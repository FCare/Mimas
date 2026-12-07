/* Inclus par vdp2.c et par le banc outils/temps-sh7604/bbus/verifie.c (même code). */
/* Attente d'un accès du processeur à la VRAM du VDP2 (bus B), d'après le VDP2 du cœur MiSTer
   (VDP2.sv : le processeur n'a la VRAM qu'aux créneaux que les plans ne prennent pas) simulé par
   Verilator, son bus B piloté comme la SCU le pilote (outils/temps-sh7604/bbus, bbus.cpp ; mesures
   et méthode dans docs/BUS_CYCLE_ETAPE_D.md). Mednafen (vdp2.cpp, RecalcVRAMPenalty) n'ajoute aux
   accès du processeur qu'une pénalité moyenne (0 à 4 cycles selon le nombre de créneaux pris, et
   seulement pour le DMA de la SCU) : il diffère. Le manuel du VDP2 corrigé (ST-058-R2 v1.0, « Read/Write
   Access by the CPU ») dit la même chose que MiSTer : le processeur attend les créneaux choisis (E, F,
   codes d'un plan non affiché) ; il ne donne pas la chronologie au point, prise de MiSTer.
   Mesures (320 points, NTSC ; un créneau d'accès par point = 4 cycles du SH-2) :
   - VRAM libre : demande (REQ) -> prêt (RDY) = 10 - p cycles, p = phase de la demande dans le
     point (0 à 3) ;
   - lecture des plans d'une ligne affichée : points 403 à 426 de la ligne d'avant puis 0 à 303
     (noms de motif, défilement vertical) et 407 à 307 (caractères) ; créneau du point d : T0 à T7 =
     (d - 3) mod 8 à partir du point 397, d mod 8 avant (CELLX) ; il est pris quand son code (CYCxx)
     lit un plan allumé : 0-3 noms de motif, 4-7 caractères de NBG0-3, C-D défilement vertical ;
     E (processeur) et F (rien) sont libres ; chaque créneau pris coûte 4 cycles ; tous pris :
     attente jusqu'au point 304 (1306 cycles au plus) ;
   - VRAM A ou B : il faut un créneau libre dans A0 et A1 (ou B0 et B1) à la fois ; banc séparé
     (RAMCTL VRAMD, VRBMD) : un code F interdit le créneau (VCP_NA) du point 403 au point 319, et
     pendant la lecture des plans le créneau précédent doit être libre aussi (VRAMA_ALLOW) ; RBG0 prend
     tout banc que RAMCTL (RDBS) lui donne ;
   - sur toute ligne : points 320 à 323, 392 et 400 à 402 pris (lectures hors affichage, avec ou sans
     plan).
   Le modèle redonne les 1980 mesures de neuf réglages (modele.py, même calcul en Python).
   Repère de temps : l'interruption de début de retour de ligne (Vdp2HBlankIN_It, 1164 cycles après
   le début de la ligne dans yabause.c) tombe au point 323 (HBLANK de MiSTer, HCT = 143H) : le début
   de ligne de Kronos est au point 32. À FAIRE : haute résolution (640/704 points : deux créneaux
   par point, T0-T3), écritures (posées dans le VDP2 : non mesurées, voir le document), RBG1. */
static u32 vdp2LineStart;   // instant (cycles de l'image) du début de la ligne en cours
static int vdp2Line;        // ligne en cours (yabsys.LineCount)
void Vdp2BusLineStart(u32 t, int line) { vdp2LineStart = t; vdp2Line = line; }
/* Point de la rangée affichée où tombe une écriture faite maintenant par ctx (CRAM changée en cours de
   ligne, rendu par ligne : vk_vdp2_snap.c) : 0 à largeur - 1 pendant l'affichage, largeur si la rangée
   est déjà tracée (points 320 à 339, avant le relevé de la ligne au HBLANK-IN), -1 pendant le retour de
   ligne, après le relevé de la ligne (déciligne 11, HBLANK-IN) : la rangée suivante prend tout. Même repère que Vdp2VramReadWait (point 32 au début de la
   ligne de Kronos, HBLANK au point 323). PROVISOIRE : 352 et 704 points (période de 427 points comme en
   320). */
int Vdp2WritePoint(SH2_struct *ctx) {
  const int large = Vdp2Regs ? (Vdp2Regs->TVMD & 1) : 0, w = large ? 352 : 320;
  u32 dt;
  int d;
  if (ctx == NULL) ctx = MSH2;
  if (ctx == NULL || Vdp2Regs == NULL) return -1;
  dt = ctx->cycles + (u32)ctx->frameOff - vdp2LineStart;
  if ((s32)dt < 0) return -1;
  d = (int)(dt >> 2) + 32;
  if (d >= 427) { d -= 427; if (d >= 32) return -1; }
  if (d < 32) return d;                          // fin de la ligne de Kronos : la rangée suivante commence
  if (yabsys.DecilineCount >= 11) return -1;     // après le relevé de la ligne (HBLANK-IN) : retour de ligne
  return d < w ? d : w;
}
static int vdp2SlotBusy(int bank, int d, int line) {
  const Vdp2 *r = Vdp2Regs;
  const int part = (r->RAMCTL >> (8 + bank)) & 1;
  int slot, b;
  if (((d >= 320) && (d <= 323)) || ((d >= 400) && (d <= 402)) || (d == 392)) return 1;
  if (!(r->TVMD & 0x8000) || (r->TVMD & 0x2)) return 0;          // affichage éteint ; haute résolution : À FAIRE
  if (d >= 397) line++;                                           // la fin de ligne lit la ligne suivante
  if (line >= yabsys.VBlankLineCount && line < yabsys.MaxLineCount) return 0;   // retour de trame
  if ((d >= 403 || d < 304) && (r->BGON & 0x10) && ((r->RAMCTL >> (bank * 4)) & 0xF)) return 1;   // RBG0 (RDBS)
  slot = (d >= 397) ? ((d - 3) & 7) : (d & 7);
  for (b = bank * 2; b < bank * 2 + 2; b++) {
    const u16 *cyc = &r->CYCA0L + ((b & 1) && !part ? b - 1 : b) * 2;   // A1/B1 non séparés : codes de A0/B0
    const int code = (cyc[slot >> 2] >> (12 - 4 * (slot & 3))) & 0xF;
    int k, win;
    if (code <= 3) { k = code; win = (d >= 403 || d < 304); }                   // noms de motif
    else if (code <= 7) { k = code & 3; win = (d >= 407 || d < 308); }          // caractères
    else if (code == 0xC || code == 0xD) { k = code - 0xC; win = (d >= 403 || d < 304); }   // défilement vertical
    else {
      if (part && code == 0xF && (d >= 403 || d < 320)) return 2;               // banc séparé : F interdit (VCP_NA)
      continue;
    }
    if (win && ((r->BGON >> k) & 1)) return 1;
  }
  return 0;
}
static int vdp2SlotFree(int bank, int d, int line) {
  if (vdp2SlotBusy(bank, d, line)) return 0;
  // banc séparé (RAMCTL VRAMD/VRBMD) : le créneau précédent doit être libre aussi (VRAMA_ALLOW)
  /* banc séparé : le créneau précédent doit être libre ou « sans accès » (F) dans les deux bancs
     (manuel du VDP2 corrigé, 3.x « Read/Write Access by the CPU » : la commande d'avant doit être
     une commande qui n'accède pas ; MiSTer, VRAMA_ALLOW || VA_PIPE[1].AxNA : d'accord) */
  if (((Vdp2Regs->RAMCTL >> (8 + bank)) & 1) && (d >= 403 || d < 304))
    return (d > 0 ? vdp2SlotBusy(bank, d - 1, line) : vdp2SlotBusy(bank, 426, line - 1)) != 1;
  return 1;
}
/* Cycles entre la demande (REQ_N du bus B) et le prêt (RDY_N) d'une lecture de la VRAM du VDP2
   à l'instant t (cycles de l'image). */
u32 Vdp2VramReadWait(u32 t, u32 addr) {
  const u32 dt = t - vdp2LineStart;
  int d = (int)(dt >> 2) + 32, line = vdp2Line, n = 0;
  const int bank = (addr >> 18) & 1;
  if (Vdp2Regs == NULL) return 0;
  while (d >= 427) { d -= 427; line++; }
  while (!vdp2SlotFree(bank, d, line) && n < 512) { n++; if (++d >= 427) { d = 0; line++; } }
  return 10 - (dt & 3) + 4 * (u32)n;
}

