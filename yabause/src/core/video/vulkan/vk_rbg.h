#ifndef KRONOS_VK_RBG_H
#define KRONOS_VK_RBG_H

/*  Générateur des plans de rotation (RBG) en Vulkan : parties propres au rendu
    de rbg_compute.cpp (seconde compilation, rbg_compute_vk.cpp). Mêmes
    programmes compute et mêmes liaisons qu'en OpenGL :
      0 image du plan, 1 VRAM, 2 paramètres de rotation, 3 uniformes,
      5 CRAM, 6 fenêtre de rotation, 7 image du coefficient de couleur de ligne,
      8 transparence par ligne.
    Le travail passe dans les lots du VDP1 (vk_vdp1.c), dans l'ordre. */

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

int vkrbg_create_program(int count, const char** sources);
void vkrbg_init(int param_struct_size, int uniform_size);
void vkrbg_resize(int width, int height);
void vkrbg_upload_vram(const void* data, size_t size);
/* target : image 0 (RBG0, et RBG1 hors type 4) ou 1 ; cram et rotwin NULL :
   non transmis (le programme ne les lit pas). */
void vkrbg_dispatch(int prg, int target, const void* cram, const void* rotwin, const void* alpha,
                    const void* param_first, const void* param_second, size_t param_size, const void* uniform,
                    int groups_x, int groups_y);
void vkrbg_deinit(void);
/* Rejoue dans le fil principal les opérations demandées par la préparation des plans. */
void vkrbg_flush(void);

#ifdef VK_VERSION_1_0
VkImageView vkrbg_view(int index);
VkImageView vkrbg_lncl_view(int index);
#endif

#ifdef __cplusplus
}
#endif

#endif
