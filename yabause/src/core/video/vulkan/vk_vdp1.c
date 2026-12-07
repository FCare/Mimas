/*  VDP1 en Vulkan : les parties propres au rendu de vdp1_compute.c.

    Même découpage qu'en OpenGL : les programmes compute sont les mêmes sources
    GLSL (vdp1_prog_compute*.h ; seuls les uniformes deviennent des constantes
    poussées, voir vdp1_shader_uniforms.h), avec les mêmes liaisons :
      0 tampon d'image (image de stockage), 1 maillage, 2 liste de lignes,
      3 mémoire VDP1, 6 commande (voie agrandie) ; relecture : 1 tampon.

    Ordonnancement : chaque appel d'OpenGL (glDispatchCompute, glBufferSubData)
    devient une commande enregistrée dans le lot courant ; les données
    transmises (lignes, commande, mémoire VDP1) sont recopiées dans un anneau
    visible du processeur, une tranche par lot. Une barrière mémoire précède
    chaque répartition, comme les glMemoryBarrier d'OpenGL.
*/
#include "vk_snap_names.h"
#include "vk_live_names.h"  /* état VDP2 vivant (composition, VDP1) */

#include <stdlib.h>
#include <string.h>

#include "vk_vdp1.h"
#include "vdp1_compute.h"
#include "vdp1.h"
#include "ygl.h"
#include "yui.h"
#include "vk_vdp1_fil.h"  /* état du fil VDP1 */

extern Ygl* _Ygl;
extern const char** vdp1_program_source(int progId);
extern int vdp1_current_program(void);
extern int vdp1_tex_ratio(void);
extern void vdp1_reset_current_program(void);

/* Même disposition que cmd_poly (vdp1_compute.c) et cmdparameter_struct (GLSL). */
typedef struct {
  u32 CMDPMOD;
  u32 CMDSRCA;
  u32 CMDSIZE;
  s32 CMDXA;
  s32 CMDYA;
  s32 CMDXB;
  s32 CMDYB;
  u32 CMDCOLR;
  float G[6];
  u32 misc;
  u32 idx;
} cmd_poly;
typedef char kvk_cmd_poly_size_check[(sizeof(cmd_poly) == 64) ? 1 : -1];

/* Constantes poussées : mêmes dispositions que vdp1_shader_uniforms.h (std430). */
typedef struct {
  s32 usrClip[4];
  s32 sysClip[2];
  s32 bound[2];
  u32 is8bit, antialiased;
  s32 nbLines, nbLineDraw;
  s32 dieLine;  /* double entrelacement : parité des lignes tracées (DIL), -1 sans DIE */
} Vk1LinePush;
typedef struct {
  s32 usrClip[4];
  s32 sysClip[2];
  s32 tl[2];
  float upscale[2];
  u32 is8bit;
} Vk1DrawPush;
typedef struct {
  float upscale[2];
  s32 rangee;   /* points par rangée du tampon matériel : 1024 en 8 bits haute résolution, 512 sinon */
} Vk1RWPush;
typedef struct {
  float col[4];
  s32 limits[4];
} Vk1ClearPush;

#define VK1_BATCHES 6
#define VK1_SLOT (4u << 20)                                /* anneau : 8 Mo par lot */
#define VK1_LINES_RANGE (NB_LINE_MAX_PER_DRAW * sizeof(cmd_poly))
#define VK1_LOCAL 8                                        /* local_size de vdp1_compute.c */

typedef struct {
  VkBuffer buffer;
  VkDeviceMemory memory;
  void* mapped;
  VkDeviceSize size;
} Vk1Buffer;

typedef struct {
  VkCommandBuffer cmd;
  VkFence fence;
  int recording, submitted;
  unsigned gen;       /* enregistrements commencés (repères de temps : un lot mesuré par enregistrement) */
  VkDeviceSize used;  /* octets utilisés dans la tranche de ce lot */
  void* timer;        /* mesure du temps GPU (KRONOS_TIMING) */
} Vk1Batch;

enum { L_DRAW = 0, L_CLEAR, L_WRITE, L_READ, L_COUNT };

static struct {
  int ready;
  unsigned w, h;
  KvkImage fb[2], mesh[2], access[2];
  Vk1Buffer ram, ring, readback;
  VkDeviceSize align;
  Vk1Batch batch[VK1_BATCHES];
  int cur;
  VkDescriptorSetLayout set_layout[L_COUNT];
  VkPipelineLayout layout[L_COUNT];
  VkDescriptorPool pool;
  VkDescriptorSet set[L_COUNT][2];
  VkPipeline pipe[NB_PRG];
  char failed[NB_PRG];  /* compilation ratée : ne pas réessayer à chaque tracé */
  /* état fixé par startVdp1Render, comme les liaisons OpenGL */
  int prog, frame, upscale_path;
  Vk1LinePush line;
  Vk1DrawPush draw;
  u32 read_buf[2][0x40000];   /* tampon de 256 Ko : un point par entrée (mots en 16 bits, octets en 8 bits) */
} V;

/* ------------------------------------------------------------------------- */

static int vk1_buffer(Vk1Buffer* b, VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags flags) {
  memset(b, 0, sizeof(*b));
  VkBufferCreateInfo bci = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
  bci.size = size;
  bci.usage = usage;
  if (vkCreateBuffer(g_vk.device, &bci, NULL, &b->buffer) != VK_SUCCESS) return 0;
  VkMemoryRequirements req;
  vkGetBufferMemoryRequirements(g_vk.device, b->buffer, &req);
  VkMemoryAllocateInfo mai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
  mai.allocationSize = req.size;
  mai.memoryTypeIndex = kvk_memory_type(req.memoryTypeBits, flags);
  if (vkAllocateMemory(g_vk.device, &mai, NULL, &b->memory) != VK_SUCCESS) return 0;
  vkBindBufferMemory(g_vk.device, b->buffer, b->memory, 0);
  if (flags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) vkMapMemory(g_vk.device, b->memory, 0, size, 0, &b->mapped);
  b->size = size;
  return 1;
}

static void vk1_buffer_destroy(Vk1Buffer* b) {
  if (!b->buffer) return;
  vkDestroyBuffer(g_vk.device, b->buffer, NULL);
  vkFreeMemory(g_vk.device, b->memory, NULL);
  memset(b, 0, sizeof(*b));
}

static void submit(VkCommandBuffer cmd, VkFence fence) {
  VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO};
  si.commandBufferCount = 1;
  si.pCommandBuffers = &cmd;
  if (g_vk.iface->lock_queue) g_vk.iface->lock_queue(g_vk.iface->handle);
  vkQueueSubmit(g_vk.queue, 1, &si, fence);
  if (g_vk.iface->unlock_queue) g_vk.iface->unlock_queue(g_vk.iface->handle);
}

static Vk1Batch* begin(void) {
  Vk1Batch* b = &V.batch[V.cur];
  if (b->recording) return b;
  if (b->submitted) {
    vkWaitForFences(g_vk.device, 1, &b->fence, VK_TRUE, UINT64_MAX);
    b->submitted = 0;
  }
  vkResetFences(g_vk.device, 1, &b->fence);
  vkResetCommandBuffer(b->cmd, 0);
  VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vkBeginCommandBuffer(b->cmd, &bi);
  { static KvkGpuTimer bt[VK1_BATCHES]; kvk_timer_begin(&bt[V.cur], b->cmd, 1); b->timer = &bt[V.cur]; }
  b->recording = 1;
  b->gen++;
  b->used = 0;
  return b;
}

/* Mesure (KRONOS_VK_TRACE) : soumissions et attentes du GPU par le fil principal. */
static unsigned long long g_flushes, g_waits, g_reads, g_wait_ns;
#include <time.h>
static unsigned long long now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (unsigned long long)t.tv_sec * 1000000000ull + t.tv_nsec; }
void vk1_report(void) {
  if (getenv("KRONOS_VK_TRACE"))
    YuiMsg("[vdp1] %llu soumissions, %llu attentes (%llu relectures), %.2f s d'attente\n", g_flushes, g_waits, g_reads, g_wait_ns / 1e9);
}

void vk1_flush(int wait) {
  if (!V.ready) return;
  g_flushes++;
  if (wait) g_waits++;
  unsigned long long t0 = wait ? now_ns() : 0;
  Vk1Batch* b = &V.batch[V.cur];
  if (b->recording) {
    if (b->timer) kvk_timer_end((KvkGpuTimer*)b->timer, b->cmd);
    vkEndCommandBuffer(b->cmd);
    submit(b->cmd, b->fence);
    b->recording = 0;
    b->submitted = 1;
    V.cur = (V.cur + 1) % VK1_BATCHES;
  }
  if (wait) {
    for (int i = 0; i < VK1_BATCHES; ++i)
      if (V.batch[i].submitted) {
        vkWaitForFences(g_vk.device, 1, &V.batch[i].fence, VK_TRUE, UINT64_MAX);
        V.batch[i].submitted = 0;
      }
    g_wait_ns += now_ns() - t0;
  }
}

/* Place `size` octets dans la tranche du lot courant ; renvoie le décalage
   absolu dans l'anneau. Tranche pleine : le lot part et le suivant prend le relais. */
static VkDeviceSize ring_alloc(VkDeviceSize size, void** ptr) {
  Vk1Batch* b = begin();
  VkDeviceSize off = (b->used + V.align - 1) & ~(V.align - 1);
  if (off + size > VK1_SLOT) {
    vk1_flush(0);
    b = begin();
    off = 0;
  }
  b->used = off + size;
  VkDeviceSize abs_off = (VkDeviceSize)V.cur * VK1_SLOT + off;
  *ptr = (char*)V.ring.mapped + abs_off;
  return abs_off;
}

/* glMemoryBarrier : tout ce qui précède (calcul, transferts) est visible. */
static void barrier(VkCommandBuffer cmd) {
  VkMemoryBarrier mb = {VK_STRUCTURE_TYPE_MEMORY_BARRIER};
  mb.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
  mb.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_READ_BIT |
                     VK_ACCESS_TRANSFER_WRITE_BIT;
  vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
                       VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
}

static int layout_of(int progId) {
  switch (progId) {
    case WRITE: return L_WRITE;
    case READ: return L_READ;
    case CLEAR:
    case CLEAR_MESH: return L_CLEAR;
    default: return L_DRAW;
  }
}

static VkPipeline pipeline(int progId) {
  if (V.pipe[progId]) return V.pipe[progId];
  if (V.failed[progId]) return VK_NULL_HANDLE;
  V.failed[progId] = 1;
  const char** src = vdp1_program_source(progId);
  size_t len = 1;
  for (int i = 0; i < 6 && src[i]; ++i) len += strlen(src[i]);
  char* all = (char*)malloc(len);
  all[0] = 0;
  for (int i = 0; i < 6 && src[i]; ++i) strcat(all, src[i]);
  char name[48];
  snprintf(name, sizeof(name), "VDP1 %d", progId);
  VkShaderModule cs = kvk_compile_glsl(all, VK_SHADER_STAGE_COMPUTE_BIT, name);
  free(all);
  if (!cs) return VK_NULL_HANDLE;
  VkComputePipelineCreateInfo cpi = {VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
  cpi.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  cpi.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
  cpi.stage.module = cs;
  cpi.stage.pName = "main";
  cpi.layout = V.layout[layout_of(progId)];
  if (vkCreateComputePipelines(g_vk.device, g_vk.pcache, 1, &cpi, NULL, &V.pipe[progId]) == VK_SUCCESS) kvk_pipeline_created();
  vkDestroyShaderModule(g_vk.device, cs, NULL);
  if (V.pipe[progId]) V.failed[progId] = 0;
  return V.pipe[progId];
}

static void write_image(VkDescriptorSet set, uint32_t binding, VkImageView view) {
  VkDescriptorImageInfo ii = {VK_NULL_HANDLE, view, VK_IMAGE_LAYOUT_GENERAL};
  VkWriteDescriptorSet w = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
  w.dstSet = set;
  w.dstBinding = binding;
  w.descriptorCount = 1;
  w.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
  w.pImageInfo = &ii;
  vkUpdateDescriptorSets(g_vk.device, 1, &w, 0, NULL);
}

static void write_buffer(VkDescriptorSet set, uint32_t binding, VkDescriptorType type, VkBuffer buf, VkDeviceSize range) {
  VkDescriptorBufferInfo bi = {buf, 0, range};
  VkWriteDescriptorSet w = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
  w.dstSet = set;
  w.dstBinding = binding;
  w.descriptorCount = 1;
  w.descriptorType = type;
  w.pBufferInfo = &bi;
  vkUpdateDescriptorSets(g_vk.device, 1, &w, 0, NULL);
}

static void make_layout(int id, const VkDescriptorSetLayoutBinding* b, uint32_t n) {
  VkDescriptorSetLayoutCreateInfo dli = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
  dli.bindingCount = n;
  dli.pBindings = b;
  vkCreateDescriptorSetLayout(g_vk.device, &dli, NULL, &V.set_layout[id]);
  VkPushConstantRange pr = {VK_SHADER_STAGE_COMPUTE_BIT, 0, 64};
  VkPipelineLayoutCreateInfo pli = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  pli.setLayoutCount = 1;
  pli.pSetLayouts = &V.set_layout[id];
  pli.pushConstantRangeCount = 1;
  pli.pPushConstantRanges = &pr;
  vkCreatePipelineLayout(g_vk.device, &pli, NULL, &V.layout[id]);
}

static void destroy_images(void) {
  for (int i = 0; i < 2; ++i) {
    kvk_image_destroy(&V.fb[i]);
    kvk_image_destroy(&V.mesh[i]);
    kvk_image_destroy(&V.access[i]);
  }
}

static void vk1x_deinit(void);
static void vk1x_images_changees(void);
void vk1_deinit(void) {
  if (!V.ready) return;
  vk1_report();
  vk1x_deinit();
  vk1_flush(1);
  vkDeviceWaitIdle(g_vk.device);
  VkDevice d = g_vk.device;
  for (int i = 0; i < NB_PRG; ++i)
    if (V.pipe[i]) vkDestroyPipeline(d, V.pipe[i], NULL);
  for (int i = 0; i < L_COUNT; ++i) {
    vkDestroyPipelineLayout(d, V.layout[i], NULL);
    vkDestroyDescriptorSetLayout(d, V.set_layout[i], NULL);
  }
  vkDestroyDescriptorPool(d, V.pool, NULL);
  for (int i = 0; i < VK1_BATCHES; ++i) {
    vkFreeCommandBuffers(d, g_vk.pool, 1, &V.batch[i].cmd);
    vkDestroyFence(d, V.batch[i].fence, NULL);
  }
  destroy_images();
  vk1_buffer_destroy(&V.ram);
  vk1_buffer_destroy(&V.ring);
  vk1_buffer_destroy(&V.readback);
  memset(&V, 0, sizeof(V));
}

int vk1_ready(void) { return V.ready; }
VkImageView vk1_fb_view(int frame) { return V.fb[frame & 1].view; }
VkImageView vk1_mesh_view(int frame) { return V.mesh[frame & 1].view; }

/* Objets indépendants de la taille du tampon d'image. */
static int vk1_init_once(void) {
  if (V.ready) return 1;
  if (!g_vk.device || !g_vk.iface) return 0;
  VkPhysicalDeviceProperties props;
  vkGetPhysicalDeviceProperties(g_vk.gpu, &props);
  V.align = props.limits.minStorageBufferOffsetAlignment;
  if (props.limits.minUniformBufferOffsetAlignment > V.align) V.align = props.limits.minUniformBufferOffsetAlignment;
  if (V.align < 16) V.align = 16;
  if (!vk1_buffer(&V.ram, 0x80000, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                  VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) ||
      !vk1_buffer(&V.ring, (VkDeviceSize)VK1_BATCHES * VK1_SLOT + VK1_LINES_RANGE,
                  VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                  VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) ||
      !vk1_buffer(&V.readback, 0x40000 * 4, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                  VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT) &&
          !vk1_buffer(&V.readback, 0x40000 * 4, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT))
    return 0;
  VkCommandBufferAllocateInfo cai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
  cai.commandPool = g_vk.pool;
  cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cai.commandBufferCount = 1;
  VkFenceCreateInfo fci = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
  for (int i = 0; i < VK1_BATCHES; ++i) {
    vkAllocateCommandBuffers(g_vk.device, &cai, &V.batch[i].cmd);
    vkCreateFence(g_vk.device, &fci, NULL, &V.batch[i].fence);
  }
  const VkShaderStageFlags cs = VK_SHADER_STAGE_COMPUTE_BIT;
  VkDescriptorSetLayoutBinding draw[5] = {{0, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, cs, NULL},
                                          {1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, cs, NULL},
                                          {2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, 1, cs, NULL},
                                          {3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, cs, NULL},
                                          {6, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, 1, cs, NULL}};
  VkDescriptorSetLayoutBinding two_img[2] = {{0, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, cs, NULL},
                                             {1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, cs, NULL}};
  VkDescriptorSetLayoutBinding read[2] = {{0, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, cs, NULL},
                                          {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, cs, NULL}};
  make_layout(L_DRAW, draw, 5);
  make_layout(L_CLEAR, two_img, 2);
  make_layout(L_WRITE, two_img, 2);
  make_layout(L_READ, read, 2);
  VkDescriptorPoolSize ps[3] = {{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 16},
                                {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 8},
                                {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, 8}};
  VkDescriptorPoolCreateInfo dpi = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
  dpi.maxSets = 2 * L_COUNT;
  dpi.poolSizeCount = 3;
  dpi.pPoolSizes = ps;
  vkCreateDescriptorPool(g_vk.device, &dpi, NULL, &V.pool);
  for (int l = 0; l < L_COUNT; ++l)
    for (int f = 0; f < 2; ++f) {
      VkDescriptorSetAllocateInfo dai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
      dai.descriptorPool = V.pool;
      dai.descriptorSetCount = 1;
      dai.pSetLayouts = &V.set_layout[l];
      vkAllocateDescriptorSets(g_vk.device, &dai, &V.set[l][f]);
    }
  for (int f = 0; f < 2; ++f) {
    write_buffer(V.set[L_DRAW][f], 2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, V.ring.buffer, VK1_LINES_RANGE);
    write_buffer(V.set[L_DRAW][f], 3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, V.ram.buffer, 0x80000);
    write_buffer(V.set[L_DRAW][f], 6, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, V.ring.buffer, sizeof(vdp1cmd_struct));
    write_buffer(V.set[L_READ][f], 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, V.readback.buffer, 0x40000 * 4);
  }
  V.prog = -1;
  V.ready = 1;
  return 1;
}

/* ------------------------------------------------------------------------- */
/* Fonctions de vdp1_compute.c propres au rendu (noms renommés vk_*)          */
/* ------------------------------------------------------------------------- */

/* Texture d'accès du processeur et tampon de relecture : un point du tampon matériel par entrée,
   rangées de 512 mots (16 bits), de 1024 octets (8 bits, haute résolution, TVM 1) ou de 512 octets
   sur 512 lignes (8 bits en rotation, TVM 3) : la largeur et la hauteur du tampon d'image au tracé
   non agrandi. L'index d'un point est son adresse (en mots en 16 bits, en octets en 8 bits). */
static unsigned vk1_acces_l(int w) { const float r = _Ygl->vdp1ratio > 0.0f ? _Ygl->vdp1ratio : 1.0f; unsigned v = (unsigned)((float)w / r); return v ? v : 512; }
static unsigned vk1_acces_h(int h) { const float r = _Ygl->vdp1ratio > 0.0f ? _Ygl->vdp1ratio : 1.0f; unsigned v = (unsigned)((float)h / r); return v ? v : 256; }
/* Tracé non agrandi : un seul tampon de 1024 x 512 pour tous les modes de TVMR (16 bits : 512 x 256
   mots ; 8 bits haute résolution : 1024 x 256 octets ; 8 bits rotation : 512 x 512 octets), pour
   qu'un changement de mode ne recrée rien (les points au-delà de x = 511 en 8 bits étaient perdus
   quand le tracé tombait avant le changement de forme, appliqué à la fin d'image). */
void vk1_taille_alloc(int w, int h, int* aw, int* ah) {
  const float r = _Ygl->vdp1ratio > 0.0f ? _Ygl->vdp1ratio : 1.0f;
  *aw = w; *ah = h;
  if (r <= 1.0f) { if (*aw < 1024) *aw = 1024; if (*ah < 512) *ah = 512; }
}
static s32 vk1_rangee(void) { return (Vdp1Regs->TVMR & 3) == 1 ? 1024 : 512; }

/* generateComputeBuffer : tampons d'image et maillages à la taille du VDP1,
   effacés ; toute la mémoire VDP1 sera retransférée. */
int vdp1_backend_init(int w, int h) {
  if (!vk1_init_once()) return -1;
  vk1_taille_alloc(w, h, &w, &h);
  vk1_flush(1);
  vkDeviceWaitIdle(g_vk.device);
  destroy_images();
  const VkImageUsageFlags usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                                  VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
  for (int i = 0; i < 2; ++i) {
    if (!kvk_image_create(&V.fb[i], (uint32_t)w, (uint32_t)h, VK_FORMAT_R8G8B8A8_UNORM, usage) ||
        !kvk_image_create(&V.mesh[i], (uint32_t)w, (uint32_t)h, VK_FORMAT_R8G8B8A8_UNORM, usage) ||
        !kvk_image_create(&V.access[i], vk1_acces_l(w), vk1_acces_h(h), VK_FORMAT_R8G8B8A8_UNORM, usage))
      return -1;
    write_image(V.set[L_DRAW][i], 0, V.fb[i].view);
    write_image(V.set[L_DRAW][i], 1, V.mesh[i].view);
    write_image(V.set[L_CLEAR][i], 0, V.fb[i].view);
    write_image(V.set[L_CLEAR][i], 1, V.mesh[i].view);
    write_image(V.set[L_WRITE][i], 0, V.fb[i].view);
    write_image(V.set[L_WRITE][i], 1, V.access[i].view);
    write_image(V.set[L_READ][i], 0, V.fb[i].view);
  }
  V.w = (unsigned)w;
  V.h = (unsigned)h;
  vk1x_images_changees();
  Vk1Batch* b = begin();
  VkClearColorValue zero = {{0.0f, 0.0f, 0.0f, 0.0f}};
  VkImageSubresourceRange range = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  KvkImage* imgs[6] = {&V.fb[0], &V.fb[1], &V.mesh[0], &V.mesh[1], &V.access[0], &V.access[1]};
  for (int i = 0; i < 6; ++i) {
    kvk_image_barrier(b->cmd, imgs[i]->image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, 0,
                      VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
    vkCmdClearColorImage(b->cmd, imgs[i]->image, VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &range);
  }
  barrier(b->cmd);
  vk1_flush(1);
  vdp1Ram_update_start = 0x0;
  vdp1Ram_update_end = 0x80000;
  vk1_ram_dirty = 1;
  return 0;
}

void vdp1_prepare_program(int progId) {
  if (V.ready) pipeline(progId);
}

/* Mémoire VDP1 modifiée depuis le dernier transfert : recopiée à sa place, dans
   l'ordre des commandes (les tracés déjà enregistrés gardent l'ancienne). */
void vdp1_upload_ram(void) {
  if (!V.ready || vk1_ram_dirty == 0) return;
  if (vdp1Ram_update_end > vdp1Ram_update_start) {
    VkDeviceSize size = (VkDeviceSize)(vdp1Ram_update_end - vdp1Ram_update_start);
    void* p;
    VkDeviceSize off = ring_alloc(size, &p);
    memcpy(p, &Vdp1Ram[vdp1Ram_update_start], size);
    Vk1Batch* b = begin();
    barrier(b->cmd);
    VkBufferCopy region = {off, (VkDeviceSize)vdp1Ram_update_start, size};
    vkCmdCopyBuffer(b->cmd, V.ring.buffer, V.ram.buffer, 1, &region);
  }
  vdp1Ram_update_start = 0x80000;
  vdp1Ram_update_end = 0x0;
  vk1_ram_dirty = 0;
}

static void bind_and_push(VkCommandBuffer cmd, int progId, int lay, VkDescriptorSet set, uint32_t ndyn,
                          const uint32_t* dyn, const void* push, uint32_t push_size) {
  vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, V.pipe[progId]);
  vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, V.layout[lay], 0, 1, &set, ndyn, dyn);
  vkCmdPushConstants(cmd, V.layout[lay], VK_SHADER_STAGE_COMPUTE_BIT, 0, push_size, push);
}

void vdp1_dispatch_lines(cmd_poly* cmd_pol, int nbTotalLines, int nbLines, int antialiased, point Bound, int dx, int dy) {
  if (!V.ready || V.prog < 0 || !V.pipe[V.prog]) return;
  Vk1LinePush pc = V.line;
  pc.antialiased = (u32)antialiased;
  pc.bound[0] = Bound.x;
  pc.bound[1] = Bound.y;
  if (pc.dieLine >= 0) {
    /* double entrelacement : lignes du tampon dont la ligne de tracé 2y + DIL est dans la
       boîte [Bound.y, Bound.y + dy - 1] */
    const int d = pc.dieLine;
    const int fy0 = (Bound.y - d + 1) >> 1;
    const int fy1 = (Bound.y + dy - 1 - d) >> 1;
    if (fy1 < fy0) return;
    pc.bound[1] = fy0;
    dy = fy1 - fy0 + 1;
  }
  pc.nbLines = nbTotalLines;
  for (int i = 0; i < nbLines; i += NB_LINE_MAX_PER_DRAW) {
    int n = MIN(NB_LINE_MAX_PER_DRAW, (nbLines - i));
    void* p;
    VkDeviceSize off = ring_alloc((VkDeviceSize)n * sizeof(cmd_poly), &p);
    memcpy(p, &cmd_pol[i], (size_t)n * sizeof(cmd_poly));
    pc.nbLineDraw = n;
    Vk1Batch* b = begin();
    uint32_t dyn[2] = {(uint32_t)off, (uint32_t)off};
    barrier(b->cmd);
    bind_and_push(b->cmd, V.prog, L_DRAW, V.set[L_DRAW][V.frame], 2, dyn, &pc, sizeof(pc));
    vkCmdDispatch(b->cmd, (uint32_t)((dx + 7) / 8), (uint32_t)((dy + 7) / 8), 1);
  }
}

void vdp1_dispatch_cmd(vdp1cmd_struct* cmd, point tl, int wx, int wy) {
  if (!V.ready || V.prog < 0 || !V.pipe[V.prog]) return;
  Vk1DrawPush pc = V.draw;
  pc.tl[0] = tl.x;
  pc.tl[1] = tl.y;
  vdp1_upload_ram();
  void* p;
  VkDeviceSize off = ring_alloc(sizeof(vdp1cmd_struct), &p);
  memcpy(p, cmd, sizeof(vdp1cmd_struct));
  Vk1Batch* b = begin();
  uint32_t dyn[2] = {(uint32_t)off, (uint32_t)off};
  barrier(b->cmd);
  bind_and_push(b->cmd, V.prog, L_DRAW, V.set[L_DRAW][V.frame], 2, dyn, &pc, sizeof(pc));
  vkCmdDispatch(b->cmd, (uint32_t)wx, (uint32_t)wy, 1);
}

/* startVdp1Render : fige le programme, le tampon d'image et les uniformes. */
void startVdp1Render(void) {
  V.prog = vdp1_current_program();
  if (V.prog == -1) return;
  V.frame = _Ygl->drawframe & 1;
  memset(&V.line, 0, sizeof(V.line));
  V.line.is8bit = (Vdp1Regs->TVMR & 0x1);
  V.line.sysClip[0] = Vdp1Regs->systemclipX2;
  V.line.sysClip[1] = Vdp1Regs->systemclipY2;
  V.line.usrClip[0] = Vdp1Regs->userclipX1;
  V.line.usrClip[1] = Vdp1Regs->userclipY1;
  V.line.usrClip[2] = Vdp1Regs->userclipX2;
  V.line.usrClip[3] = Vdp1Regs->userclipY2;
  /* DIE et DIL pris au départ du tracé (vdp1.c). Le tracé agrandi (2X, 4X) garde l'ancien
     tracé de toutes les lignes dans un tampon de double hauteur (vidcs.c, Vdp1SetTextureRatio). */
  V.line.dieLine = (Vdp1Regs->drawFBCR & 0x8) ? ((Vdp1Regs->drawFBCR >> 2) & 1) : -1;
}

void endVdp1Render(void) {
  V.prog = -1;
  vdp1_reset_current_program();
}

void startVdp1RenderUpscale(void) {
  V.prog = vdp1_current_program();
  if (V.prog == -1) return;
  V.frame = _Ygl->drawframe & 1;
  memset(&V.draw, 0, sizeof(V.draw));
  V.draw.is8bit = (Vdp1Regs->TVMR & 0x1);
  V.draw.upscale[0] = V.draw.upscale[1] = (float)vdp1_tex_ratio();
  V.draw.sysClip[0] = Vdp1Regs->systemclipX2;
  V.draw.sysClip[1] = Vdp1Regs->systemclipY2;
  V.draw.usrClip[0] = Vdp1Regs->userclipX1;
  V.draw.usrClip[1] = Vdp1Regs->userclipY1;
  V.draw.usrClip[2] = Vdp1Regs->userclipX2;
  V.draw.usrClip[3] = Vdp1Regs->userclipY2;
}

void endVdp1RenderUpscale(void) {
  V.prog = -1;
  vdp1_reset_current_program();
}

void vdp1_clear(int id, float* col, int* lim) {
  if (!V.ready || !pipeline(CLEAR)) return;
  const int ratio = vdp1_tex_ratio();
  Vk1ClearPush pc;
  memcpy(pc.col, col, sizeof(pc.col));
  pc.limits[0] = lim[0] * _Ygl->vdp1width / 512;
  pc.limits[1] = lim[1] * _Ygl->vdp1height / 256;
  pc.limits[2] = lim[2] * _Ygl->vdp1width / 512 + ratio - 1;
  pc.limits[3] = lim[3] * _Ygl->vdp1height / 256 + ratio - 1;
  Vk1Batch* b = begin();
  barrier(b->cmd);
  bind_and_push(b->cmd, CLEAR, L_CLEAR, V.set[L_CLEAR][id & 1], 0, NULL, &pc, sizeof(pc));
  vkCmdDispatch(b->cmd, (uint32_t)(_Ygl->vdp1width / VK1_LOCAL), (uint32_t)(_Ygl->vdp1height / VK1_LOCAL), 1);
}

/* Données du processeur (vdp1AccessTex) vers le tampon d'image en cours de tracé. */
void vdp1_write(void) {
  if (!V.ready || !pipeline(WRITE)) return;
  Vk1RWPush pc;
  pc.upscale[0] = pc.upscale[1] = 1.0f / _Ygl->vdp1ratio;
  pc.rangee = vk1_rangee();
  Vk1Batch* b = begin();
  barrier(b->cmd);
  bind_and_push(b->cmd, WRITE, L_WRITE, V.set[L_WRITE][_Ygl->drawframe & 1], 0, NULL, &pc, sizeof(pc));
  vkCmdDispatch(b->cmd, (uint32_t)(V.w / VK1_LOCAL), (uint32_t)(V.h / VK1_LOCAL), 1);
}

/* Relecture par le processeur : le tracé en attente part et on l'attend. */
u32* vdp1_read(int frame) {
  frame &= 1;
  g_reads++;
  if (!V.ready || !pipeline(READ)) return &V.read_buf[frame][0];
  Vk1RWPush pc;
  pc.upscale[0] = pc.upscale[1] = 1.0f / _Ygl->vdp1ratio;
  pc.rangee = vk1_rangee();
  Vk1Batch* b = begin();
  barrier(b->cmd);
  bind_and_push(b->cmd, READ, L_READ, V.set[L_READ][frame], 0, NULL, &pc, sizeof(pc));
  vkCmdDispatch(b->cmd, (uint32_t)(V.w / VK1_LOCAL), (uint32_t)(V.h / VK1_LOCAL), 1);
  VkMemoryBarrier mb = {VK_STRUCTURE_TYPE_MEMORY_BARRIER};
  mb.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
  mb.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
  vkCmdPipelineBarrier(b->cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
  vk1_flush(1);
  memcpy(&V.read_buf[frame][0], V.readback.mapped, sizeof(V.read_buf[0]));
  return &V.read_buf[frame][0];
}

void vk1_upload_access(int frame, const u32* data) {
  if (!V.ready) return;
  void* p;
  /* tableau du processeur : index = adresse du point ; rangées de 512 ou 1024 points (vk1_rangee),
     posées en 2D dans la texture d'accès (non agrandi) ; agrandi : 512 x 256 tel quel */
  const int agrandi = _Ygl->vdp1ratio > 1.0f;
  const unsigned aw = agrandi ? V.access[frame & 1].width : (unsigned)vk1_rangee();
  const unsigned ah = agrandi ? V.access[frame & 1].height : 0x40000u / aw;
  VkDeviceSize off = ring_alloc((VkDeviceSize)aw * ah * 4, &p);
  memcpy(p, data, (size_t)aw * ah * 4);
  Vk1Batch* b = begin();
  barrier(b->cmd);
  VkBufferImageCopy region = {0};
  region.bufferOffset = off;
  region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  region.imageSubresource.layerCount = 1;
  region.imageExtent.width = aw;
  region.imageExtent.height = ah;
  region.imageExtent.depth = 1;
  vkCmdCopyBufferToImage(b->cmd, V.ring.buffer, V.access[frame & 1].image, VK_IMAGE_LAYOUT_GENERAL, 1, &region);
}

int get_vdp1_tex(int id) { return id + 1; }
int get_vdp1_mesh(int id) { return id + 3; }

/* Programmes à recompiler (changement de maillage ou de bandes). */
void vdp1_backend_reset(void) {
  if (!V.ready) return;
  vk1_flush(1);
  vkDeviceWaitIdle(g_vk.device);
  for (int i = 0; i < NB_PRG; ++i)
    if (V.pipe[i]) {
      vkDestroyPipeline(g_vk.device, V.pipe[i], NULL);
      V.pipe[i] = VK_NULL_HANDLE;
    }
  memset(V.failed, 0, sizeof(V.failed));
  V.prog = -1;
}

/* --- Partage avec le générateur RBG --- */
VkCommandBuffer vk1_cmd(void) { return begin()->cmd; }
VkDeviceSize vk1_ring_alloc(VkDeviceSize size, void** ptr) { return ring_alloc(size, ptr); }
VkBuffer vk1_ring_buffer(void) { return V.ring.buffer; }
VkDeviceSize vk1_ring_size(void) { return V.ring.size; }
void vk1_barrier(VkCommandBuffer cmd) { barrier(cmd); }

/* ------------------------------------------------------------------------- */
/* Sauvegarde d'état : contenu brut des textures du VDP1 (docs/SAVESTATE.md)   */
/* ------------------------------------------------------------------------- */
/* Les textures du rendu sont plus riches que le tampon de 16 bits vu par la machine :
   en haute résolution entrelacée elles font 1024 x 512 (les deux trames), et les canaux
   bleu et alpha gardent la précision étendue du Gouraud. Pour que la première image après
   un chargement soit exacte, on les garde telles quelles. kind : 0 tampon, 1 maillage. */
static KvkImage* vk1_state_image(int frame, int kind) { return kind ? &V.mesh[frame & 1] : &V.fb[frame & 1]; }

static int vk1_state_copy(int frame, int kind, u8* data, int to_image) {
  KvkImage* img = vk1_state_image(frame, kind);
  const VkDeviceSize bytes = (VkDeviceSize)V.w * V.h * 4;
  Vk1Buffer t;
  if (!vk1_buffer(&t, bytes, to_image ? VK_BUFFER_USAGE_TRANSFER_SRC_BIT : VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                  VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT))
    return 0;
  if (to_image) memcpy(t.mapped, data, (size_t)bytes);
  Vk1Batch* b = begin();
  barrier(b->cmd);
  VkBufferImageCopy region = {0};
  region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  region.imageSubresource.layerCount = 1;
  region.imageExtent.width = V.w;
  region.imageExtent.height = V.h;
  region.imageExtent.depth = 1;
  if (to_image)
    vkCmdCopyBufferToImage(b->cmd, t.buffer, img->image, VK_IMAGE_LAYOUT_GENERAL, 1, &region);
  else
    vkCmdCopyImageToBuffer(b->cmd, img->image, VK_IMAGE_LAYOUT_GENERAL, t.buffer, 1, &region);
  barrier(b->cmd);
  vk1_flush(1);
  if (!to_image) memcpy(data, t.mapped, (size_t)bytes);
  vk1_buffer_destroy(&t);
  return 1;
}

/* Lecture : rend un tampon alloué par malloc (w * h * 4 octets), NULL si rien. */
u8* vk1_state_read(int frame, int kind, unsigned* w, unsigned* h) {
  *w = *h = 0;
  if (!V.ready || !V.w || !V.h) return NULL;
  vk1_flush(1);
  u8* data = (u8*)malloc((size_t)V.w * V.h * 4);
  if (data == NULL) return NULL;
  if (!vk1_state_copy(frame, kind, data, 0)) { free(data); return NULL; }
  *w = V.w;
  *h = V.h;
  return data;
}

/* Écriture : 0 si la taille n'est pas celle des textures en place. */
int vk1_state_write(int frame, int kind, const u8* data, unsigned w, unsigned h) {
  if (!V.ready || w != V.w || h != V.h) return 0;
  return vk1_state_copy(frame, kind, (u8*)data, 1);
}

/* Tracé exact (docs/modernisation/VDP1_EXACT.md) */
#include "vk_vdp1x.inc"
