/*  Fonctions du rendu que l'émulation (sys/vdp1, sys/vdp2) appelle en dehors de la
    table VIDCore. Elles sont définies par le rendu Vulkan (core/video/vulkan).
*/
#ifndef KRONOS_RENDERER_H
#define KRONOS_RENDERER_H

#include "core.h"

#ifdef __cplusplus
extern "C" {
#endif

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
