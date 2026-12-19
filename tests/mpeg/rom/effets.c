// Démonstration de la carte MPEG : cinq effets avec l'écran externe (EXBG) du VDP2, sur une vidéo
// libre (piste 2, faite par ffmpeg : effets.sh), puis trois démonstrations des copies de la carte. Chaque
// partie écrit en bas de l'image, en cinq mots, ce qu'elle teste.
//
//   1. une planète à anneau faite de carrés : d'abord la vidéo vue à travers (fenêtre de sprite, SPWINEN,
//      bit 15 posé par MSB ON, sur NBG1 qui est l'écran externe), puis la forme explose et chaque carré
//      emporte la vidéo de sa place d'origine (image rendue par la carte au processeur, 94H sortie hôte,
//      A5H, MPEGRGB, copiée en texture du VDP1), avant de revenir en place ;
//   2. la vidéo à moitié transparente (calcul de couleur de NBG1) au-dessus d'un plan RBG0 en bitmap qui
//      tourne, des sprites devant (priorité 6) et derrière (priorité 4), une teinte qui pulse (décalage de
//      couleur) ;
//   3. la vidéo aux bords ondulés : fenêtre W0 ligne par ligne (table en VRAM) sur NBG1 ;
//   4. la vidéo plaquée sur un cube qui tourne : la carte rend l'image au processeur (94H sortie hôte, A5H
//      puis registre MPEGRGB), copiée en texture du VDP1 (couleurs directes) et tracée en sprites déformés ;
//   5. la vidéo en drapeau : même voie, grille de 8 x 6 sprites déformés dont les sommets ondulent, ombrés
//      par le dégradé de Gouraud du VDP1 selon la pente de la vague, le tout qui zoome et tourne ;
//   6. après la vidéo, en image fixe : les quatre bancs d'images de la carte lus par A7H (plans Y, Cr, Cb
//      dans des secteurs du bloc CD), remis en couleurs par le processeur et montrés en photos ;
//   7. le banc 0 retourné en miroir par le processeur, écrit dans le banc 1 par A8H, relu par A7H ;
//   8. en tampon de secteurs MPEG : le plan Y écrit dans la mémoire de la carte (AAH), relu (A9H) et
//      montré en gris.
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
#define MPCM   0x1000
#define ESEL   0x0040
#define DRDY   0x0002
#define EHST   0x0080
#define DONNEE16 REG16(0x25890000)
#define PISTE2 (150u + 4096u + 150u)   // piste 1, puis prégap de 2 s (ode.py)
#define TVSTAT REG16(0x25F80004)
#define VRAM1  0x25C00000
#define VRAM2  0x25E00000
#define CRAM   0x25F00000
#define TVMR1  REG16(0x25D00000)
#define FBCR1  REG16(0x25D00002)
#define PTMR1  REG16(0x25D00004)

static u16 r[4];
static int commande(u16 c1, u16 c2, u16 c3, u16 c4) {
  u32 i, essai;
  for (essai = 0; essai < 60; essai++) {               // réponse WAIT (80H) : commande non exécutée, on la renvoie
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

// ---- planète à anneau en carrés (effet 1) ---------------------------------------------------------------
// Zone de 30 x 16 cases de 8 points en (40, 40) ; chaque case de la forme est une pièce carrée, tracée en
// sprite déformé avec sa texture de 8 x 8 points (le morceau de vidéo de sa place).
#define CEL 8
#define PX0 40
#define PY0 40
#define PNX 30
#define PNY 16
#define PTEX 0x20000                                   // textures des pièces en VRAM du VDP1, 128 octets chacune
#define NPMAX (PNX * PNY)
static s16 piece_case[PNY][PNX];                       // pièce de la case (-1 : hors de la forme)
static int np;
static struct { s16 cx, cy, x, y, vx, vy, a, va; } pc[NPMAX];
// planète (disque de rayon 50) et anneau incliné (entre deux ellipses), en (160, 104)
static int dans_forme(int x, int y) {
  int dx = x - 160, dy = y - 104, ey = dy + dx / 4;   // anneau incliné
  if (dx * dx + dy * dy <= 50 * 50) return 1;
  {
    int ex = dx * 100 / 118, ey2 = ey * 100 / 28, ix = dx * 100 / 82, iy = ey * 100 / 16;
    return ex * ex + ey2 * ey2 <= 10000 && ix * ix + iy * iy >= 10000;
  }
}
static void pieces_prepare(void) {
  int cx, cy;
  u32 i;
  np = 0;
  for (cy = 0; cy < PNY; cy++)
    for (cx = 0; cx < PNX; cx++) {
      piece_case[cy][cx] = -1;
      if (!dans_forme(PX0 + cx * CEL + CEL / 2, PY0 + cy * CEL + CEL / 2)) continue;
      piece_case[cy][cx] = (s16)np;
      {
        int a = (int)((cx * 7 + cy * 13) * 37) & 255;
        // centre du carré et vitesse vers l'extérieur, rotation
        pc[np].cx = (s16)(PX0 + cx * CEL + CEL / 2); pc[np].cy = (s16)(PY0 + cy * CEL + CEL / 2);
        pc[np].vx = (s16)((pc[np].cx - 160) / 2 + (sn(a) >> 11));
        pc[np].vy = (s16)((pc[np].cy - 104) / 2 + (cs(a) >> 11) - 24);
        pc[np].va = (s16)((a & 15) - 8); if (!pc[np].va) pc[np].va = 5;
        np++;
      }
    }
  for (i = 0; i < (u32)np * CEL * CEL; i++) REG16(VRAM1 + PTEX + i * 2) = 0;
}
// carré de la fenêtre de sprite
static void carre_fenetre(int k) {
  volatile u16 *c = cmd(4);
  int x0 = pc[k].cx - CEL / 2, y0 = pc[k].cy - CEL / 2, x1 = x0 + CEL - 1, y1 = y0 + CEL - 1;
  c[2] = 0x80C0; c[3] = 0;
  c[6] = (u16)x0; c[7] = (u16)y0; c[8] = (u16)x1; c[9] = (u16)y0;
  c[10] = (u16)x1; c[11] = (u16)y1; c[12] = (u16)x0; c[13] = (u16)y1;
}
// liseré : les côtés des cases de la forme qui bordent une case vide, en blanc (type 3, bit 15 à 0)
static int case_pleine(int cx, int cy) { return cx >= 0 && cy >= 0 && cx < PNX && cy < PNY && piece_case[cy][cx] >= 0; }
static void lisere(void) {
  int cx, cy;
  for (cy = 0; cy < PNY; cy++)
    for (cx = 0; cx < PNX; cx++) {
      const int x0 = PX0 + cx * CEL, y0 = PY0 + cy * CEL, x1 = x0 + CEL - 1, y1 = y0 + CEL - 1;
      volatile u16 *c;
      if (!case_pleine(cx, cy)) continue;
      if (!case_pleine(cx, cy - 1)) { c = cmd(6); c[2] = 0x00C0; c[3] = 0x0001; c[6] = (u16)x0; c[7] = (u16)y0; c[8] = (u16)x1; c[9] = (u16)y0; }
      if (!case_pleine(cx, cy + 1)) { c = cmd(6); c[2] = 0x00C0; c[3] = 0x0001; c[6] = (u16)x0; c[7] = (u16)y1; c[8] = (u16)x1; c[9] = (u16)y1; }
      if (!case_pleine(cx - 1, cy)) { c = cmd(6); c[2] = 0x00C0; c[3] = 0x0001; c[6] = (u16)x0; c[7] = (u16)y0; c[8] = (u16)x0; c[9] = (u16)y1; }
      if (!case_pleine(cx + 1, cy)) { c = cmd(6); c[2] = 0x00C0; c[3] = 0x0001; c[6] = (u16)x1; c[7] = (u16)y0; c[8] = (u16)x1; c[9] = (u16)y1; }
    }
}

// carré texturé tourné autour de son centre
static void piece_texturee(int k) {
  volatile u16 *c = cmd(2);
  static const signed char coin[4][2] = {{-CEL / 2, -CEL / 2}, {CEL / 2, -CEL / 2}, {CEL / 2, CEL / 2}, {-CEL / 2, CEL / 2}};
  int i, ca = cs(pc[k].a), sa = sn(pc[k].a);
  c[2] = 0x00A8;                                       // couleurs directes, codes de fin ignorés
  c[4] = (u16)((PTEX + k * CEL * CEL * 2) / 8); c[5] = (u16)(((CEL / 8) << 8) | CEL);
  for (i = 0; i < 4; i++) {
    int x = coin[i][0], y = coin[i][1];
    c[6 + i * 2] = (u16)(pc[k].x + ((x * ca - y * sa) >> 14));
    c[7 + i * 2] = (u16)(pc[k].y + ((x * sa + y * ca) >> 14));
  }
}
// Sortie vers l'hôte : sur console (carte MK-80310, relevé du 19 décembre), A5H annonce en CR3 une
// largeur double de la fenêtre (01E0H pour 240 points, compte F000H = 480 x 128) : en résolution normale
// la carte compte en points lumineux (un point = 2 x 2), et MPEGRGB rend deux mots par point d'image.
// Lire un mot sur deux ; Kronos rend un mot par point et CR3 = 0A00H, d'où le choix d'après CR3.
static int pas_rgb = 1;
static void regle_pas(int largeur) { pas_rgb = (r[2] == 2 * largeur) ? 2 : 1; }
static u16 lit_rgb(void) { u16 w = MPEGRGB; if (pas_rgb == 2) (void)MPEGRGB; return w; }

// lecture d'une partie de l'image rendue (rangées [r0, r1) de la zone) vers les textures des pièces
static void pieces_textures(int r0, int r1) {
  int y, x;
  for (y = r0; y < r1; y++) {
    const int cy = y / CEL, v = y % CEL;
    for (x = 0; x < PNX * CEL; x++) {
      const u16 w = lit_rgb();
      const int k = piece_case[cy][x / CEL], u = x % CEL;
      if (k >= 0) REG16(VRAM1 + PTEX + k * CEL * CEL * 2 + (v * CEL + u) * 2) = w;
    }
  }
}

// ---- drapeau (effet 5) : image rendue de 128 x 96 points, découpée en 8 x 6 cases de 16 x 16 ----------
#define DTEX 0x40000                                   // textures des cases, 512 octets chacune
#define DGRD 0x48000                                   // tables de Gouraud, 8 octets par case
#define DNX 8
#define DNY 6
static int dvx[DNY + 1][DNX + 1], dvy[DNY + 1][DNX + 1], dlum[DNY + 1][DNX + 1];
static void drapeau_textures(int r0, int r1) {
  int y, x;
  for (y = r0; y < r1; y++)
    for (x = 0; x < DNX * 16; x++) {
      const u16 w = lit_rgb();
      REG16(VRAM1 + DTEX + ((y >> 4) * DNX + (x >> 4)) * 512 + ((y & 15) * 16 + (x & 15)) * 2) = w;
    }
}
static void drapeau(int t) {
  const int zoom = 200 + (sn(t) >> 7), ang = sn(t / 2) >> 9;   // zoom en 1/256, angle en 1/256 de tour
  int i, j;
  for (j = 0; j <= DNY; j++)
    for (i = 0; i <= DNX; i++) {
      const int ph = i * 28 + j * 6 - t * 5;          // vague qui court le long du drapeau
      int x = (i - DNX / 2) * 32, y = (j - DNY / 2) * 32 + (sn(ph) * (4 + i * 2) >> 14), xr, yr;
      x = x * zoom >> 8; y = y * zoom >> 8;
      xr = (x * cs(ang) - y * sn(ang)) >> 14; yr = (x * sn(ang) + y * cs(ang)) >> 14;
      dvx[j][i] = 160 + xr; dvy[j][i] = 112 + yr;
      dlum[j][i] = cs(ph) >> 11;                       // -8 à 8 : pente de la vague, ombre ou lumière
    }
  for (j = 0; j < DNY; j++)
    for (i = 0; i < DNX; i++) {
      const int q = j * DNX + i;
      static const signed char di[4] = {0, 1, 1, 0}, dj[4] = {0, 0, 1, 1};
      volatile u16 *c = cmd(2);
      int k;
      c[2] = 0x00AC;                                   // couleurs directes, codes de fin ignorés, Gouraud
      c[4] = (u16)((DTEX + q * 512) / 8); c[5] = (u16)((2 << 8) | 16);
      for (k = 0; k < 4; k++) {
        const int l = 16 + dlum[j + dj[k]][i + di[k]];
        c[6 + k * 2] = (u16)dvx[j + dj[k]][i + di[k]];
        c[7 + k * 2] = (u16)dvy[j + dj[k]][i + di[k]];
        REG16(VRAM1 + DGRD + q * 8 + k * 2) = (u16)(0x8000 | l | (l << 5) | (l << 10));
      }
      c[14] = (u16)((DGRD + q * 8) / 8);
    }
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
// Réglage du bloc CD exécuté par une tâche du firmware (40H-48H par la tâche 4, 30H par la tâche 5) :
// la réponse arrive tout de suite, le réglage plus tard, signalé par ESEL. On attend ESEL avant la
// commande suivante, sinon un 48H encore en cours peut défaire les réglages qui suivent ou
// débrancher le lecteur choisi par 30H (RE sector-buffer.md, « Task 4 » ; host-commands.md, ESEL).
static void reglage(u16 c1, u16 c2, u16 c3, u16 c4) {
  HIRQ = (u16)~ESEL;
  commande(c1, c2, c3, c4);
  attend_hirq(ESEL, 30);
}

// Diagnostic affiché sur les lignes 2 et 3 (photo de l'écran si la vidéo ne démarre pas sur console) :
// statut de 93H et de 94H (01 accepté, FF rejeté), filtre relié au lecteur (31H, FF = aucun),
// secteurs des partitions 0 et 1 après 20 images, statut de 9AH, état de la carte (90H) après 10 images.
static u16 diag[8];

// EXTEN bit 1 (DASEL, manuel VDP2 2.5 : écran externe dans toute la zone d'affichage standard, pas
// seulement dans la zone réglée) : le lecteur Video CD de la MK-80310 met EXTEN = 0003H ; les jeux
// NTSC (Lunar) se contentent d'EXBGEN (0001H). Posé en PAL comme ce lecteur, sauf avec -DEXSYNC_PAL=0
// (nom historique : ce n'est pas EXSYEN, qui est le bit 8).
#ifndef EXSYNC_PAL
#define EXSYNC_PAL 1
#endif
static u16 exsync;

// Suivi de la carte pendant les parties 0 à 3 (écran externe), toutes les 4 images, lignes 26-27 :
// réponse brute de 90H (CR1 : statut et état, son en haut, vidéo en bas : 1 arrêt, 2-3 préparation,
// 4 transfert, 6 reprise ; CR2-CR4 : compteurs et indicateurs), puis les drapeaux de 91H cumulés
// (VSRDY 1, VORDY 4, VOSTRT 8, PSTRT 100H...) et le nombre de relevés en transfert (V4) et en reprise (V6).
static u32 drapeaux91;
static u16 n4, n6;
static void suivi(void) {
  commande(0x9100, 0, 0, 0);
  drapeaux91 |= ((u32)(r[0] & 0xFF) << 16) | r[1];
  commande(0x9000, 0, 0, 0);
  if ((r[0] & 0x0F) == 4) n4++;
  if ((r[0] & 0x0F) == 6) n6++;
  ecrit(1, 26, 3, "90                                      ");
  ecrit_hex(4, 26, 3, r[0], 4); ecrit_hex(9, 26, 3, r[1], 4); ecrit_hex(14, 26, 3, r[2], 4); ecrit_hex(19, 26, 3, r[3], 4);
  ecrit(1, 27, 3, "91         V4      V6                   ");
  ecrit_hex(4, 27, 3, drapeaux91, 6); ecrit_hex(14, 27, 3, n4, 4); ecrit_hex(22, 27, 3, n6, 4);
}

// Réponse de A5H (Get Image : mots à lire par MPEGRGB en CR1 bas:CR2, largeur et hauteur de la fenêtre
// en CR3 et CR4 sur la carte), affichée ligne 3 pendant les parties qui lisent l'image rendue.
static void montre_a5(void) {
  const u16 a = r[0], b = r[1], c = r[2], d = r[3];
  ecrit(1, 3, 3, "A5                                      ");
  ecrit_hex(4, 3, 3, a, 4); ecrit_hex(9, 3, 3, b, 4); ecrit_hex(14, 3, 3, c, 4); ecrit_hex(19, 3, 3, d, 4);
}

static void carte_demarre(u32 nsect) {
  // Séquence du lecteur Video CD de la MK-80310 (carte PAL), relevée dans Kronos sur un vrai Video CD
  // PAL (docs/modernisation/MPEG_LOGICIELS.md, § 5), précédée de la mise en route des jeux :
  // remise à zéro logicielle du bloc CD, contrôle de la carte par le BIOS (SYS_CHKMPEG), 93H, puis
  // attente de MPED et de trois VSYNC.
  const int pal = TVSTAT & 1;
  int (*chkmpeg)(int) = *(int (**)(int))0x06000274;
  u32 k;
  commande(0x0401, 0xFFFF, 0x0000, 0xFFFF);            // CDC_CdInit : remise à zéro logicielle
  attend_hirq(ESEL, 120);
  commande(0x0100, 0, 0, 0);                           // Get Hardware Info
  if (chkmpeg(0) != 0) chkmpeg(0);                     // la bibliothèque Sega le tente deux fois
  HIRQ = (u16)~(MPED | MPCM);
  commande(0x9300, 0x0001, 0, 0);                      // CDC_MpInit(ON)
  diag[0] = r[0] >> 8;
  attend_hirq(MPED, 120);
  attente_vblank(); attente_vblank(); attente_vblank();
  commande(0x92FF, 0xFFFF, 0, 0);
  commande(0x9100, 0, 0, 0);
  // Balayage seul, comme MPG_Init : la carte PAL (MK-80310, code SH-1 version 2) rejette un balayage
  // NTSC, les cartes NTSC (version 1) rejettent le PAL. Lecteur de la MK-80310 : 03H.
  commande(0x94FF, 0xFFFF, pal ? 0x0300 : 0x0100, 0);
  diag[1] = r[0] >> 8;
  // Filtres et lecteur, valeurs et ordre du lecteur de la MK-80310 : filtre 0 = vidéo (sous-mode
  // 02H, canal 1) vers la partition 0, faux vers le filtre 1 = son (sous-mode 04H) vers la partition 1,
  // plage de FAD de la piste 2 ; puis le lecteur sur le filtre 0, et chaque réglage attend ESEL.
  reglage(0x48FC, 0, 0, 0);
  reglage(0x4401, 0, 0x0000, 0);
  reglage(0x4200, 0x0000, 0x00FF, 0x0000);
  reglage(0x4603, 0x00FF, 0x0000, 0);
  reglage(0x4446, 0, 0x0000, 0);
  reglage(0x4201, 0x02FF, 0x00FF, 0x02FF);
  reglage((u16)(0x4000 | ((PISTE2 >> 16) & 0xFF)), (u16)PISTE2, (u16)(0x0000 | ((nsect >> 16) & 0xFF)), (u16)nsect);
  reglage(0x4603, 0x00FF, 0x0000, 0);
  reglage(0x4401, 0, 0x0100, 0);
  reglage(0x4200, 0x0000, 0x01FF, 0x0000);
  reglage(0x4603, 0x01FF, 0x0100, 0);
  reglage(0x4446, 0, 0x0100, 0);
  reglage(0x4201, 0x04FF, 0x01FF, 0x04FF);
  reglage((u16)(0x4000 | ((PISTE2 >> 16) & 0xFF)), (u16)PISTE2, (u16)(0x0100 | ((nsect >> 16) & 0xFF)), (u16)nsect);
  reglage(0x4603, 0x01FF, 0x0100, 0);
  reglage(0x4603, 0x0001, 0x0000, 0);
  reglage(0x3000, 0, 0x0000, 0);
  commande(0x3100, 0, 0, 0);
  diag[2] = r[2] >> 8;
  commande((u16)(0x1080 | ((PISTE2 >> 16) & 0x7F)), (u16)PISTE2, (u16)(0x0080 | ((nsect >> 16) & 0x7F)), (u16)nsect);
  // Le lecteur laisse la lecture démarrer (une vingtaine d'images) avant de régler le décodage
  for (k = 0; k < 20; k++) attente_vblank();
  commande(0x5100, 0, 0x0000, 0); diag[3] = r[3];
  commande(0x5100, 0, 0x0100, 0); diag[4] = r[3];
  commande(0xA100, 0x0001, 0, 0);
  commande(0xA101, 0x0001, 1, 1);
  commande(0xA102, 0x0001, 16, 8);
  commande(0xA103, 0x0001, 320, 224);
  commande(0xA200, 0x0000, 0, 0);
  commande(0x9400, 0x0000, 0xFF00, 0);                 // film, VSYNC, sortie VDP2, balayage inchangé
  commande(0x9604, 0x0001, 0, 0x0001);
  commande(0x9500, 0xFFFF, 0, 0x00FF);                 // lecture synchronisée, transferts inchangés
  commande(0x9A06, 0x0001, 0x0026, 0xC000);            // son : partition 1 ; vidéo : partition 0
  diag[5] = r[0] >> 8;
  commande(0xA000, 0x0100, 0, 0);
  for (k = 0; k < 10; k++) attente_vblank();
  commande(0x9000, 0, 0, 0); diag[6] = r[0] & 0xFF; diag[7] = r[2];
  ecrit(1, 2, 3, "93    94    31    P0      P1     9A   ");
  ecrit_hex(4, 2, 3, diag[0], 2); ecrit_hex(10, 2, 3, diag[1], 2); ecrit_hex(16, 2, 3, diag[2], 2);
  ecrit_hex(22, 2, 3, diag[3], 4); ecrit_hex(30, 2, 3, diag[4], 4); ecrit_hex(38, 2, 3, diag[5], 2);
  ecrit(1, 3, 3, "90 ETAT    CR3     ");
  ecrit_hex(9, 3, 3, diag[6], 2); ecrit_hex(16, 3, 3, diag[7], 4);
}

static void titre(const char *t) {
  int i;
  for (i = 1; i < 39; i++) ecrit(i, 25, 3, " ");
  ecrit(1, 25, 3, t);
}

// ---- copies de la carte (A7H, A8H, A9H, AAH) après la vidéo ----------------------------------------------
// Fenêtre d'image : tout le banc, 352 x 240 ; plans Y (84480 octets, 42 secteurs), Cr et Cb (21120
// octets, 11 secteurs chacun) rangés par les filtres 13, 14, 15 dans les partitions 13, 14, 15 (A7H) ou
// pris dans les partitions 10, 11, 12 (A8H). Copies du processeur en mémoire de travail basse.
#define IW 352
#define IH 240
#define NY 42
#define NC 11
#define BUF_Y  ((u8 *)0x20200000)                      // plan Y du banc 0 (84480 octets)
#define BUF_CR ((u8 *)0x20220000)
#define BUF_CB ((u8 *)0x20228000)
#define PHOTO 0x50000                                  // photos en VRAM du VDP1 : 176 x 120 points directs
#define PW 176
#define PH 120
static void attend_drdy(void) { u32 i; for (i = 0; i < 4000000; i++) if (HIRQ & DRDY) break; }
// Get Then Delete Sector Data (63H) : n secteurs de la partition vers dst
// Transferts de données : la commande (63H, 64H) est renvoyée tant que le bloc CD la rejette, et la fin
// (06H) attend EHST. Sur console (19 décembre), une lecture lancée juste après un long transfert était
// rejetée (fin du précédent pas encore close) : le plan Cr restait dans sa partition, lu à zéro.
static void ouvre_transfert(u16 c1, u8 part, u32 n) {
  int essai;
  for (essai = 0; essai < 60; essai++) {
    HIRQ = (u16)~(DRDY | EHST);
    commande(c1, 0, (u16)(part << 8), (u16)n);
    if ((r[0] >> 8) != 0xFF) break;
    attente_vblank();
  }
  attend_drdy();
}
static void ferme_transfert(void) {
  u32 i;
  commande(0x0600, 0, 0, 0);
  for (i = 0; i < 4000000; i++) if (HIRQ & EHST) break;
}
static void prend(u8 part, u32 n, u8 *dst) {
  u32 k;
  if (!n) return;
  ouvre_transfert(0x6300, part, n);
  for (k = 0; k < n * 1024; k++) { u16 w = DONNEE16; if (dst) { dst[2 * k] = (u8)(w >> 8); dst[2 * k + 1] = (u8)w; } }
  ferme_transfert();
}
// Put Sector Data (64H) : n secteurs de src dans la partition
static void depose(u8 part, u32 n, const u8 *src) {
  u32 k;
  if (!n) return;
  ouvre_transfert(0x6400, part, n);
  for (k = 0; k < n * 1024; k++) DONNEE16 = (u16)((src[2 * k] << 8) | src[2 * k + 1]);
  ferme_transfert();
}
static void attend_mped(u16 c1, u16 c2, u16 c3, u16 c4) {
  HIRQ = (u16)~MPED;
  commande(c1, c2, c3, c4);
  attend_hirq(MPED, 300);
}
// photo k (176 x 120) depuis les plans : Y à pleine taille (un point sur deux), Cr et Cb à demi-taille
static void photo(int k, const u8 *py, const u8 *pcr, const u8 *pcb) {
  int x, y;
  for (y = 0; y < PH; y++)
    for (x = 0; x < PW; x++) {
      const int Y = py[(2 * y) * IW + 2 * x], cr = pcr ? pcr[y * PW + x] - 128 : 0, cb = pcb ? pcb[y * PW + x] - 128 : 0;
      int r = Y + ((359 * cr) >> 8), g = Y - ((88 * cb + 183 * cr) >> 8), b = Y + ((454 * cb) >> 8);
      r = r < 0 ? 0 : r > 255 ? 255 : r; g = g < 0 ? 0 : g > 255 ? 255 : g; b = b < 0 ? 0 : b > 255 ? 255 : b;
      REG16(VRAM1 + PHOTO + k * PW * PH * 2 + (y * PW + x) * 2) = (u16)(0x8000 | (r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10));
    }
}
// A7H : le banc entier lu dans les partitions 13 à 15, puis repris par le processeur
// Secteurs reçus par plan au dernier A7H (relevé affiché en partie 6). On lit ce que la partition contient
// vraiment (51H) : demander à 63H plus de secteurs qu'il n'y en a le fait rejeter, et le plan reste à zéro
// (console, 19 décembre : Cr entièrement à 00 après A7H d'une image décodée).
static u16 recus[3];
static u16 nb_secteurs(u8 part) { commande(0x5100, 0, (u16)(part << 8), 0); return r[3]; }
static void lit_banc(int banc, u8 *py, u8 *pcr, u8 *pcb) {
  u16 n;
  commande(0xA600, (u16)banc, 0, 0);
  commande(0xA601, (u16)banc, IW, IH);
  attend_mped(0xA70D, 0x0E0F, (u16)(banc << 8), 0);
  n = nb_secteurs(13); recus[0] = n; prend(13, n > NY ? NY : n, py);
  n = nb_secteurs(14); recus[1] = n; prend(14, n > NC ? NC : n, pcr);
  n = nb_secteurs(15); recus[2] = n; prend(15, n > NC ? NC : n, pcb);
}
// sprite déformé de la photo k, centre (cx, cy), demi-taille (w, h), penché de a
static void montre(int k, int cx, int cy, int w, int h, int a) {
  volatile u16 *c = cmd(2);
  static const signed char coin[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
  int i;
  c[2] = 0x00A8;
  c[4] = (u16)((PHOTO + k * PW * PH * 2) / 8); c[5] = (u16)(((PW / 8) << 8) | PH);
  for (i = 0; i < 4; i++) {
    const int x = coin[i][0] * w, y = coin[i][1] * h;
    c[6 + i * 2] = (u16)(cx + ((x * cs(a) - y * sn(a)) >> 14));
    c[7 + i * 2] = (u16)(cy + ((x * sn(a) + y * cs(a)) >> 14));
  }
}
static void fond(int t) {
  v2w(0x0E, 0x030C); v2w(0x2A, 0x1200); v2w(0x3E, 0x0001); v2w(0xBC, 0x0003); v2w(0xBE, 0xF800);
  v2w(0xE6, 0x0001); v2w(0xFC, 0x0003); rbg0_angle(t / 2, 48);
}
// Avant A7H-AAH : le disque arrêté et le tampon du bloc CD vidé. Sur console (19 décembre), A7H d'une
// image de 352 x 240 (42 + 11 + 11 secteurs) s'arrête à 34 secteurs de Y quand la lecture de la vidéo
// continue de remplir les partitions 0 et 1 : plus de place, Cr et Cb jamais livrés.
static void libere_tampon(void) {
  int i;
  reglage(0x3000, 0, 0xFF00, 0);                       // lecteur débranché des filtres
  commande(0x11FF, 0xFFFF, 0, 0);                      // pause
  for (i = 0; i < 16; i++) reglage(0x4800, 0, (u16)(i << 8), 0);   // partitions 0 à 15 vidées
}

static void copies(void) {
  const int ips = (TVSTAT & 1) ? 50 : 60;
  u8 ligne[IW];
  int t, k, i, x, y;
  v2w(0x02, (u16)(0 | exsync)); v2w(0x20, 0x0011); v2w(0xE0, 0x0020); v2w(0xEC, 0); v2w(0xD0, 0); v2w(0xD6, 0); v2w(0x110, 0);
  libere_tampon();
  // filtres 13 à 15 sans condition vers les partitions 13 à 15
  for (i = 13; i < 16; i++) { commande(0x4400, 0, (u16)(i << 8), 0); commande(0x4603, (u16)((i << 8) | 0xFF), (u16)(i << 8), 0); }
  commande(0x9401, 0x8080, 0x8000, 0);                 // image fixe

  // 6 : les quatre bancs (le banc 0 gardé pour la suite)
  titre("6 A7H LIT LES QUATRE BANCS");
  for (k = 3; k >= 0; k--) {
    lit_banc(k, BUF_Y, BUF_CR, BUF_CB);
    photo(k, BUF_Y, BUF_CR, BUF_CB);
  }
  // relevé du banc 0 (dernier lu) : avec SOURCE=motif, Y vaut 16 + numéro de ligne, Cb 40H à gauche et
  // C0H à droite, Cr 40H en haut et C0H en bas ; les octets lus disent comment la carte range l'image
  ecrit(1, 2, 3, "YL0                                     "); for (i = 0; i < 6; i++) ecrit_hex(5 + i * 3, 2, 3, BUF_Y[i * IW + 8], 2);
  ecrit(1, 3, 3, "YL120                                   "); for (i = 0; i < 6; i++) ecrit_hex(7 + i * 3, 3, 3, BUF_Y[(120 + i) * IW + 8], 2);
  ecrit(1, 4, 3, "YC0-5                                   "); for (i = 0; i < 6; i++) ecrit_hex(7 + i * 3, 4, 3, BUF_Y[i], 2);
  ecrit(1, 5, 3, "YC340                                   "); for (i = 0; i < 6; i++) ecrit_hex(7 + i * 3, 5, 3, BUF_Y[340 + i], 2);
  ecrit(1, 6, 3, "CR0                                     "); for (i = 0; i < 8; i++) ecrit_hex(5 + i * 3, 6, 3, BUF_CR[i * 22], 2);
  ecrit(1, 7, 3, "CRL80                                   "); for (i = 0; i < 8; i++) ecrit_hex(7 + i * 3, 7, 3, BUF_CR[80 * PW + i * 22], 2);
  ecrit(1, 8, 3, "CB0                                     "); for (i = 0; i < 8; i++) ecrit_hex(5 + i * 3, 8, 3, BUF_CB[i * 22], 2);
  ecrit(1, 9, 3, "CBL80                                   "); for (i = 0; i < 8; i++) ecrit_hex(7 + i * 3, 9, 3, BUF_CB[80 * PW + i * 22], 2);
  ecrit(1, 10, 3, "SECTEURS Y CR CB                        "); for (i = 0; i < 3; i++) ecrit_hex(18 + i * 3, 10, 3, recus[i], 2);
  for (t = 0; t < 6 * ips; t++) {
    attente_vblank();
    fond(t);
    liste_debut();
    for (k = 0; k < 4; k++) montre(k, 84 + (k & 1) * 152, 58 + (k >> 1) * 104, 70, 48, sn(t * 2 + k * 64) >> 11);
    liste_fin();
  }

  // 7 : le banc 0 en miroir, écrit dans le banc 1 (A8H, mode d'effacement 1), relu (A7H)
  titre("7 A8H ECRIT UNE IMAGE MIROIR");
  for (y = 0; y < IH; y++) {
    for (x = 0; x < IW; x++) ligne[x] = BUF_Y[y * IW + IW - 1 - x];
    for (x = 0; x < IW; x++) BUF_Y[y * IW + x] = ligne[x];
  }
  for (y = 0; y < IH / 2; y++) {
    u8 *l[2] = {BUF_CR + y * PW, BUF_CB + y * PW};
    for (i = 0; i < 2; i++) {
      for (x = 0; x < PW; x++) ligne[x] = l[i][PW - 1 - x];
      for (x = 0; x < PW; x++) l[i][x] = ligne[x];
    }
  }
  // un secteur de plus que nécessaire dans chaque partition : sur console, A8H ne finit pas sinon
  // (mesure tests/mpeg/rom/formats.c, 19 décembre) ; la marge est vidée ensuite
  depose(10, NY + 1, BUF_Y); depose(11, NC + 1, BUF_CR); depose(12, NC + 1, BUF_CB);
  commande(0xA600, 1, 0, 0);
  commande(0xA601, 1, IW, IH);
  attend_mped(0xA80A, 0x0B0C, 0x0101, 0);
  for (i = 10; i < 13; i++) reglage(0x4800, 0, (u16)(i << 8), 0);   // marge restée dans 10 à 12
  lit_banc(1, BUF_Y, BUF_CR, BUF_CB);
  photo(1, BUF_Y, BUF_CR, BUF_CB);
  for (t = 0; t < 6 * ips; t++) {
    attente_vblank();
    fond(t);
    liste_debut();
    montre(0, 84, 112, 72, 50, 0);
    montre(1, 236, 112, 72 * cs(t * 2) >> 14, 50, 0);   // la copie miroir tourne sur elle-même
    liste_fin();
  }

  // 8 : tampon de secteurs MPEG : le plan Y (relu du banc 1) écrit dans la mémoire de la carte (AAH),
  // la copie du processeur effacée, puis relu (A9H) et montré en gris
  titre("8 TAMPON DE SECTEURS A9H AAH");
  commande(0x9404, 0x8080, 0x8000, 0);
  // secteur par secteur : sur console, AAH sur plusieurs secteurs consomme tout puis reste en cours
  // (mesure tests/mpeg/rom/formats.c, 19 décembre) ; un secteur à la fois finit
  for (i = 0; i < NY; i++) {
    depose(10, 1, BUF_Y + i * 2048);
    attend_mped(0xAA0A, 0x0000, (u16)i, 1);
  }
  for (i = 0; i < IW * IH; i++) BUF_Y[i] = 0;
  for (i = 0; i < NY; i++) {
    attend_mped(0xA90D, 0, (u16)i, 1);
    prend(13, 1, BUF_Y + i * 2048);
  }
  photo(2, BUF_Y, 0, 0);
  for (t = 0; t < 6 * ips; t++) {
    attente_vblank();
    fond(t);
    liste_debut();
    montre(2, 160, 112, 120 + (sn(t * 2) >> 11), 82 + (sn(t * 2) >> 12), sn(t) >> 12);
    liste_fin();
  }
  titre("FIN");
}

#define TEX 0x10000            // texture du cube vidéo en VRAM du VDP1 (128 x 88 points directs)
#define TW 128
#define TH 88
#ifdef TEST_A7
// Disque de test court (CFLAGS_EXTRA=-DTEST_A7, SOURCE=motif) : 3 s de vidéo de motif, puis A7H sur les
// quatre bancs, un seul écran de résultats. Par banc : statut de A7H, MPED, secteurs reçus par les
// partitions 13 (Y), 14 (Cr), 15 (Cb), puis Y de la ligne 0 et de la ligne 120 (attendu 10H et 88H),
// Cr en haut et en bas (40H et C0H), Cb à gauche et à droite (40H et C0H).
static void test_a7(void) {
  int i, k, lig = 4;
  u8 st;
  for (i = 1; i < 28; i++) ecrit(1, i, 0, "                                      ");
  ecrit(1, 1, 0, "TEST A7H : PRENDRE EN PHOTO");
  ecrit(1, 2, 0, "B A7 M  Y CR CB  Y0 Y1 CH CB GA DR");
  libere_tampon();
  for (i = 13; i < 16; i++) { reglage(0x4400, 0, (u16)(i << 8), 0); reglage(0x4603, (u16)((i << 8) | 0xFF), (u16)(i << 8), 0); }
  commande(0x9401, 0x8080, 0x8000, 0);
  ecrit(1, 3, 0, "IMAGE FIXE"); ecrit_hex(12, 3, 3, r[0] >> 8, 2);
  for (k = 0; k < 4; k++) {
    int ok;
    for (i = 0; i < 42 * 2048; i++) BUF_Y[i] = 0xEE;
    for (i = 0; i < 11 * 2048; i++) { BUF_CR[i] = 0xEE; BUF_CB[i] = 0xEE; }
    commande(0xA600, (u16)k, 0, 0);
    commande(0xA601, (u16)k, IW, IH);
    HIRQ = (u16)~MPED;
    commande(0xA70D, 0x0E0F, (u16)(k << 8), 0);
    st = (u8)(r[0] >> 8);
    ok = 0;
    for (i = 0; i < 300 && !ok; i++) { if (HIRQ & MPED) ok = 1; else attente_vblank(); }
    recus[0] = nb_secteurs(13); recus[1] = nb_secteurs(14); recus[2] = nb_secteurs(15);
    prend(13, recus[0] > NY ? NY : recus[0], BUF_Y);
    prend(14, recus[1] > NC ? NC : recus[1], BUF_CR);
    prend(15, recus[2] > NC ? NC : recus[2], BUF_CB);
    ecrit_dec(1, lig, 3, (u32)k);
    ecrit_hex(3, lig, 3, st, 2); ecrit(6, lig, 0, ok ? "M" : "-");
    ecrit_hex(8, lig, 3, recus[0], 2); ecrit_hex(11, lig, 3, recus[1], 2); ecrit_hex(14, lig, 3, recus[2], 2);
    ecrit_hex(18, lig, 3, BUF_Y[8], 2); ecrit_hex(21, lig, 3, BUF_Y[120 * IW + 8], 2);
    ecrit_hex(24, lig, 3, BUF_CR[10], 2); ecrit_hex(27, lig, 3, BUF_CR[100 * PW + 10], 2);
    ecrit_hex(30, lig, 3, BUF_CB[10], 2); ecrit_hex(33, lig, 3, BUF_CB[150], 2);
    lig += 2;
  }
  ecrit(1, 13, 0, "Y0 Y1 : LIGNES 0 ET 120 (10 ET 88)");
  ecrit(1, 14, 0, "CH CB : CR HAUT ET BAS (40 ET C0)");
  ecrit(1, 15, 0, "GA DR : CB GAUCHE ET DROITE (40 ET C0)");
  ecrit(1, 16, 0, "EE = OCTET JAMAIS RECU");
  ecrit(1, 18, 0, "FIN");
  for (;;) attente_vblank();
}
#endif

void principal(void) {
  const int pal = TVSTAT & 1, ips = pal ? 50 : 60, duree = 10 * ips;
  u32 t, i, nsect = NB_SECTEURS, y;
  int seg = -1;

  bm_init();
  for (i = 1; i < 28; i++) ecrit(1, i, 0, "                                      ");
  ecrit(1, 1, 0, "CARTE MPEG : HUIT EFFETS");
  ecrit(1, 26, 0, "BIG BUCK BUNNY (C) BLENDER FOUNDATION");
  ecrit(1, 27, 0, "CC BY 3.0  BIGBUCKBUNNY.ORG");
  rbg0_prepare();
  // VDP1 : une image sur deux tracée à chaque changement (mode une image), effacement automatique en
  // transparent
  TVMR1 = 0; FBCR1 = 0;
  REG16(0x25D00006) = 0; REG16(0x25D00008) = 0; REG16(0x25D0000A) = (u16)((40u << 9) | 223u);
  liste_debut(); liste_fin();
  PTMR1 = 2;
  exsync = (pal && EXSYNC_PAL) ? 0x0002 : 0;
  carte_demarre(nsect);
#ifdef TEST_A7
  for (i = 0; i < 150; i++) attente_vblank();
  test_a7();
#endif
  // VDP2 : écran externe à la place de NBG1 ; NBG0 (texte) devant
  v2w(0x02, (u16)(0x0001 | exsync));                                   // EXTEN : EXBGEN
  // CHCTLA : nombre de couleurs de NBG1 = 32 768 (RVB), qui s'applique à l'écran externe (manuel VDP2,
  // table 2.2) ; comme Lunar MPEG-ban (CHCTLA = 3011H pendant ses vidéos). À 0 (16 couleurs), la
  // console affiche l'image de la carte en couleurs fausses (relevé du 19 décembre).
  v2w(0x28, 0x3000);
  v2w(0xF8, 0x0507);                                   // PRINA : NBG0 7, NBG1 5
  v2w(0x20, 0x0003);
  for (t = 0; t < (u32)(6 * duree + ips * 3); t++) {
    const int s = t < (u32)(duree / 2) ? 0 : 1 + (int)((t - duree / 2) / duree);
    attente_vblank();
    if (s <= 3 && !(t & 3)) suivi();
    if (s != seg) {
      seg = s;
      // remise à plat entre deux effets
      v2w(0xD0, 0); v2w(0xD6, 0); v2w(0xD8, 0); v2w(0xDA, 0); v2w(0xEC, 0); v2w(0x110, 0);
      v2w(0x20, 0x0003); v2w(0x0E, 0x0300); v2w(0xE0, 0x0020); v2w(0xF0, 0x0606);
      if (seg == 2) {                                    // après les morceaux : retour à la sortie VDP2
        commande(0x9480, 0x8000, 0x8000, 0);
        commande(0xA100, 0x0001, 0, 0); commande(0xA103, 0x0001, 320, 224);
        v2w(0x02, (u16)(0x0001 | exsync));
      }
      switch (seg) {
        case 0: titre("0 VIDEO SUR ECRAN EXTERNE EXBG"); break;
        case 1: titre("1 FENETRE SPRITE PUIS TEXTURES VIDEO"); pieces_prepare(); break;
        case 2: titre("2 VIDEO TRANSPARENTE SUR RBG0 TOURNANT"); break;
        case 3: titre("3 FENETRE PAR LIGNE SUR EXBG"); break;
        case 4:
          titre("4 SORTIE HOTE EN TEXTURE CUBE");
          commande(0x9480, 0x8001, 0x8000, 0);           // sortie vers l'hôte
          commande(0xA100, 0x0001, 112, 76);             // fenêtre de l'image rendue : 128 x 88 au centre
          commande(0xA103, 0x0001, TW, TH);
          v2w(0x02, (u16)(0 | exsync)); v2w(0x20, 0x0011);               // plus d'écran externe ; RBG0 derrière
          break;
        case 5:
          titre("5 TEXTURE VIDEO DEFORMEE ET GOURAUD");
          commande(0x9480, 0x8001, 0x8000, 0);
          commande(0xA100, 0x0001, 112, 72);             // 128 x 96 au centre
          commande(0xA103, 0x0001, DNX * 16, DNY * 16);
          v2w(0x02, (u16)(0 | exsync)); v2w(0x20, 0x0011);
          break;
        default: titre("FIN DE LA VIDEO"); break;
      }
    }
    liste_debut();
    if (seg == 1) {
      const int u1 = (int)t - duree / 2, eclat = 3 * ips;   // images depuis le début de l'effet ; explosion à 3 s
      if (u1 < eclat) {
        // la vidéo vue à travers la forme : fenêtre de sprite (type 3, bit 15 posé par MSB ON, comme le banc
        // matériel, scenes.c). Hors de la forme, la vidéo reste mais assombrie : calcul de couleur de NBG1
        // avec le fond (rapport 22 : 9/32 de la vidéo), coupé dans la forme par la fenêtre de calcul de
        // couleur (CCSWE, zone active à l'intérieur : 8.1, « pas de calcul dans la zone active ») ; liseré
        v2w(0xE0, 0x0013);
        v2w(0xEC, 0x0002); v2w(0x108, (u16)(22 << 8));
        v2w(0xD6, 0x2000);
        for (i = 0; i < (u32)np; i++) carre_fenetre((int)i);
        lisere();
      } else {
        // la carte rend l'image au processeur : une lecture de la zone (240 x 128) en trois images, puis
        // les carrés partent avec leur morceau de vidéo
        const int e = u1 - eclat, tour = e % 3;
        if (e == 0) {
          commande(0x9480, 0x8001, 0x8000, 0);           // sortie vers l'hôte
          commande(0xA100, 0x0001, (u16)(PX0 - 16), (u16)(PY0 + (pal ? 24 : 0)));
          commande(0xA103, 0x0001, PNX * CEL, PNY * CEL);
          for (i = 0; i < (u32)np; i++) { pc[i].x = pc[i].cx; pc[i].y = pc[i].cy; pc[i].a = 0; }
        }
        if (e < 3) {
          for (i = 0; i < (u32)np; i++) carre_fenetre((int)i);
          lisere();
        } else {
          v2w(0xE0, 0x0020); v2w(0xD0, 0); v2w(0x02, (u16)(0 | exsync));   // plus d'écran externe : la vidéo est dans les pièces
          v2w(0xEC, 0); v2w(0xD6, 0);
          // écart à la place d'origine (0 à 256) : départ en 2 s, vol, retour en place les 2 dernières s
          const int f = e - 3, F = 2 * ips, reste = duree - eclat - 3 - f;
          int k256 = f < F ? 256 * f * (2 * F - f) / (F * F) : 256;
          if (reste < F) k256 = reste <= 0 ? 0 : 256 * reste * reste / (F * F);
          for (i = 0; i < (u32)np; i++) {
            pc[i].x = (s16)(pc[i].cx + pc[i].vx * k256 / 96);
            pc[i].y = (s16)(pc[i].cy + pc[i].vy * k256 / 96);
            pc[i].a = (s16)(pc[i].va * k256 / 8);
            piece_texturee((int)i);
          }
        }
        liste_fin();
        if (tour == 0) { commande(0xA500, 0, 0, 0); montre_a5(); regle_pas(PNX * CEL); }
        pieces_textures(tour * PNY * CEL / 3, (tour + 1) * PNY * CEL / 3);
        continue;
      }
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
    else if (seg == 5) {
      v2w(0x0E, 0x030C); v2w(0x2A, 0x1200); v2w(0x3E, 0x0001); v2w(0xBC, 0x0003); v2w(0xBE, 0xF800);
      v2w(0xE6, 0x0001); v2w(0xFC, 0x0003); rbg0_angle((int)t / 2, 48);
      drapeau((int)t);
    }
    liste_fin();
    // drapeau : image rendue lue en deux images (moitié haute puis basse)
    if (seg == 5) {
      if (!(t & 1)) { if (commande(0xA500, 0, 0, 0)) { montre_a5(); regle_pas(DNX * 16); drapeau_textures(0, DNY * 8); } }
      else drapeau_textures(DNY * 8, DNY * 16);
    }
    // cube vidéo : image rendue par la carte, une image sur deux, 128 x 88 points en couleurs directes
    // (après la liste : la copie déborde du retour vertical)
    if (seg == 4 && !(t & 1) && commande(0xA500, 0, 0, 0) && (montre_a5(), regle_pas(TW), 1))
      for (i = 0; i < TW * TH; i++) REG16(VRAM1 + TEX + i * 2) = (u16)(lit_rgb() | 0x8000);
  }
  copies();
  bm_releve("IMAGES", t);
  bm_fin();
  for (;;) attente_vblank();
}
