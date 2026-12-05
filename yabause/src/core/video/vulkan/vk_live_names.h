/* Fichiers du rendu Vulkan qui travaillent dans le fil principal (composition, VDP1) :
   ils lisent l'état VDP2 vivant, pas la copie figée de la préparation (vk_snap_names.h). */
#undef Vdp2Ram
#undef Vdp2ColorRam
#undef Vdp2Regs
#undef Vdp2Lines
#undef cell_scroll_data
#undef Vdp2Ram_Updated
#undef Vdp2RamIsUpdated
#undef Vdp2External
