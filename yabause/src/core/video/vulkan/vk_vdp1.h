#ifndef KRONOS_VK_VDP1_H
#define KRONOS_VK_VDP1_H

/*  Tampons du VDP1 en Vulkan (vk_vdp1.c) vus par le reste du rendu Vulkan.

    Le tracé VDP1 arrive au fil de l'émulation (vdp1_compute.c, seconde
    compilation) : il est enregistré dans des tampons de commandes propres au
    VDP1, soumis à la file quand il faut (fin d'image, relecture par le
    processeur, tampon de transfert plein). Les images restent en disposition
    GENERAL (écrites en stockage, lues par la composition). */

#include "vk_core.h"
#include "core.h"

#ifdef __cplusplus
extern "C" {
#endif

int vk1_ready(void);
void vk1_deinit(void);
/* Soumet le tracé en attente ; wait : attendre qu'il soit fini. */
void vk1_flush(int wait);
/* Vues des images du VDP1 (tampon d'image et maillage) pour la composition. */
VkImageView vk1_fb_view(int frame);
VkImageView vk1_mesh_view(int frame);
/* Données écrites par le processeur dans le tampon d'image (512 x 256). */
void vk1_upload_access(int frame, const u32* data);

/* Lot de commandes courant, partagé avec le générateur RBG (vk_rbg.c) : même
   file, même ordre que le tracé VDP1. */
VkCommandBuffer vk1_cmd(void);
/* Place `size` octets dans l'anneau de transfert du lot courant (alignés pour
   un tampon de stockage ou d'uniformes) ; renvoie le décalage absolu. */
VkDeviceSize vk1_ring_alloc(VkDeviceSize size, void** ptr);
VkBuffer vk1_ring_buffer(void);
VkDeviceSize vk1_ring_size(void);
/* Barrière mémoire calcul/transfert -> calcul/transfert (glMemoryBarrier). */
void vk1_barrier(VkCommandBuffer cmd);

#ifdef __cplusplus
}
#endif

#endif
