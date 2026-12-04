#ifndef KRONOS_VIDVK_H
#define KRONOS_VIDVK_H

#include "vdp1.h"

/* Le cœur vidéo Vulkan est vidcs.c compilé une seconde fois (vidcs_vk.c), dont
   la table VIDCS est renommée vk_VIDCS ; son identifiant vaut VIDCORE_VK. */
#define VIDCORE_VK 3

#ifdef __cplusplus
extern "C" {
#endif

extern VideoInterface_struct vk_VIDCS;
#define VIDVK vk_VIDCS

#ifdef __cplusplus
}
#endif

#endif
