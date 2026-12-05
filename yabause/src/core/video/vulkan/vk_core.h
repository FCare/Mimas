/*  Rendu Vulkan de Kronos : contexte et outils communs.

    Le périphérique Vulkan appartient au frontal libretro ; le cœur le reçoit par
    retro_hw_render_interface_vulkan et charge ses fonctions avec volk.
*/
#ifndef KRONOS_VK_CORE_H
#define KRONOS_VK_CORE_H

#include <volk.h>
#include <libretro_vulkan.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
  const struct retro_hw_render_interface_vulkan* iface;
  VkDevice device;
  VkPhysicalDevice gpu;
  VkQueue queue;
  uint32_t queue_family;
  VkPhysicalDeviceMemoryProperties mem_props;
  VkCommandPool pool;
} KronosVk;

extern KronosVk g_vk;

/* Appelé depuis context_reset : récupère l'interface et charge les fonctions. */
int kvk_init(const struct retro_hw_render_interface_vulkan* iface);
void kvk_deinit(void);

uint32_t kvk_memory_type(uint32_t type_bits, VkMemoryPropertyFlags flags);

typedef struct {
  VkImage image;
  VkDeviceMemory memory;
  VkImageView view;
  VkImageViewCreateInfo view_info;
  uint32_t width, height;
  VkFormat format;
} KvkImage;

int kvk_image_create(KvkImage* img, uint32_t w, uint32_t h, VkFormat format, VkImageUsageFlags usage);
void kvk_image_destroy(KvkImage* img);
void kvk_image_barrier(VkCommandBuffer cmd, VkImage image, VkImageLayout from, VkImageLayout to,
                       VkAccessFlags src_access, VkAccessFlags dst_access,
                       VkPipelineStageFlags src_stage, VkPipelineStageFlags dst_stage);

/* Mesure du temps passé par le GPU sur un tampon de commandes (KRONOS_TIMING) : deux
   horodatages, lus sans attendre quand le tampon est repris. kind : 0 image (plans NBG,
   composition, sortie), 1 lots du VDP1 et des RBG. */
typedef struct {
  VkQueryPool pool;
  int pending;
} KvkGpuTimer;
void kvk_timer_begin(KvkGpuTimer* t, VkCommandBuffer cmd, int kind);
void kvk_timer_end(KvkGpuTimer* t, VkCommandBuffer cmd);
void kvk_timer_report(void);

/* GLSL vers SPIR-V (glslang). stage : VK_SHADER_STAGE_COMPUTE_BIT, _VERTEX_BIT, _FRAGMENT_BIT.
   Renvoie un module, ou VK_NULL_HANDLE (le journal du compilateur est écrit). */
VkShaderModule kvk_compile_glsl(const char* source, VkShaderStageFlagBits stage, const char* name);

#ifdef __cplusplus
}
#endif

#endif
