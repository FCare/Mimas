// Démonstration de la carte MPEG : quatre effets avec l'écran externe (EXBG) du VDP2, sur une vidéo
// libre (piste 2, faite par ffmpeg : effets.sh).
//
//   1. la vidéo vue à travers un cube du VDP1 qui tourne : fenêtre de sprite (SPWINEN, sprites de type 2,
//      bit SD) appliquée à NBG1, qui est l'écran externe ;
//   2. la vidéo à moitié transparente (calcul de couleur de NBG1) au-dessus d'un plan RBG0 en bitmap qui
//      tourne, des sprites devant (priorité 6) et derrière (priorité 4), une teinte qui pulse (décalage de
//      couleur) ;
//   3. la vidéo aux bords ondulés : fenêtre W0 ligne par ligne (table en VRAM) sur NBG1 ;
//   4. la vidéo plaquée sur un cube qui tourne : la carte rend l'image au processeur (94H sortie hôte, A5H
//      puis registre MPEGRGB), copiée en texture du VDP1 (couleurs directes) et tracée en sprites déformés.
// Registres : manuel VDP2 corrigé (2.5, 8, 9, 11, 12), VDP1 ; commandes de la carte : guide Sega
// « CD communication I/F (MPEG part) ». Sur console : graver effets-pal.cue (ou effets.cue) avec la carte.
#include "banc.h"

#define HIRQ   REG16(0x25890008)
#define CR1    REG16(0x25890018)
#define CR2    REG16(0x2589001C)
#define CR3    REG16(0x25890020)
#define CR4    REG16(0x25890024)
#define MPEGRGB REG16(0x2589002A)
#define CMOK   0x0001
#define MPED   0x0800
#define PISTE2 (150u + 4096u)
#define TVSTAT REG16(0x25F80004)
#define VRAM1  0x25C00000
#define VRAM2  0x25E00000
#define CRAM   0x25F00000
#define TVMR1  REG16(0x25D00000)
#define FBCR1  REG16(0x25D00002)
#define PTMR1  REG16(0x25D00004)

static u16 r[4];
static int commande(u16 c1, u16 c2, u16 c3, u16 c4) {
  u32 i;
  HIRQ = (u16)~CMOK;
  CR1 = c1; CR2 = c2; CR3 = c3; CR4 = c4;
  for (i = 0; i < 4000000; i++) if (HIRQ & CMOK) break;
  r[0] = CR1; r[1] = CR2; r[2] = CR3; r[3] = CR4;
  return i < 4000000;
}
static void attend_hirq(u16 bit, u32 n) {
  u32 k;
  for (k = 0; k <= n; k++) { if (HIRQ & bit) { HIRQ = (u16)~bit; return; } attente_vblank(); }
}

static const s16 sint[256] = {
  0, 402, 804, 1205, 1606, 2006, 2404, 2801, 3196, 3590, 3981, 4370, 4756, 5139, 5520, 5897,
  6270, 6639, 7005, 7366, 7723, 8076, 8423, 8765, 9102, 9434, 9760, 10080, 10394, 10702, 11003, 11297,
  11585, 11866, 12140, 12406, 12665, 12916, 13160, 13395, 13623, 13842, 14053, 14256, 14449, 14635, 14811, 14978,
  15137, 15286, 15426, 15557, 15679, 15791, 15893, 15986, 16069, 16143, 16207, 16261, 16305, 16340, 16364, 16379,
  16384, 16379, 16364, 16340, 16305, 16261, 16207, 16143, 16069, 15986, 15893, 15791, 15679, 15557, 15426, 15286,
  15137, 14978, 14811, 14635, 14449, 14256, 14053, 13842, 13623, 13395, 13160, 12916, 12665, 12406, 12140, 11866,
  11585, 11297, 11003, 10702, 10394, 10080, 9760, 9434, 9102, 8765, 8423, 8076, 7723, 7366, 7005, 6639,
  6270, 5897, 5520, 5139, 4756, 4370, 3981, 3590, 3196, 2801, 2404, 2006, 1606, 1205, 804, 402,
  0, -402, -804, -1205, -1606, -2006, -2404, -2801, -3196, -3590, -3981, -4370, -4756, -5139, -5520, -5897,
  -6270, -6639, -7005, -7366, -7723, -8076, -8423, -8765, -9102, -9434, -9760, -10080, -10394, -10702, -11003, -11297,
  -11585, -11866, -12140, -12406, -12665, -12916, -13160, -13395, -13623, -13842, -14053, -14256, -14449, -14635, -14811, -14978,
  -15137, -15286, -15426, -15557, -15679, -15791, -15893, -15986, -16069, -16143, -16207, -16261, -16305, -16340, -16364, -16379,
  -16384, -16379, -16364, -16340, -16305, -16261, -16207, -16143, -16069, -15986, -15893, -15791, -15679, -15557, -15426, -15286,
  -15137, -14978, -14811, -14635, -14449, -14256, -14053, -13842, -13623, -13395, -13160, -12916, -12665, -12406, -12140, -11866,
  -11585, -11297, -11003, -10702, -10394, -10080, -9760, -9434, -9102, -8765, -8423, -8076, -7723, -7366, -7005, -6639,
  -6270, -5897, -5520, -5139, -4756, -4370, -3981, -3590, -3196, -2801, -2404, -2006, -1606, -1205, -804, -402,
};
static int sn(int a) { return sint[a & 255]; }
static int cs(int a) { return sint[(a + 64) & 255]; }

// ---- liste du VDP1 : refaite pendant le retour vertical, tracée au changement de tampon suivant ----------
static int nc;
static volatile u16 *cmd(u16 ctrl) {
  volatile u16 *c = (volatile u16 *)(VRAM1 + nc * 32);
  int i;
  for (i = 0; i < 16; i++) c[i] = 0;
  c[0] = ctrl;
  nc++;
  return c;
}
static void liste_debut(void) {
  volatile u16 *c;
  nc = 0;
  c = cmd(9); c[10] = 319; c[11] = 223;                // découpe système
  c = cmd(8); c[6] = 0; c[7] = 0; c[10] = 319; c[11] = 223;
  c = cmd(10); c[6] = 0; c[7] = 0;                     // coordonnées locales
}
static void liste_fin(void) { cmd(0x8000); }

// ---- cube : 8 sommets, 6 faces (sommets dans l'ordre A B C D du sprite déformé) ------------------------
static const signed char sommet[8][3] = {{-1,-1,-1},{1,-1,-1},{1,1,-1},{-1,1,-1},{-1,-1,1},{1,-1,1},{1,1,1},{-1,1,1}};
static const u8 face[6][4] = {{0,1,2,3},{5,4,7,6},{4,0,3,7},{1,5,6,2},{4,5,1,0},{3,2,6,7}};
static int px[8], py[8];
static void cube_projete(int ax, int ay, int az, int taille, int cx, int cy) {
  int i;
  for (i = 0; i < 8; i++) {
    int x = sommet[i][0] * taille, y = sommet[i][1] * taille, z = sommet[i][2] * taille, t;
    t = (y * cs(ax) - z * sn(ax)) >> 14; z = (y * sn(ax) + z * cs(ax)) >> 14; y = t;
    t = (x * cs(ay) + z * sn(ay)) >> 14; z = (-x * sn(ay) + z * cs(ay)) >> 14; x = t;
    t = (x * cs(az) - y * sn(az)) >> 14; y = (x * sn(az) + y * cs(az)) >> 14; x = t;
    z += 400;
    px[i] = cx + x * 300 / z;
    py[i] = cy + y * 300 / z;
  }
}
static int face_visible(int f) {
  const u8 *q = face[f];
  int ux = px[q[1]] - px[q[0]], uy = py[q[1]] - py[q[0]], vx = px[q[3]] - px[q[0]], vy = py[q[3]] - py[q[0]];
  return ux * vy - uy * vx > 0;
}
static void sommets(volatile u16 *c, int f) {
  int k;
  for (k = 0; k < 4; k++) { c[6 + k * 2] = (u16)px[face[f][k]]; c[7 + k * 2] = (u16)py[face[f][k]]; }
}

// ---- RBG0 en bitmap 512 x 256, 256 couleurs, en VRAM A1 (20000H) ; table de paramètres en 7F000H -------
#define U 1024
static void rbg0_prepare(void) {
  u32 x, y, i;
  for (y = 0; y < 256; y++)
    for (x = 0; x < 512; x += 4) {
      u32 v = 0, k;
      for (k = 0; k < 4; k++) {
        u32 xx = x + k, c = ((xx + y) >> 1) & 0x7F;
        if (((xx >> 5) ^ (y >> 5)) & 1) c |= 0x80;
        v |= c << (24 - 8 * k);
      }
      REG32(VRAM2 + 0x20000 + y * 512 + x) = v;
    }
  // palette de RBG0 en CRAM 100H-1FFH (décalage 1) : arc-en-ciel, plus sombre pour les cases impaires
  for (i = 0; i < 256; i++) {
    int a = (int)(i & 0x7F) * 2, rr = 16 + (sn(a) >> 10), gg = 16 + (sn(a + 85) >> 10), bb = 16 + (sn(a + 170) >> 10);
    rr = rr > 31 ? 31 : rr < 0 ? 0 : rr;
    gg = gg > 31 ? 31 : gg < 0 ? 0 : gg;
    bb = bb > 31 ? 31 : bb < 0 ? 0 : bb;
    if (i & 0x80) { rr >>= 1; gg >>= 1; bb >>= 1; }
    REG16(CRAM + 0x200 + i * 2) = (u16)(rr | (gg << 5) | (bb << 10));
  }
}
static void rbg0_angle(int a, int zoom) {
  u32 t = VRAM2 + 0x7F000, i;
  s32 v[13];
  for (i = 0; i < 0x80; i += 4) REG32(t + i) = 0;
  v[0] = 0; v[1] = 0; v[2] = 0;                       // Xst Yst Zst
  v[3] = 0; v[4] = U; v[5] = U; v[6] = 0;             // DXst DYst DX DY
  v[7] = cs(a) * U / 16384 * zoom / 64; v[8] = -sn(a) * U / 16384 * zoom / 64; v[9] = 0;
  v[10] = sn(a) * U / 16384 * zoom / 64; v[11] = cs(a) * U / 16384 * zoom / 64; v[12] = 0;
  for (i = 0; i < 13; i++) { REG16(t + i * 4) = (u16)(v[i] >> 10); REG16(t + i * 4 + 2) = (u16)(v[i] << 6); }
  REG16(t + 0x3C) = 160; REG16(t + 0x3E) = 112;      // centre de rotation
  REG16(t + 0x44) = (u16)((256 * U) >> 10); REG16(t + 0x46) = 0;   // Mx, My : centre du bitmap
  REG16(t + 0x48) = (u16)((128 * U) >> 10); REG16(t + 0x4A) = 0;
  REG16(t + 0x4C) = 1; REG16(t + 0x4E) = 0;          // kx = ky = 1,0
  REG16(t + 0x50) = 1; REG16(t + 0x52) = 0;
}

// ---- carte MPEG : mise en route et lecture de la piste 2 ------------------------------------------------
static void carte_demarre(u32 nsect) {
  commande(0xE000, 0x0001, 0, 0);
  attend_hirq(MPED, 120);
  commande(0x9300, 0x0001, 0, 0);
  attend_hirq(MPED, 120);
  commande(0x92FF, 0xFFFF, 0, 0);
  commande(0x9100, 0, 0, 0);
  commande(0x9400, 0x0000, 0x0100, 0);                // film, VSYNC, sortie VDP2
  commande(0xA100, 0x0001, 0, 0);
  commande(0xA101, 0x0001, 1, 1);
  commande(0xA102, 0x0001, 16, 8);
  commande(0xA103, 0x0001, 320, 224);
  commande(0xA200, 0x0000, 0, 0);
  commande(0x9604, 0x0001, 0, 0x0001);
  commande(0x9500, 0x0000, 0, 0x00FF);
  commande(0x9D00, 0x0000, 0x0000, 0x0000);
  commande(0x48FC, 0, 0, 0);
  commande(0x3000, 0, 0x0000, 0);
  commande(0x4200, 0x0200, 0x0000, 0x0200);
  commande(0x4404, 0, 0x0000, 0);
  commande(0x4603, 0x0001, 0x0000, 0);
  commande(0x4200, 0x0400, 0x0100, 0x0400);
  commande(0x4404, 0, 0x0100, 0);
  commande(0x4603, 0x01FF, 0x0100, 0);
  commande(0x9A07, 0x0001, 0x0027, 0x0000);
  commande(0xA000, 0x0100, 0, 0);
  commande((u16)(0x1080 | ((PISTE2 >> 16) & 0x7F)), (u16)PISTE2, (u16)(0x0080 | ((nsect >> 16) & 0x7F)), (u16)nsect);
}

static void titre(const char *t) {
  int i;
  for (i = 1; i < 39; i++) ecrit(i, 25, 3, " ");
  ecrit(1, 25, 3, t);
}

#define TEX 0x10000            // texture du cube vidéo en VRAM du VDP1 (128 x 88 points directs)
#define TW 128
#define TH 88
void principal(void) {
  const int pal = TVSTAT & 1, ips = pal ? 50 : 60, duree = 10 * ips;
  u32 t, i, nsect = NB_SECTEURS, y;
  int seg = -1;

  bm_init();
  for (i = 1; i < 28; i++) ecrit(1, i, 0, "                                      ");
  ecrit(1, 1, 0, "CARTE MPEG : QUATRE EFFETS");
  rbg0_prepare();
  // VDP1 : une image sur deux tracée à chaque changement (mode une image), effacement automatique en
  // transparent
  TVMR1 = 0; FBCR1 = 0;
  REG16(0x25D00006) = 0; REG16(0x25D00008) = 0; REG16(0x25D0000A) = (u16)((40u << 9) | 223u);
  liste_debut(); liste_fin();
  PTMR1 = 2;
  carte_demarre(nsect);
  // VDP2 : écran externe à la place de NBG1 ; NBG0 (texte) devant
  v2w(0x02, 0x0001);                                   // EXTEN : EXBGEN
  v2w(0xF8, 0x0507);                                   // PRINA : NBG0 7, NBG1 5
  v2w(0x20, 0x0003);
  for (t = 0; t < (u32)(5 * duree + ips * 3); t++) {
    const int s = t < (u32)(duree / 2) ? 0 : 1 + (int)((t - duree / 2) / duree);
    attente_vblank();
    if (s != seg) {
      seg = s;
      // remise à plat entre deux effets
      v2w(0xD0, 0); v2w(0xD8, 0); v2w(0xDA, 0); v2w(0xEC, 0); v2w(0x110, 0);
      v2w(0x20, 0x0003); v2w(0x0E, 0x0300); v2w(0xE0, 0x0020); v2w(0xF0, 0x0606);
      switch (seg) {
        case 0: titre("LA VIDEO, TELLE QUELLE"); break;
        case 1: titre("1 VUE A TRAVERS UN CUBE (FENETRE SPRITE)"); break;
        case 2: titre("2 TRANSPARENTE SUR RBG0 QUI TOURNE"); break;
        case 3: titre("3 BORDS ONDULES (FENETRE PAR LIGNE)"); break;
        case 4:
          titre("4 PLAQUEE SUR UN CUBE (SORTIE HOTE)");
          commande(0x9480, 0x8001, 0x8000, 0);           // sortie vers l'hôte
          commande(0xA100, 0x0001, 112, 76);             // fenêtre de l'image rendue : 128 x 88 au centre
          commande(0xA103, 0x0001, TW, TH);
          v2w(0x02, 0); v2w(0x20, 0x0011);               // plus d'écran externe ; RBG0 derrière
          break;
        default: titre("FIN"); break;
      }
    }
    liste_debut();
    if (seg == 1) {
      // fenêtre de sprite : sprites de type 3, bit 15 posé par MSB ON (comme le banc matériel, scenes.c) ;
      // NBG1 transparent hors de la fenêtre (N1SWE, N1SWA)
      v2w(0xE0, 0x0013);
      v2w(0xD0, 0x3000);
      cube_projete((int)t, (int)(t * 3 / 2), (int)(t / 2), 70, 160, 112);
      for (i = 0; i < 6; i++)
        if (face_visible((int)i)) { volatile u16 *c = cmd(4); c[2] = 0x80C0; c[3] = 0; sommets(c, (int)i); }
      for (i = 0; i < 6; i++)                            // arêtes en blanc (bit 15 à 0 : sprite visible)
        if (face_visible((int)i)) { volatile u16 *c = cmd(5); c[2] = 0x00C0; c[3] = 0x0001; sommets(c, (int)i); }
    } else if (seg == 2 || seg == 3) {
      // RBG0 en bitmap qui tourne, derrière
      {
        v2w(0x0E, 0x030C);                               // RAMCTL : VRAM A1 aux motifs de RBG0
        v2w(0x2A, 0x1200);                               // CHCTLB : RBG0 bitmap 512 x 256, 256 couleurs
        v2w(0x3E, 0x0001);                               // MPOFR : bitmap en 20000H
        v2w(0xBC, 0x0003); v2w(0xBE, 0xF800);            // RPTA : 7F000H / 2
        v2w(0xB0, 0); v2w(0xB2, 0); v2w(0xB4, 0);
        v2w(0xE6, 0x0001);                               // CRAOFB : RBG0 en CRAM 100H
        v2w(0xFC, 0x0003);                               // PRIR : 3
        rbg0_angle((int)t, 64 + (sn((int)t * 2) >> 9));
        v2w(0x20, 0x0013);
      }
      if (seg == 2) {
        // NBG1 à moitié transparent sur ce qui est dessous ; teinte rouge qui pulse sur NBG1
        v2w(0xEC, 0x0002);                               // CCCTL : N1CCEN
        v2w(0x108, (u16)(14 << 8));                      // CCRNA : N1CCRT = 14
        v2w(0x110, 0x0002); v2w(0x112, 0);               // CLOFEN : NBG1, jeu A
        v2w(0x114, (u16)((sn((int)t * 3) >> 9) & 0x1FF)); v2w(0x116, 0); v2w(0x118, 0);
        // sprites palette type 0 : PR = 0 devant (priorité 6), PR = 1 derrière la vidéo (priorité 4)
        v2w(0xE0, 0x0000); v2w(0xF0, 0x0406);
        for (i = 0; i < 8; i++) {
          volatile u16 *c = cmd(4);
          int a = (int)(t * 2 + i * 32), xx = 160 + (cs(a) >> 7) * 1, yy = 112 + (sn(a * 2) >> 8);
          c[2] = 0x00C0; c[3] = (u16)(((i & 1) << 14) | (0x11 + (i % 3) * 0x10));
          c[6] = (u16)(xx - 16); c[7] = (u16)(yy - 16); c[8] = (u16)(xx + 16); c[9] = (u16)(yy - 16);
          c[10] = (u16)(xx + 16); c[11] = (u16)(yy + 16); c[12] = (u16)(xx - 16); c[13] = (u16)(yy + 16);
        }
      } else {
        // fenêtre W0 par ligne (table en 7E000H : début et fin par ligne, coordonnées x 2), NBG1
        // transparent hors de la fenêtre (N1W0E, N1W0A)
        for (y = 0; y < 224; y++) {
          int d = 50 + (sn((int)(y * 3 + t * 4)) * 40 >> 14), f = 270 + (sn((int)(y * 3 + t * 4 + 90)) * 40 >> 14);
          REG16(VRAM2 + 0x7E000 + y * 4) = (u16)(d << 1);
          REG16(VRAM2 + 0x7E000 + y * 4 + 2) = (u16)(f << 1);
        }
        v2w(0xC0, 0); v2w(0xC2, 0); v2w(0xC4, 639); v2w(0xC6, 223);
        v2w(0xD8, (u16)(0x8000 | ((0x7E000 >> 17) & 7))); v2w(0xDA, (u16)((0x7E000 >> 1) & 0xFFFE));   // LWTA0 : adresse en mots
        v2w(0xD0, 0x0300);
      }
    } else if (seg == 4) {
      cube_projete((int)t, (int)(t * 2), (int)(t / 3), 75, 160, 112);
      v2w(0x0E, 0x030C); v2w(0x2A, 0x1200); v2w(0x3E, 0x0001); v2w(0xBC, 0x0003); v2w(0xBE, 0xF800);
      v2w(0xE6, 0x0001); v2w(0xFC, 0x0003); rbg0_angle(-(int)t, 64);
      for (i = 0; i < 6; i++)
        if (face_visible((int)i)) {
          volatile u16 *c = cmd(2);
          c[2] = 0x00E8; c[4] = (u16)(TEX / 8); c[5] = (u16)(((TW / 8) << 8) | TH);
          sommets(c, (int)i);
        }
    }
    liste_fin();
    // cube vidéo : image rendue par la carte, une image sur deux, 128 x 88 points en couleurs directes
    // (après la liste : la copie déborde du retour vertical)
    if (seg == 4 && !(t & 1) && commande(0xA500, 0, 0, 0))
      for (i = 0; i < TW * TH; i++) REG16(VRAM1 + TEX + i * 2) = (u16)(MPEGRGB | 0x8000);
  }
  bm_releve("IMAGES", t);
  bm_fin();
  for (;;) attente_vblank();
}
