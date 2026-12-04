#include "renderer.h"

int g_renderer_vulkan = 0;

/* Implémentations OpenGL (core/video/opengl) */
void gl_clearVDP1Framebuffer(int frame);
u32* gl_getVDP1ReadFramebuffer(void);
u32* gl_getVDP1WriteFramebuffer(int frame);
void gl_syncVDP2ColorLine(int line);
void gl_syncVdp1FBBuffer(u32 addr);
void gl_updateVdp1DrawingFBMem(int frame);
void gl_waitVdp2DrawScreensEnd(int sync);
void gl_YglGenerate(void);

#ifdef HAVE_VULKAN
/* Implémentations Vulkan (core/video/vulkan) */
void vk_clearVDP1Framebuffer(int frame);
u32* vk_getVDP1ReadFramebuffer(void);
u32* vk_getVDP1WriteFramebuffer(int frame);
void vk_syncVDP2ColorLine(int line);
void vk_syncVdp1FBBuffer(u32 addr);
void vk_updateVdp1DrawingFBMem(int frame);
void vk_waitVdp2DrawScreensEnd(int sync);
void vk_YglGenerate(void);
#define VK_OR_GL(vk, gl) (g_renderer_vulkan ? (vk) : (gl))
#else
/* Sans Vulkan (build Makefile historique) : toujours OpenGL. */
#define vk_clearVDP1Framebuffer gl_clearVDP1Framebuffer
#define vk_getVDP1ReadFramebuffer gl_getVDP1ReadFramebuffer
#define vk_getVDP1WriteFramebuffer gl_getVDP1WriteFramebuffer
#define vk_syncVDP2ColorLine gl_syncVDP2ColorLine
#define vk_syncVdp1FBBuffer gl_syncVdp1FBBuffer
#define vk_updateVdp1DrawingFBMem gl_updateVdp1DrawingFBMem
#define vk_waitVdp2DrawScreensEnd gl_waitVdp2DrawScreensEnd
#define vk_YglGenerate gl_YglGenerate
#endif

void clearVDP1Framebuffer(int frame) { if (g_renderer_vulkan) vk_clearVDP1Framebuffer(frame); else gl_clearVDP1Framebuffer(frame); }
u32* getVDP1ReadFramebuffer(void) { return g_renderer_vulkan ? vk_getVDP1ReadFramebuffer() : gl_getVDP1ReadFramebuffer(); }
u32* getVDP1WriteFramebuffer(int frame) { return g_renderer_vulkan ? vk_getVDP1WriteFramebuffer(frame) : gl_getVDP1WriteFramebuffer(frame); }
void syncVDP2ColorLine(int line) { if (g_renderer_vulkan) vk_syncVDP2ColorLine(line); else gl_syncVDP2ColorLine(line); }
void syncVdp1FBBuffer(u32 addr) { if (g_renderer_vulkan) vk_syncVdp1FBBuffer(addr); else gl_syncVdp1FBBuffer(addr); }
void updateVdp1DrawingFBMem(int frame) { if (g_renderer_vulkan) vk_updateVdp1DrawingFBMem(frame); else gl_updateVdp1DrawingFBMem(frame); }
void waitVdp2DrawScreensEnd(int sync) { if (g_renderer_vulkan) vk_waitVdp2DrawScreensEnd(sync); else gl_waitVdp2DrawScreensEnd(sync); }
void YglGenerate(void) { if (g_renderer_vulkan) vk_YglGenerate(); else gl_YglGenerate(); }
