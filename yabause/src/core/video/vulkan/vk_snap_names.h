/*  Noms de l'état VDP2 vus par les relevés du fil VDP2 (vidcs.c) :
    elle tourne dans le fil VDP2 et lit une copie figée de l'état (vk_vdp2_snap.c).
*/
#ifndef KRONOS_VK_SNAP_NAMES_H
#define KRONOS_VK_SNAP_NAMES_H
/* Préparation des plans VDP2 dans son fil : elle lit une copie figée de l'état
   (vk_vdp2_snap.c). Les zones de vidcs.c qui doivent lire l'état vivant (tracé VDP1,
   composition) annulent ces renvois (vk_live_begin.h / vk_live_end.h). */
#define Vdp2Ram vk_Vdp2RamSnap
#define Vdp2ColorRam vk_Vdp2ColorRamSnap
#define Vdp2Regs vk_Vdp2RegsSnap
#define Vdp2Lines vk_Vdp2LinesSnap
#define cell_scroll_data vk_cell_scroll_dataSnap
#define Vdp2External vk_Vdp2ExternalSnap
#endif

