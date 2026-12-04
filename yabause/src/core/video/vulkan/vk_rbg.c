/*  Générateur RBG en Vulkan (voir vk_rbg.h). */
#include <stdlib.h>
#include <string.h>

#include "vk_core.h"
#include "vk_rbg.h"
#include "vk_vdp1.h"
#include "yui.h"

#define VKRBG_MAX_PROGRAMS 128

static struct {
  int ready;
  int param_struct_size, uniform_size;
  KvkImage surface[2], lncl[2];
  int width, height;
  VkBuffer vram;
  VkDeviceMemory vram_mem;
  VkDescriptorSetLayout set_layout;
  VkPipelineLayout layout;
  VkDescriptorPool pool;
  VkDescriptorSet set[2];
  VkPipeline pipe[VKRBG_MAX_PROGRAMS + 1];
  char* source[VKRBG_MAX_PROGRAMS + 1];
  char failed[VKRBG_MAX_PROGRAMS + 1];
  int nprog;
} G;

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

/* Programme : on garde la source et on crée le pipeline au premier usage
   (OpenGL les compile tous à l'initialisation ; ici seuls ceux qui servent). */
int vkrbg_create_program(int count, const char** sources) {
  if (G.nprog >= VKRBG_MAX_PROGRAMS) return 0;
  size_t len = 1;
  for (int i = 0; i < count; ++i)
    if (sources[i]) len += strlen(sources[i]);
  char* all = (char*)malloc(len);
  all[0] = 0;
  for (int i = 0; i < count; ++i)
    if (sources[i]) strcat(all, sources[i]);
  G.nprog++;
  G.source[G.nprog] = all;
  G.pipe[G.nprog] = VK_NULL_HANDLE;
  return G.nprog;
}

static VkPipeline pipeline(int prg) {
  if (prg <= 0 || prg > G.nprog) return VK_NULL_HANDLE;
  if (G.pipe[prg]) return G.pipe[prg];
  if (G.failed[prg]) return VK_NULL_HANDLE;  /* compilation ratée : ne pas réessayer */
  G.failed[prg] = 1;
  char name[32];
  snprintf(name, sizeof(name), "RBG %d", prg);
  VkShaderModule cs = kvk_compile_glsl(G.source[prg], VK_SHADER_STAGE_COMPUTE_BIT, name);
  if (!cs) return VK_NULL_HANDLE;
  VkComputePipelineCreateInfo cpi = {VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
  cpi.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  cpi.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
  cpi.stage.module = cs;
  cpi.stage.pName = "main";
  cpi.layout = G.layout;
  vkCreateComputePipelines(g_vk.device, VK_NULL_HANDLE, 1, &cpi, NULL, &G.pipe[prg]);
  vkDestroyShaderModule(g_vk.device, cs, NULL);
  if (G.pipe[prg]) G.failed[prg] = 0;
  return G.pipe[prg];
}

void vkrbg_init(int param_struct_size, int uniform_size) {
  G.param_struct_size = param_struct_size;
  G.uniform_size = uniform_size;
  if (G.ready || !g_vk.device || !vk1_ready()) return;
  G.param_struct_size = param_struct_size;
  G.uniform_size = uniform_size;
  /* VRAM : 1 Mo, en mémoire de la carte, alimentée par l'anneau. */
  VkBufferCreateInfo bci = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
  bci.size = 0x100000;
  bci.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
  vkCreateBuffer(g_vk.device, &bci, NULL, &G.vram);
  VkMemoryRequirements req;
  vkGetBufferMemoryRequirements(g_vk.device, G.vram, &req);
  VkMemoryAllocateInfo mai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
  mai.allocationSize = req.size;
  mai.memoryTypeIndex = kvk_memory_type(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  vkAllocateMemory(g_vk.device, &mai, NULL, &G.vram_mem);
  vkBindBufferMemory(g_vk.device, G.vram, G.vram_mem, 0);

  const VkShaderStageFlags cs = VK_SHADER_STAGE_COMPUTE_BIT;
  VkDescriptorSetLayoutBinding b[8] = {{0, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, cs, NULL},
                                       {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, cs, NULL},
                                       {2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, 1, cs, NULL},
                                       {3, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1, cs, NULL},
                                       {5, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, 1, cs, NULL},
                                       {6, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, 1, cs, NULL},
                                       {7, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, cs, NULL},
                                       {8, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, 1, cs, NULL}};
  VkDescriptorSetLayoutCreateInfo dli = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
  dli.bindingCount = 8;
  dli.pBindings = b;
  vkCreateDescriptorSetLayout(g_vk.device, &dli, NULL, &G.set_layout);
  VkPipelineLayoutCreateInfo pli = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  pli.setLayoutCount = 1;
  pli.pSetLayouts = &G.set_layout;
  vkCreatePipelineLayout(g_vk.device, &pli, NULL, &G.layout);
  VkDescriptorPoolSize ps[4] = {{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 4},
                                {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 2},
                                {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, 8},
                                {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 2}};
  VkDescriptorPoolCreateInfo dpi = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
  dpi.maxSets = 2;
  dpi.poolSizeCount = 4;
  dpi.pPoolSizes = ps;
  vkCreateDescriptorPool(g_vk.device, &dpi, NULL, &G.pool);
  VkBuffer ring = vk1_ring_buffer();
  for (int i = 0; i < 2; ++i) {
    VkDescriptorSetAllocateInfo dai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    dai.descriptorPool = G.pool;
    dai.descriptorSetCount = 1;
    dai.pSetLayouts = &G.set_layout;
    vkAllocateDescriptorSets(g_vk.device, &dai, &G.set[i]);
    write_buffer(G.set[i], 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, G.vram, 0x100000);
    write_buffer(G.set[i], 2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, ring, (VkDeviceSize)param_struct_size * 2);
    write_buffer(G.set[i], 3, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, ring, (VkDeviceSize)uniform_size);
    write_buffer(G.set[i], 5, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, ring, 0x1000);
    write_buffer(G.set[i], 6, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, ring, 0x800);
    write_buffer(G.set[i], 8, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, ring, 270 * 4);
    if (G.surface[i].image) {
      write_image(G.set[i], 0, G.surface[i].view);
      write_image(G.set[i], 7, G.lncl[i].view);
    }
  }
  G.ready = 1;
}

/* Images des plans (et du coefficient de ligne) à la taille de rendu, effacées. */
static void rbg_resize_now(int width, int height) {
  if (!g_vk.device || width <= 0 || height <= 0) return;
  if (G.surface[0].image && G.width == width && G.height == height) return;
  vk1_flush(1);
  vkDeviceWaitIdle(g_vk.device);
  const VkImageUsageFlags usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
  for (int i = 0; i < 2; ++i) {
    kvk_image_destroy(&G.surface[i]);
    kvk_image_destroy(&G.lncl[i]);
    kvk_image_create(&G.surface[i], (uint32_t)width, (uint32_t)height, VK_FORMAT_R8G8B8A8_UNORM, usage);
    kvk_image_create(&G.lncl[i], (uint32_t)width, (uint32_t)height, VK_FORMAT_R8G8B8A8_UNORM, usage);
    if (G.ready) {
      write_image(G.set[i], 0, G.surface[i].view);
      write_image(G.set[i], 7, G.lncl[i].view);
    }
  }
  G.width = width;
  G.height = height;
  VkCommandBuffer cmd = vk1_cmd();
  VkClearColorValue zero = {{0.0f, 0.0f, 0.0f, 0.0f}};
  VkImageSubresourceRange range = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  KvkImage* imgs[4] = {&G.surface[0], &G.surface[1], &G.lncl[0], &G.lncl[1]};
  for (int i = 0; i < 4; ++i) {
    kvk_image_barrier(cmd, imgs[i]->image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, 0,
                      VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
    vkCmdClearColorImage(cmd, imgs[i]->image, VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &range);
  }
  vk1_barrier(cmd);
}

static void rbg_upload_vram_now(const void* data, size_t size) {
  if (!G.ready && G.param_struct_size) vkrbg_init(G.param_struct_size, G.uniform_size);
  if (!G.ready || size == 0) return;
  if (size > 0x100000) size = 0x100000;
  void* p;
  VkDeviceSize off = vk1_ring_alloc(size, &p);
  memcpy(p, data, size);
  VkCommandBuffer cmd = vk1_cmd();
  vk1_barrier(cmd);
  VkBufferCopy region = {off, 0, size};
  vkCmdCopyBuffer(cmd, vk1_ring_buffer(), G.vram, 1, &region);
}

static uint32_t ring_put(const void* data, size_t size, size_t copy) {
  void* p;
  VkDeviceSize off = vk1_ring_alloc(size, &p);
  if (data) memcpy(p, data, copy);
  else memset(p, 0, size);
  return (uint32_t)off;
}

static void rbg_dispatch_now(int prg, int target, const void* cram, const void* rotwin, const void* alpha,
                             const void* param_first, const void* param_second, size_t param_size, const void* uniform,
                             int groups_x, int groups_y) {
  if (!G.ready && G.param_struct_size) vkrbg_init(G.param_struct_size, G.uniform_size);
  if (!G.ready || !G.surface[0].image) return;
  VkPipeline pipe = pipeline(prg);
  if (!pipe) return;
  /* données de ce tracé dans l'anneau (avant de prendre le lot : l'anneau peut
     faire partir le lot courant) */
  void* p;
  VkDeviceSize off_param = vk1_ring_alloc((VkDeviceSize)G.param_struct_size * 2, &p);
  memset(p, 0, (size_t)G.param_struct_size * 2);
  memcpy(p, param_first, param_size);
  memcpy((char*)p + G.param_struct_size, param_second, param_size);
  uint32_t dyn[5];
  dyn[0] = (uint32_t)off_param;
  dyn[1] = ring_put(uniform, (size_t)G.uniform_size, (size_t)G.uniform_size);
  dyn[2] = ring_put(cram, 0x1000, 0x1000);
  dyn[3] = ring_put(rotwin, 0x800, 0x800);
  dyn[4] = ring_put(alpha, 270 * 4, 270 * 4);
  VkCommandBuffer cmd = vk1_cmd();
  vk1_barrier(cmd);
  vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipe);
  vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, G.layout, 0, 1, &G.set[target & 1], 5, dyn);
  vkCmdDispatch(cmd, (uint32_t)groups_x, (uint32_t)groups_y, 1);
}

VkImageView vkrbg_view(int index) { return G.surface[index & 1].view; }
VkImageView vkrbg_lncl_view(int index) { return G.lncl[index & 1].view; }

void vkrbg_deinit(void) {
  if (!g_vk.device) return;
  vkDeviceWaitIdle(g_vk.device);
  for (int i = 1; i <= G.nprog; ++i) {
    if (G.pipe[i]) vkDestroyPipeline(g_vk.device, G.pipe[i], NULL);
    G.pipe[i] = VK_NULL_HANDLE;
  }
  for (int i = 0; i < 2; ++i) {
    kvk_image_destroy(&G.surface[i]);
    kvk_image_destroy(&G.lncl[i]);
  }
  if (G.ready) {
    vkDestroyPipelineLayout(g_vk.device, G.layout, NULL);
    vkDestroyDescriptorSetLayout(g_vk.device, G.set_layout, NULL);
    vkDestroyDescriptorPool(g_vk.device, G.pool, NULL);
    vkDestroyBuffer(g_vk.device, G.vram, NULL);
    vkFreeMemory(g_vk.device, G.vram_mem, NULL);
  }
  /* les sources restent : les numéros de programme de rbg_compute.cpp restent valables */
  G.ready = 0;
  G.width = G.height = 0;
  G.vram = VK_NULL_HANDLE;
  G.vram_mem = VK_NULL_HANDLE;
}

/* --- File d'attente : le générateur est appelé par la préparation des plans VDP2, qui
   tourne dans son propre fil (vk_vdp2_snap.c) ; tout ce qui touche au GPU (lot de
   commandes du VDP1, images) est rejoué par le fil principal, dans l'ordre, quand la
   préparation est terminée (vkrbg_flush). Les données sont copiées à l'appel. --- */
typedef struct {
  int kind;  /* 0 redimensionnement, 1 VRAM, 2 calcul */
  int w, h, prg, target, gx, gy;
  size_t size, param_size;
  void *data, *cram, *rotwin, *alpha, *pa, *pb, *uniform;
} RbgJob;
static RbgJob* jobs = NULL;
static size_t njobs = 0, capjobs = 0;

static void* dup_mem(const void* p, size_t n) {
  if (!p) return NULL;
  void* d = malloc(n);
  memcpy(d, p, n);
  return d;
}

static RbgJob* push_job(void) {
  if (njobs == capjobs) {
    capjobs = capjobs ? capjobs * 2 : 16;
    jobs = (RbgJob*)realloc(jobs, capjobs * sizeof(RbgJob));
  }
  RbgJob* j = &jobs[njobs++];
  memset(j, 0, sizeof(*j));
  return j;
}

void vkrbg_resize(int width, int height) {
  RbgJob* j = push_job();
  j->kind = 0;
  j->w = width;
  j->h = height;
}

void vkrbg_upload_vram(const void* data, size_t size) {
  RbgJob* j = push_job();
  j->kind = 1;
  j->size = size;
  j->data = dup_mem(data, size);
}

void vkrbg_dispatch(int prg, int target, const void* cram, const void* rotwin, const void* alpha,
                    const void* param_first, const void* param_second, size_t param_size, const void* uniform,
                    int groups_x, int groups_y) {
  RbgJob* j = push_job();
  j->kind = 2;
  j->prg = prg;
  j->target = target;
  j->cram = dup_mem(cram, 0x1000);
  j->rotwin = dup_mem(rotwin, 0x800);
  j->alpha = dup_mem(alpha, 270 * 4);
  j->pa = dup_mem(param_first, param_size);
  j->pb = dup_mem(param_second, param_size);
  j->param_size = param_size;
  j->uniform = dup_mem(uniform, (size_t)G.uniform_size);
  j->gx = groups_x;
  j->gy = groups_y;
}

extern void vk_vdp1_sync(void);
void vkrbg_flush(void) {
  if (njobs) vk_vdp1_sync();  /* même lot de commandes GPU que le VDP1 */
  for (size_t i = 0; i < njobs; ++i) {
    RbgJob* j = &jobs[i];
    if (j->kind == 0) rbg_resize_now(j->w, j->h);
    else if (j->kind == 1) rbg_upload_vram_now(j->data, j->size);
    else rbg_dispatch_now(j->prg, j->target, j->cram, j->rotwin, j->alpha, j->pa, j->pb, j->param_size, j->uniform,
                          j->gx, j->gy);
    free(j->data); free(j->cram); free(j->rotwin); free(j->alpha); free(j->pa); free(j->pb); free(j->uniform);
  }
  njobs = 0;
}
