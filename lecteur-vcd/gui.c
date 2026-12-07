// Interface graphique du lecteur de Kronos (voir gui.h). Tout est dessiné par le programme : formes,
// police 5 x 7 (et son agrandissement lissé par Scale2x), chiffres à segments, icônes.
#include "gui.h"

#define VDP2 0x25F80000
#define VDP2_VRAM 0x25E00000
#define VDP2_CRAM 0x25F00000
#define LARG 512

static u8 fb[LARG * 256] __attribute__((aligned(4)));   // image préparée (copie de la VRAM de NBG0)
static void v2w(unsigned r, u16 v) { REG16(VDP2 + r) = v; }

// Police 5x7 du banc matériel de Kronos, caractères 20H à 5FH. Un octet par ligne, bit 4 à gauche.
static const u8 police[64][7] = {
  {0x00,0x00,0x00,0x00,0x00,0x00,0x00}, {0x04,0x04,0x04,0x04,0x04,0x00,0x04}, {0x0A,0x0A,0x0A,0x00,0x00,0x00,0x00},
  {0x0A,0x0A,0x1F,0x0A,0x1F,0x0A,0x0A}, {0x04,0x0F,0x14,0x0E,0x05,0x1E,0x04}, {0x18,0x19,0x02,0x04,0x08,0x13,0x03},
  {0x0C,0x12,0x14,0x08,0x15,0x12,0x0D}, {0x0C,0x04,0x08,0x00,0x00,0x00,0x00}, {0x02,0x04,0x08,0x08,0x08,0x04,0x02},
  {0x08,0x04,0x02,0x02,0x02,0x04,0x08}, {0x00,0x04,0x15,0x0E,0x15,0x04,0x00}, {0x00,0x04,0x04,0x1F,0x04,0x04,0x00},
  {0x00,0x00,0x00,0x00,0x0C,0x04,0x08}, {0x00,0x00,0x00,0x1F,0x00,0x00,0x00}, {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C},
  {0x00,0x01,0x02,0x04,0x08,0x10,0x00},
  {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}, {0x0E,0x11,0x01,0x02,0x04,0x08,0x1F},
  {0x1F,0x02,0x04,0x02,0x01,0x11,0x0E}, {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E},
  {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, {0x1F,0x01,0x02,0x04,0x08,0x08,0x08}, {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E},
  {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C}, {0x00,0x0C,0x0C,0x00,0x0C,0x0C,0x00}, {0x00,0x0C,0x0C,0x00,0x0C,0x04,0x08},
  {0x02,0x04,0x08,0x10,0x08,0x04,0x02}, {0x00,0x00,0x1F,0x00,0x1F,0x00,0x00}, {0x08,0x04,0x02,0x01,0x02,0x04,0x08},
  {0x0E,0x11,0x01,0x02,0x04,0x00,0x04},
  {0x0E,0x11,0x01,0x0D,0x15,0x15,0x0E}, {0x0E,0x11,0x11,0x11,0x1F,0x11,0x11}, {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E},
  {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}, {0x1C,0x12,0x11,0x11,0x11,0x12,0x1C}, {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F},
  {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10}, {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F}, {0x11,0x11,0x11,0x1F,0x11,0x11,0x11},
  {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E}, {0x07,0x02,0x02,0x02,0x02,0x12,0x0C}, {0x11,0x12,0x14,0x18,0x14,0x12,0x11},
  {0x10,0x10,0x10,0x10,0x10,0x10,0x1F}, {0x11,0x1B,0x15,0x15,0x11,0x11,0x11}, {0x11,0x11,0x19,0x15,0x13,0x11,0x11},
  {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}, {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}, {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D},
  {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}, {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}, {0x1F,0x04,0x04,0x04,0x04,0x04,0x04},
  {0x11,0x11,0x11,0x11,0x11,0x11,0x0E}, {0x11,0x11,0x11,0x11,0x11,0x0A,0x04}, {0x11,0x11,0x11,0x15,0x15,0x15,0x0A},
  {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11}, {0x11,0x11,0x11,0x0A,0x04,0x04,0x04}, {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F},
  {0x0E,0x08,0x08,0x08,0x08,0x08,0x0E}, {0x00,0x10,0x08,0x04,0x02,0x01,0x00}, {0x0E,0x02,0x02,0x02,0x02,0x02,0x0E},
  {0x04,0x0A,0x11,0x00,0x00,0x00,0x00}, {0x00,0x00,0x00,0x00,0x00,0x00,0x1F},
};
static u16 grande[64][14];           // police agrandie (10 x 14), lissée par Scale2x

static int pt(int c, int x, int y) { return x >= 0 && x < 5 && y >= 0 && y < 7 && (police[c][y] & (0x10 >> x)); }

static void prepare_police(void) {
  int c, x, y;
  for (c = 0; c < 64; c++)
    for (y = 0; y < 7; y++)
      for (x = 0; x < 5; x++) {
        int P = pt(c, x, y), A = pt(c, x, y - 1), B = pt(c, x + 1, y), C = pt(c, x - 1, y), D = pt(c, x, y + 1);
        int e0 = (C == A && C != D && A != B) ? A : P, e1 = (A == B && A != C && B != D) ? B : P;
        int e2 = (D == C && D != B && C != A) ? C : P, e3 = (B == D && B != A && D != C) ? D : P;
        if (e0) grande[c][2 * y] |= (u16)(1u << (9 - 2 * x));
        if (e1) grande[c][2 * y] |= (u16)(1u << (8 - 2 * x));
        if (e2) grande[c][2 * y + 1] |= (u16)(1u << (9 - 2 * x));
        if (e3) grande[c][2 * y + 1] |= (u16)(1u << (8 - 2 * x));
      }
}

static u16 rvb(int r, int g, int b) { return (u16)(((b >> 3) << 10) | ((g >> 3) << 5) | (r >> 3)); }
static void couleur(int i, int r, int g, int b, int translucide) {
  REG16(VDP2_CRAM + i * 2) = (u16)(rvb(r, g, b) | (translucide ? 0x8000 : 0));
}

static void palette(void) {
  int i;
  for (i = 0; i < 256; i++) REG16(VDP2_CRAM + i * 2) = 0;
  couleur(C_NOIR, 0, 0, 0, 0);
  couleur(C_BLANC, 255, 255, 255, 0);
  couleur(C_GRIS_C, 200, 205, 215, 0);
  couleur(C_GRIS, 140, 148, 165, 0);
  couleur(C_GRIS_F, 70, 76, 92, 0);
  couleur(C_ORANGE, 255, 160, 40, 0);
  couleur(C_ORANGE_F, 190, 90, 10, 0);
  couleur(C_JAUNE, 255, 230, 90, 0);
  couleur(C_BLEU_C, 120, 190, 255, 0);
  couleur(C_OMBRE, 0, 0, 16, 0);
  for (i = 0; i < 32; i++)               // fond : bleu nuit vers violet
    couleur(C_FOND + i, 10 + i * 2, 20 + i, 60 + i * 3, 0);
  for (i = 0; i < 8; i++) {
    couleur(C_PANNEAU + i, 30 - i * 3, 40 - i * 4, 70 - i * 6, 1);      // translucides
    couleur(C_TOUCHE + i, 110 - i * 9, 125 - i * 9, 160 - i * 10, 0);   // acier
    couleur(C_FOCUS + i, 255, 190 - i * 12, 80 - i * 9, 0);              // orange
    couleur(C_CARTE + i, 50 - i * 3, 70 - i * 4, 120 - i * 6, 0);
  }
}

void gui_init(void) {
  u32 i;
  prepare_police();
  v2w(0x00, 0);
  for (i = 0x0E; i < 0x120; i += 2) v2w(i, 0);
  v2w(0x0E, 0x0300);                  // RAMCTL : CRAM mode 0 (RVB 555, bit 15 libre), VRAM en quatre banques
  v2w(0x10, 0x44FF); v2w(0x12, 0xFFFF);   // CYCA0 : deux accès de NBG0 (image 256 couleurs)
  v2w(0x14, 0xFFFF); v2w(0x16, 0xFFFF);
  v2w(0x18, 0xFFFF); v2w(0x1A, 0xFFFF);
  v2w(0x1C, 0xFFFF); v2w(0x1E, 0xFFFF);
  v2w(0x28, 0x0012);                  // CHCTLA : NBG0 image point par point 512 x 256, 256 couleurs
  v2w(0x78, 1); v2w(0x7C, 1);         // pas d'agrandissement
  v2w(0x88, 1); v2w(0x8C, 1);
  v2w(0xAC, 0x0001); v2w(0xAE, 0xFFFF);   // couleur de fond en 3FFFEH : noire
  REG16(VDP2_VRAM + 0x3FFFE) = 0;
  v2w(0xEE, 0x0003);                  // SFCCMD : calcul de couleur de NBG0 selon le bit 15 de la couleur
  v2w(0xEC, 0x0001);                  // CCCTL : calcul de couleur de NBG0
  v2w(0x108, 0x000C);                 // CCRNA : panneaux à 12/32 du plan de dessous
  v2w(0xF8, 0x0507);                  // NBG0 (interface) en priorité 7, NBG1 (vidéo, photo) en 5
  palette();
  for (i = 0; i < sizeof(fb); i++) fb[i] = 0;
  gui_maj_tout();
  gui_photo(0);
  v2w(0x00, 0x8011);                  // TVMD : affichage, 352 x 240
}

void gui_photo(int oui) {
  u32 i;
  if (oui) {
    v2w(0x02, 0x0000);                // pas d'écran externe
    v2w(0x28, 0x3212);                // NBG1 : image point par point 512 x 256, 32 768 couleurs
    v2w(0x3C, 0x0020);                // image de NBG1 en VRAM 40000H
    v2w(0x18, 0x5555); v2w(0x1A, 0xFFFF);
    v2w(0x1C, 0x5555); v2w(0x1E, 0xFFFF);
    for (i = 0; i < 512 * 256; i++) REG16(VDP2_VRAM + 0x40000 + i * 2) = 0;
  } else {
    v2w(0x28, 0x0012);
    v2w(0x3C, 0x0000);
    v2w(0x02, 0x0001);                // EXTEN : écran externe (carte MPEG) à la place de NBG1
  }
  v2w(0x20, 0x0003);                  // BGON : NBG0 et NBG1
}

static void bornes(int *x, int *y, int *w, int *h) {
  if (*x < 0) { *w += *x; *x = 0; }
  if (*y < 0) { *h += *y; *y = 0; }
  if (*x + *w > LARG) *w = LARG - *x;
  if (*y + *h > 256) *h = 256 - *y;
}

void gui_rect(int x, int y, int w, int h, u8 c) {
  int i, j;
  bornes(&x, &y, &w, &h);
  for (j = 0; j < h; j++) { u8 *p = fb + (y + j) * LARG + x; for (i = 0; i < w; i++) p[i] = c; }
}

void gui_efface(int x, int y, int w, int h) { gui_rect(x, y, w, h, C_VIDE); }

void gui_fond(int x, int y, int w, int h) {
  int i, j;
  bornes(&x, &y, &w, &h);
  for (j = 0; j < h; j++) {
    u8 *p = fb + (y + j) * LARG + x;
    for (i = 0; i < w; i++) {
      // dégradé vertical tramé (ordre 2 x 2) sur 32 teintes
      int v = ((y + j) * 31 * 4) / H_ECRAN + (((x + i) & 1) + ((y + j) & 1) * 2);
      v >>= 2;
      p[i] = (u8)(C_FOND + (v > 31 ? 31 : v));
    }
  }
}

// largeur d'une ligne d'un rectangle arrondi (retrait de chaque côté) à la rangée j
static int retrait(int j, int h, int r) {
  int d, k;
  if (j < r) d = r - j - 1; else if (j >= h - r) d = j - (h - r); else return 0;
  for (k = 0; k <= r && (r - k) * (r - k) + d * d > r * r; k++) {}
  return k;
}

void gui_arrondi_degrade(int x, int y, int w, int h, int r, u8 c0, int n) {
  int j;
  for (j = 0; j < h; j++) {
    int k = retrait(j, h, r);
    gui_rect(x + k, y + j, w - 2 * k, 1, (u8)(c0 + (n > 1 ? j * n / h : 0)));
  }
}

void gui_arrondi(int x, int y, int w, int h, int r, u8 c) { gui_arrondi_degrade(x, y, w, h, r, c, 1); }

void gui_cadre(int x, int y, int w, int h, int r, u8 c) {
  int j;
  for (j = 0; j < h; j++) {
    int k = retrait(j, h, r);
    if (j == 0 || j == h - 1) gui_rect(x + k, y + j, w - 2 * k, 1, c);
    else {
      int kp = retrait(j - 1, h, r), ks = retrait(j + 1, h, r), a = k, b;
      b = (kp > ks ? kp : ks); if (b < a + 1) b = a + 1;
      gui_rect(x + a, y + j, b - a, 1, c);
      gui_rect(x + w - b, y + j, b - a, 1, c);
    }
  }
}

void gui_triangle(int x0, int y0, int x1, int y1, int x2, int y2, u8 c) {
  int y, ymin = y0, ymax = y0;
  if (y1 < ymin) ymin = y1;
  if (y2 < ymin) ymin = y2;
  if (y1 > ymax) ymax = y1;
  if (y2 > ymax) ymax = y2;
  for (y = ymin; y <= ymax; y++) {
    int xs[3], n = 0, k, a, b;
    int px[3] = { x0, x1, x2 }, py[3] = { y0, y1, y2 };
    for (k = 0; k < 3; k++) {
      int i = k, j = (k + 1) % 3;
      if ((py[i] <= y && py[j] > y) || (py[j] <= y && py[i] > y) || (py[i] == y && py[j] == y)) {
        if (py[i] == py[j]) { xs[n++] = px[i]; if (n < 3) xs[n++] = px[j]; }
        else xs[n++] = px[i] + (y - py[i]) * (px[j] - px[i]) / (py[j] - py[i]);
        if (n >= 3) break;
      }
    }
    if (n < 2) continue;
    a = xs[0]; b = xs[0];
    for (k = 1; k < n; k++) { if (xs[k] < a) a = xs[k]; if (xs[k] > b) b = xs[k]; }
    gui_rect(a, y, b - a + 1, 1, c);
  }
}

void gui_disque(int cx, int cy, int r, u8 c) {
  int y;
  for (y = -r; y <= r; y++) {
    int x = 0;
    while ((x + 1) * (x + 1) + y * y <= r * r) x++;
    gui_rect(cx - x, cy + y, 2 * x + 1, 1, c);
  }
}

static int glyphe(char ch) {
  if (ch >= 'a' && ch <= 'z') ch -= 32;
  if (ch < 0x20 || ch > 0x5F) ch = '?';
  return ch - 0x20;
}

int gui_largeur(const char *t, int taille) {
  int n = 0;
  while (*t++) n++;
  return n * (taille == 2 ? 12 : 6) - (n ? (taille == 2 ? 2 : 1) : 0);
}

int gui_texte(int x, int y, const char *t, u8 c, int taille) {
  int x0 = x;
  for (; *t; t++) {
    int g = glyphe(*t), i, j;
    if (taille == 2) {
      for (j = 0; j < 14; j++) for (i = 0; i < 10; i++) if (grande[g][j] & (1u << (9 - i))) gui_rect(x + i, y + j, 1, 1, c);
      x += 12;
    } else {
      for (j = 0; j < 7; j++) for (i = 0; i < 5; i++) if (police[g][j] & (0x10 >> i)) gui_rect(x + i, y + j, 1, 1, c);
      x += 6;
    }
  }
  return x - x0;
}

void gui_texte_ombre(int x, int y, const char *t, u8 c, int taille) {
  gui_texte(x + 1, y + 1, t, C_OMBRE, taille);
  gui_texte(x, y, t, c, taille);
}

// chiffres à segments, 14 x 24 : segments a (haut), b, c (droite), d (bas), e, f (gauche), g (milieu)
static const u8 segments[10] = { 0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F };
static void segment_h(int x, int y, u8 c) { gui_rect(x + 2, y, 10, 3, c); gui_rect(x + 3, y - 1, 8, 1, c); gui_rect(x + 3, y + 3, 8, 1, c); }
static void segment_v(int x, int y, u8 c) { gui_rect(x, y + 2, 3, 7, c); gui_rect(x + 1, y + 1, 1, 9, c); }

int gui_chiffres(int x, int y, const char *t, u8 c) {
  int x0 = x;
  for (; *t; t++) {
    if (*t == ':') { gui_rect(x + 1, y + 7, 3, 3, c); gui_rect(x + 1, y + 15, 3, 3, c); x += 7; continue; }
    if (*t < '0' || *t > '9') { x += 17; continue; }
    {
      u8 s = segments[*t - '0'];
      if (s & 0x01) segment_h(x, y + 1, c);
      if (s & 0x02) segment_v(x + 11, y + 1, c);
      if (s & 0x04) segment_v(x + 11, y + 12, c);
      if (s & 0x08) segment_h(x, y + 20, c);
      if (s & 0x10) segment_v(x, y + 12, c);
      if (s & 0x20) segment_v(x, y + 1, c);
      if (s & 0x40) segment_h(x, y + 10, c);
    }
    x += 17;
  }
  return x - x0;
}

void gui_icone(int id, int cx, int cy, u8 c) {
  int x = cx - 10, y = cy - 10;
  switch (id) {
    case I_LECTURE: gui_triangle(x + 5, y + 3, x + 5, y + 17, x + 17, y + 10, c); break;
    case I_PAUSE: gui_rect(x + 5, y + 3, 4, 14, c); gui_rect(x + 12, y + 3, 4, 14, c); break;
    case I_ARRET: gui_rect(x + 4, y + 4, 12, 12, c); break;
    case I_PRECEDENT:
      gui_rect(x + 3, y + 4, 3, 12, c);
      gui_triangle(x + 16, y + 4, x + 16, y + 16, x + 7, y + 10, c); break;
    case I_SUIVANT:
      gui_rect(x + 14, y + 4, 3, 12, c);
      gui_triangle(x + 4, y + 4, x + 4, y + 16, x + 13, y + 10, c); break;
    case I_LISTE:
      gui_rect(x + 3, y + 4, 3, 3, c); gui_rect(x + 8, y + 4, 10, 3, c);
      gui_rect(x + 3, y + 9, 3, 3, c); gui_rect(x + 8, y + 9, 10, 3, c);
      gui_rect(x + 3, y + 14, 3, 3, c); gui_rect(x + 8, y + 14, 10, 3, c); break;
    case I_RETOUR:
      gui_triangle(x + 2, y + 7, x + 9, y + 1, x + 9, y + 13, c);
      gui_rect(x + 9, y + 5, 6, 4, c); gui_rect(x + 13, y + 5, 4, 12, c); gui_rect(x + 6, y + 14, 11, 3, c); break;
    case I_VALIDE:
      gui_triangle(x + 2, y + 10, x + 5, y + 7, x + 9, y + 15, c);
      gui_triangle(x + 5, y + 13, x + 15, y + 2, x + 18, y + 5, c);
      gui_triangle(x + 5, y + 13, x + 9, y + 17, x + 18, y + 5, c); break;
    case I_GAUCHE: gui_triangle(x + 14, y + 3, x + 14, y + 17, x + 5, y + 10, c); break;
    case I_DROITE: gui_triangle(x + 6, y + 3, x + 6, y + 17, x + 15, y + 10, c); break;
    case I_HAUT: gui_triangle(x + 3, y + 14, x + 17, y + 14, x + 10, y + 5, c); break;
    case I_BAS: gui_triangle(x + 3, y + 6, x + 17, y + 6, x + 10, y + 15, c); break;
    case I_DIAPO:
      gui_cadre(x + 1, y + 3, 18, 14, 2, c); gui_cadre(x + 2, y + 4, 16, 12, 2, c);
      gui_triangle(x + 8, y + 7, x + 8, y + 13, x + 13, y + 10, c); break;
    case I_INFO:
      gui_disque(x + 10, y + 5, 2, c); gui_rect(x + 8, y + 9, 4, 8, c); gui_rect(x + 6, y + 9, 2, 2, c); gui_rect(x + 6, y + 15, 8, 2, c); break;
    case I_DISQUE:
      gui_disque(x + 10, y + 10, 9, c); gui_disque(x + 10, y + 10, 3, C_VIDE); break;
    case I_PHOTO:
      gui_cadre(x + 1, y + 3, 18, 14, 1, c);
      gui_triangle(x + 3, y + 15, x + 8, y + 8, x + 12, y + 15, c);
      gui_triangle(x + 9, y + 15, x + 13, y + 10, x + 17, y + 15, c);
      gui_disque(x + 14, y + 7, 2, c); break;
    default: break;
  }
}

void gui_bouton(int x, int y, int icone, int choisi) {
  gui_arrondi(x + 1, y + 2, 30, 30, 7, C_OMBRE);
  gui_arrondi_degrade(x, y, 30, 30, 7, choisi ? C_FOCUS : C_TOUCHE, 8);
  gui_cadre(x, y, 30, 30, 7, choisi ? C_JAUNE : C_GRIS_C);
  gui_icone(icone, x + 15, y + 15, choisi ? C_NOIR : C_BLANC);
}

void gui_maj(int x, int y, int w, int h) {
  int j, i;
  bornes(&x, &y, &w, &h);
  { int x0 = x & ~3; w = ((x + w + 3) & ~3) - x0; x = x0; }
  if (x + w > LARG) w = LARG - x;
  for (j = 0; j < h; j++) {
    const u32 *s = (const u32 *)(fb + (y + j) * LARG + x);
    volatile u32 *d = (volatile u32 *)(VDP2_VRAM + (y + j) * LARG + x);
    for (i = 0; i < w / 4; i++) d[i] = s[i];
  }
}

void gui_maj_tout(void) { gui_maj(0, 0, LARG, 256); }
