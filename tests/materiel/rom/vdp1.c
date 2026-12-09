// Tranche 1 du banc matériel : VDP1.
//
// Source de vérité : « VDP1 User's Manual », ST-013-R3-061694 (sections citées par bm_ref).
// Principe : le VDP1 est mis en mode manuel (FBCR : FCM = 1, FCT = 1, manuel 4.2), ce qui
// fige le tampon de tracé. Chaque test écrit une liste de commandes, lance le tracé par
// PTMR = 1 (4.3), attend CEF (4.6), puis relit le tampon de tracé (seul accessible, 4.2)
// et le compare, point par point, à un modèle calculé ici d'après le manuel.
//
// Un test ne s'appuie que sur ce que le manuel fixe sans ambiguïté : figures alignées sur
// les axes, textures unies quand l'échantillonnage n'est pas décrit. Ce qui reste une
// lecture de ma part porte bm_provisoire().
#include "banc.h"

#define VRAM1 0x25C00000
#define TAMPON 0x25C80000
#define TVMR REG16(0x25D00000)
#define FBCR REG16(0x25D00002)
#define PTMR REG16(0x25D00004)
#define EWDR REG16(0x25D00006)
#define EWLR REG16(0x25D00008)
#define EWRR REG16(0x25D0000A)
#define ENDR REG16(0x25D0000C)
#define EDSR REG16(0x25D00010)
#define LOPR REG16(0x25D00012)
#define COPR REG16(0x25D00014)
#define MODR REG16(0x25D00016)

// Champs d'une table de commande (mots de 16 bits)
enum { CTRL, LINK, PMOD, COLR, SRCA, SIZE, XA, YA, XB, YB, XC, YC, XD, YD, GRDA };
// CMDCTRL
#define NORMAL 0x0
#define AGRANDI 0x1
#define DEFORME 0x2
#define POLYGONE 0x4
#define POLYLIGNE 0x5
#define LIGNE 0x6
#define FIN 0x8000
// CMDPMOD
#define MSBON 0x8000
#define CLIP 0x0400
#define CMOD 0x0200
#define MESH 0x0100
#define ECD 0x0080
#define SPD 0x0040
#define MODE(n) ((n) << 3)

#define TEXTURE 0x10000   // adresses en VRAM du VDP1
#define GOURAUD 0x20000
#define TABLE 0x20100

#define RVB(r, v, b) ((u16)(0x8000 | ((b) << 10) | ((v) << 5) | (r)))

static int n_cmd;
static int zx = 16, zy = 16;      // origine de la zone à l'écran
static int clip_x = 319, clip_y = 223;   // découpe système posée par debut()
static u16 att[ZH][ZL];           // modèle de la zone
static u16 masque = 0xFFFF;       // bits comparés par la prochaine vérification
static u32 delais;                // tracés dont la fin n'a pas été signalée par CEF

static volatile u16 *commande(u16 ctrl) {
  volatile u16 *c = (volatile u16 *)(VRAM1 + n_cmd * 32);
  int i;
  for (i = 0; i < 16; i++) c[i] = 0;
  c[CTRL] = ctrl;
  n_cmd++;
  return c;
}

static volatile u16 *figure(u16 ctrl, u16 pmod, u16 couleur, int xa, int ya, int xb, int yb, int xc, int yc, int xd, int yd) {
  volatile u16 *c = commande(ctrl);
  c[PMOD] = pmod;
  c[COLR] = couleur;
  c[XA] = (u16)xa; c[YA] = (u16)ya;
  c[XB] = (u16)xb; c[YB] = (u16)yb;
  c[XC] = (u16)xc; c[YC] = (u16)yc;
  c[XD] = (u16)xd; c[YD] = (u16)yd;
  return c;
}

static volatile u16 *rectangle(u16 pmod, u16 couleur, int x0, int y0, int x1, int y1) {
  return figure(POLYGONE, pmod, couleur, x0, y0, x1, y0, x1, y1, x0, y1);
}

static volatile u16 *sprite(u16 ctrl, u16 pmod, u16 colr, int l, int h, int x, int y) {
  volatile u16 *c = commande(ctrl);
  c[PMOD] = pmod;
  c[COLR] = colr;
  c[SRCA] = TEXTURE / 8;
  c[SIZE] = (u16)(((l / 8) << 8) | h);
  c[XA] = (u16)x;
  c[YA] = (u16)y;
  c[GRDA] = GOURAUD / 8;
  return c;
}

static void decoupe_systeme(int x, int y) {
  volatile u16 *c = commande(0x9);
  c[XC] = (u16)x; c[YC] = (u16)y;
}
static void decoupe_utilisateur(int x0, int y0, int x1, int y1) {
  volatile u16 *c = commande(0x8);
  c[XA] = (u16)x0; c[YA] = (u16)y0; c[XC] = (u16)x1; c[YC] = (u16)y1;
}
static void coordonnees_locales(int x, int y) {
  volatile u16 *c = commande(0xA);
  c[XA] = (u16)x; c[YA] = (u16)y;
}

// Nouvelle liste : découpes plein écran, origine locale sur la zone, zone remplie de `fond`.
static void debut(u16 fond) {
  int x, y;
  n_cmd = 0;
  decoupe_systeme(clip_x, clip_y);
  decoupe_utilisateur(0, 0, clip_x, clip_y);
  coordonnees_locales(zx, zy);
  rectangle(ECD | SPD, fond, 0, 0, ZL - 1, ZH - 1);
  for (y = 0; y < ZH; y++)
    for (x = 0; x < ZL; x++) att[y][x] = fond;
}

static void att_point(int x, int y, u16 v) {
  if (x >= 0 && x < ZL && y >= 0 && y < ZH) att[y][x] = v;
}
static void att_rect(int x0, int y0, int x1, int y1, u16 v) {
  int x, y;
  for (y = y0; y <= y1; y++)
    for (x = x0; x <= x1; x++) att_point(x, y, v);
}

static void trace(void) {
  u32 i;
  commande(FIN);
  PTMR = 1;                                   // 4.3 : le tracé part à l'écriture de 01B
  for (i = 0; i < 2000000; i++)
    if (EDSR & 2) return;                     // 4.6 : CEF = 1 quand la commande de fin est lue
  delais++;
}

static u16 lit(int x, int y) { return REG16(TAMPON + ((zy + y) * 512 + zx + x) * 2); }

static void verifie(const char *nom) {
  int x, y;
  u32 ecarts = 0, premier = 0, valeurs = 0;
  for (y = 0; y < ZH; y++)
    for (x = 0; x < ZL; x++) {
      u16 o = lit(x, y);
      if ((o ^ att[y][x]) & masque) {
        if (!ecarts) { premier = ((u32)x << 16) | (u32)y; valeurs = ((u32)att[y][x] << 16) | o; }
        ecarts++;
      }
    }
  if (!bm_verifie(nom, 0, ecarts)) {
    struct bm_entree *e = bm_derniere();
    struct bm_releve *r = bm_nouveau_releve();
    e->aux0 = premier;
    e->aux1 = valeurs;
    if (r) {
      r->origine = ((u32)zx << 16) | (u32)zy;
      for (y = 0; y < ZH; y++)
        for (x = 0; x < ZL; x++) { r->attendu[y][x] = att[y][x] & masque; r->obtenu[y][x] = lit(x, y) & masque; }
    }
  }
  masque = 0xFFFF;
}

static void trace_verifie(const char *nom) { trace(); verifie(nom); }

// ---- calculs de couleur du manuel (6.x « Color Calculation ») ---------------------------
static u16 demi(u16 c) { return (u16)((c & 0x8000) | ((c & 0x7BDE) >> 1)); }
// Demi-transparence : le manuel corrigé écrit « one half (average) the sum », soit (a + b) / 2, comme
// Mednafen ; MiSTer prend a/2 + b/2. Règle de Francois : un manuel clair l'emporte sur MiSTer seul.
static u16 moyenne(u16 a, u16 b) {
  u32 r = ((a & 31) + (b & 31)) >> 1, v = (((a >> 5) & 31) + ((b >> 5) & 31)) >> 1, bl = (((a >> 10) & 31) + ((b >> 10) & 31)) >> 1;
  return (u16)((a & 0x8000) | (bl << 10) | (v << 5) | r);
}
static u16 gouraud(u16 c, u16 g) {
  int k;
  u16 s = c & 0x8000;
  for (k = 0; k < 15; k += 5) {
    int v = ((c >> k) & 31) + ((g >> k) & 31) - 16;
    if (v < 0) v = 0;
    if (v > 31) v = 31;
    s |= (u16)(v << k);
  }
  return s;
}
static void table_gouraud(u16 g) {
  int i;
  for (i = 0; i < 4; i++) REG16(VRAM1 + GOURAUD + i * 2) = g;
}

// ---- textures ----------------------------------------------------------------------------
static u16 tex16[8][16];
static u8 tex8[8][16];
static void charge16(int l, int h) {
  int x, y;
  for (y = 0; y < h; y++)
    for (x = 0; x < l; x++) REG16(VRAM1 + TEXTURE + (y * l + x) * 2) = tex16[y][x];
}
static void charge8(int l, int h) {
  int x, y;
  for (y = 0; y < h; y++)
    for (x = 0; x < l; x++) REG8(VRAM1 + TEXTURE + y * l + x) = tex8[y][x];
}
static void charge4(int l, int h) {   // tex8 contient un point par octet (0 à 15)
  int x, y;
  for (y = 0; y < h; y++)
    for (x = 0; x < l; x += 2) REG8(VRAM1 + TEXTURE + (y * l + x) / 2) = (u8)((tex8[y][x] << 4) | tex8[y][x + 1]);
}
static u16 motif16(int x, int y) { return RVB(x + 1, y + 1, 1); }
static void texture_rvb(void) {
  int x, y;
  for (y = 0; y < 8; y++)
    for (x = 0; x < 16; x++) tex16[y][x] = motif16(x, y);
}
static void texture_unie(u16 v) {
  int x, y;
  for (y = 0; y < 8; y++)
    for (x = 0; x < 16; x++) tex16[y][x] = v;
  charge16(16, 8);
}

// ------------------------------------------------------------------------------------------
static void registres(void) {
  bm_section("VDP1 REGISTRES");
  bm_ref("VDP1 4.9");
  bm_verifie("MODR VERSION", 1, MODR >> 12);
  bm_verifie("MODR FCM", 1, (MODR >> 4) & 1);
  bm_verifie("MODR TVM VBE", 0, MODR & 15);
  PTMR = 2;
  bm_verifie("MODR PTM1 A 1", 1, (MODR >> 8) & 1);
  PTMR = 0;
  bm_verifie("MODR PTM1 A 0", 0, (MODR >> 8) & 1);

  debut(0);
  rectangle(ECD | SPD, 0xFFFF, 1, 1, 2, 2);
  trace();
  bm_ref("VDP1 4.6");
  bm_verifie("EDSR CEF APRES FIN", 1, (EDSR >> 1) & 1);
  bm_ref("VDP1 4.8");
  bm_verifie("COPR SUR COMMANDE DE FIN", (u32)(n_cmd - 1) * 4, COPR);
}

static void polygones(void) {
  int i, x, y;
  bm_section("VDP1 POLYGONES ET LIGNES");
  bm_ref("VDP1 7.7");
  debut(0);
  rectangle(ECD | SPD, 0xFFFF, 4, 3, 20, 12);
  att_rect(4, 3, 20, 12, 0xFFFF);
  trace_verifie("POLYGONE RECTANGLE");

  debut(0);
  rectangle(ECD | SPD, 0xFFFF, 7, 5, 7, 5);
  att_point(7, 5, 0xFFFF);
  trace_verifie("POLYGONE UN POINT");

  debut(0);
  figure(POLYGONE, ECD | SPD, 0xFFFF, 20, 12, 4, 12, 4, 3, 20, 3);
  att_rect(4, 3, 20, 12, 0xFFFF);
  trace_verifie("POLYGONE SOMMETS INVERSES");

  debut(0x8421);
  rectangle(ECD | SPD, 0x0000, 4, 3, 20, 12);
  att_rect(4, 3, 20, 12, 0x0000);
  trace_verifie("POLYGONE COULEUR 0000");   // 7.x : la couleur sans texture n'est pas un code transparent

  bm_ref("VDP1 7.9");
  debut(0);
  figure(LIGNE, ECD | SPD, 0xFFFF, 3, 5, 25, 5, 0, 0, 0, 0);
  att_rect(3, 5, 25, 5, 0xFFFF);
  trace_verifie("LIGNE HORIZONTALE");

  debut(0);
  figure(LIGNE, ECD | SPD, 0xFFFF, 9, 2, 9, 20, 0, 0, 0, 0);
  att_rect(9, 2, 9, 20, 0xFFFF);
  trace_verifie("LIGNE VERTICALE");

  debut(0);
  figure(LIGNE, ECD | SPD, 0xFFFF, 25, 7, 3, 7, 0, 0, 0, 0);
  att_rect(3, 7, 25, 7, 0xFFFF);
  trace_verifie("LIGNE DE DROITE A GAUCHE");

  debut(0);
  figure(LIGNE, ECD | SPD, 0xFFFF, 2, 2, 15, 15, 0, 0, 0, 0);
  // le VDP1 de MiSTer ajoute à chaque pas en diagonale un point d'anticrénelage, ici sous la
  // diagonale, en (i, i - 1). Le manuel (1, « Anti-aliasing ») ne le décrit que pour les sprites
  // déformés et les polygones et ne dit rien des lignes : il n'est pas clair, MiSTer fait foi
  // (Mednafen n'en met pas sur les lignes).
  for (i = 2; i <= 15; i++) att_point(i, i, 0xFFFF);
  for (i = 3; i <= 15; i++) att_point(i, i - 1, 0xFFFF);
  trace_verifie("LIGNE DIAGONALE 45");

  bm_ref("VDP1 7.8");
  debut(0);
  figure(POLYLIGNE, ECD | SPD, 0xFFFF, 4, 3, 20, 3, 20, 12, 4, 12);
  att_rect(4, 3, 20, 3, 0xFFFF);
  att_rect(4, 12, 20, 12, 0xFFFF);
  att_rect(4, 3, 4, 12, 0xFFFF);
  att_rect(20, 3, 20, 12, 0xFFFF);
  trace_verifie("POLYLIGNE RECTANGLE");

  bm_ref("VDP1 7.3");
  debut(0);
  coordonnees_locales(zx + 5, zy + 7);
  rectangle(ECD | SPD, 0xFFFF, 0, 0, 3, 2);
  att_rect(5, 7, 8, 9, 0xFFFF);
  trace_verifie("COORDONNEES LOCALES");

  debut(0);
  rectangle(ECD | SPD, 0xFFFF, -5, -5, 3, 3);
  att_rect(0, 0, 3, 3, 0xFFFF);
  trace_verifie("COORDONNEES NEGATIVES");

  bm_ref("VDP1 7.1");
  debut(0);
  decoupe_systeme(zx + 15, zy + 11);
  rectangle(ECD | SPD, 0xFFFF, 0, 0, ZL - 1, ZH - 1);
  att_rect(0, 0, 15, 11, 0xFFFF);
  trace_verifie("DECOUPE SYSTEME");

  bm_ref("VDP1 7.2");
  debut(0);
  decoupe_utilisateur(zx + 4, zy + 4, zx + 19, zy + 15);
  rectangle(ECD | SPD | CLIP, 0xFFFF, 0, 0, ZL - 1, ZH - 1);
  att_rect(4, 4, 19, 15, 0xFFFF);
  trace_verifie("DECOUPE UTIL INTERIEUR");

  debut(0);
  decoupe_utilisateur(zx + 4, zy + 4, zx + 19, zy + 15);
  rectangle(ECD | SPD | CLIP | CMOD, 0xFFFF, 0, 0, ZL - 1, ZH - 1);
  att_rect(0, 0, ZL - 1, ZH - 1, 0xFFFF);
  att_rect(4, 4, 19, 15, 0);
  trace_verifie("DECOUPE UTIL EXTERIEUR");

  debut(0);
  decoupe_utilisateur(zx + 4, zy + 4, zx + 19, zy + 15);
  rectangle(ECD | SPD, 0xFFFF, 0, 0, ZL - 1, ZH - 1);
  att_rect(0, 0, ZL - 1, ZH - 1, 0xFFFF);
  trace_verifie("DECOUPE UTIL NON DEMANDEE");

  // 6.x « Mesh Enable » : seuls les points où X + Y est pair sont tracés (coordonnées d'écran).
  bm_ref("VDP1 6 MESH");
  debut(0);
  rectangle(ECD | SPD | MESH, 0xFFFF, 3, 3, 20, 12);
  for (y = 3; y <= 12; y++)
    for (x = 3; x <= 20; x++)
      if (!((zx + x + zy + y) & 1)) att_point(x, y, 0xFFFF);
  trace_verifie("MAILLAGE POLYGONE");

  zx = 17;
  debut(0);
  rectangle(ECD | SPD | MESH, 0xFFFF, 3, 3, 20, 12);
  for (y = 3; y <= 12; y++)
    for (x = 3; x <= 20; x++)
      if (!((zx + x + zy + y) & 1)) att_point(x, y, 0xFFFF);
  trace_verifie("MAILLAGE ORIGINE IMPAIRE");
  zx = 16;

  debut(0);
  figure(LIGNE, ECD | SPD | MESH, 0xFFFF, 3, 5, 25, 5, 0, 0, 0, 0);
  for (x = 3; x <= 25; x++)
    if (!((zx + x + zy + 5) & 1)) att_point(x, 5, 0xFFFF);
  trace_verifie("MAILLAGE LIGNE");

  // 6.x « MSB ON » : seul le bit de poids fort du tampon passe à 1, la couleur n'est pas écrite.
  bm_ref("VDP1 6 MSB ON");
  debut(0x1234);
  rectangle(ECD | SPD | MSBON, 0xFFFF, 4, 3, 20, 12);
  att_rect(4, 3, 20, 12, 0x9234);
  trace_verifie("MSB ON POLYGONE");
}

static void calculs(void) {
  const u16 S = RVB(7, 13, 20), F = RVB(0, 31, 10), T = RVB(31, 1, 20);
  bm_section("VDP1 CALCUL DE COULEUR");
  bm_ref("VDP1 6 COLOR");

  // Le manuel ne dit pas ce que devient le bit 15 du point écrit en demi-luminance, Gouraud
  // et demi-transparence : ces tests ne comparent que les 15 bits de couleur.
  debut(0);
  rectangle(ECD | SPD | 2, S, 4, 3, 20, 12);
  att_rect(4, 3, 20, 12, demi(S));
  masque = 0x7FFF;
  trace_verifie("DEMI LUMINANCE");

  debut(S);
  rectangle(ECD | SPD | 1, 0xFFFF, 4, 3, 20, 12);
  att_rect(4, 3, 20, 12, demi(S));        // le bit 15 du fond ne change pas
  trace_verifie("OMBRE SUR FOND MSB 1");

  debut(0x5555);
  rectangle(ECD | SPD | 1, 0xFFFF, 4, 3, 20, 12);
  trace_verifie("OMBRE SUR FOND MSB 0");

  debut(F);
  rectangle(ECD | SPD | 3, T, 4, 3, 20, 12);
  att_rect(4, 3, 20, 12, moyenne(T, F));
  masque = 0x7FFF;
  trace_verifie("DEMI TRANSP SUR FOND MSB 1");

  debut(0x1234);
  rectangle(ECD | SPD | 3, T, 4, 3, 20, 12);
  att_rect(4, 3, 20, 12, T);
  trace_verifie("DEMI TRANSP SUR FOND MSB 0");

  // Gouraud avec quatre sommets identiques : aucune interpolation à modéliser.
  table_gouraud(RVB(16, 16, 16));
  debut(0);
  rectangle(ECD | SPD | 4, S, 4, 3, 20, 12)[GRDA] = GOURAUD / 8;
  att_rect(4, 3, 20, 12, S);
  masque = 0x7FFF;
  trace_verifie("GOURAUD NEUTRE 10H");

  table_gouraud(RVB(24, 16, 8));
  debut(0);
  rectangle(ECD | SPD | 4, S, 4, 3, 20, 12)[GRDA] = GOURAUD / 8;
  att_rect(4, 3, 20, 12, gouraud(S, RVB(24, 16, 8)));
  masque = 0x7FFF;
  trace_verifie("GOURAUD PLUS ET MOINS");

  table_gouraud(RVB(31, 0, 16));
  debut(0);
  rectangle(ECD | SPD | 4, RVB(25, 13, 20), 4, 3, 20, 12)[GRDA] = GOURAUD / 8;
  att_rect(4, 3, 20, 12, gouraud(RVB(25, 13, 20), RVB(31, 0, 16)));
  masque = 0x7FFF;
  trace_verifie("GOURAUD SATURATION");

  table_gouraud(RVB(24, 16, 8));
  debut(0);
  rectangle(ECD | SPD | 6, S, 4, 3, 20, 12)[GRDA] = GOURAUD / 8;
  att_rect(4, 3, 20, 12, demi(gouraud(S, RVB(24, 16, 8))));
  masque = 0x7FFF;
  trace_verifie("GOURAUD DEMI LUMINANCE");

  debut(F);
  rectangle(ECD | SPD | 7, S, 4, 3, 20, 12)[GRDA] = GOURAUD / 8;
  att_rect(4, 3, 20, 12, moyenne(gouraud(S, RVB(24, 16, 8)), F));
  masque = 0x7FFF;
  trace_verifie("GOURAUD DEMI TRANSP");
}

// Modèle d'un sprite 16 bits non déformé : `fin` = codes de fin actifs, `transp` = 0000 transparent.
static void att_sprite16(int l, int h, int px, int py, int fin, int transp, int retourne) {
  int x, y;
  for (y = 0; y < h; y++) {
    int codes = 0;
    for (x = 0; x < l; x++) {
      u16 t = tex16[y][x];
      int dx = (retourne & 1) ? l - 1 - x : x, dy = (retourne & 2) ? h - 1 - y : y;
      if (fin == 1 && t == 0x7FFF) {
        if (++codes == 2) break;
        continue;
      }
      if (fin == 2 && t == 0x7FFF) continue;   // pas de fin de ligne, mais point non tracé (voir ECD 1)
      if (transp && t == 0) continue;
      att_point(px + dx, py + dy, t);
    }
  }
}

static void sprites(void) {
  int x, y, i;
  bm_section("VDP1 SPRITES");
  bm_ref("VDP1 7.4");

  texture_rvb();
  charge16(16, 8);
  debut(0);
  sprite(NORMAL, MODE(5), 0, 16, 6, 5, 4);
  att_sprite16(16, 6, 5, 4, 1, 1, 0);
  trace_verifie("SPRITE RVB 16X6");

  bm_ref("VDP1 6 DIR");
  for (i = 1; i < 4; i++) {
    static const char *const noms[4] = {"", "RETOURNEMENT HORIZONTAL", "RETOURNEMENT VERTICAL", "RETOURNEMENT H ET V"};
    debut(0);
    sprite((u16)(NORMAL | (i << 4)), MODE(5), 0, 16, 6, 5, 4);
    att_sprite16(16, 6, 5, 4, 1, 1, i);
    trace_verifie(noms[i]);
  }

  // Points transparents (6.x « Transparent Pixel Disable »)
  bm_ref("VDP1 6 SPD");
  for (y = 0; y < 8; y++)
    for (x = 0; x < 16; x++)
      if (((x + y) % 3) == 0) tex16[y][x] = 0;
  charge16(16, 8);
  debut(0x8421);
  sprite(NORMAL, MODE(5), 0, 16, 6, 5, 4);
  att_sprite16(16, 6, 5, 4, 1, 1, 0);
  trace_verifie("TRANSPARENT RVB SPD 0");

  debut(0x8421);
  sprite(NORMAL, MODE(5) | SPD, 0, 16, 6, 5, 4);
  att_sprite16(16, 6, 5, 4, 1, 0, 0);
  trace_verifie("TRANSPARENT RVB SPD 1");

  // Codes de fin (6.x « End Code Disable ») : le premier est transparent, le second arrête la ligne.
  bm_ref("VDP1 6 ECD");
  texture_rvb();
  tex16[0][2] = 0x7FFF; tex16[0][5] = 0x7FFF;      // deux codes : la ligne s'arrête au second
  tex16[1][7] = 0x7FFF;                            // un seul code : un point transparent
  tex16[2][0] = 0x7FFF; tex16[2][1] = 0x7FFF;      // deux codes en tête : ligne vide
  tex16[3][3] = 0x7FFF; tex16[3][9] = 0x7FFF; tex16[3][12] = 0x7FFF;
  charge16(16, 8);
  debut(0);
  sprite(NORMAL, MODE(5), 0, 16, 6, 5, 4);
  att_sprite16(16, 6, 5, 4, 1, 1, 0);
  trace_verifie("CODE DE FIN RVB ECD 0");

  debut(0);
  sprite(NORMAL, MODE(5) | ECD, 0, 16, 6, 5, 4);
  // le manuel trace 7FFFH quand ECD = 1 ; MiSTer (VDP1.sv : un point RVB au bit 15 à 0 est transparent
  // sans SPD) et Mednafen ne le tracent pas, et la ligne continue : ils font foi
  att_sprite16(16, 6, 5, 4, 2, 1, 0);
  trace_verifie("CODE DE FIN RVB ECD 1");

  // Modes de couleur (6.x « Color Mode »)
  bm_ref("VDP1 6 COLOR MODE");
  for (y = 0; y < 8; y++)
    for (x = 0; x < 16; x++) tex8[y][x] = (u8)(1 + ((x + y * 3) % 14));
  charge4(16, 8);
  debut(0);
  sprite(NORMAL, MODE(0), 0x1230, 16, 6, 5, 4);
  for (y = 0; y < 6; y++)
    for (x = 0; x < 16; x++) att_point(5 + x, 4 + y, (u16)(0x1230 | tex8[y][x]));
  trace_verifie("MODE 0 16 COULEURS BANQUE");

  // même texture, table de couleurs : l'entrée 5 vaut 0000 mais le point n'est pas transparent
  for (i = 0; i < 16; i++) REG16(VRAM1 + TABLE + i * 2) = (u16)(i == 5 ? 0 : 0x8000 | (i * 0x0843 + 0x0100));
  debut(0x8421);
  sprite(NORMAL, MODE(1), TABLE / 8, 16, 6, 5, 4);
  for (y = 0; y < 6; y++)
    for (x = 0; x < 16; x++) att_point(5 + x, 4 + y, (u16)(tex8[y][x] == 5 ? 0 : 0x8000 | (tex8[y][x] * 0x0843 + 0x0100)));
  trace_verifie("MODE 1 16 COULEURS TABLE");

  // 4 bits : point 0 transparent, code de fin F
  for (x = 0; x < 16; x++) { tex8[0][x] = (u8)((x & 3) == 1 ? 0 : 3); tex8[1][x] = 4; tex8[2][x] = 5; }
  tex8[1][4] = 15; tex8[1][10] = 15;
  tex8[2][6] = 15;
  charge4(16, 8);
  debut(0);
  sprite(NORMAL, MODE(0), 0x1230, 16, 3, 5, 4);
  for (x = 0; x < 16; x++) {
    if (tex8[0][x]) att_point(5 + x, 4, 0x1233);
    if (x < 10 && x != 4) att_point(5 + x, 5, 0x1234);
    if (x != 6) att_point(5 + x, 6, 0x1235);
  }
  trace_verifie("MODE 0 TRANSPARENT ET FIN");

  debut(0);
  sprite(NORMAL, MODE(0) | ECD | SPD, 0x1230, 16, 3, 5, 4);
  for (y = 0; y < 3; y++)
    for (x = 0; x < 16; x++) att_point(5 + x, 4 + y, (u16)(0x1230 | tex8[y][x]));
  trace_verifie("MODE 0 ECD 1 SPD 1");

  for (i = 2; i <= 4; i++) {
    static const char *const noms[5] = {"", "", "MODE 2 64 COULEURS", "MODE 3 128 COULEURS", "MODE 4 256 COULEURS"};
    static const u16 banque[5] = {0, 0, 0x1240, 0x1280, 0x1300};
    int n = i == 2 ? 62 : i == 3 ? 126 : 254;
    for (y = 0; y < 8; y++)
      for (x = 0; x < 16; x++) tex8[y][x] = (u8)(1 + ((x * 37 + y * 101) % n));
    charge8(16, 8);
    debut(0);
    sprite(NORMAL, (u16)MODE(i), banque[i], 16, 6, 5, 4);
    for (y = 0; y < 6; y++)
      for (x = 0; x < 16; x++) att_point(5 + x, 4 + y, (u16)(banque[i] | tex8[y][x]));
    trace_verifie(noms[i]);
  }

  for (x = 0; x < 16; x++) { tex8[0][x] = (u8)((x & 3) == 1 ? 0 : 0x33); tex8[1][x] = 0x44; }
  tex8[1][4] = 0xFF; tex8[1][10] = 0xFF;
  charge8(16, 8);
  debut(0);
  sprite(NORMAL, MODE(4), 0x1300, 16, 2, 5, 4);
  for (x = 0; x < 16; x++) {
    if (tex8[0][x]) att_point(5 + x, 4, 0x1333);
    if (x < 10 && x != 4) att_point(5 + x, 5, 0x1344);
  }
  trace_verifie("MODE 4 TRANSPARENT ET FIN");

  // Calculs de couleur sur un sprite RVB
  bm_ref("VDP1 6 COLOR");
  texture_rvb();
  for (y = 0; y < 8; y++) tex16[y][y] = 0;
  charge16(16, 8);
  debut(0);
  sprite(NORMAL, MODE(5) | 2, 0, 16, 6, 5, 4);
  for (y = 0; y < 6; y++)
    for (x = 0; x < 16; x++)
      if (tex16[y][x]) att_point(5 + x, 4 + y, demi(tex16[y][x]));
  masque = 0x7FFF;
  trace_verifie("SPRITE DEMI LUMINANCE");

  table_gouraud(RVB(24, 16, 8));
  debut(0);
  sprite(NORMAL, MODE(5) | 4, 0, 16, 6, 5, 4);
  for (y = 0; y < 6; y++)
    for (x = 0; x < 16; x++)
      if (tex16[y][x]) att_point(5 + x, 4 + y, gouraud(tex16[y][x], RVB(24, 16, 8)));
  masque = 0x7FFF;
  trace_verifie("SPRITE GOURAUD UNI");

  debut(RVB(20, 30, 10));
  sprite(NORMAL, MODE(5) | 1, 0, 16, 6, 5, 4);
  for (y = 0; y < 6; y++)
    for (x = 0; x < 16; x++)
      if (tex16[y][x]) att_point(5 + x, 4 + y, demi(RVB(20, 30, 10)));
  trace_verifie("SPRITE OMBRE");

  bm_ref("VDP1 6 MSB ON");
  debut(0x1234);
  sprite(NORMAL, MODE(5) | MSBON, 0, 16, 6, 5, 4);
  for (y = 0; y < 6; y++)
    for (x = 0; x < 16; x++)
      if (tex16[y][x]) att_point(5 + x, 4 + y, 0x9234);
  trace_verifie("SPRITE MSB ON");

  bm_ref("VDP1 6 MESH");
  debut(0);
  sprite(NORMAL, MODE(5) | MESH, 0, 16, 6, 5, 4);
  for (y = 0; y < 6; y++)
    for (x = 0; x < 16; x++)
      if (tex16[y][x] && !((zx + 5 + x + zy + 4 + y) & 1)) att_point(5 + x, 4 + y, tex16[y][x]);
  trace_verifie("SPRITE MAILLAGE");

  // Découpes
  bm_ref("VDP1 7.2");
  texture_rvb();
  charge16(16, 8);
  debut(0);
  decoupe_utilisateur(zx + 8, zy + 5, zx + 15, zy + 7);
  sprite(NORMAL, MODE(5) | CLIP, 0, 16, 6, 5, 4);
  for (y = 5; y <= 7; y++)
    for (x = 8; x <= 15; x++) att_point(x, y, tex16[y - 4][x - 5]);
  trace_verifie("SPRITE DECOUPE UTIL");

  bm_ref("VDP1 7.1");
  zx = 0; zy = 0;
  debut(0);
  sprite(NORMAL, MODE(5), 0, 16, 6, -5, -2);
  att_sprite16(16, 6, -5, -2, 1, 1, 0);
  trace_verifie("SPRITE DEBORDE HAUT GAUCHE");
  zx = 16; zy = 16;

  // Sprites agrandis (7.5). Texture unie : la surface couverte est fixée par le manuel,
  // l'échantillonnage de la texture ne l'est pas.
  bm_ref("VDP1 7.5");
  texture_unie(RVB(3, 9, 27));
  debut(0);
  {
    volatile u16 *c = sprite(AGRANDI, MODE(5), 0, 16, 8, 2, 2);
    c[XC] = 25; c[YC] = 13;
  }
  att_rect(2, 2, 25, 13, RVB(3, 9, 27));
  trace_verifie("AGRANDI DEUX POINTS");

  // Figure 6.2 : point de zoom à gauche, côté droit = XA + XB ; au centre, XA - XB/2 à XA + (XB+1)/2.
  bm_ref("VDP1 FIG 6.2");
  debut(0);
  {
    volatile u16 *c = sprite(AGRANDI | 0x500, MODE(5), 0, 16, 8, 4, 3);
    c[XB] = 20; c[YB] = 10;
  }
  att_rect(4, 3, 24, 13, RVB(3, 9, 27));
  trace_verifie("ZOOM HAUT GAUCHE");

  debut(0);
  {
    volatile u16 *c = sprite(AGRANDI | 0xA00, MODE(5), 0, 16, 8, 15, 11);
    c[XB] = 21; c[YB] = 10;
  }
  att_rect(15 - 10, 11 - 5, 15 + 11, 11 + 5, RVB(3, 9, 27));
  trace_verifie("ZOOM CENTRE");

  debut(0);
  {
    volatile u16 *c = sprite(AGRANDI | 0xF00, MODE(5), 0, 16, 8, 26, 20);
    c[XB] = 20; c[YB] = 10;
  }
  att_rect(6, 10, 26, 20, RVB(3, 9, 27));
  trace_verifie("ZOOM BAS DROITE");

  texture_rvb();
  charge16(16, 8);
  debut(0);
  {
    volatile u16 *c = sprite(AGRANDI, MODE(5), 0, 16, 6, 5, 4);
    c[XC] = 5 + 15; c[YC] = 4 + 5;
  }
  att_sprite16(16, 6, 5, 4, 1, 1, 0);
  // à l'échelle 1, un point d'écran par point de texture : confirmé par le VDP1 du cœur MiSTer simulé
  trace_verifie("AGRANDI ECHELLE 1");

  // Sprites déformés (7.6)
  bm_ref("VDP1 7.6");
  texture_unie(RVB(3, 9, 27));
  debut(0);
  {
    volatile u16 *c = sprite(DEFORME, MODE(5), 0, 16, 8, 4, 3);
    c[XB] = 20; c[YB] = 3; c[XC] = 20; c[YC] = 12; c[XD] = 4; c[YD] = 12;
  }
  att_rect(4, 3, 20, 12, RVB(3, 9, 27));
  trace_verifie("DEFORME RECTANGLE UNI");

  texture_rvb();
  charge16(16, 8);
  debut(0);
  {
    volatile u16 *c = sprite(DEFORME, MODE(5), 0, 16, 6, 5, 4);
    c[XB] = 20; c[YB] = 4; c[XC] = 20; c[YC] = 9; c[XD] = 5; c[YD] = 9;
  }
  att_sprite16(16, 6, 5, 4, 1, 1, 0);
  // même chose pour le déformé : confirmé par le VDP1 du cœur MiSTer simulé
  trace_verifie("DEFORME ECHELLE 1");
}

// Enchaînement des commandes (6.x « Jump Select », CMDLINK)
static void enchainement(void) {
  volatile u16 *c;
  bm_section("VDP1 ENCHAINEMENT");
  bm_ref("VDP1 6 JUMP");

  debut(0);
  rectangle(ECD | SPD, 0x1111, 1, 1, 4, 4);
  att_rect(1, 1, 4, 4, 0x1111);
  n_cmd++;                                       // la commande de fin prendra cette place
  rectangle(ECD | SPD, 0x2222, 6, 1, 9, 4);      // après la fin : jamais lue
  n_cmd -= 2;
  trace_verifie("RIEN APRES LA FIN");

  debut(0);                                      // commandes 0 à 3
  c = rectangle(ECD | SPD, 0x1111, 1, 1, 4, 4);  // 4 : saut vers 6
  c[CTRL] |= 0x1000; c[LINK] = 6 * 4;
  rectangle(ECD | SPD, 0x2222, 6, 1, 9, 4);      // 5 : sautée
  rectangle(ECD | SPD, 0x3333, 11, 1, 14, 4);    // 6
  att_rect(1, 1, 4, 4, 0x1111);
  att_rect(11, 1, 14, 4, 0x3333);
  trace_verifie("SAUT ASSIGNE");

  debut(0);
  c = rectangle(ECD | SPD, 0x1111, 1, 1, 4, 4);  // 4 : non tracée, on passe à la suivante
  c[CTRL] |= 0x4000;
  rectangle(ECD | SPD, 0x2222, 6, 1, 9, 4);
  att_rect(6, 1, 9, 4, 0x2222);
  trace_verifie("IGNOREE PUIS SUIVANTE");

  debut(0);
  c = rectangle(ECD | SPD, 0x1111, 1, 1, 4, 4);  // 4 : non tracée, saut vers 6
  c[CTRL] |= 0x5000; c[LINK] = 6 * 4;
  rectangle(ECD | SPD, 0x2222, 6, 1, 9, 4);      // 5 : sautée
  rectangle(ECD | SPD, 0x3333, 11, 1, 14, 4);    // 6
  att_rect(11, 1, 14, 4, 0x3333);
  trace_verifie("IGNOREE PUIS SAUT");

  // Appel et retour : 4 appelle 8, qui revient à 5. La 5 recouvre en partie la 8 : elle
  // doit être tracée après elle.
  debut(0);
  c = rectangle(ECD | SPD, 0x1111, 1, 1, 4, 4);  // 4
  c[CTRL] |= 0x2000; c[LINK] = 8 * 4;
  rectangle(ECD | SPD, 0x2222, 6, 1, 12, 4);     // 5
  commande(FIN);                                 // 6
  n_cmd = 8;
  c = rectangle(ECD | SPD, 0x3333, 10, 1, 16, 4);  // 8 : retour
  c[CTRL] |= 0x3000;
  n_cmd = 7;                                     // la fin ajoutée par trace() ne sert pas
  att_rect(1, 1, 4, 4, 0x1111);
  att_rect(10, 1, 16, 4, 0x3333);
  att_rect(6, 1, 12, 4, 0x2222);
  trace_verifie("APPEL ET RETOUR");

  debut(0);
  c = rectangle(ECD | SPD, 0x1111, 1, 1, 4, 4);  // 4 : non tracée, mais l'appel a lieu
  c[CTRL] |= 0x6000; c[LINK] = 8 * 4;
  rectangle(ECD | SPD, 0x2222, 6, 1, 12, 4);     // 5
  commande(FIN);                                 // 6
  n_cmd = 8;
  c = rectangle(ECD | SPD, 0x3333, 10, 1, 16, 4);  // 8 : retour
  c[CTRL] |= 0x3000;
  n_cmd = 7;
  att_rect(10, 1, 16, 4, 0x3333);
  att_rect(6, 1, 12, 4, 0x2222);
  trace_verifie("IGNOREE PUIS APPEL");
}

// Valeurs limites que le manuel donne : coordonnées de -1024 à 1023 (6.x, tables de
// commande), caractères de 8 à 504 points de large et de 1 à 255 de haut (6.6), découpe
// de (0, 0) à (1023, 511), tampon de 512 x 256 en mode normal.
static void limites(void) {
  int x, y;
  bm_section("VDP1 VALEURS LIMITES");
  bm_ref("VDP1 6 COORD");
  debut(0);
  rectangle(ECD | SPD, 0xFFFF, -1024, -1024, 1023, 1023);
  att_rect(0, 0, ZL - 1, ZH - 1, 0xFFFF);
  trace_verifie("POLYGONE DE -1024 A 1023");

  debut(0);
  figure(LIGNE, ECD | SPD, 0xFFFF, -1024, 5, 1023, 5, 0, 0, 0, 0);
  att_rect(0, 5, ZL - 1, 5, 0xFFFF);
  trace_verifie("LIGNE H DE -1024 A 1023");

  debut(0);
  figure(LIGNE, ECD | SPD, 0xFFFF, 9, -1024, 9, 1023, 0, 0, 0, 0);
  att_rect(9, 0, 9, ZH - 1, 0xFFFF);
  trace_verifie("LIGNE V DE -1024 A 1023");

  debut(0);
  coordonnees_locales(zx - 1000, zy - 1000);
  rectangle(ECD | SPD, 0xFFFF, 1000, 1000, 1003, 1003);
  att_rect(0, 0, 3, 3, 0xFFFF);
  trace_verifie("ORIGINE LOCALE A -1000");

  debut(0);
  coordonnees_locales(zx + 1000, zy + 1000);
  rectangle(ECD | SPD, 0xFFFF, -1000, -1000, -997, -997);
  att_rect(0, 0, 3, 3, 0xFFFF);
  trace_verifie("ORIGINE LOCALE A +1000");

  bm_ref("VDP1 6.6");
  texture_rvb();
  charge16(16, 8);
  debut(0);
  sprite(NORMAL, MODE(5), 0, 8, 1, 5, 4);
  for (x = 0; x < 8; x++) att_point(5 + x, 4, tex16[0][x]);
  trace_verifie("SPRITE 8 X 1");

  // 8 x 255 : la zone est placée en haut de l'écran et montre les 24 dernières lignes
  for (y = 0; y < 255; y++)
    for (x = 0; x < 8; x++) REG16(VRAM1 + TEXTURE + (y * 8 + x) * 2) = RVB(x + 1, y & 31, (y >> 5) + 1);
  zy = 0;
  debut(0);
  sprite(NORMAL, MODE(5), 0, 8, 255, 5, -231);
  for (y = 0; y < ZH; y++)
    for (x = 0; x < 8; x++) att_point(5 + x, y, RVB(x + 1, (y + 231) & 31, ((y + 231) >> 5) + 1));
  trace_verifie("SPRITE 8 X 255");
  zy = 16;

  // 504 x 1 : la zone montre les 32 derniers points
  for (x = 0; x < 504; x++) REG16(VRAM1 + TEXTURE + x * 2) = RVB(x & 31, (x >> 5) + 1, 1);
  debut(0);
  sprite(NORMAL, MODE(5), 0, 504, 1, -(504 - ZL), 4);
  for (x = 0; x < ZL; x++) att_point(x, 4, RVB((x + 472) & 31, ((x + 472) >> 5) + 1, 1));
  trace_verifie("SPRITE 504 X 1");

  bm_ref("VDP1 7.1");
  zx = 0; zy = 0;
  debut(0);
  decoupe_systeme(0, 0);
  rectangle(ECD | SPD, 0xFFFF, 0, 0, ZL - 1, ZH - 1);
  att_point(0, 0, 0xFFFF);
  trace_verifie("DECOUPE SYSTEME 0 0");

  // coin bas droit du tampon de 512 x 256
  zx = 512 - ZL; zy = 256 - ZH;
  clip_x = 511; clip_y = 255;
  debut(0);
  rectangle(ECD | SPD, 0xFFFF, 0, 0, ZL - 1, ZH - 1);
  att_rect(0, 0, ZL - 1, ZH - 1, 0xFFFF);
  trace_verifie("COIN 511 255 DU TAMPON");
  debut(0);
  rectangle(ECD | SPD, 0xFFFF, ZL - 1, ZH - 1, ZL + 40, ZH + 40);   // déborde du tampon : un seul point
  att_point(ZL - 1, ZH - 1, 0xFFFF);
  trace_verifie("DEBORDEMENT DU TAMPON");
  clip_x = 319; clip_y = 223;
  zx = 16; zy = 16;

  bm_ref("VDP1 7.2");
  debut(0);
  decoupe_utilisateur(zx + 5, zy + 5, zx + 5, zy + 5);
  rectangle(ECD | SPD | CLIP, 0xFFFF, 0, 0, ZL - 1, ZH - 1);
  att_point(5, 5, 0xFFFF);
  trace_verifie("DECOUPE UTIL UN POINT INT");

  debut(0);
  decoupe_utilisateur(zx + 5, zy + 5, zx + 5, zy + 5);
  rectangle(ECD | SPD | CLIP | CMOD, 0xFFFF, 0, 0, ZL - 1, ZH - 1);
  att_rect(0, 0, ZL - 1, ZH - 1, 0xFFFF);
  att_point(5, 5, 0);
  trace_verifie("DECOUPE UTIL UN POINT EXT");
}

// Cas tirés des tickets de FCare/Kronos (le numéro est dans le nom de la vérification).
// Attend que l'image suivante soit en cours d'affichage et que le changement de tampon soit
// fait. Le manuel (4.2) place ce changement entre le premier H-blank IN qui suit le V-blank OUT
// et le H-blank IN suivant : on laisse donc passer quatre lignes après la fin du retour de trame
// avant de toucher au tampon.
static void image_suivante(void) {
  int i;
  attente_vblank();
  while (REG16(0x25F80004) & 8) {}
  for (i = 0; i < 4; i++) {
    while (!(REG16(0x25F80004) & 4)) {}          // H-blank IN
    while (REG16(0x25F80004) & 4) {}
  }
}

static void tickets(void) {
  const u16 F = RVB(0, 31, 10), T = RVB(31, 1, 20), C = RVB(9, 9, 9), E = 0x8010;
  int x, y;
  bm_section("VDP1 TICKETS KRONOS");

  // #691 (Powerslave) : deux polygones demi-transparents de suite sur les mêmes points se
  // cumulent. Le manuel ne dit pas ce que vaut le bit 15 après le premier ; je le suppose à 1
  // (celui de la couleur écrite), sans quoi le second remplacerait au lieu de mélanger.
  bm_ref("VDP1 6 COLOR");
  debut(F);
  rectangle(ECD | SPD | 3, T, 4, 3, 20, 12);
  rectangle(ECD | SPD | 3, T, 4, 3, 20, 12);
  att_rect(4, 3, 20, 12, moyenne(T, moyenne(T, F)));
  masque = 0x7FFF;   // cœur MiSTer (VDP1_pkg.sv, ColorCalc) : bit 15 = fond | couleur, le second calcul mélange
  trace_verifie("T691 DEMI TRANSP CUMULEE");

  // #474 (Sonic Z-treme), #557 (Sokko Seitokai) : les calculs de couleur s'appliquent aussi à
  // un code de palette, traité comme trois champs de cinq bits (manuel corrigé p. 90 et 93 :
  // le calcul est exécuté, c'est le résultat à l'écran qui dépend de l'ordre de la CRAM).
  bm_ref("VDP1 6 COLOR");
  for (y = 0; y < 8; y++)
    for (x = 0; x < 16; x++) tex8[y][x] = (u8)(1 + ((x + y * 3) % 14));
  charge4(16, 8);
  table_gouraud(RVB(24, 16, 8));
  debut(0);
  sprite(NORMAL, MODE(0) | 4, 0x1230, 16, 6, 5, 4);
  for (y = 0; y < 6; y++)
    for (x = 0; x < 16; x++) att_point(5 + x, 4 + y, gouraud((u16)(0x1230 | tex8[y][x]), RVB(24, 16, 8)));
  masque = 0x7FFF;
  trace_verifie("T474 GOURAUD SUR PALETTE");

  debut(0);
  rectangle(ECD | SPD | 2, 0x1236, 4, 3, 20, 12);
  att_rect(4, 3, 20, 12, demi(0x1236));
  masque = 0x7FFF;
  trace_verifie("T557 DEMI LUM SUR PALETTE");

  // #957 (J. League Go Go Goal) : MSB ON avec maillage, le bit 15 n'est mis que sur les points
  // du maillage (6, « MSB ON »). Demander en plus le calcul « ombre », que le manuel
  // déconseille, ne change rien sur la console d'après le ticket : provisoire.
  bm_ref("VDP1 6 MSB ON");
  debut(0x1234);
  rectangle(ECD | SPD | MSBON | MESH, 0xFFFF, 4, 3, 20, 12);
  for (y = 3; y <= 12; y++)
    for (x = 4; x <= 20; x++)
      if (!((zx + x + zy + y) & 1)) att_point(x, y, 0x9234);
  trace_verifie("T957 MSB ON AVEC MAILLAGE");

  debut(0x1234);
  rectangle(ECD | SPD | MSBON | 1, 0xFFFF, 4, 3, 20, 12);
  att_rect(4, 3, 20, 12, 0x9234);   // cœur MiSTer (VDP1.sv 1656) : MSB ON écrit le fond avec le bit 15, quel que soit le calcul
  trace_verifie("T957 MSB ON ET OMBRE");

  // #1036 (Darklight Conflict) : l'origine locale posée par une liste vaut encore pour la
  // suivante. Le manuel ne parle d'aucune remise à zéro : provisoire.
  bm_ref("VDP1 7.3");
  debut(0);
  coordonnees_locales(zx + 5, zy + 7);
  trace();
  n_cmd = 0;
  rectangle(ECD | SPD, 0xFFFF, 0, 0, 3, 2);
  att_rect(5, 7, 8, 9, 0xFFFF);   // cœur MiSTer : LOC_COORD n'est remis à zéro qu'à la mise sous tension
  trace_verifie("T1036 ORIGINE CONSERVEE");

  // #1327, #1351, #1363 : l'effacement ne touche que la zone donnée par EWLR et EWRR (4.4).
  // Mode 1 cycle : ce qui est tracé à l'image N est effacé pendant son affichage à l'image
  // N + 1, et redevient lisible à l'image N + 2.
  bm_ref("VDP1 4.4");
  attente_vblank();
  FBCR = 0;
  attente_vblank();
  attente_vblank();
  EWDR = E;
  clip_x = 511; clip_y = 255;

  EWLR = 0; EWRR = (44 << 9) | 223;             // de (0, 0) à (351, 223)
  image_suivante();
  debut(C);
  trace();
  image_suivante(); image_suivante();
  att_rect(0, 0, ZL - 1, ZH - 1, E);
  verifie("EFFACEMENT DANS LA ZONE");

  zx = 400;                                      // au-delà de X3 = 351
  image_suivante();
  debut(C);
  trace();
  image_suivante(); image_suivante();
  verifie("T1327 HORS ZONE NON EFFACE");
  zx = 16;

  EWLR = (3 << 9) | 20; EWRR = (5 << 9) | 30;    // de (24, 20) à (39, 30)
  image_suivante();
  debut(C);
  trace();
  image_suivante(); image_suivante();
  for (y = 20; y <= 30; y++)
    for (x = 24; x <= 39; x++) att_point(x - zx, y - zy, E);
  verifie("T1351 ZONE PARTIELLE");

  // X1 >= X3 : l'effacement se réduit à un point en (X1, Y1) en mode normal (4.4)
  EWLR = 0; EWRR = 0;
  image_suivante();
  debut(C);
  rectangle(ECD | SPD, C, -zx, -zy, -zx, -zy);       // un point de la même couleur en (0, 0) de l'écran
  trace();
  image_suivante(); image_suivante();
  verifie("T1363 EWLR EWRR A 0");
  bm_verifie("T1363 POINT 0 0 EFFACE", E, REG16(TAMPON));

  // #1466 (Virtual On) : EDSR en tracé automatique (PTMR = 2, mode 1 cycle). BEF dit si la fin
  // de liste a été lue à l'image précédente, CEF si elle l'a été à celle-ci (4.6).
  bm_ref("VDP1 4.6");
  debut(0);
  commande(FIN);
  PTMR = 2;
  image_suivante(); image_suivante(); image_suivante();
  for (x = 0; x < 20000; x++)
    if (EDSR & 2) break;
  bm_verifie("T1466 EDSR TRACE AUTO", 3, EDSR & 3);
  PTMR = 0;                                      // plus de tracé : les deux bits retombent en deux images
  image_suivante();
  bm_verifie("T1466 EDSR UNE IMAGE APRES", 1, EDSR & 3);
  image_suivante();
  bm_verifie("T1466 EDSR DEUX IMAGES APRES", 0, EDSR & 3);

  EWDR = 0; EWLR = 0; EWRR = (40 << 9) | 223;
  clip_x = 319; clip_y = 223;
  attente_vblank();
  FBCR = 3;                                      // retour au mode manuel
  attente_vblank();
  attente_vblank();
}

// ---- changement de tampon, effacement, arrêt forcé (V1-4 ; manuel VDP1 4.2, 4.5 à 4.8) ------------
#define TVSTAT_1 REG16(0x25F80004)
static void apres_vblank_out(void) { while (!(TVSTAT_1 & 8)) {} while (TVSTAT_1 & 8) {} }
static u16 sonde(void) { return REG16(TAMPON + (100 * 512 + 100) * 2); }
static void carre(u16 c) {
  n_cmd = 0;
  decoupe_systeme(319, 223);
  decoupe_utilisateur(0, 0, 319, 223);
  coordonnees_locales(0, 0);
  rectangle(ECD | SPD, c, 90, 90, 110, 110);
  trace();
}
// FBCR s'écrit juste après la fin du retour vertical (4.2) ; le changement a lieu au changement
// d'image suivant : on attend deux retours verticaux.
static void fbcr(u16 v) { apres_vblank_out(); FBCR = v; attente_vblank(); attente_vblank(); }

static void changement(void) {
  int i;
  u16 c;
  bm_section("VDP1 CHANGEMENT ET ARRET");
  bm_ref("VDP1 4.2");
  EWLR = 0; EWRR = (40 << 9) | 223;
  carre(RVB(31, 0, 0));                           // tampon P
  fbcr(3);
  carre(RVB(0, 31, 0));                           // tampon Q
  fbcr(3);
  bm_verifie("CHANGEMENT RETOUR AU 1ER", RVB(31, 0, 0), sonde());
  fbcr(3);
  bm_verifie("CHANGEMENT RETOUR AU 2E", RVB(0, 31, 0), sonde());
  // effacement manuel (FCM = 1, FCT = 0) : le tampon affiché (P) est effacé, pas celui de tracé (Q)
  EWDR = RVB(0, 0, 31);
  fbcr(2);
  bm_verifie("EFFACEMENT GARDE LE TRACE", RVB(0, 31, 0), sonde());
  fbcr(3);
  bm_verifie("EFFACEMENT DE L AFFICHE", RVB(0, 0, 31), sonde());
  // effacement et changement par VBE (TVMR bit 3), posés juste après l'entrée du retour vertical :
  // le tampon affiché (Q) est effacé pendant le retour vertical puis devient celui de tracé
  EWDR = RVB(31, 31, 0);
  attente_vblank();
  TVMR = 8;
  FBCR = 3;
  apres_vblank_out();
  TVMR = 0;
  attente_vblank();
  bm_verifie("VBE EFFACE PUIS CHANGE", RVB(31, 31, 0), sonde());
  fbcr(3);
  bm_verifie("VBE N EFFACE QU UN TAMPON", RVB(0, 0, 31), sonde());
  EWDR = 0;

  // tracé long : 40 polygones plein écran, puis un carré sur la sonde
  bm_ref("VDP1 4.6");
  n_cmd = 0;
  decoupe_systeme(319, 223);
  decoupe_utilisateur(0, 0, 319, 223);
  coordonnees_locales(0, 0);
  for (i = 0; i < 40; i++) rectangle(ECD | SPD, (u16)(RVB(i & 31, 8, 8)), 0, 0, 319, 223);
  rectangle(ECD | SPD, RVB(1, 2, 3), 90, 90, 110, 110);
  commande(FIN);
  PTMR = 1;
  c = EDSR;
  bm_verifie("CEF PENDANT UN LONG TRACE", 0, (u32)((c >> 1) & 1));
  bm_ref("VDP1 4.8");
  bm_verifie("COPR AVANT LA FIN", 1, (u32)(COPR < (u16)((n_cmd - 1) * 4)));
  for (i = 0; i < 4000000; i++) if (EDSR & 2) break;
  bm_ref("VDP1 4.6");
  bm_verifie("CEF A LA FIN DU LONG TRACE", 1, (u32)((EDSR >> 1) & 1));
  bm_verifie("LONG TRACE COMPLET", RVB(1, 2, 3), sonde());
  fbcr(3);
  bm_ref("VDP1 4.7");
  bm_verifie("LOPR APRES CHANGEMENT", (u32)((n_cmd - 1) * 4), LOPR);
  bm_verifie("BEF APRES CHANGEMENT", 1, EDSR & 1);
  fbcr(3);

  // arrêt forcé (ENDR, 4.5) juste après le départ : la dernière commande n'est pas tracée et CEF reste à 0
  bm_ref("VDP1 4.5");
  carre(RVB(0, 0, 0));
  n_cmd = 0;
  decoupe_systeme(319, 223);
  decoupe_utilisateur(0, 0, 319, 223);
  coordonnees_locales(0, 0);
  for (i = 0; i < 40; i++) rectangle(ECD | SPD, RVB(8, 8, i & 31), 0, 0, 319, 223);
  rectangle(ECD | SPD, RVB(3, 2, 1), 90, 90, 110, 110);
  commande(FIN);
  PTMR = 1;
  ENDR = 0;
  for (i = 0; i < 200000; i++) {}
  bm_verifie("ARRET FORCE SANS CEF", 0, (u32)((EDSR >> 1) & 1));
  bm_verifie("ARRET FORCE AVANT LA FIN", 1, (u32)(sonde() != RVB(3, 2, 1)));
  PTMR = 0;

  // accès du processeur pendant le tracé (manuel VDP1 4.6 : la VRAM reste accessible pendant le tracé) :
  // la couleur de la dernière commande, changée juste après l'ordre de tracé, alors que le VDP1 trace
  // encore les 40 polygones plein écran qui la précèdent, est celle qui est tracée
  bm_ref("VDP1 4.6");
  n_cmd = 0;
  decoupe_systeme(319, 223);
  decoupe_utilisateur(0, 0, 319, 223);
  coordonnees_locales(0, 0);
  for (i = 0; i < 40; i++) rectangle(ECD | SPD, RVB(8, i & 31, 8), 0, 0, 319, 223);
  c = (u16)n_cmd;
  rectangle(ECD | SPD, RVB(1, 1, 1), 90, 90, 110, 110);
  commande(FIN);
  PTMR = 1;
  REG16(VRAM1 + c * 32 + COLR * 2) = RVB(30, 2, 9);
  for (i = 0; i < 4000000; i++) if (EDSR & 2) break;
  bm_verifie("COMMANDE CHANGEE PENDANT LE TRACE", RVB(30, 2, 9), sonde());
  PTMR = 0;

  // interruption de fin de tracé : le SCU en garde la trace dans IST (bit 13, « Sprite Draw End »), même
  // masquée ; une écriture de 0 l'efface (manuel SCU, IST ; cœur MiSTer, SCU.sv 2757 et 2768)
  bm_ref("SCU IST");
  REG32(0x25FE00A4) = ~(1u << 13);
  bm_verifie("IST FIN DE TRACE EFFACEE", 0, (REG32(0x25FE00A4) >> 13) & 1);
  carre(RVB(5, 5, 5));
  bm_verifie("IST FIN DE TRACE APRES CEF", 1, (REG32(0x25FE00A4) >> 13) & 1);
  REG32(0x25FE00A4) = ~(1u << 13);
  bm_verifie("IST FIN DE TRACE EFFACEE ENSUITE", 0, (REG32(0x25FE00A4) >> 13) & 1);
}

// Listes sans limite de longueur (manuel VDP1 corrigé 3.1 et 4.6) : le VDP1 suit la liste jusqu'à la
// commande de fin, quel que soit le nombre de commandes ; une liste sans commande de fin atteignable
// tourne jusqu'à ce qu'un tracé ou un changement de tampon l'interrompe, et CEF reste à 0. MiSTer
// (VDP1.sv, CMDS_END) et Mednafen (vdp1.cpp, DoDrawing) n'ont pas de plafond non plus. Les commandes
// sont rangées à partir de 40000H, hors des textures et des tables (et hors de ce que relit trace.c).
#define LISTE_LOIN 0x40000
static void saut_loin(void) {
  volatile u16 *c = commande(0x1000 | 0x4000);   // JP = 101B : saut, table sautée (3.2, 7.1)
  c[LINK] = LISTE_LOIN / 8;
  n_cmd = LISTE_LOIN / 32;
}
static void listes_sans_fin(void) {
  int i;
  u16 a, b;
  volatile u16 *c;
  // (dans la section « VDP1 CHANGEMENT ET ARRET » : une section de plus renumérote toutes les suivantes
  // dans les références enregistrées)

  // 3000 commandes de tracé (au-delà des 2048 où Kronos s'arrêtait) : 2999 carrés de 2 points, puis un
  // carré sur la sonde ; la commande de fin est lue (CEF = 1) et le carré est tracé
  bm_ref("VDP1 4.6");
  carre(RVB(0, 0, 0));
  n_cmd = 0;
  decoupe_systeme(319, 223);
  decoupe_utilisateur(0, 0, 319, 223);
  coordonnees_locales(0, 0);
  saut_loin();
  for (i = 0; i < 2999; i++) {
    int x = 10 + (i % 150) * 2, y = 150 + (i / 150) * 2;
    rectangle(ECD | SPD, RVB(i & 31, 4, 4), x, y, x + 1, y + 1);
  }
  rectangle(ECD | SPD, RVB(7, 21, 3), 90, 90, 110, 110);
  commande(FIN);
  PTMR = 1;
  for (i = 0; i < 4000000; i++) if (EDSR & 2) break;
  bm_verifie("CEF APRES 3000 COMMANDES", 1, (u32)((EDSR >> 1) & 1));
  bm_verifie("3000 COMMANDES TRACEES", RVB(7, 21, 3), sonde());
  bm_verifie("CARRE 2999 TRACE", RVB(2998 & 31, 4, 4),
             REG16(TAMPON + ((150 + (2998 / 150) * 2) * 512 + 10 + (2998 % 150) * 2) * 2));
  PTMR = 0;

  // liste qui boucle sur une commande de tracé (saut vers elle-même) : pas de commande de fin, CEF
  // reste à 0 ; le carré qui suit n'est jamais atteint
  carre(RVB(0, 0, 0));
  n_cmd = 0;
  decoupe_systeme(319, 223);
  decoupe_utilisateur(0, 0, 319, 223);
  coordonnees_locales(0, 0);
  saut_loin();
  c = rectangle(ECD | SPD, RVB(31, 31, 0), 200, 20, 201, 21);
  c[CTRL] |= 0x1000;                              // JP = 001B : saut vers CMDLINK
  c[LINK] = LISTE_LOIN / 8;
  rectangle(ECD | SPD, RVB(1, 30, 1), 90, 90, 110, 110);
  commande(FIN);
  PTMR = 1;
  attente_vblank();
  attente_vblank();
  attente_vblank();
  bm_verifie("BOUCLE DE TRACE SANS CEF", 0, (u32)((EDSR >> 1) & 1));
  bm_verifie("BOUCLE DE TRACE SANS SUITE", 1, (u32)(sonde() != RVB(1, 30, 1)));
  bm_ref("VDP1 4.8");
  a = COPR;
  bm_verifie("COPR DANS BOUCLE DE TRACE", LISTE_LOIN / 8, a);
  // un nouveau tracé (PTMR = 1, 4.3) repart du début de la VRAM : la boucle est abandonnée
  bm_ref("VDP1 4.3");
  carre(RVB(9, 9, 27));
  bm_verifie("TRACE APRES UNE BOUCLE", RVB(9, 9, 27), sonde());
  bm_verifie("CEF APRES UNE BOUCLE", 1, (u32)((EDSR >> 1) & 1));

  // deux tables sautées qui se renvoient l'une à l'autre : rien n'est tracé, le VDP1 ne fait que lire
  // des tables, CEF reste à 0 ; au changement de tampon BEF prend CEF, donc 0 (4.6)
  bm_ref("VDP1 4.6");
  n_cmd = 0;
  saut_loin();
  c = commande(0x5000);                           // JP = 101B : saut, table sautée
  c[LINK] = (LISTE_LOIN + 32) / 8;
  c = commande(0x5000);
  c[LINK] = LISTE_LOIN / 8;
  PTMR = 1;
  attente_vblank();
  attente_vblank();
  bm_verifie("BOUCLE DE SAUTS SANS CEF", 0, (u32)((EDSR >> 1) & 1));
  bm_ref("VDP1 4.8");
  a = COPR;
  b = (u16)(a == LISTE_LOIN / 8 || a == (LISTE_LOIN + 32) / 8);
  bm_verifie("COPR DANS BOUCLE DE SAUTS", 1, b);
  bm_ref("VDP1 4.6");
  fbcr(3);
  bm_verifie("BEF APRES BOUCLE DE SAUTS", 0, EDSR & 1);
  bm_ref("VDP1 4.3");
  carre(RVB(27, 9, 9));
  bm_verifie("TRACE APRES BOUCLE SAUTS", RVB(27, 9, 9), sonde());
  PTMR = 0;
  fbcr(3);
  fbcr(3);
  REG16(VRAM1 + LISTE_LOIN) = FIN;
  REG16(VRAM1 + LISTE_LOIN + 32) = FIN;
}

void tests_vdp1(void) {
  // Mise en place : TV normale, mode manuel avec un changement de tampon (4.2), puis le
  // tampon de tracé ne bouge plus.
  TVMR = 0;
  PTMR = 0;
  EWDR = 0;
  EWLR = 0;
  EWRR = (40 << 9) | 223;
  REG16(VRAM1) = FIN;
  attente_vblank();
  FBCR = 3;
  attente_vblank();
  attente_vblank();
  attente_vblank();

  registres();
  polygones();
  calculs();
  sprites();
  enchainement();
  limites();
  tickets();
  changement();
  listes_sans_fin();

  bm_section("VDP1 FIN DE TRACE");
  bm_ref("VDP1 4.6");
  bm_verifie("TRACES SANS CEF", 0, delais);
}
