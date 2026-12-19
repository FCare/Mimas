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
//   Version 2 (19 décembre) : sur console, A8H avec un secteur par plan reste en cours (Cr consommé, Y et
//   Cb non) ; on essaie des quantités croissantes, la carte remise à zéro (93H) entre deux essais.
//   Version 3 : secteurs marqués (Y 00-7F puis 80-FF), relecture A7H d'une fenêtre deux fois plus haute.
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
static u8 relu[3][4096];   // jusqu'à 2 secteurs par plan

static int commande(u16 c1, u16 c2, u16 c3, u16 c4) {
  u32 i, essai;
  for (essai = 0; essai < 60; essai++) {
    HIRQ = (u16)~CMOK;
    CR1 = c1; CR2 = c2; CR3 = c3; CR4 = c4;
    for (i = 0; i < 4000000; i++) if (HIRQ & CMOK) break;
    r[0] = CR1; r[1] = CR2; r[2] = CR3; r[3] = CR4;
    if (i >= 4000000) return 0;
    if ((r[0] >> 8) == 0xFF || !(r[0] & 0x8000)) return 1;   // WAIT : bit 7 du statut (80H + état du lecteur)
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

// remise à zéro de la carte (un travail A7H-AAH resté en cours fait rejeter les suivants) et mode
static void carte(int pal, u16 mode) {
  int i;
  commande(0x9300, 0x0000, 0, 0);
  attend_hirq(MPED, 60);
  HIRQ = (u16)~(MPED | MPCM);
  commande(0x9300, 0x0001, 0, 0);
  attend_hirq(MPED, 120);
  attente_vblank(); attente_vblank(); attente_vblank();
  commande(0x94FF, 0xFFFF, pal ? 0x0300 : 0x0100, 0);
  for (i = 10; i < 16; i++) vide_partition((u8)i);
  commande(mode, 0x8080, 0x8000, 0);
}
static void depose_n(u8 part, int n, const u8 *src) { int i; for (i = 0; i < n; i++) depose(part, src); }

// essai d'A8H : y, c secteurs déposés pour Y et pour chaque plan de chrominance ; ligne lig :
// statut, MPED, secteurs restants dans 10 (Y), 11 (Cr), 12 (Cb) ; puis, si fini, A7H et ses secteurs
static int essai_a8(int pal, int lig, int y, int c) {
  u8 st;
  int ok;
  carte(pal, 0x9401);
  depose_n(10, y, tampon[0]); depose_n(11, c, tampon[1]); depose_n(12, c, tampon[2]);
  commande(0xA600, 1, 0, 0); commande(0xA601, 1, W, H);
  ok = travail(0xA80A, 0x0B0C, 0x0100, 0, &st);
  ecrit(1, lig, 0, "Y"); ecrit_dec(2, lig, 3, (u32)y); ecrit(4, lig, 0, "C"); ecrit_dec(5, lig, 3, (u32)c);
  ecrit(7, lig, 0, "A8"); ecrit_hex(10, lig, 3, st, 2); ecrit(13, lig, 0, ok ? "MPED" : "----");
  ecrit(18, lig, 0, "R"); ecrit_hex(20, lig, 3, secteurs(10), 2); ecrit_hex(23, lig, 3, secteurs(11), 2); ecrit_hex(26, lig, 3, secteurs(12), 2);
  if (!ok) return 0;
  ok = travail(0xA70D, 0x0E0F, 0x0100, 0, &st);
  ecrit(29, lig, 0, "A7"); ecrit_hex(32, lig, 3, st, 2); ecrit(35, lig, 0, ok ? "M" : "-");
  ecrit(1, lig + 1, 0, "  RELU"); ecrit_hex(8, lig + 1, 3, secteurs(13), 2); ecrit_hex(11, lig + 1, 3, secteurs(14), 2); ecrit_hex(14, lig + 1, 3, secteurs(15), 2);
  return 1;
}

static u8 marque[4][2048];
static void prepare_marques(void) {
  int k;
  for (k = 0; k < 2048; k++) {
    marque[0][k] = (u8)(k & 0x7F);              // Y, secteur 0 : 00-7F
    marque[1][k] = (u8)(0x80 | (k & 0x7F));     // Y, secteur 1 : 80-FF
    marque[2][k] = (u8)(0xA0 + (k & 0x0F));     // Cr : A0-AF
    marque[3][k] = (u8)(0x50 + (k & 0x0F));     // Cb : 50-5F
  }
}

void principal(void) {
  const int pal = TVSTAT & 1;
  int (*chkmpeg)(int) = *(int (**)(int))0x06000274;
  int i, k, ok, lig;
  u8 st;
  u16 n[3];

  bm_init();
  for (i = 1; i < 28; i++) ecrit(1, i, 0, "                                      ");
  ecrit(1, 1, 0, pal ? "FORMATS 3 : SECTEURS MARQUES  PAL" : "FORMATS 3 : SECTEURS MARQUES  NTSC");
  commande(0x0401, 0xFFFF, 0x0000, 0xFFFF);
  attend_hirq(ESEL, 120);
  commande(0x0100, 0, 0, 0);
  if (chkmpeg(0) != 0) chkmpeg(0);
  reglage(0x48FC, 0, 0, 0);
  for (i = 13; i < 16; i++) { reglage(0x4400, 0, (u16)(i << 8), 0); reglage(0x4603, (u16)((i << 8) | 0xFF), (u16)(i << 8), 0); }
  prepare_marques();

  // A8H, fenêtre 64 x 32 : Y = secteur 0 puis secteur 1 ; Cr 2 secteurs, Cb 2 secteurs
  carte(pal, 0x9401);
  depose(10, marque[0]); depose(10, marque[1]);
  depose(11, marque[2]); depose(11, marque[2]);
  depose(12, marque[3]); depose(12, marque[3]);
  commande(0xA600, 1, 0, 0); commande(0xA601, 1, W, H);
  ok = travail(0xA80A, 0x0B0C, 0x0100, 0, &st);
  ecrit(1, 2, 0, "A8"); ecrit_hex(4, 2, 3, st, 2); ecrit(7, 2, 0, ok ? "MPED" : "----");
  ecrit(12, 2, 0, "R"); ecrit_hex(14, 2, 3, secteurs(10), 2); ecrit_hex(17, 2, 3, secteurs(11), 2); ecrit_hex(20, 2, 3, secteurs(12), 2);
  lig = 3;
  if (ok) {
    // relecture d'une fenêtre deux fois plus haute (64 x 64) : où est allé le 2e secteur de Y ?
    commande(0xA601, 1, W, 2 * H);
    ok = travail(0xA70D, 0x0E0F, 0x0100, 0, &st);
    n[0] = secteurs(13); n[1] = secteurs(14); n[2] = secteurs(15);
    ecrit(1, lig, 0, "A7 64X64"); ecrit_hex(10, lig, 3, st, 2); ecrit(13, lig, 0, ok ? "M" : "-");
    ecrit(15, lig, 0, "S"); ecrit_hex(17, lig, 3, n[0], 2); ecrit_hex(20, lig, 3, n[1], 2); ecrit_hex(23, lig, 3, n[2], 2); lig++;
    for (i = 0; i < 3; i++) { for (k = 0; k < 4096; k++) relu[i][k] = 0; prend((u8)(13 + i), n[i], relu[i]); }
    ecrit(1, lig, 0, "Y0");    octets(6, lig, relu[0], 10); lig++;
    ecrit(1, lig, 0, "Y64");   octets(6, lig, relu[0] + 64, 10); lig++;
    ecrit(1, lig, 0, "Y128");  octets(6, lig, relu[0] + 128, 10); lig++;
    ecrit(1, lig, 0, "Y2048"); octets(6, lig, relu[0] + 2048, 10); lig++;
    ecrit(1, lig, 0, "Y2112"); octets(6, lig, relu[0] + 2112, 10); lig++;
    ecrit(1, lig, 0, "Y4032"); octets(6, lig, relu[0] + 4032, 10); lig++;
    ecrit(1, lig, 0, "CR0");   octets(6, lig, relu[1], 10); lig++;
    ecrit(1, lig, 0, "CR16");  octets(6, lig, relu[1] + 16, 10); lig++;
    ecrit(1, lig, 0, "CR512"); octets(6, lig, relu[1] + 512, 10); lig++;
    ecrit(1, lig, 0, "CR1K");  octets(6, lig, relu[1] + 1024, 10); lig++;
    ecrit(1, lig, 0, "CB0");   octets(6, lig, relu[2], 10); lig++;
    ecrit(1, lig, 0, "CB1K");  octets(6, lig, relu[2] + 1024, 10); lig++;
  }
  // AAH puis A9H : 2 et 3 secteurs (marques 0 et 1 alternées)
  lig++;
  for (k = 2; k <= 3; k++) {
    carte(pal, 0x9404);
    for (i = 0; i < k; i++) depose(10, marque[i & 1]);
    ok = travail(0xAA0A, 0x0000, 0, (u16)k, &st);
    ecrit(1, lig, 0, "AA"); ecrit_dec(3, lig, 3, (u32)k); ecrit_hex(5, lig, 3, st, 2); ecrit(8, lig, 0, ok ? "MPED" : "----");
    ecrit(13, lig, 0, "R"); ecrit_hex(15, lig, 3, secteurs(10), 2);
    ok = travail(0xA90D, 0, 0, (u16)k, &st);
    ecrit(18, lig, 0, "A9"); ecrit_hex(21, lig, 3, st, 2); ecrit(24, lig, 0, ok ? "MPED" : "----");
    ecrit(29, lig, 0, "S"); ecrit_hex(31, lig, 3, secteurs(13), 2);
    lig++;
  }
  ecrit(1, 27, 0, "FIN");
  for (;;) attente_vblank();
}
