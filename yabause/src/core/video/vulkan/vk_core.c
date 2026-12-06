#include "vk_core.h"

#include <glslang/Include/glslang_c_interface.h>
#include <glslang/Public/resource_limits_c.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "yui.h"

KronosVk g_vk;
static int g_glslang_ready = 0;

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
  vkGetPhysicalDeviceMemoryProperties(g_vk.gpu, &g_vk.mem_props);
  VkCommandPoolCreateInfo pci = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
  pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  pci.queueFamilyIndex = g_vk.queue_family;
  if (vkCreateCommandPool(g_vk.device, &pci, NULL, &g_vk.pool) != VK_SUCCESS) return 0;
  if (!g_glslang_ready) g_glslang_ready = glslang_initialize_process();
  return 1;
}

void kvk_deinit(void) {
  if (!g_vk.device) return;
  vkDeviceWaitIdle(g_vk.device);
  if (g_vk.pool) vkDestroyCommandPool(g_vk.device, g_vk.pool, NULL);
  memset(&g_vk, 0, sizeof(g_vk));
}

uint32_t kvk_memory_type(uint32_t type_bits, VkMemoryPropertyFlags flags) {
  for (uint32_t i = 0; i < g_vk.mem_props.memoryTypeCount; ++i)
    if ((type_bits & (1u << i)) && (g_vk.mem_props.memoryTypes[i].propertyFlags & flags) == flags) return i;
  return 0;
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

VkShaderModule kvk_compile_glsl(const char* source, VkShaderStageFlagBits stage, const char* name) {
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
    vkCreateShaderModule(g_vk.device, &smi, NULL, &module);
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
void kvk_timer_begin(KvkGpuTimer* t, VkCommandBuffer cmd, int kind) {
  if (timer_on < 0) {
    timer_on = getenv("KRONOS_TIMING") != NULL;
    VkPhysicalDeviceProperties pp;
    vkGetPhysicalDeviceProperties(g_vk.gpu, &pp);
    timer_period = pp.limits.timestampPeriod;
    if (!pp.limits.timestampComputeAndGraphics) timer_on = 0;
  }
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
void kvk_timer_report(void) {
  if (timer_on <= 0) return;
  for (int k = 0; k < 2; ++k)
    if (timer_n[k])
      YuiMsg("[temps] GPU, %s : %llu tampons de commandes, %.3f ms en moyenne, %.3f ms au plus\n", k ? "lots VDP1 et RBG" : "image (plans NBG, composition, sortie)",
             timer_n[k], (double)timer_ns[k] / (double)timer_n[k] / 1e6, (double)timer_max[k] / 1e6);
}
