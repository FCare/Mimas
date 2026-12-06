/*  Plans NBG du VDP2 calculés par le GPU (vk_nbg.c). */
#ifndef KRONOS_VK_NBG_H
#define KRONOS_VK_NBG_H

#include "vk_core.h"
#include "core.h"

/* Toujours 1 : les plans NBG ne sont calculés que par le GPU (tracé des cellules par le
   processeur retiré en 7cdae5e85, KRONOS_VDP2_NBG=cpu n'existe plus). */
int vknbg_active(void);

/* Registres d'affichage identiques (les compteurs HCNT, VCNT et l'état TVSTAT, qui changent à
   chaque ligne, ne comptent pas). */
#include <stddef.h>
#include <string.h>
#include "vdp2.h"
static inline int vk_regs_same(const Vdp2* a, const Vdp2* b) {
  return a->TVMD == b->TVMD && a->EXTEN == b->EXTEN && a->VRSIZE == b->VRSIZE &&
         !memcmp(&a->RAMCTL, &b->RAMCTL, sizeof(Vdp2) - offsetof(Vdp2, RAMCTL));
}

/* Fil VDP2 : suivi des écritures en VRAM (vk_vdp2_snap.c). */
void vknbg_rec_write(u32 addr, int size);
void vknbg_rec_all(void);
void vknbg_rec_line(int line);

/* Fil principal : cibles des quatre plans et tables de CRAM de la composition. */
typedef struct {
  VkImageView layer[4];
  unsigned w, h;
  unsigned gen;  /* change quand les cibles sont recréées */
  VkImageView cram, cmap;
  VkSampler sampler;
  VkImageView rbg[2];  /* cibles de RBG0 et RBG1 (taille de rendu) */
  unsigned rw, rh;
} VkNbgTargets;
/* 1 : RBG0 et RBG1 calculés par le GPU ligne par ligne ; 0 (KRONOS_VDP2_RBG=cpu) : ancien calcul. */
int vknbg_rbg_active(void);
void vknbg_rot_line(int line);            /* fil VDP2 : paramètres de rotation de la ligne */
VkImageView vknbg_lncl_view(int k);       /* couleur de ligne tirée des coefficients de RBG0 (0) ou RBG1 (1) */
/* Trace les plans dans leurs cibles ; renvoie le masque des plans allumés sur au moins
   une ligne (bits 0 à 3 : NBG ; 4 et 5 : RBG0 et RBG1 s'ils sont calculés ici), ou -1 si
   rien n'a été tracé. */
int vknbg_render(VkCommandBuffer cmd, unsigned frame, unsigned nframes, const VkNbgTargets* t);
void vknbg_targets_lost(void);
void vknbg_deinit(void);
void vknbg_report(void);

#endif
