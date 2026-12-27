/*  Rendu Vulkan de Mimas : contexte et outils communs.

    Le périphérique Vulkan appartient au frontal libretro ; le cœur le reçoit par
    retro_hw_render_interface_vulkan et charge ses fonctions avec volk.
*/
#ifndef MIMAS_VK_CORE_H
#define MIMAS_VK_CORE_H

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
  VkPipelineCache pcache;  /* cache des pipelines, gardé d'une session à l'autre (kvk_set_cache_dir) */
} MimasVk;

extern MimasVk g_vk;

/* Dossier du cache des programmes (SPIR-V et cache de pipelines du pilote), à donner avant
   kvk_init ; NULL ou vide : pas de cache sur disque. MIMAS_VK_CACHE=0 le coupe aussi ;
   MIMAS_VK_CACHE_DIR=<dossier> le remplace (mimas-run, dont le dossier de sauvegarde est temporaire). */
void kvk_set_cache_dir(const char* dir);

/* À appeler après chaque création de pipeline avec g_vk.pcache : le cache sera réécrit. */
int kvk_envoyer(VkCommandBuffer cmd, VkFence fence, const char* quoi);   /* 0 si le pilote refuse l'envoi */
void kvk_envoyer_et_finir(VkCommandBuffer cmd, const char* quoi);
void kvk_attendre(VkFence fence, const char* quoi);
void kvk_pipeline_created(void);
/* Réécrit le cache du pilote s'il a changé (aussi fait par kvk_deinit). */
void kvk_pipeline_cache_save(void);

/* Appelé depuis context_reset : récupère l'interface et charge les fonctions. */
int kvk_init(const struct retro_hw_render_interface_vulkan* iface);
void kvk_deinit(void);

#define KVK_NO_MEMORY_TYPE UINT32_MAX
uint32_t kvk_memory_type(uint32_t type_bits, VkMemoryPropertyFlags flags); /* KVK_NO_MEMORY_TYPE si aucun ne convient */
extern void (*kvk_etape)(const char* fmt, ...); /* journal de démarrage (libretro/journal_plantage.c), ou NULL */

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

/* Mesure du temps passé par le GPU sur un tampon de commandes (MIMAS_TIMING) : deux
   horodatages, lus sans attendre quand le tampon est repris. kind : 0 image (plans NBG,
   composition, sortie), 1 lots du VDP1 et des RBG. */
typedef struct {
  VkQueryPool pool;
  int pending;
} KvkGpuTimer;
void kvk_timer_begin(KvkGpuTimer* t, VkCommandBuffer cmd, int kind);
void kvk_timer_end(KvkGpuTimer* t, VkCommandBuffer cmd);
void kvk_timer_report(void);

/* Horodatages entre les passes d'un tampon de commandes (MIMAS_TIMING) : repère 0 au début,
   repère i (1 à KVK_MARKS - 1) à la fin de la passe i ; un repère non écrit (passe absente de
   cette image) est ignoré. Lus sans attendre quand le tampon est repris. */
#define KVK_MARKS 8
typedef struct {
  VkQueryPool pool;
  int pending;
} KvkMarks;
/* names : libellés des passes 1 à KVK_MARKS - 1 (NULL : non utilisée), gardés par l'appelant */
void kvk_marks_begin(KvkMarks* m, VkCommandBuffer cmd, const char* group, const char* const* names);
void kvk_mark(KvkMarks* m, VkCommandBuffer cmd, int index);

/* GLSL vers SPIR-V (glslang). stage : VK_SHADER_STAGE_COMPUTE_BIT, _VERTEX_BIT, _FRAGMENT_BIT.
   Renvoie un module, ou VK_NULL_HANDLE (le journal du compilateur est écrit). */
VkShaderModule kvk_compile_glsl(const char* source, VkShaderStageFlagBits stage, const char* name);

#ifdef __cplusplus
}
#endif

#endif
