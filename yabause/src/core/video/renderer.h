/*  Aiguillage entre le rendu OpenGL et le rendu Vulkan.

    L'émulation (sys/vdp1, sys/vdp2) appelle quelques fonctions du rendu en
    dehors de la table VIDCore : elles passent par ici et vont vers
    l'implémentation du rendu actif, choisi au démarrage par libretro.c.
*/
#ifndef KRONOS_RENDERER_H
#define KRONOS_RENDERER_H

#include "core.h"

#ifdef __cplusplus
extern "C" {
#endif

extern int g_renderer_vulkan;  /* 1 : rendu Vulkan, 0 : rendu OpenGL */

void clearVDP1Framebuffer(int frame);
u32* getVDP1ReadFramebuffer(void);
u32* getVDP1WriteFramebuffer(int frame);
void syncVDP2ColorLine(int line);
void syncVdp1FBBuffer(u32 addr);
void updateVdp1DrawingFBMem(int frame);
void waitVdp2DrawScreensEnd(int sync);
void YglGenerate(void);

#ifdef __cplusplus
}
#endif

#endif
