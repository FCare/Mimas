/* Vérifie le modèle de vdp2.c (vdp2bus.inc, le code même de Kronos) contre les mesures du VDP2 de
   MiSTer simulé : cc -O2 -o obj/verifie verifie.c && obj/verifie obj/bbus.txt
   Neuf réglages, ceux de bbus.cpp ; la ligne mesurée est une ligne affichée (50). */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef int32_t s32;
typedef struct { u16 TVMD, RAMCTL, CYCA0L, CYCA0U, CYCA1L, CYCA1U, CYCB0L, CYCB0U, CYCB1L, CYCB1U, BGON; } Vdp2;
static Vdp2 regs, *Vdp2Regs = &regs;
static struct { int VBlankLineCount, MaxLineCount; } yabsys = { 224, 263 };
#include "../../../yabause/src/sys/vdp2/src/vdp2bus.inc"
static const struct { const char *nom; u16 bgon, ramctl, cyc[8]; } scen[] = {
  { "aucun",     0x0000, 0x0000, { 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF } },
  { "a0_plein",  0x0001, 0x0000, { 0x0444, 0x4444, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF } },
  { "a0_2",      0x0001, 0x0000, { 0x04FF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF } },
  { "a0_4e",     0x0001, 0x0000, { 0x0444, 0xEEEE, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF } },
  { "a0_6",      0x0001, 0x0000, { 0x044F, 0x44F4, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF } },
  { "a0_6_part", 0x0001, 0x0100, { 0x044F, 0x44F4, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF } },
  { "a01_part",  0x0001, 0x0100, { 0x044F, 0x44F4, 0x44FF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF } },
  { "a0_n1off",  0x0001, 0x0000, { 0x0145, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF } },
  { "a0_t7",     0x0001, 0x0000, { 0x0444, 0x444F, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF } },
};
int main(int argc, char **argv) {
  FILE *f = fopen(argc > 1 ? argv[1] : "obj/bbus.txt", "r");
  char nom[32], genre[8]; int k, h, n, ok = 0, ko = 0;
  if (!f) { perror("bbus.txt"); return 2; }
  while (fscanf(f, "%31s %7s %d %d %d", nom, genre, &k, &h, &n) == 5) {
    int s;
    for (s = 0; s < 9 && strcmp(scen[s].nom, nom); s++) ;
    if (s == 9) continue;
    regs.TVMD = 0x8000; regs.BGON = scen[s].bgon; regs.RAMCTL = scen[s].ramctl;
    memcpy(&regs.CYCA0L, scen[s].cyc, sizeof scen[s].cyc);
    /* début de la ligne 50 de Kronos à l'instant 0 : le point 0 de MiSTer y est 32 points plus loin */
    Vdp2BusLineStart(0, 50);
    { const u32 t = (u32)k + (427 - 32) * 4;   // point d = k/4 de la ligne de MiSTer
      const u32 w = Vdp2VramReadWait(t, 0x100);
      if ((int)w == n) ok++; else { ko++; if (ko <= 10) printf("écart %s k=%d : mesuré %d, modèle %u\n", nom, k, n, w); } }
  }
  printf("conformes %d, écarts %d\n", ok, ko);
  return ko != 0;
}
