// Formats des copies de la carte MPEG (A7H, A8H, A9H, AAH), mesurés sur console.
//
// Programme de diagnostic (PROGRAMME=formats tests/mpeg/construire.sh) : la démo des effets montre sur
// console une image écrite par A8H puis relue (partie 7) en teinte verte et dédoublée, et un tampon de
// secteurs écrit par AAH puis relu par A9H (partie 8) noir. Leurs formats viennent de la
// rétro-ingénierie et de l'émulation. Ici, des motifs connus passent par chaque commande et l'écran
// affiche, en hexadécimal, les statuts, le nombre de secteurs de chaque partition et les premiers
// octets relus, à photographier.
//
//   Écran : 1 statuts de la mise en route ; 2 A8H (écriture d'une fenêtre de 64 x 32 dans le banc 1
//   depuis les partitions 10 Y, 11 Cr, 12 Cb) ; 3 A7H (relecture du banc 1 vers 13, 14, 15) : secteurs
//   et octets ; 4 AAH puis A9H (un secteur dans le tampon MPEG, relu vers 13).
//   Motifs : Y[k] = k & FFH ; Cr[k] = A0H + (k & 0FH) ; Cb[k] = 50H + (k & 0FH).
#include "banc.h"

#define HIRQ   REG16(0x25890008)
#define CR1    REG16(0x25890018)
#define CR2    REG16(0x2589001C)
#define CR3    REG16(0x25890020)
#define CR4    REG16(0x25890024)
#define CMOK   0x0001
#define DRDY   0x0002
#define ESEL   0x0040
#define MPED   0x0800
#define MPCM   0x1000
#define DONNEE16 REG16(0x25890000)
#define TVSTAT REG16(0x25F80004)
#define W 64
#define H 32

static u16 r[4];
static u8 tampon[3][2048];
static u8 relu[3][4096];

static int commande(u16 c1, u16 c2, u16 c3, u16 c4) {
  u32 i, essai;
  for (essai = 0; essai < 60; essai++) {
    HIRQ = (u16)~CMOK;
    CR1 = c1; CR2 = c2; CR3 = c3; CR4 = c4;
    for (i = 0; i < 4000000; i++) if (HIRQ & CMOK) break;
    r[0] = CR1; r[1] = CR2; r[2] = CR3; r[3] = CR4;
    if (i >= 4000000) return 0;
    if ((r[0] >> 8) != 0x80) return 1;
    attente_vblank();
  }
  return 1;
}
static int attend_hirq(u16 bit, u32 n) {
  u32 k;
  for (k = 0; k <= n; k++) { if (HIRQ & bit) { HIRQ = (u16)~bit; return 1; } attente_vblank(); }
  return 0;
}
static void reglage(u16 c1, u16 c2, u16 c3, u16 c4) { HIRQ = (u16)~ESEL; commande(c1, c2, c3, c4); attend_hirq(ESEL, 30); }
// commande de copie : statut de la réponse, et 1 si MPED est arrivé (fin du travail de la carte)
static int travail(u16 c1, u16 c2, u16 c3, u16 c4, u8 *statut) {
  HIRQ = (u16)~MPED;
  commande(c1, c2, c3, c4);
  *statut = (u8)(r[0] >> 8);
  return attend_hirq(MPED, 120);
}
static u16 secteurs(u8 part) { commande(0x5100, 0, (u16)(part << 8), 0); return r[3]; }
static void attend_drdy(void) { u32 i; for (i = 0; i < 4000000; i++) if (HIRQ & DRDY) break; }
static void depose(u8 part, const u8 *src) {
  u32 k;
  HIRQ = (u16)~DRDY;
  commande(0x6400, 0, (u16)(part << 8), 1);
  attend_drdy();
  for (k = 0; k < 1024; k++) DONNEE16 = (u16)((src[2 * k] << 8) | src[2 * k + 1]);
  commande(0x0600, 0, 0, 0);
}
static void prend(u8 part, u32 n, u8 *dst) {
  u32 k;
  if (!n) return;
  if (n > 2) n = 2;
  HIRQ = (u16)~DRDY;
  commande(0x6300, 0, (u16)(part << 8), (u16)n);
  attend_drdy();
  for (k = 0; k < n * 1024; k++) { u16 w = DONNEE16; dst[2 * k] = (u8)(w >> 8); dst[2 * k + 1] = (u8)w; }
  commande(0x0600, 0, 0, 0);
}
static void octets(int col, int lig, const u8 *p, int n) {
  int i;
  for (i = 0; i < n; i++) ecrit_hex(col + i * 3, lig, 3, p[i], 2);
}
static void vide_partition(u8 p) { reglage(0x4800, 0, (u16)(p << 8), 0); }

void principal(void) {
  const int pal = TVSTAT & 1;
  int (*chkmpeg)(int) = *(int (**)(int))0x06000274;
  int i, k, ok;
  u8 st;
  u16 n[3];

  bm_init();
  for (i = 1; i < 28; i++) ecrit(1, i, 0, "                                      ");
  ecrit(1, 1, 0, pal ? "FORMATS A7 A8 A9 AA  PAL" : "FORMATS A7 A8 A9 AA  NTSC");

  // mise en route, comme la démo des effets
  commande(0x0401, 0xFFFF, 0x0000, 0xFFFF);
  attend_hirq(ESEL, 120);
  commande(0x0100, 0, 0, 0);
  if (chkmpeg(0) != 0) chkmpeg(0);
  HIRQ = (u16)~(MPED | MPCM);
  commande(0x9300, 0x0001, 0, 0);
  ecrit(1, 2, 0, "93"); ecrit_hex(4, 2, 3, r[0] >> 8, 2);
  attend_hirq(MPED, 120);
  attente_vblank(); attente_vblank(); attente_vblank();
  commande(0x94FF, 0xFFFF, pal ? 0x0300 : 0x0100, 0);
  ecrit(7, 2, 0, "94"); ecrit_hex(10, 2, 3, r[0] >> 8, 2);
  // filtres 13 à 15 sans condition vers les partitions 13 à 15 ; partitions 10 à 15 vidées
  reglage(0x48FC, 0, 0, 0);
  for (i = 13; i < 16; i++) { reglage(0x4400, 0, (u16)(i << 8), 0); reglage(0x4603, (u16)((i << 8) | 0xFF), (u16)(i << 8), 0); }
  for (i = 10; i < 16; i++) vide_partition((u8)i);
  commande(0x9401, 0x8080, 0x8000, 0);                 // image fixe
  ecrit(13, 2, 0, "IMFIX"); ecrit_hex(19, 2, 3, r[0] >> 8, 2);

  // motifs
  for (k = 0; k < 2048; k++) {
    tampon[0][k] = (u8)k;
    tampon[1][k] = (u8)(0xA0 + (k & 0x0F));
    tampon[2][k] = (u8)(0x50 + (k & 0x0F));
  }

  // A8H : fenêtre 64 x 32 à l'origine du banc 1, depuis 10 (Y), 11 (Cr), 12 (Cb), sans effacement
  depose(10, tampon[0]); depose(11, tampon[1]); depose(12, tampon[2]);
  commande(0xA600, 1, 0, 0);
  ecrit(1, 4, 0, "A6"); ecrit_hex(4, 4, 3, r[0] >> 8, 2);
  commande(0xA601, 1, W, H);
  ecrit_hex(7, 4, 3, r[0] >> 8, 2);
  ok = travail(0xA80A, 0x0B0C, 0x0100, 0, &st);
  ecrit(10, 4, 0, "A8"); ecrit_hex(13, 4, 3, st, 2); ecrit(16, 4, 0, ok ? "MPED" : "----");
  n[0] = secteurs(10); n[1] = secteurs(11); n[2] = secteurs(12);
  ecrit(21, 4, 0, "RESTE"); ecrit_hex(27, 4, 3, n[0], 2); ecrit_hex(30, 4, 3, n[1], 2); ecrit_hex(33, 4, 3, n[2], 2);

  // A7H : relecture du banc 1 vers 13 (Y), 14 (Cr), 15 (Cb)
  ok = travail(0xA70D, 0x0E0F, 0x0100, 0, &st);
  ecrit(1, 6, 0, "A7"); ecrit_hex(4, 6, 3, st, 2); ecrit(7, 6, 0, ok ? "MPED" : "----");
  n[0] = secteurs(13); n[1] = secteurs(14); n[2] = secteurs(15);
  ecrit(12, 6, 0, "SECT Y CR CB"); ecrit_hex(25, 6, 3, n[0], 2); ecrit_hex(28, 6, 3, n[1], 2); ecrit_hex(31, 6, 3, n[2], 2);
  for (i = 0; i < 3; i++) prend((u8)(13 + i), n[i], relu[i]);
  // Y : octets 0-9, 60-69 (fin de la 1re ligne si 64 de large), 64-73, 128-137 ; Cr et Cb : 0-9, 30-39
  ecrit(1, 7, 0, "Y0");  octets(5, 7, relu[0], 10);
  ecrit(1, 8, 0, "Y60"); octets(5, 8, relu[0] + 60, 10);
  ecrit(1, 9, 0, "Y128"); octets(6, 9, relu[0] + 128, 10);
  ecrit(1, 10, 0, "Y1K"); octets(5, 10, relu[0] + 1024, 10);
  ecrit(1, 11, 0, "CR0"); octets(5, 11, relu[1], 10);
  ecrit(1, 12, 0, "CR30"); octets(6, 12, relu[1] + 30, 10);
  ecrit(1, 13, 0, "CB0"); octets(5, 13, relu[2], 10);
  ecrit(1, 14, 0, "CB30"); octets(6, 14, relu[2] + 30, 10);
  ecrit(1, 15, 0, "CR512"); octets(7, 15, relu[1] + 512, 10);

  // AAH puis A9H : un secteur (motif Y) vers le secteur 0 du tampon MPEG, relu vers 13
  for (i = 10; i < 16; i++) vide_partition((u8)i);
  commande(0x9404, 0x8080, 0x8000, 0);                 // tampon de secteurs
  ecrit(1, 17, 0, "SBUF"); ecrit_hex(6, 17, 3, r[0] >> 8, 2);
  depose(10, tampon[0]);
  ok = travail(0xAA0A, 0x0000, 0, 1, &st);
  ecrit(9, 17, 0, "AA"); ecrit_hex(12, 17, 3, st, 2); ecrit(15, 17, 0, ok ? "MPED" : "----");
  ecrit(20, 17, 0, "RESTE"); ecrit_hex(26, 17, 3, secteurs(10), 2);
  ok = travail(0xA90D, 0, 0, 1, &st);
  ecrit(1, 18, 0, "A9"); ecrit_hex(4, 18, 3, st, 2); ecrit(7, 18, 0, ok ? "MPED" : "----");
  n[0] = secteurs(13);
  ecrit(12, 18, 0, "SECT"); ecrit_hex(17, 18, 3, n[0], 2);
  for (k = 0; k < 2048; k++) relu[0][k] = 0;
  prend(13, n[0], relu[0]);
  ecrit(1, 19, 0, "S0");  octets(5, 19, relu[0], 10);
  ecrit(1, 20, 0, "S1K"); octets(5, 20, relu[0] + 1024, 10);
  ecrit(1, 22, 0, "FIN");
  for (;;) attente_vblank();
}
