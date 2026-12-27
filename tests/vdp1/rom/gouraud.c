// Disque de mesure du coût du Gouraud (VDP1), fait pour la vraie console : un seul écran, à photographier.
//
// Chaque ligne de l'écran donne la durée d'une figure, en cycles de l'horloge du système, sans puis avec
// Gouraud : une liste de centaines de figures identiques est tracée, chronométrée au compteur libre du SH-2
// (φ/8), et la durée d'une liste vide est retirée avant de diviser. Quatre tailles par quadrilatère séparent
// le coût par figure, par ligne et par point :
//   point  X = (E(64x64) - E(8x64)) / (56 x 64)
//   ligne  L = (E(8x64) - E(64x8)) / 56          (mêmes points, 64 lignes au lieu de 8)
//   figure P = E(8x8) - 8 L - 64 X
// où E est l'écart entre avec et sans Gouraud.
//
// La fin du tracé est lue dans l'état des interruptions de la SCU (IST, bit 13) et non dans EDSR : le SH-2
// ne touche pas au VDP1 pendant la mesure. Le VDP1 est en mode manuel, sans changement ni effacement du
// tampon pendant les mesures, et son plan n'est pas affiché.
#include "banc.h"

#define VRAM1 0x25C00000
#define TVMR_ REG16(0x25D00000)
#define FBCR_ REG16(0x25D00002)
#define PTMR_ REG16(0x25D00004)
#define ENDR_ REG16(0x25D0000C)
#define IST_ REG32(0x25FE00A4)
#define FIN_TRACE 0x2000u
#define TEXTURE 0x10000
#define TABLE 0x20000
#define PASSES 4

static u16 frc(void) { u16 h = REG8(0xFFFFFE12); return (u16)((h << 8) | REG8(0xFFFFFE13)); }

static int n_cmd;
static volatile u16 *commande(u16 ctrl) {
  volatile u16 *c = (volatile u16 *)(VRAM1 + n_cmd * 32);
  int i;
  for (i = 0; i < 16; i++) c[i] = 0;
  c[0] = ctrl;
  n_cmd++;
  return c;
}

// Durée d'une liste en tics (φ/8), du lancement à la fin du tracé ; 0 si le tracé ne finit pas
static u32 chrono(void) {
  u32 total = 0;
  u16 avant, t;
  IST_ = ~FIN_TRACE;                                      // écrire 0 efface le bit
  avant = frc();
  PTMR_ = 1;
  while (!(IST_ & FIN_TRACE)) {
    t = frc();
    total += (u16)(t - avant);
    avant = t;
    if (total > 2000000) { ENDR_ = 0; return 0; }
  }
  t = frc();
  return total + (u16)(t - avant);
}

static u32 ecart_passes, vide;                            // plus grand écart entre passes (pour mille), liste vide
// Durée d'une figure en dixièmes de cycle (moyenne des passes). comm : commande du VDP1.
static u32 mesure(u16 comm, u16 pmod, int l, int h, int n) {
  u32 somme = 0, mini = 0xFFFFFFFF, maxi = 0;
  volatile u16 *c;
  int i, p;
  n_cmd = 0;
  c = commande(9); c[10] = 319; c[11] = 223;
  c = commande(10);
  for (i = 0; i < n; i++) {
    const int col = 320 / l, lig = 192 / h;
    const u16 x = (u16)(i % col * l), y = (u16)(i / col % lig * h);
    const u16 x2 = (u16)(x + l - 1), y2 = (u16)(y + h - 1);
    c = commande(comm);
    c[2] = pmod; c[3] = 0xC210;
    c[4] = TEXTURE / 8; c[5] = (u16)(l / 8 << 8 | h);
    c[6] = x; c[7] = y; c[8] = x2; c[9] = comm == 6 ? y2 : y;
    c[10] = x2; c[11] = y2; c[12] = x; c[13] = y2;
    c[14] = TABLE / 8;
  }
  commande(0x8000);
  for (p = 0; p < PASSES; p++) {
    const u32 t = chrono();
    if (!t) return 0;
    somme += t;
    if (t < mini) mini = t;
    if (t > maxi) maxi = t;
  }
  if (!n) return somme;
  if ((maxi - mini) * 1000 / mini > ecart_passes) ecart_passes = (maxi - mini) * 1000 / mini;
  return ((somme - vide) * 80 / PASSES + n / 2) / (u32)n;
}

// Nombre en dixièmes, cadré à droite sur `large` colonnes
static void dixiemes(int col, int lig, int pal, s32 v, int large) {
  char t[12];
  int i = 11;
  u32 a = (u32)(v < 0 ? -v : v);
  t[11] = 0;
  t[--i] = (char)('0' + a % 10); a /= 10; t[--i] = '.';
  do { t[--i] = (char)('0' + a % 10); a /= 10; } while (a);
  if (v < 0) t[--i] = '-';
  ecrit(col + large - (11 - i), lig, pal, t + i);
}

static s32 div(s32 a, s32 b) { return (a + (a < 0 ? -b / 2 : b / 2)) / b; }

void principal(void) {
  static const struct { const char *nom; u16 comm, pmod; } q[4] = {
    {"POLYGONE", 4, 0x00C0}, {"SPRITE", 0, 0x00E8}, {"ZOOM", 1, 0x00E8}, {"DEFORME", 2, 0x00E8}};
  static const struct { const char *nom; u8 l, h; u16 n; } t[4] = {
    {" 8X8", 8, 8, 1000}, {"64X8", 64, 8, 400}, {" 8X64", 8, 64, 400}, {"64X64", 64, 64, 100}};
  static const struct { const char *nom; const char *taille; u16 comm, pmod; u8 l, h; u16 n; } a[3] = {
    {"POLY 1/2TR", "64X8", 4, 0x00C3, 64, 8, 400}, {"POLYLIGNE", "64X64", 5, 0x00C0, 64, 64, 400},
    {"LIGNE", "64X1", 6, 0x00C0, 64, 1, 1000}};
  s32 surcout[4][4], polygone[4];
  int i, k, lig = 3;
  u32 tot = 0;
  u16 av, tt;
  bm_init();
  for (i = 0xF0; i < 0xF8; i += 2) v2w((unsigned)i, 0);   // plan du VDP1 caché
  ecrit(1, 0, 3, "VDP1 GOURAUD   MESURE EN COURS...   ");
  PTMR_ = 0; TVMR_ = 0; ENDR_ = 0;
  FBCR_ = 3;                                              // mode manuel, un dernier changement de tampon
  for (i = 0; i < 4; i++) attente_vblank();
  // texture en couleurs directes sans point transparent ni code de fin, table de Gouraud
  for (i = 0; i < 0x2000; i += 2) REG16(VRAM1 + TEXTURE + i) = (u16)(0x8000 | (i * 37 & 0x3FFF));
  REG16(VRAM1 + TABLE) = 0x4210; REG16(VRAM1 + TABLE + 2) = 0x7C1F;
  REG16(VRAM1 + TABLE + 4) = 0x03E0; REG16(VRAM1 + TABLE + 6) = 0x2D6B;
  REG8(0xFFFFFE16) = 0;                                   // compteur libre à φ/8

  // témoin : tics par image (66 825 en PAL avec l'horloge de 320 points, 71 208 avec celle de 352)
  attente_vblank();
  av = frc();
  while (REG16(0x25F80004) & 8) { tt = frc(); tot += (u16)(tt - av); av = tt; }
  while (!(REG16(0x25F80004) & 8)) { tt = frc(); tot += (u16)(tt - av); av = tt; }

  vide = mesure(0, 0, 8, 8, 0);
  ecrit(1, 2, 3, "FIGURE     TAILLE  SANS    AVEC  ECART");
  for (i = 0; i < 4; i++)
    for (k = 0; k < 4; k++, lig++) {
      const s32 s = (s32)mesure(q[i].comm, q[i].pmod, t[k].l, t[k].h, t[k].n);
      const s32 g = (s32)mesure(q[i].comm, q[i].pmod | 4, t[k].l, t[k].h, t[k].n);
      const int pal = i & 1;
      if (i == 0) polygone[k] = s;
      surcout[i][k] = g - s;
      ecrit(1, lig, pal, q[i].nom);
      ecrit(12, lig, pal, t[k].nom);
      dixiemes(17, lig, pal, s, 7);
      dixiemes(24, lig, pal, g, 8);
      dixiemes(32, lig, 3, g - s, 7);
      if (!s || !g) ecrit(32, lig, 2, "  BLOQUE");
    }
  for (i = 0; i < 3; i++, lig++) {
    const s32 s = (s32)mesure(a[i].comm, a[i].pmod, a[i].l, a[i].h, a[i].n);
    const s32 g = (s32)mesure(a[i].comm, a[i].pmod | 4, a[i].l, a[i].h, a[i].n);
    ecrit(1, lig, 0, a[i].nom);
    ecrit(12, lig, 0, a[i].taille);
    dixiemes(17, lig, 0, s, 7);
    dixiemes(24, lig, 0, g, 8);
    dixiemes(32, lig, 3, g - s, 7);
    if (!s || !g) ecrit(32, lig, 2, "  BLOQUE");
  }

  // Coût du Gouraud par figure, ligne et point (centièmes de cycle pour le point), et part de la durée du
  // polygone 64 x 64 sans texture
  ecrit(1, 22, 3, "COUT GOURAUD  /FIGURE /LIGNE /100PT  %");
  for (i = 0; i < 4; i++) {
    const s32 *e = surcout[i];
    const s32 cent = div((e[3] - e[2]) * 100, 3584);      // dixièmes de cycle pour 100 points
    const s32 ligne = div(e[2] - e[1], 56);
    const s32 figure = div(e[0] * 3584 * 7 - (e[2] - e[1]) * 3584 - (e[3] - e[2]) * 64 * 7, 3584 * 7);
    ecrit(1, 23 + i, i & 1, q[i].nom);
    dixiemes(15, 23 + i, i & 1, figure, 7);
    dixiemes(22, 23 + i, i & 1, ligne, 7);
    dixiemes(29, 23 + i, i & 1, cent, 7);
    if (polygone[3]) {
      const s32 pc = div(e[3] * 100, polygone[3]);
      if (pc >= 0) ecrit_dec(pc < 10 ? 38 : pc < 100 ? 37 : 36, 23 + i, 3, (u32)pc);
      else ecrit(37, 23 + i, 3, "<0");
    }
  }
  ecrit(1, 1, 0, "TICS/IMAGE        ENTRE PASSES       %");
  ecrit_dec(12, 1, 0, tot);
  dixiemes(32, 1, ecart_passes > 20 ? 2 : 0, (s32)(ecart_passes > 999 ? 999 : ecart_passes), 5);
  ecrit(1, 0, 3, "VDP1 GOURAUD   FINI : PHOTOGRAPHIER  ");
  for (;;) {}
}
