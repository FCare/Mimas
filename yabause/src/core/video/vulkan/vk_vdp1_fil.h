/*  Fil VDP1 (vk_vdp1_fil.c) : dans le tracé VDP1 (vdp1_compute_vk.c, vk_vdp1.c), l'état lu
    est celui du fil VDP1 : registres VDP1 et SPCTL de la commande en cours, copie de la
    VRAM du VDP1 et zone de cette copie à envoyer au GPU. À inclure après vk_live_names.h. */
#ifndef VK_VDP1_FIL_H
#define VK_VDP1_FIL_H
#include "vdp1.h"
#include "vdp2.h"
extern Vdp1 vk1_regs_cur;
extern Vdp2 vk1_vdp2_cur;
extern u8* vk1_ram;
extern int vk1_ram_start, vk1_ram_end, vk1_ram_dirty;
#undef Vdp1Regs
#undef Vdp1Ram
#undef Vdp2Regs
#define Vdp1Regs (&vk1_regs_cur)
#define Vdp1Ram vk1_ram
#define Vdp2Regs (&vk1_vdp2_cur)
#define vdp1Ram_update_start vk1_ram_start
#define vdp1Ram_update_end vk1_ram_end
/* fil principal (vidcs.c, vk_backend.c, vk_rbg.c, renderer.c) */
void vk_vdp1_post_add(vdp1cmd_struct* cmd, int clip);
void vk_vdp1_post_add_upscale(vdp1cmd_struct* cmd, int clip);
void vk_vdp1_post_start(int upscale);
void vk_vdp1_post_end(int upscale);
void vk_vdp1_sync(void);
#endif
