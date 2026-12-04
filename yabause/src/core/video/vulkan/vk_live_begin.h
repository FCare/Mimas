/* Début d'une zone de vidcs.c qui lit l'état VDP2 vivant (tracé VDP1, composition) :
   annule, dans la seconde compilation (Vulkan), le renvoi vers la copie figée. */
#ifdef KRONOS_VK_BUILD
#pragma push_macro("Vdp2Ram")
#pragma push_macro("Vdp2ColorRam")
#pragma push_macro("Vdp2Regs")
#pragma push_macro("Vdp2Lines")
#pragma push_macro("cell_scroll_data")
#pragma push_macro("Vdp2External")
#undef Vdp2Ram
#undef Vdp2ColorRam
#undef Vdp2Regs
#undef Vdp2Lines
#undef cell_scroll_data
#undef Vdp2External
extern u8* Vdp2Ram;
extern u8* Vdp2ColorRam;
extern Vdp2* Vdp2Regs;
extern Vdp2 Vdp2Lines[270];
extern struct CellScrollData cell_scroll_data[270];
extern Vdp2External_struct Vdp2External;
#endif
