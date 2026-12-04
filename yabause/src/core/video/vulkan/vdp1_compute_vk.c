/*  Seconde compilation de vdp1_compute.c pour le rendu Vulkan : la logique
    processeur (découpage des commandes VDP1 en lignes, choix des programmes)
    est commune ; les parties propres au rendu sont dans vk_vdp1.c. */
#include "vk_rename.h"
#include "vk_live_names.h"  /* le tracé VDP1 lit l'état VDP2 vivant */
#include "vdp1.h"
#include "vk_vdp1_fil.h"  /* état du fil VDP1 (registres, VRAM) */
#include "../opengl/compute_shader/src/vdp1_compute.c"
