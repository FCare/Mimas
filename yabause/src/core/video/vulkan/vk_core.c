#include "vk_core.h"

#include <glslang/Include/glslang_c_interface.h>
#include <glslang/Public/resource_limits_c.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "yui.h"

#ifdef _WIN32
#include <process.h>
#define kvk_getpid _getpid
#else
#include <unistd.h>
#define kvk_getpid getpid
#endif

MimasVk g_vk;
static int g_glslang_ready = 0;
void (*kvk_etape)(const char* fmt, ...) = NULL;  /* journal de démarrage (libretro/journal_plantage.c) */

/* ------------------------------------------------------------------------- */
/* Cache des programmes sur disque                                            */
/* ------------------------------------------------------------------------- */
/* Deux étages, tous deux sans effet sur l'image (mêmes programmes, mêmes octets) :
   - SPIR-V produit par glslang, rangé sous l'empreinte du texte GLSL ; le texte entier est
     gardé dans le fichier et comparé à la relecture (une collision d'empreinte retombe sur
     une compilation) ;
   - VkPipelineCache du pilote, relu à l'initialisation et réécrit à la fin, s'il vient du
     même GPU et du même pilote.
   Écritures dans un fichier temporaire puis renommage : plusieurs mimas-run peuvent partager
   le dossier. (Khronos, « Pipeline Management » : créer les pipelines tôt, garder le cache
   d'une session à l'autre.) */
static char g_cache_dir[1024];
static int g_cache_dirty = 0;  /* pipelines créés depuis la relecture du cache */
unsigned long long g_tm_glsl_ns, g_glsl_compiled, g_glsl_cached;

static int cache_on(void) {
  static int on = -1;
  if (on < 0) {
    const char* e = getenv("MIMAS_VK_CACHE");
    on = !(e && *e == '0');
  }
  return on && g_cache_dir[0];
}

void kvk_set_cache_dir(const char* dir) {
  const char* e = getenv("MIMAS_VK_CACHE_DIR");  /* mimas-run : son dossier de sauvegarde est temporaire */
  if (e && *e) dir = e;
  if (!dir) dir = "";
  snprintf(g_cache_dir, sizeof(g_cache_dir), "%s", dir);
}

static void* read_file(const char* path, size_t* size) {
  FILE* f = fopen(path, "rb");
  if (!f) return NULL;
  void* data = NULL;
  if (fseek(f, 0, SEEK_END) == 0) {
    long n = ftell(f);
    if (n > 0 && fseek(f, 0, SEEK_SET) == 0) {
      data = malloc((size_t)n);
      if (data && fread(data, 1, (size_t)n, f) != (size_t)n) { free(data); data = NULL; }
      else *size = (size_t)n;
    }
  }
  fclose(f);
  return data;
}

/* Écriture atomique : fichier temporaire propre au processus, puis renommage. */
static void write_file(const char* path, const void* a, size_t na, const void* b, size_t nb) {
  char tmp[1100];
  snprintf(tmp, sizeof(tmp), "%s.%d.tmp", path, (int)kvk_getpid());
  FILE* f = fopen(tmp, "wb");
  if (!f) return;
  int ok = fwrite(a, 1, na, f) == na && (!nb || fwrite(b, 1, nb, f) == nb);
  ok = (fclose(f) == 0) && ok;
#ifdef _WIN32
  if (ok) remove(path);
#endif
  if (!ok || rename(tmp, path) != 0) remove(tmp);
}

static void pcache_path(char* out, size_t n) { snprintf(out, n, "%s/pipelines.bin", g_cache_dir); }

static void pcache_create(void) {
  VkPipelineCacheCreateInfo ci = {VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
  void* data = NULL;
  size_t size = 0;
  if (cache_on()) {
    char path[1100];
    pcache_path(path, sizeof(path));
    data = read_file(path, &size);
    if (data) {
      /* en-tête VkPipelineCacheHeaderVersionOne : on ne rend au pilote que son propre cache */
      VkPhysicalDeviceProperties pp;
      vkGetPhysicalDeviceProperties(g_vk.gpu, &pp);
      const uint32_t* h = (const uint32_t*)data;
      if (size < 16 + VK_UUID_SIZE || h[0] < 16 + VK_UUID_SIZE || h[1] != VK_PIPELINE_CACHE_HEADER_VERSION_ONE ||
          h[2] != pp.vendorID || h[3] != pp.deviceID || memcmp((const char*)data + 16, pp.pipelineCacheUUID, VK_UUID_SIZE)) {
        free(data);
        data = NULL;
        size = 0;
      }
    }
  }
  ci.initialDataSize = size;
  ci.pInitialData = data;
  if (vkCreatePipelineCache(g_vk.device, &ci, NULL, &g_vk.pcache) != VK_SUCCESS) {
    ci.initialDataSize = 0;
    ci.pInitialData = NULL;
    if (vkCreatePipelineCache(g_vk.device, &ci, NULL, &g_vk.pcache) != VK_SUCCESS) g_vk.pcache = VK_NULL_HANDLE;
  }
  free(data);
  g_cache_dirty = 0;
}

void kvk_pipeline_created(void) {
  g_cache_dirty = 1;
  if (kvk_etape) kvk_etape("pipeline created");
}

/* Cache du pilote réécrit sur disque s'il a reçu des pipelines depuis la relecture. */
void kvk_pipeline_cache_save(void) {
  if (!g_vk.pcache || !g_cache_dirty || !cache_on()) return;
  size_t size = 0;
  if (vkGetPipelineCacheData(g_vk.device, g_vk.pcache, &size, NULL) != VK_SUCCESS || size == 0) return;
  void* data = malloc(size);
  if (data && vkGetPipelineCacheData(g_vk.device, g_vk.pcache, &size, data) == VK_SUCCESS) {
    char path[1100];
    pcache_path(path, sizeof(path));
    write_file(path, data, size, NULL, 0);
    g_cache_dirty = 0;
  }
  free(data);
}

static unsigned long long fnv64(const void* p, size_t n, unsigned long long h) {
  const unsigned char* c = (const unsigned char*)p;
  for (size_t i = 0; i < n; ++i) h = (h ^ c[i]) * 1099511628211ull;
  return h;
}

/* Fichier SPIR-V : "KSPV", étape, longueur du texte, texte, puis les mots SPIR-V. */
static void spirv_path(char* out, size_t n, const char* source, uint32_t stage) {
  unsigned long long h = fnv64(&stage, sizeof(stage), 14695981039346656037ull);
  h = fnv64(source, strlen(source), h);
  snprintf(out, n, "%s/spirv-%016llx.bin", g_cache_dir, h);
}

static VkShaderModule spirv_load(const char* source, uint32_t stage) {
  if (!cache_on()) return VK_NULL_HANDLE;
  char path[1100];
  spirv_path(path, sizeof(path), source, stage);
  size_t size = 0;
  unsigned char* d = (unsigned char*)read_file(path, &size);
  if (!d) return VK_NULL_HANDLE;
  VkShaderModule m = VK_NULL_HANDLE;
  const size_t len = strlen(source);
  uint32_t hdr[3];
  if (size >= 12) memcpy(hdr, d, 12);
  if (size > 12 + len && memcmp(hdr, "KSPV", 4) == 0 && hdr[1] == stage && hdr[2] == len && memcmp(d + 12, source, len) == 0 &&
      (size - 12 - len) % 4 == 0) {
    VkShaderModuleCreateInfo smi = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    smi.codeSize = size - 12 - len;
    uint32_t* code = (uint32_t*)malloc(smi.codeSize);  /* aligné sur 4 octets */
    if (code) {
      memcpy(code, d + 12 + len, smi.codeSize);
      smi.pCode = code;
      if (vkCreateShaderModule(g_vk.device, &smi, NULL, &m) != VK_SUCCESS) m = VK_NULL_HANDLE;
      free(code);
    }
  }
  free(d);
  return m;
}

static void spirv_store(const char* source, uint32_t stage, const void* code, size_t bytes) {
  if (!cache_on()) return;
  char path[1100];
  spirv_path(path, sizeof(path), source, stage);
  const size_t len = strlen(source);
  unsigned char* buf = (unsigned char*)malloc(12 + len);
  if (!buf) return;
  uint32_t hdr[3] = {0, stage, (uint32_t)len};
  memcpy(hdr, "KSPV", 4);
  memcpy(buf, hdr, 12);
  memcpy(buf + 12, source, len);
  write_file(path, buf, 12 + len, code, bytes);
  free(buf);
}

int kvk_init(const struct retro_hw_render_interface_vulkan* iface) {
  memset(&g_vk, 0, sizeof(g_vk));
  if (!iface || iface->interface_type != RETRO_HW_RENDER_INTERFACE_VULKAN) return 0;
  volkInitializeCustom(iface->get_instance_proc_addr);
  volkLoadInstanceOnly(iface->instance);
  volkLoadDevice(iface->device);
  g_vk.iface = iface;
  g_vk.device = iface->device;
  g_vk.gpu = iface->gpu;
  g_vk.queue = iface->queue;
  g_vk.queue_family = iface->queue_index;
  if (kvk_etape) {
    VkPhysicalDeviceProperties pp;
    vkGetPhysicalDeviceProperties(g_vk.gpu, &pp);
    kvk_etape("GPU %s, driver 0x%x, Vulkan %u.%u.%u", pp.deviceName, pp.driverVersion, VK_VERSION_MAJOR(pp.apiVersion),
              VK_VERSION_MINOR(pp.apiVersion), VK_VERSION_PATCH(pp.apiVersion));
  }
  vkGetPhysicalDeviceMemoryProperties(g_vk.gpu, &g_vk.mem_props);
  /* Essai : les types de mémoire de PowerVR (Pixel 10), où la mémoire en cache n'est pas cohérente. */
  if (getenv("MIMAS_VK_MEMOIRE_POWERVR"))
    for (uint32_t i = 0; i < g_vk.mem_props.memoryTypeCount; ++i)
      if (g_vk.mem_props.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_HOST_CACHED_BIT)
        g_vk.mem_props.memoryTypes[i].propertyFlags &= ~VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
  VkCommandPoolCreateInfo pci = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
  pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  pci.queueFamilyIndex = g_vk.queue_family;
  if (vkCreateCommandPool(g_vk.device, &pci, NULL, &g_vk.pool) != VK_SUCCESS) return 0;
  pcache_create();
  if (!g_glslang_ready) g_glslang_ready = glslang_initialize_process();
  return 1;
}

void kvk_deinit(void) {
  if (!g_vk.device) return;
  vkDeviceWaitIdle(g_vk.device);
  if (g_vk.pcache) {
    kvk_pipeline_cache_save();
    vkDestroyPipelineCache(g_vk.device, g_vk.pcache, NULL);
  }
  if (g_vk.pool) vkDestroyCommandPool(g_vk.device, g_vk.pool, NULL);
  memset(&g_vk, 0, sizeof(g_vk));
}

uint32_t kvk_memory_type(uint32_t type_bits, VkMemoryPropertyFlags flags) {
  for (uint32_t i = 0; i < g_vk.mem_props.memoryTypeCount; ++i)
    if ((type_bits & (1u << i)) && (g_vk.mem_props.memoryTypes[i].propertyFlags & flags) == flags) return i;
  /* « Rapide pour le GPU » n'est qu'un souhait. Mémoire lisible par le processeur : jamais un autre type à la
     place, le pilote PowerVR (Pixel 10) appelle un pointeur nul quand vkMapMemory reçoit une mémoire du GPU seul. */
  if (flags == VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)
    for (uint32_t i = 0; i < g_vk.mem_props.memoryTypeCount; ++i)
      if (type_bits & (1u << i)) return i;
  return KVK_NO_MEMORY_TYPE;
}

int kvk_image_create(KvkImage* img, uint32_t w, uint32_t h, VkFormat format, VkImageUsageFlags usage) {
  memset(img, 0, sizeof(*img));
  VkImageCreateInfo ici = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
  ici.imageType = VK_IMAGE_TYPE_2D;
  ici.format = format;
  ici.extent.width = w;
  ici.extent.height = h;
  ici.extent.depth = 1;
  ici.mipLevels = 1;
  ici.arrayLayers = 1;
  ici.samples = VK_SAMPLE_COUNT_1_BIT;
  ici.tiling = VK_IMAGE_TILING_OPTIMAL;
  ici.usage = usage;
  ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  if (vkCreateImage(g_vk.device, &ici, NULL, &img->image) != VK_SUCCESS) return 0;
  VkMemoryRequirements req;
  vkGetImageMemoryRequirements(g_vk.device, img->image, &req);
  VkMemoryAllocateInfo mai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
  mai.allocationSize = req.size;
  mai.memoryTypeIndex = kvk_memory_type(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  if (vkAllocateMemory(g_vk.device, &mai, NULL, &img->memory) != VK_SUCCESS) return 0;
  vkBindImageMemory(g_vk.device, img->image, img->memory, 0);
  VkImageViewCreateInfo vci = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
  vci.image = img->image;
  vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
  vci.format = format;
  vci.components.r = VK_COMPONENT_SWIZZLE_R;
  vci.components.g = VK_COMPONENT_SWIZZLE_G;
  vci.components.b = VK_COMPONENT_SWIZZLE_B;
  vci.components.a = VK_COMPONENT_SWIZZLE_A;
  vci.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  vci.subresourceRange.levelCount = 1;
  vci.subresourceRange.layerCount = 1;
  if (vkCreateImageView(g_vk.device, &vci, NULL, &img->view) != VK_SUCCESS) return 0;
  img->view_info = vci;
  img->width = w;
  img->height = h;
  img->format = format;
  return 1;
}

void kvk_image_destroy(KvkImage* img) {
  if (!g_vk.device) return;
  if (img->view) vkDestroyImageView(g_vk.device, img->view, NULL);
  if (img->image) vkDestroyImage(g_vk.device, img->image, NULL);
  if (img->memory) vkFreeMemory(g_vk.device, img->memory, NULL);
  memset(img, 0, sizeof(*img));
}

void kvk_image_barrier(VkCommandBuffer cmd, VkImage image, VkImageLayout from, VkImageLayout to,
                       VkAccessFlags src_access, VkAccessFlags dst_access,
                       VkPipelineStageFlags src_stage, VkPipelineStageFlags dst_stage) {
  VkImageMemoryBarrier b = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
  b.oldLayout = from;
  b.newLayout = to;
  b.srcAccessMask = src_access;
  b.dstAccessMask = dst_access;
  b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  b.image = image;
  b.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  b.subresourceRange.levelCount = 1;
  b.subresourceRange.layerCount = 1;
  vkCmdPipelineBarrier(cmd, src_stage, dst_stage, 0, 0, NULL, 0, NULL, 1, &b);
}

#include <time.h>
static unsigned long long core_now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (unsigned long long)t.tv_sec * 1000000000ull + t.tv_nsec; }
static VkShaderModule compile_glsl(const char* source, VkShaderStageFlagBits stage, const char* name);
VkShaderModule kvk_compile_glsl(const char* source, VkShaderStageFlagBits stage, const char* name) {
  const unsigned long long t0 = core_now_ns();
  if (kvk_etape) kvk_etape("shader %s", name);
  VkShaderModule m = spirv_load(source, (uint32_t)stage);
  if (m) g_glsl_cached++;
  else {
    m = compile_glsl(source, stage, name);
    if (m) g_glsl_compiled++;
  }
  g_tm_glsl_ns += core_now_ns() - t0;
  if (kvk_etape) kvk_etape("shader %s: %s", name, m ? "ok" : "FAILED");
  return m;
}

static VkShaderModule compile_glsl(const char* source, VkShaderStageFlagBits stage, const char* name) {
  glslang_stage_t gstage = stage == VK_SHADER_STAGE_COMPUTE_BIT  ? GLSLANG_STAGE_COMPUTE
                           : stage == VK_SHADER_STAGE_VERTEX_BIT ? GLSLANG_STAGE_VERTEX
                                                                 : GLSLANG_STAGE_FRAGMENT;
  glslang_input_t input;
  memset(&input, 0, sizeof(input));
  input.language = GLSLANG_SOURCE_GLSL;
  input.stage = gstage;
  input.client = GLSLANG_CLIENT_VULKAN;
  input.client_version = GLSLANG_TARGET_VULKAN_1_1;
  input.target_language = GLSLANG_TARGET_SPV;
  input.target_language_version = GLSLANG_TARGET_SPV_1_3;
  input.code = source;
  input.default_version = 450;
  input.default_profile = GLSLANG_NO_PROFILE;
  input.messages = GLSLANG_MSG_DEFAULT_BIT;
  input.resource = glslang_default_resource();
  glslang_shader_t* sh = glslang_shader_create(&input);
  VkShaderModule module = VK_NULL_HANDLE;
  if (!glslang_shader_preprocess(sh, &input) || !glslang_shader_parse(sh, &input)) {
    YuiMsg("[vulkan] shader %s : %s\n", name, glslang_shader_get_info_log(sh));
    glslang_shader_delete(sh);
    return VK_NULL_HANDLE;
  }
  glslang_program_t* prog = glslang_program_create();
  glslang_program_add_shader(prog, sh);
  if (!glslang_program_link(prog, GLSLANG_MSG_SPV_RULES_BIT | GLSLANG_MSG_VULKAN_RULES_BIT)) {
    YuiMsg("[vulkan] shader %s (édition de liens) : %s\n", name, glslang_program_get_info_log(prog));
  } else {
    glslang_program_SPIRV_generate(prog, gstage);
    VkShaderModuleCreateInfo smi = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    smi.codeSize = glslang_program_SPIRV_get_size(prog) * sizeof(unsigned int);
    smi.pCode = glslang_program_SPIRV_get_ptr(prog);
    if (vkCreateShaderModule(g_vk.device, &smi, NULL, &module) == VK_SUCCESS)
      spirv_store(source, (uint32_t)stage, smi.pCode, smi.codeSize);
    else
      module = VK_NULL_HANDLE;
  }
  glslang_program_delete(prog);
  glslang_shader_delete(sh);
  return module;
}

/* ------------------------------------------------------------------------- */
/* Temps GPU par tampon de commandes                                          */
/* ------------------------------------------------------------------------- */
#include <stdlib.h>
static int timer_on = -1;
static double timer_period = 1.0;
static unsigned long long timer_ns[2], timer_n[2], timer_max[2];
static void timer_init(void) {
  if (timer_on >= 0) return;
  timer_on = getenv("MIMAS_TIMING") != NULL;
  VkPhysicalDeviceProperties pp;
  vkGetPhysicalDeviceProperties(g_vk.gpu, &pp);
  timer_period = pp.limits.timestampPeriod;
  if (!pp.limits.timestampComputeAndGraphics) timer_on = 0;
}
void kvk_timer_begin(KvkGpuTimer* t, VkCommandBuffer cmd, int kind) {
  timer_init();
  if (!timer_on) return;
  if (!t->pool) {
    VkQueryPoolCreateInfo qi = {VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
    qi.queryType = VK_QUERY_TYPE_TIMESTAMP;
    qi.queryCount = 2;
    if (vkCreateQueryPool(g_vk.device, &qi, NULL, &t->pool) != VK_SUCCESS) { t->pool = VK_NULL_HANDLE; return; }
  } else if (t->pending) {
    uint64_t v[2] = {0, 0};
    if (vkGetQueryPoolResults(g_vk.device, t->pool, 0, 2, sizeof(v), v, sizeof(uint64_t), VK_QUERY_RESULT_64_BIT) == VK_SUCCESS && v[1] >= v[0]) {
      const unsigned long long ns = (unsigned long long)((double)(v[1] - v[0]) * timer_period);
      const int k = (t->pending - 1) & 1;
      timer_ns[k] += ns;
      timer_n[k]++;
      if (ns > timer_max[k]) timer_max[k] = ns;
    }
  }
  vkCmdResetQueryPool(cmd, t->pool, 0, 2);
  vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, t->pool, 0);
  t->pending = 1 + (kind & 1);
}
void kvk_timer_end(KvkGpuTimer* t, VkCommandBuffer cmd) {
  if (timer_on > 0 && t->pool && t->pending) vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, t->pool, 1);
}
/* Repères entre passes : un groupe (tampon de l'image, lot VDP1...) par appelant. */
#define KVK_GROUPS 4
static struct {
  const char* group;
  const char* const* names;
  unsigned long long ns[KVK_MARKS], n[KVK_MARKS], max[KVK_MARKS];
} marks_acc[KVK_GROUPS];
static int marks_group(const char* group, const char* const* names) {
  for (int g = 0; g < KVK_GROUPS; ++g) {
    if (marks_acc[g].group == group) return g;
    if (!marks_acc[g].group) {
      marks_acc[g].group = group;
      marks_acc[g].names = names;
      return g;
    }
  }
  return -1;
}
void kvk_marks_begin(KvkMarks* m, VkCommandBuffer cmd, const char* group, const char* const* names) {
  timer_init();
  if (timer_on <= 0) return;
  const int g = marks_group(group, names);
  if (g < 0) return;
  if (!m->pool) {
    VkQueryPoolCreateInfo qi = {VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
    qi.queryType = VK_QUERY_TYPE_TIMESTAMP;
    qi.queryCount = KVK_MARKS;
    if (vkCreateQueryPool(g_vk.device, &qi, NULL, &m->pool) != VK_SUCCESS) { m->pool = VK_NULL_HANDLE; return; }
  } else if (m->pending) {
    /* valeur puis disponibilité, par repère */
    uint64_t v[KVK_MARKS][2];
    memset(v, 0, sizeof(v));
    vkGetQueryPoolResults(g_vk.device, m->pool, 0, KVK_MARKS, sizeof(v), v, sizeof(v[0]),
                          VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WITH_AVAILABILITY_BIT);
    if (v[0][1]) {
      uint64_t prev = v[0][0];
      for (int i = 1; i < KVK_MARKS; ++i) {
        if (!v[i][1] || v[i][0] < prev) continue;
        const unsigned long long ns = (unsigned long long)((double)(v[i][0] - prev) * timer_period);
        marks_acc[g].ns[i] += ns;
        marks_acc[g].n[i]++;
        if (ns > marks_acc[g].max[i]) marks_acc[g].max[i] = ns;
        prev = v[i][0];
      }
    }
  }
  vkCmdResetQueryPool(cmd, m->pool, 0, KVK_MARKS);
  vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, m->pool, 0);
  m->pending = 1;
}
void kvk_mark(KvkMarks* m, VkCommandBuffer cmd, int index) {
  if (timer_on > 0 && m->pool && m->pending && index > 0 && index < KVK_MARKS)
    vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, m->pool, (uint32_t)index);
}

void kvk_timer_report(void) {
  YuiMsg("[temps] programmes GLSL : %llu compilés, %llu repris du cache sur disque, %.3f s\n", g_glsl_compiled, g_glsl_cached,
         (double)g_tm_glsl_ns / 1e9);
  if (timer_on <= 0) return;
  for (int k = 0; k < 2; ++k)
    if (timer_n[k])
      YuiMsg("[temps] GPU, %s : %llu tampons de commandes, %.3f ms en moyenne, %.3f ms au plus\n", k ? "lots VDP1 et RBG" : "image (plans NBG, composition, sortie)",
             timer_n[k], (double)timer_ns[k] / (double)timer_n[k] / 1e6, (double)timer_max[k] / 1e6);
  for (int g = 0; g < KVK_GROUPS && marks_acc[g].group; ++g)
    for (int i = 1; i < KVK_MARKS; ++i)
      if (marks_acc[g].n[i] && marks_acc[g].names && marks_acc[g].names[i - 1])
        YuiMsg("[temps] GPU, %s, %s : %llu fois, %.3f ms en moyenne, %.3f ms au plus\n", marks_acc[g].group, marks_acc[g].names[i - 1],
               marks_acc[g].n[i], (double)marks_acc[g].ns[i] / (double)marks_acc[g].n[i] / 1e6, (double)marks_acc[g].max[i] / 1e6);
}

/* Android : mêmes appels au pilote qu'avant les protections ci-dessous (attente sans fin, barrière toujours attendue).
   Avec elles, des jeux ne démarraient plus par intermittence sur Pixel 10 (PowerVR), et redémarraient sans elles
   (26 et 27 décembre 2026) ; lequel des appels gêne ce pilote n'est pas établi. Même règle dans vulkan_host.cpp. */
#ifdef __ANDROID__
#define PROTEGER 0
#else
#define PROTEGER 1
#endif

static int envoyer(VkCommandBuffer cmd, VkFence fence, const char* quoi) {
  VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO};
  si.commandBufferCount = 1;
  si.pCommandBuffers = &cmd;
  VkResult r = vkQueueSubmit(g_vk.queue, 1, &si, fence);
  if (r != VK_SUCCESS) fprintf(stderr, "[vulkan] envoi refusé (%s) : erreur %d\n", quoi, (int)r);
  return !PROTEGER || r == VK_SUCCESS;
}

/* Envoi d'un tampon de commandes ; 0 si le pilote le refuse (la barrière ne sera alors jamais signalée). */
int kvk_envoyer(VkCommandBuffer cmd, VkFence fence, const char* quoi) {
  if (g_vk.iface->lock_queue) g_vk.iface->lock_queue(g_vk.iface->handle);
  int ok = envoyer(cmd, fence, quoi);
  if (g_vk.iface->unlock_queue) g_vk.iface->unlock_queue(g_vk.iface->handle);
  return ok;
}

/* Envoi, puis attente de la file, sans rendre la file entre les deux. */
void kvk_envoyer_et_finir(VkCommandBuffer cmd, const char* quoi) {
  if (g_vk.iface->lock_queue) g_vk.iface->lock_queue(g_vk.iface->handle);
  envoyer(cmd, VK_NULL_HANDLE, quoi);
  vkQueueWaitIdle(g_vk.queue);
  if (g_vk.iface->unlock_queue) g_vk.iface->unlock_queue(g_vk.iface->handle);
}

/* Attente d'une barrière. Sur PC, jamais sans fin ni sans un mot : un GPU muet une minute arrête le programme, avec sa trace. */
void kvk_attendre(VkFence fence, const char* quoi) {
  for (int s = 10;; s += 10) {
    VkResult r = vkWaitForFences(g_vk.device, 1, &fence, VK_TRUE, PROTEGER ? 10000000000ull : UINT64_MAX);
    if (r == VK_SUCCESS) return;
    fprintf(stderr, "[vulkan] attente du GPU (%s), %d s : résultat %d\n", quoi, s, (int)r);
    if (r != VK_TIMEOUT) return;
    if (PROTEGER && s >= 60) abort();
  }
}
