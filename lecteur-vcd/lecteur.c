// Lecteur Video CD et Photo CD de Kronos : programme chargé par le module (module.c) depuis la ROM de la carte.
//
// Il prend toute la console : affichage par le VDP2 (texte sur NBG0, vidéo de la carte par l'écran
// externe EXBG à la place de NBG1), manette du port 1 par le SMPC, disque et carte par le bloc CD.
//   Arrêt : liste des pistes vidéo (haut et bas pour choisir, START ou A pour lire).
//   Lecture : START ou A pause et reprise, B arrêt, L/R (ou gauche/droite) piste précédente/suivante,
//             C affiche ou cache les informations. Les pistes s'enchaînent jusqu'à la dernière.
// Norme Video CD 2.0 : INFO.VCD au FAD 300, ENTRIES.VCD au FAD 301 ; pistes 2 et suivantes : MPEG-1
// système en secteurs mode 2 forme 2 (sous-mode vidéo 62H, son 64H).
// Commandes de la carte : guide Sega « CD communication interface (MPEG part) » ; mêmes réglages que la
// démonstration tests/mpeg/rom/mpeg.c, vérifiée sur la carte émulée.
#include "socle.h"

u16 rep[4];

void *memset(void *d, int c, unsigned n) { u8 *p = d; while (n--) *p++ = (u8)c; return d; }
void *memcpy(void *d, const void *s, unsigned n) { u8 *p = d; const u8 *q = s; while (n--) *p++ = *q++; return d; }

// ---------------------------------------------------------------- VDP2 : texte et écran externe
#define VDP2 0x25F80000
#define VDP2_VRAM 0x25E00000
#define VDP2_CRAM 0x25F00000
#define TVSTAT REG16(VDP2 + 0x04)
#define COLONNES 44
#define LIGNES 30

static void v2w(unsigned r, u16 v) { REG16(VDP2 + r) = v; }

static void attente_vblank(void) {
  while (TVSTAT & 8) {}
  while (!(TVSTAT & 8)) {}
}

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

// Palettes du texte : 0 blanc, 1 vert, 2 gris, 3 jaune ; couleur 2 de chaque palette = ombre noire.
#define BLANC 0
#define VERT 1
#define GRIS 2
#define JAUNE 3

static void affichage(void) {
  u32 i, c, l, x;
  v2w(0x00, 0);
  for (i = 0x0E; i < 0x120; i += 2) v2w(i, 0);
  v2w(0x0E, 0x0300);                  // RAMCTL : CRAM mode 0, VRAM A et B coupées en deux
  v2w(0x10, 0x04FF);                  // CYCA0 : nom de motif NBG0, motif NBG0
  v2w(0x12, 0xFFFF);
  for (i = 0x14; i < 0x20; i += 2) v2w(i, 0xFFFF);
  v2w(0x30, 0x8000);                  // PNCN0 : nom de motif sur un mot
  v2w(0x40, 0x0202);                  // plans de NBG0 en VRAM 0x4000
  v2w(0x42, 0x0202);
  v2w(0x78, 1);
  v2w(0x7C, 1);
  v2w(0x88, 1);
  v2w(0x8C, 1);
  v2w(0xAC, 0x0003);                  // couleur de fond en fin de VRAM : noir
  v2w(0xAE, 0xFFFF);
  v2w(0xF8, 0x0507);                  // NBG0 (texte) en priorité 7, NBG1 (écran externe) en 5
  for (i = 0; i < 0x8000; i += 2) REG16(VDP2_VRAM + i) = 0;
  REG16(VDP2_VRAM + 0x7FFFE) = 0;
  // motifs 8x8 en 16 couleurs : le caractère en couleur 1, son ombre (un point à droite et en bas) en 2
  for (c = 0; c < 64; c++)
    for (l = 0; l < 8; l++) {
      u32 v = 0;
      for (x = 0; x < 8; x++) {
        u32 p = l < 7 && x < 5 && (police[c][l] & (0x10 >> x));
        u32 o = l > 0 && x > 0 && x < 6 && (police[c][l - 1] & (0x10 >> (x - 1)));
        if (p) v |= 1u << (28 - 4 * x);
        else if (o) v |= 2u << (28 - 4 * x);
      }
      REG32(VDP2_VRAM + (0x20 + c) * 32 + l * 4) = v;
    }
  for (i = 0; i < 0x800; i += 2) REG16(VDP2_CRAM + i) = 0;
  REG16(VDP2_CRAM + 0x02) = 0x7FFF;   // blanc
  REG16(VDP2_CRAM + 0x22) = 0x03E0;   // vert
  REG16(VDP2_CRAM + 0x42) = 0x56B5;   // gris
  REG16(VDP2_CRAM + 0x62) = 0x03FF;   // jaune
  for (i = 0; i < 4; i++) REG16(VDP2_CRAM + i * 0x20 + 4) = 0x8000;   // ombre noire (bit 15 : opaque)
  v2w(0x02, 0x0001);                  // EXTEN : écran externe (carte MPEG) à la place de NBG1
  v2w(0x20, 0x0003);                  // BGON : NBG0 et NBG1
  v2w(0x00, 0x8011);                  // TVMD : affichage, 352 x 240
}

static void ecrit(int col, int lig, int pal, const char *t) {
  volatile u16 *p = (volatile u16 *)(VDP2_VRAM + 0x4000 + (lig * 64 + col) * 2);
  while (*t && col++ < COLONNES) {
    char c = *t++;
    if (c >= 'a' && c <= 'z') c -= 32;
    if (c < 0x20 || c > 0x5F) c = '?';
    *p++ = (u16)((pal << 12) | c);
  }
}

static void efface_ligne(int lig) {
  int i;
  for (i = 0; i < 64; i++) REG16(VDP2_VRAM + 0x4000 + (lig * 64 + i) * 2) = 0;
}

static void efface_tout(void) {
  int l;
  for (l = 0; l < LIGNES; l++) efface_ligne(l);
}

// nombre sur n chiffres décimaux
static void num(char *d, u32 v, int n) {
  while (n--) { d[n] = (char)('0' + v % 10); v /= 10; }
}

// ---------------------------------------------------------------- manette (port 1)
#define SMPC(r) REG8(0x20100000 + (r))
#define B_DROITE 0x8000
#define B_GAUCHE 0x4000
#define B_BAS    0x2000
#define B_HAUT   0x1000
#define B_START  0x0800
#define B_A      0x0400
#define B_C      0x0200
#define B_B      0x0100
#define B_R      0x0080
#define B_X      0x0040
#define B_Y      0x0020
#define B_Z      0x0010
#define B_L      0x0008

// INTBACK des périphériques (SMPC, manuel ST-169 chapitre 3), premier paquet seulement ; rend les
// boutons enfoncés de la première manette numérique ou analogique du port 1 (1 = enfoncé).
static u16 manette(void) {
  u32 t;
  u16 b = 0;
  for (t = 0; t < 400000 && (SMPC(0x63) & 1); t++) {}
  REG32(0x25FE00A4) = ~0x80u;
  SMPC(0x01) = 0x00; SMPC(0x03) = 0x08; SMPC(0x05) = 0xF0;
  SMPC(0x63) = 1; SMPC(0x1F) = 0x10;
  for (t = 0; t < 400000 && !(REG32(0x25FE00A4) & 0x80); t++) {}
  if (REG32(0x25FE00A4) & 0x80) {
    u8 st = SMPC(0x21), id = SMPC(0x23);
    REG32(0x25FE00A4) = ~0x80u;
    if (st == 0xF1 && ((id >> 4) == 0 || (id >> 4) == 1) && (id & 15) >= 2)
      b = (u16)~((SMPC(0x25) << 8) | SMPC(0x27));
    if (SMPC(0x61) & 0x20) SMPC(0x01) = 0x40;   // données restantes : arrêt
  }
  for (t = 0; t < 400000 && (SMPC(0x63) & 1); t++) {}
  return b;
}

// ---------------------------------------------------------------- disque
static u32 toc[102];
static u32 premiere, derniere;     // pistes
static u32 secteur[512];
static char album[17];

static u32 piste_fad(u32 t) { return toc[t - 1] & 0xFFFFFF; }
static u32 piste_fin(u32 t) { return t < derniere ? piste_fad(t + 1) : (toc[101] & 0xFFFFFF); }

static int lit_toc(void) {
  u32 i, t;
  commande(0x0200, 0, 0, 0);
  for (t = 0; t < 4000000; t++) if (HIRQ & DRDY) break;
  if (t >= 4000000) return 0;
  for (i = 0; i < 102; i++) toc[i] = ((u32)DONNEE16 << 16) | DONNEE16;
  commande(0x0600, 0, 0, 0);
  premiere = (toc[99] >> 16) & 0xFF;
  derniere = (toc[100] >> 16) & 0xFF;
  return premiere >= 1 && derniere >= premiere && derniere <= 99;
}

static int lit_secteurs(u32 fad, u32 n, u32 *dst);

static int lit_secteur(u32 fad) {
  u32 i;
  commande(0x48FC, 0, 0, 0);
  commande(0x3000, 0, 0x0000, 0);
  commande(0x4603, 0x00FF, 0x0000, 0);
  commande(0x6000, 0, 0, 0);
  commande((u16)(0x1080 | ((fad >> 16) & 0x7F)), (u16)fad, 0x0080, 0x0001);
  for (i = 0; i < 600; i++) {
    commande(0x5100, 0, 0x0000, 0);
    if (rep[3] >= 1) break;
    attente_vblank();
  }
  if (i >= 600) return 0;
  return prend_secteurs(0, 1, secteur);
}

// ---------------------------------------------------------------- carte MPEG
static void carte_prete(void) {
  commande(0x9300, 0x0001, 0, 0);               // carte remise à zéro (décodeurs arrêtés)
  attend_hirq(MPED, 4000000);
  commande(0x92FF, 0xFFFF, 0, 0);
  commande(0x9100, 0, 0, 0);
  commande(0x9400, 0x0000, 0x0100, 0);          // film, décodage au VSYNC, sortie vers le VDP2
  // fenêtres (A1H) : image entière, rapport 1, affichée en 352 x 240 (réglages du lecteur d'origine)
  commande(0xA100, 0x0001, 0x0010, 0);
  commande(0xA101, 0x0001, 1, 1);
  commande(0xA102, 0x0001, 0, 0);
  commande(0xA103, 0x0001, 352, 240);
  commande(0xA200, 0x8000, 0, 0);               // bord noir
  commande(0x9604, 0x0001, 0, 0x0001);          // son ouvert, pause et gel levés
  commande(0x9500, 0x0000, 0, 0x00FF);          // lecture synchronisée, transferts automatiques
  commande(0x9D00, 0x0000, 0x0000, 0x0000);     // flux : tout
}

// Bloc CD : secteurs vidéo (sous-mode bit 1) vers la partition 0, son (bit 2) vers la partition 1.
static void filtres(void) {
  commande(0x48FC, 0, 0, 0);
  commande(0x3000, 0, 0x0000, 0);
  commande(0x4200, 0x0200, 0x0000, 0x0200);
  commande(0x4404, 0, 0x0000, 0);
  commande(0x4603, 0x0001, 0x0000, 0);
  commande(0x4200, 0x0400, 0x0100, 0x0400);
  commande(0x4404, 0, 0x0100, 0);
  commande(0x4603, 0x01FF, 0x0100, 0);
}

// ---------------------------------------------------------------- lecture d'un élément
// Élément joué : piste entière, point d'entrée jusqu'à la fin de sa piste, ou élément de segment
// (images fixes, menus). Une seule lecture à la fois : le disque, les filtres et la carte sont remis
// en place à chaque élément.
static u32 vu_transfert;       // la vidéo de l'élément a démarré (état de transfert atteint)
static u32 temps;              // secondes écoulées dans l'élément (code temporel du GOP)
static u32 image_sig, image_fixe;   // image affichée (98H) et images depuis son dernier changement
static int en_pause;
static u32 decalage;            // secondes du début de la piste au départ de la lecture
static u32 t0, t0_vu;          // premier code temporel vu : le temps affiché part de là

static void arret_disque(void) {
  commande(0x11FF, 0xFFFF, 0, 0);               // Seek : pause de la tête
  commande(0x9300, 0x0001, 0, 0);               // décodeurs arrêtés
  attend_hirq(MPED, 4000000);
  commande(0x48FC, 0, 0, 0);
}

static void joue(u32 d, u32 n) {
  arret_disque();
  carte_prete();
  filtres();
  // connexions (9AH) : son sur la partition 1, vidéo sur la partition 0 ; fin au bit EOR ou au code de
  // fin du système, secteurs effacés une fois pris, tampons vidés au départ
  commande(0x9A07, 0x0001, 0x0027, 0x0000);
  commande(0xA000, 0x0100, 0, 0);               // affichage de la carte allumé
  commande((u16)(0x1080 | ((d >> 16) & 0x7F)), (u16)d, (u16)(0x0080 | ((n >> 16) & 0x7F)), (u16)n);
  vu_transfert = 0;
  image_fixe = 0;
  temps = 0;
  t0_vu = 0;
  decalage = 0;
  en_pause = 0;
}

static void pause(int p) {
  commande(0x9680, p ? 0x0000 : 0x0001, 0, 0xFFFF);   // pause tenue (0) ou levée (1)
  en_pause = p;
}

// À chaque image pendant une lecture : rend 1 quand l'élément est fini.
static int suit_lecture(void) {
  // état de la vidéo (90H, octet bas de CR1, bits 0 à 2) : 4 transfert, retour à l'arrêt (1) à la fin
  commande(0x9000, 0, 0, 0);
  if ((rep[0] & 7) >= 4) vu_transfert = 1;
  if (vu_transfert && (rep[0] & 7) == 1) return 1;
  // code temporel du dernier GOP (98H) : CR3 heures (bits 8-12) et minutes, CR4 secondes (bits 8-13)
  commande(0x9800, 0, 0, 0);
  // les codes temporels ne repartent pas toujours de zéro à chaque piste ni à chaque point d'entrée :
  // le temps affiché compte depuis le premier vu, plus la place du départ dans la piste
  {
    u32 brut = ((rep[2] >> 8) & 31) * 3600 + (rep[2] & 63) * 60 + ((rep[3] >> 8) & 63);
    if (!t0_vu && vu_transfert) { t0 = brut; t0_vu = 1; }
    temps = decalage + ((t0_vu && brut >= t0) ? brut - t0 : 0);
  }
  // fin sans retour à l'arrêt de la carte (flux sans bit EOR ni code de fin dans les secteurs vidéo,
  // vcdimager par exemple, ou image fixe seule) : le disque a fini l'élément (PAUSE) et l'image ne
  // change plus depuis 2 s
  {
    u32 sig = ((u32)rep[0] << 16 ^ (u32)rep[1] << 8 ^ rep[3]) & 0xFFFFFF;
    if (sig != image_sig) { image_sig = sig; image_fixe = 0; }
    else if (!en_pause) image_fixe++;
  }
  if (image_fixe >= 120) {
    commande(0x0000, 0, 0, 0);
    if (((rep[0] >> 8) & 0x0F) == 1) return 1;
  }
  return 0;
}

// ---------------------------------------------------------------- Video CD : fichiers de la norme
// INFO.VCD (FAD 300) : identifiant, album, taille de PSD.VCD (octet 44), adresse du premier segment
// (48, MSF en BCD), nombre d'éléments de segment (54), contenu de chacun (56 : bit 5 = suite du
// précédent). ENTRIES.VCD (FAD 301) : nombre de points d'entrée (10), puis piste et MSF en BCD (12).
// PSD.VCD (FAD 334, LBA 184) : listes de lecture, de choix et de fin ; renvois en multiples de 8 octets.
#define PSD_MAX 32768
static u8 info[2048], entrees[2048];
static u32 psd_mots[PSD_MAX / 4];
#define psd ((u8 *)psd_mots)
static u32 psd_taille, n_entrees, n_segments, seg0;

static u32 bcd(u8 v) { return (v >> 4) * 10 + (v & 15); }
static u32 msf(const u8 *p) { return bcd(p[0]) * 4500 + bcd(p[1]) * 75 + bcd(p[2]); }
static u32 g16(const u8 *p) { return ((u32)p[0] << 8) | p[1]; }
static u32 g32(const u8 *p) { return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3]; }

static int lit_fichiers_vcd(void) {
  u32 i;
  if (!lit_secteur(300)) return 0;
  memcpy(info, secteur, 2048);
  for (i = 0; i < 16; i++) {
    char c = (char)info[10 + i];
    album[i] = (c >= 0x20 && c < 0x7F) ? c : ' ';
  }
  album[16] = 0;
  if (lit_secteur(301)) {
    memcpy(entrees, secteur, 2048);
    n_entrees = g16(entrees + 10);
    if (n_entrees > 509) n_entrees = 509;
  }
  psd_taille = g32(info + 44);
  seg0 = msf(info + 48);
  n_segments = g16(info + 54);
  if (n_segments > 1980) n_segments = 1980;
  if (psd_taille > PSD_MAX) psd_taille = PSD_MAX;
  if (psd_taille && !lit_secteurs(150 + 184, (psd_taille + 2047) / 2048, psd_mots)) psd_taille = 0;
  return 1;
}

// Position d'un élément (numéros de la norme) : 2-99 piste, 100-599 point d'entrée jusqu'à la fin de sa
// piste, 1000-2979 élément de segment (150 secteurs, et les suivants marqués « suite »).
static int element(u32 id, u32 *d, u32 *n) {
  if (id >= 2 && id <= 99) {
    if (id < premiere + 1 || id > derniere) return 0;
    *d = piste_fad(id); *n = piste_fin(id) - *d;
    return 1;
  }
  if (id >= 100 && id <= 599) {
    u32 e = id - 100, t;
    if (e >= n_entrees) return 0;
    t = bcd(entrees[12 + 4 * e]);
    if (t < premiere + 1 || t > derniere) return 0;
    *d = msf(entrees + 13 + 4 * e); *n = piste_fin(t) - *d;
    return 1;
  }
  if (id >= 1000 && id <= 2979) {
    u32 sg = id - 1000, c = 1;
    if (sg >= n_segments || !seg0) return 0;
    while (sg + c < n_segments && (info[56 + sg + c] & 0x20)) c++;
    *d = seg0 + sg * 150; *n = 150 * c;
    return 1;
  }
  return 0;
}

// temps d'attente de la norme (wtime, atime, totime) en images ; 0xFFFFFFFF : sans fin
static u32 attente_images(u32 w) {
  if (w == 255) return 0xFFFFFFFF;
  return (w <= 60 ? w : (w - 60) * 10 + 60) * 60;
}

// ---------------------------------------------------------------- lecteur
// Deux façons de lire : avec le contrôle de lecture du disque (PBC, menus du PSD) quand il y en a un,
// ou piste par piste (liste des pistes, X pour y passer, Y pour revenir aux menus).
enum { ARRET, PISTES, PBC };
static int mode = ARRET;
static u32 piste, choix;
static u32 osd;                // images restantes d'affichage des informations (0 : caché)

// état du PBC
enum { P_JOUE, P_ATTENTE };
static u32 liste;              // début de la liste courante dans psd[]
static int phase;
static u32 p_item;             // liste de lecture : élément suivant
static u32 p_boucle;           // liste de choix : lectures restantes de l'élément (0 : sans fin)
static u32 p_compte;           // attente : images restantes
static u32 p_choix;            // liste de choix : numéro choisi

static void ecran_arret(void) {
  u32 t, l = 4;
  char ligne[COLONNES + 1];
  efface_tout();
  ecrit(2, 1, JAUNE, "KRONOS VIDEO CD");
  ecrit(19, 1, BLANC, album);
  for (t = premiere + 1; t <= derniere && l < 24; t++, l++) {
    u32 s = (piste_fin(t) - piste_fad(t)) / 75;
    memset(ligne, ' ', sizeof(ligne));
    memcpy(ligne, "PISTE ", 6);
    num(ligne + 6, t - premiere, 2);   // numérotation du Video CD : piste 2 du disque = 1
    num(ligne + 12, s / 60, 2);
    ligne[14] = ':';
    num(ligne + 15, s % 60, 2);
    ligne[17] = 0;
    ecrit(4, (int)l, t == choix ? JAUNE : BLANC, ligne);
    if (t == choix) ecrit(2, (int)l, JAUNE, ">");
  }
  ecrit(2, 26, GRIS, "HAUT/BAS CHOIX   START LECTURE");
  if (psd_taille) ecrit(2, 27, GRIS, "Y MENUS DU DISQUE");
}

static void arreter(void) {
  arret_disque();
  commande(0xA000, 0x0000, 0, 0);               // affichage de la carte éteint
  mode = ARRET;
  if (choix < premiere + 1 || choix > derniere) choix = premiere + 1;
  ecran_arret();
}

static u32 debut;               // FAD de départ de la lecture en cours (piste ou chapitre)

static void lit_depuis(u32 t, u32 d) {
  joue(d, piste_fin(t) - d);
  decalage = (d - piste_fad(t)) / 75;
  piste = t;
  debut = d;
  mode = PISTES;
  osd = 240;
  efface_tout();
}

static void lit_piste(u32 t) { lit_depuis(t, piste_fad(t)); }

// Chapitres : points d'entrée (ENTRIES.VCD) de la piste en cours ; le premier est le début de la piste.
static u32 entree_fad(u32 e) { return msf(entrees + 13 + 4 * e); }
static u32 entree_piste(u32 e) { return bcd(entrees[12 + 4 * e]); }
// position approchée dans la piste : code temporel du GOP (75 secteurs par seconde sur un Video CD)
static u32 position(void) {
  u32 p = piste_fad(piste) + temps * 75;
  return p < debut ? debut : p;
}
static u32 chapitre(u32 *n) {   // numéro (1...) du chapitre en cours, et nombre de chapitres de la piste
  u32 e, c = 0, k = 0, pos = position();
  for (e = 0; e < n_entrees; e++) {
    if (entree_piste(e) != piste) continue;
    k++;
    if (entree_fad(e) <= pos + 37) c = k;
  }
  if (n) *n = k;
  return c ? c : 1;
}
// chapitre suivant (sens 1) ou précédent (sens -1) ; rend 0 s'il n'y en a pas dans la piste
static int saute(int sens) {
  u32 e, pos = position(), cible = 0, trouve = 0;
  for (e = 0; e < n_entrees; e++) {
    u32 f = entree_fad(e);
    if (entree_piste(e) != piste) continue;
    if (sens > 0 && f > pos + 75 && (!trouve || f < cible)) { cible = f; trouve = 1; }
    // précédent : début du chapitre en cours après 3 s, sinon le chapitre d'avant
    if (sens < 0 && f + 225 <= pos && (!trouve || f > cible)) { cible = f; trouve = 1; }
  }
  if (!trouve) return 0;
  lit_depuis(piste, cible);
  return 1;
}

static void ligne_temps(char *l, const char *quoi) {
  memset(l, ' ', COLONNES);
  memcpy(l, quoi, 8);
  num(l + 13, temps / 60, 2);
  l[15] = ':';
  num(l + 16, temps % 60, 2);
  memcpy(l + 21, en_pause ? "PAUSE  " : "LECTURE", 7);
  l[28] = 0;
}

static void ecran_pistes(void) {
  char l[COLONNES + 1], q[9] = "PISTE   ";
  u32 nc, c = chapitre(&nc);
  num(q + 6, piste - premiere, 2);
  ligne_temps(l, q);
  num(l + 9, derniere - premiere, 2);
  l[8] = '/';
  if (nc > 1) {   // chapitres : « CHAP 03/09 » après l'état
    l[28] = ' ';
    memcpy(l + 29, "CHAP   /  ", 10);
    num(l + 34, c, 2);
    num(l + 37, nc, 2);
    l[39] = 0;
  }
  efface_ligne(26);
  efface_ligne(27);
  if (!osd && !en_pause) return;
  ecrit(2, 26, BLANC, l);
  ecrit(2, 27, GRIS, nc > 1 ? "START PAUSE  B ARRET  L/R CHAPITRE" : "START PAUSE  B ARRET  L/R PISTE");
}

// --- PBC
static u32 ofs(u32 o) { return g16(psd + liste + o); }   // renvoi d'une liste (multiple de 8 octets)
static int est_choix(void);
// renvois : liste de lecture (10H) précédente 4, suivante 6, retour 8 ; liste de choix (18H, 1AH)
// précédente 6, suivante 8, retour 10, défaut 12, délai 14
static u32 o_prec(void) { return ofs(est_choix() ? 6 : 4); }
static u32 o_suiv(void) { return ofs(est_choix() ? 8 : 6); }
static u32 o_retour(void) { return ofs(est_choix() ? 10 : 8); }

static void pbc_fin(void) {
  choix = premiere + 1;
  arreter();
}

static void pbc_element(u32 id) {
  u32 d, n;
  if (element(id, &d, &n)) { joue(d, n); phase = P_JOUE; }
  else { arret_disque(); phase = P_ATTENTE; p_compte = 0; }
}

static void pbc_liste_suivante(void);

// Entre dans la liste à l'offset o (unités de 8 octets) ; 0xFFFF : renvoi absent
static void pbc_va(u32 o) {
  u32 t;
  if (o == 0xFFFF) return;
  if (o * 8 + 8 > psd_taille) { pbc_fin(); return; }
  liste = o * 8;
  t = psd[liste];
  mode = PBC;
  osd = 240;
  efface_tout();
  if (t == 0x10) { p_item = 0; pbc_liste_suivante(); }            // liste de lecture
  else if (t == 0x18 || t == 0x1A) {                               // liste de choix
    p_boucle = psd[liste + 17] & 0x7F;
    p_choix = psd[liste + 3];
    pbc_element(g16(psd + liste + 18));
    if (phase == P_ATTENTE) p_compte = attente_images(psd[liste + 16]);
  } else pbc_fin();                                                // fin (1FH), commandes (20H)
}

// liste de lecture : élément suivant, ou attente puis liste suivante
static void pbc_liste_suivante(void) {
  u32 noi = psd[liste + 1];
  while (p_item < noi) {
    u32 d, n, id = g16(psd + liste + 14 + 2 * p_item++);
    if (element(id, &d, &n)) { joue(d, n); phase = P_JOUE; return; }
  }
  phase = P_ATTENTE;
  p_compte = attente_images(psd[liste + 12]);
}

static int est_choix(void) { return psd[liste] == 0x18 || psd[liste] == 0x1A; }

// fin de l'élément joué ou de l'attente
static void pbc_avance(void) {
  if (!est_choix()) {
    if (phase == P_JOUE) { pbc_liste_suivante(); return; }
    if (o_suiv() != 0xFFFF) pbc_va(o_suiv()); else pbc_fin();      // suivante
    return;
  }
  if (phase == P_JOUE) {
    if (p_boucle != 1) {                                           // encore une lecture (0 : sans fin)
      if (p_boucle) p_boucle--;
      pbc_element(g16(psd + liste + 18));
      return;
    }
    phase = P_ATTENTE;
    p_compte = attente_images(psd[liste + 16]);
    return;
  }
  if (ofs(14) != 0xFFFF) pbc_va(ofs(14));                          // délai écoulé
  else p_compte = 0xFFFFFFFF;
}

static void ecran_pbc(int cache) {
  char l[COLONNES + 1];
  efface_ligne(25);
  efface_ligne(26);
  efface_ligne(27);
  efface_ligne(28);
  if (cache) return;
  if (est_choix()) {
    u32 bsn = psd[liste + 3], nos = psd[liste + 2];
    memset(l, ' ', sizeof(l));
    memcpy(l, "MENU   CHOIX <  >", 17);
    num(l + 14, p_choix, 2);
    if (nos) { l[19] = '('; num(l + 20, bsn, 2); l[22] = '-'; num(l + 23, bsn + nos - 1, 2); l[25] = ')'; }
    l[26] = 0;
    ecrit(2, 25, JAUNE, l);
    ecrit(2, 26, GRIS, "HAUT/BAS CHOIX  A VALIDER  START DEFAUT");
    ecrit(2, 27, GRIS, "B RETOUR  L/R PRECEDENT/SUIVANT");
    ecrit(2, 28, GRIS, "X LISTE DES PISTES");
    return;
  }
  if (!osd && !en_pause) return;
  ligne_temps(l, "LECTURE ");
  memcpy(l, "        ", 8);
  ecrit(2, 26, BLANC, l);
  ecrit(2, 27, GRIS, "START PAUSE  B RETOUR  L/R PRECEDENT/SUIVANT");
  ecrit(2, 28, GRIS, "X LISTE DES PISTES");
}

static void pbc_touches(u16 nouveau) {
  if (est_choix()) {
    u32 bsn = psd[liste + 3], nos = psd[liste + 2];
    if ((nouveau & B_HAUT) && p_choix + 1 < bsn + nos) p_choix++;
    if ((nouveau & B_BAS) && p_choix > bsn) p_choix--;
    if ((nouveau & B_A) && nos && p_choix >= bsn && p_choix < bsn + nos) { pbc_va(g16(psd + liste + 20 + 2 * (p_choix - bsn))); return; }
    if (nouveau & B_START) {                                       // choix par défaut
      u32 o = ofs(12);
      if (o >= 0xFFFD && nos && p_choix >= bsn) o = g16(psd + liste + 20 + 2 * (p_choix - bsn));
      pbc_va(o);
      return;
    }
    if (nouveau & B_B) { pbc_va(o_retour()); return; }
    if (nouveau & B_L) { pbc_va(o_prec()); return; }
    if (nouveau & B_R) { pbc_va(o_suiv()); return; }
    return;
  }
  if ((nouveau & (B_START | B_A)) && phase == P_JOUE) pause(!en_pause);
  if (nouveau & B_B) { pbc_va(o_retour()); return; }
  if (nouveau & (B_L | B_GAUCHE)) { pbc_va(o_prec()); return; }
  if (nouveau & (B_R | B_DROITE)) { pbc_va(o_suiv()); return; }
}

// ---------------------------------------------------------------- Photo CD
// Disque Photo CD : signature « PPPPHHHHOOOOTTTTOOOO____CCCCDDDD » à l'octet 64 du secteur 0 (FAD 150),
// images dans /PHOTO_CD/IMAGES/IMGnnnn.PCD (ISO 9660). Dans chaque fichier : attribut de rotation à
// l'octet E02H (2 bits), image Base/4 (384 x 256) au secteur 23, en PhotoYCC : pour chaque paire de
// lignes, deux lignes de luminance puis une ligne de chaque chrominance (demi-largeur).
// Affichage : NBG1 en image point par point 512 x 256, 32 768 couleurs, en VRAM 40000H (banques B0, B1).
#define MAX_PHOTOS 999
#define BASE4 (384 * 256 * 3 / 2)
static u32 photos[MAX_PHOTOS];     // FAD du début de chaque fichier
static u32 n_photos;
static u32 ycc[(BASE4 + 2047) / 2048 * 512];

// Lit n secteurs de 2048 octets depuis fad dans dst (par lots, au fil de leur arrivée).
static int lit_secteurs(u32 fad, u32 n, u32 *dst) {
  u32 fait = 0, attente = 0;
  commande(0x48FC, 0, 0, 0);
  commande(0x3000, 0, 0x0000, 0);
  commande(0x4603, 0x00FF, 0x0000, 0);
  commande(0x6000, 0, 0, 0);
  commande((u16)(0x1080 | ((fad >> 16) & 0x7F)), (u16)fad, (u16)(0x0080 | ((n >> 16) & 0x7F)), (u16)n);
  while (fait < n) {
    u32 k;
    commande(0x5100, 0, 0x0000, 0);
    k = rep[3];
    if (k > n - fait) k = n - fait;
    if (!k) { if (++attente > 600) return 0; attente_vblank(); continue; }
    attente = 0;
    if (!prend_secteurs(0, k, dst)) return 0;
    dst += k * 512;
    fait += k;
  }
  return 1;
}

// Entrée de répertoire ISO 9660 nommée nom (sans « ;1 ») dans le répertoire (étendue, taille) ;
// rend l'étendue (LBA) ou 0. Les images IMG*.PCD sont rangées dans photos[] quand avec_images.
static u32 cherche(u32 lba, u32 taille, const char *nom, int avec_images, u32 *taille_trouvee) {
  u32 s, o, trouve = 0;
  for (s = 0; s < (taille + 2047) / 2048 && s < 16; s++) {
    const u8 *d = (const u8 *)secteur;
    if (!lit_secteur(150 + lba + s)) return 0;
    for (o = 0; o < 2048 && d[o]; o += d[o]) {
      const u8 *e = d + o;
      u32 ext = e[2] | (e[3] << 8) | (e[4] << 16) | ((u32)e[5] << 24), nl = e[32], k;
      const char *n = (const char *)e + 33;
      for (k = 0; nom[k] && k < nl && n[k] == nom[k]; k++) {}
      if (nom[k] == 0 && (k == nl || n[k] == ';')) {
        trouve = ext;
        if (taille_trouvee) *taille_trouvee = e[10] | (e[11] << 8) | (e[12] << 16) | ((u32)e[13] << 24);
      }
      if (avec_images && nl >= 7 && n[0] == 'I' && n[1] == 'M' && n[2] == 'G' && n_photos < MAX_PHOTOS)
        photos[n_photos++] = 150 + ext;
    }
  }
  return trouve;
}

static int photocd_lit_liste(void) {
  const u8 *d = (const u8 *)secteur;
  u32 racine, taille, pcd, img, t_pcd = 2048, t_img = 2048;
  if (!lit_secteur(150 + 16)) return 0;                     // descripteur de volume
  racine = d[156 + 2] | (d[156 + 3] << 8) | (d[156 + 4] << 16);
  taille = d[156 + 10] | (d[156 + 11] << 8) | (d[156 + 12] << 16);
  pcd = cherche(racine, taille, "PHOTO_CD", 0, &t_pcd);
  if (!pcd) return 0;
  img = cherche(pcd, t_pcd, "IMAGES", 0, &t_img);
  if (!img) return 0;
  n_photos = 0;
  cherche(img, t_img, "", 1, 0);
  return n_photos > 0;
}

static void affichage_photo(void) {
  u32 i;
  v2w(0x02, 0x0000);                  // EXTEN : pas d'écran externe
  v2w(0x28, 0x3200);                  // CHCTLA : NBG1 en image point par point, 512 x 256, 32 768 couleurs
  v2w(0x3C, 0x0020);                  // MPOFN : image de NBG1 en VRAM 40000H
  v2w(0x18, 0x5555); v2w(0x1A, 0xFFFF);   // CYCB0, CYCB1 : quatre accès de NBG1 par banque
  v2w(0x1C, 0x5555); v2w(0x1E, 0xFFFF);
  v2w(0xAC, 0x0001);                  // couleur de fond déplacée en 3FFFEH (fin de la banque A1)
  v2w(0xAE, 0xFFFF);
  REG16(VDP2_VRAM + 0x3FFFE) = 0;
  for (i = 0; i < 512 * 256; i++) REG16(VDP2_VRAM + 0x40000 + i * 2) = 0;
}

static u16 ycc_rvb(int Y, int c1, int c2) {
  // PhotoYCC vers RVB (Kodak) : L = 1,3584 Y ; C1 = 2,2179 (c1 - 156) ; C2 = 1,8215 (c2 - 137) ;
  // R = L + C2, V = L - 0,194 C1 - 0,509 C2, B = L + C1 ; en entiers sur 256
  int L = Y * 348, a = c1 - 156, b = c2 - 137;
  int r = (L + 466 * b) >> 8, g = (L - 110 * a - 237 * b) >> 8, bl = (L + 568 * a) >> 8;
  r = r < 0 ? 0 : (r > 255 ? 255 : r);
  g = g < 0 ? 0 : (g > 255 ? 255 : g);
  bl = bl < 0 ? 0 : (bl > 255 ? 255 : bl);
  return (u16)(0x8000 | ((bl >> 3) << 10) | ((g >> 3) << 5) | (r >> 3));
}

// Point (x, y) de l'image Base/4 (384 x 256)
static u16 ycc_point(u32 x, u32 y) {
  const u8 *d = (const u8 *)ycc + (y >> 1) * 384 * 3;
  return ycc_rvb(d[(y & 1) * 384 + x], d[768 + (x >> 1)], d[768 + 192 + (x >> 1)]);
}

// Image n : Base/4 réduite pour tenir en 352 x 240 (paysage : 352 x 234 ; portrait : 160 x 240)
static int montre_photo(u32 n) {
  u32 x, y, rot, w, h;
  volatile u16 *bm = (volatile u16 *)(VDP2_VRAM + 0x40000);
  if (!lit_secteurs(photos[n] + 1, 1, (u32 *)secteur)) return 0;
  rot = ((const u8 *)secteur)[0x602] & 3;
  if (!lit_secteurs(photos[n] + 23, (BASE4 + 2047) / 2048, ycc)) return 0;
  for (y = 0; y < 256; y++) for (x = 0; x < 512; x++) bm[y * 512 + x] = 0;
  if (rot & 1) { w = 160; h = 240; } else { w = 352; h = 234; }
  for (y = 0; y < h; y++) {
    volatile u16 *l = bm + (y + (240 - h) / 2) * 512 + (352 - w) / 2;
    for (x = 0; x < w; x++) {
      u32 sx, sy;
      if (!(rot & 1)) { sx = x * 384 / w; sy = y * 256 / h; if (rot == 2) { sx = 383 - sx; sy = 255 - sy; } }
      else {
        u32 u = x * 256 / w, v = y * 384 / h;      // u : 0..255 (largeur affichée), v : 0..383
        if (rot == 1) { sx = 383 - v; sy = u; }     // quart de tour vers la gauche
        else { sx = v; sy = 255 - u; }
      }
      l[x] = ycc_point(sx, sy);
    }
  }
  return 1;
}

static void osd_photo(u32 n, int diapo, int visible) {
  char l[COLONNES + 1];
  efface_ligne(1);
  efface_ligne(27);
  efface_ligne(28);
  if (!visible) return;
  memset(l, ' ', sizeof(l));
  memcpy(l, "PHOTO ", 6);
  num(l + 6, n + 1, 3);
  l[9] = '/';
  num(l + 10, n_photos, 3);
  if (diapo) memcpy(l + 16, "DIAPORAMA", 9);
  l[25] = 0;
  ecrit(2, 27, BLANC, l);
  ecrit(2, 28, GRIS, "L/R PHOTO  START DIAPORAMA  C INFOS");
}

static void photocd(void) {
  u16 avant = 0xFFFF, b, nouveau;
  u32 n = 0, compte = 0, osd_n = 180;
  int diapo = 0, cache = 0;
  efface_tout();
  ecrit(2, 1, JAUNE, "KRONOS PHOTO CD");
  if (!photocd_lit_liste()) {
    ecrit(2, 4, BLANC, "PAS D'IMAGE");
    for (;;) attente_vblank();
  }
  affichage_photo();
  for (;;) {
    efface_ligne(27);
    ecrit(2, 27, GRIS, "CHARGEMENT");
    if (!montre_photo(n)) { ecrit(2, 27, BLANC, "IMAGE ILLISIBLE"); }
    compte = 0;
    osd_n = 180;
    osd_photo(n, diapo, !cache);
    for (;;) {
      attente_vblank();
      b = manette();
      nouveau = (u16)(b & ~avant);
      avant = b;
      if (nouveau) osd_n = 180;
      if (nouveau & (B_R | B_DROITE)) { n = (n + 1) % n_photos; break; }
      if (nouveau & (B_L | B_GAUCHE)) { n = (n + n_photos - 1) % n_photos; break; }
      if (nouveau & (B_START | B_A)) { diapo = !diapo; compte = 0; }
      if (nouveau & B_C) cache = !cache;
      if (diapo && ++compte >= 300) { n = (n + 1) % n_photos; break; }   // diaporama : 5 s par photo
      if (osd_n) osd_n--;
      osd_photo(n, diapo, !cache && (osd_n || !diapo));
    }
  }
}

void principal(void) {
  u16 avant = 0xFFFF, b, nouveau;
  u32 i;
  REG32(0x25FE00A0) = 0xFFFFFFFF;               // SCU : interruptions masquées (attente active)
  REG16(0x25C00000) = 0x8000;                   // VDP1 : liste de commandes vide (fin)
  affichage();
  ecrit(2, 1, JAUNE, "KRONOS VIDEO CD");
  if (!lit_toc()) {
    ecrit(2, 4, BLANC, "DISQUE ILLISIBLE");
    for (;;) attente_vblank();
  }
  // Photo CD (signature du secteur 0, comme le module) ou Video CD
  if (lit_secteur(150)) {
    static const char sig[] = "PPPPHHHHOOOOTTTTOOOO____CCCCDDDD";
    const u8 *d = (const u8 *)secteur + 64;
    for (i = 0; i < 32 && d[i] == (u8)sig[i]; i++) {}
    if (i == 32) photocd();
  }
  if (!lit_fichiers_vcd()) {
    ecrit(2, 4, BLANC, "DISQUE ILLISIBLE");
    for (;;) attente_vblank();
  }
  choix = premiere + 1;
  if (choix > derniere) {
    ecrit(2, 4, BLANC, "PAS DE PISTE VIDEO");
    for (;;) attente_vblank();
  }
  // départ d'elle-même, comme un lecteur de salon : menus du disque (liste 1, au début de PSD.VCD) s'il
  // y en a, sinon première piste
  if (psd_taille) pbc_va(0); else lit_piste(choix);
  for (;;) {
    attente_vblank();
    b = manette();
    nouveau = (u16)(b & ~avant);
    avant = b;
    if (nouveau) osd = 240;
    if (nouveau & B_C) osd = osd ? 0 : 0x7FFFFFFF;
    if (mode == ARRET) {
      if (nouveau & (B_HAUT | B_GAUCHE | B_L)) { if (choix > premiere + 1) choix--; ecran_arret(); }
      if (nouveau & (B_BAS | B_DROITE | B_R)) { if (choix < derniere) choix++; ecran_arret(); }
      if (nouveau & (B_START | B_A)) lit_piste(choix);
      else if ((nouveau & B_Y) && psd_taille) pbc_va(0);
      continue;
    }
    if (mode == PBC) {
      if (nouveau & B_X) { pbc_fin(); continue; }
      pbc_touches(nouveau);
      if (mode != PBC) continue;
      if (phase == P_JOUE && suit_lecture()) pbc_avance();
      else if (phase == P_ATTENTE && p_compte != 0xFFFFFFFF && (p_compte == 0 || --p_compte == 0)) pbc_avance();
      if (mode == PBC) ecran_pbc(osd == 0 && !est_choix());
      if (osd && osd != 0x7FFFFFFF) osd--;
      continue;
    }
    // piste par piste
    if (nouveau & (B_START | B_A)) pause(!en_pause);
    if (nouveau & B_B) { choix = piste; arreter(); continue; }
    // L/R : chapitre précédent ou suivant dans la piste, sinon piste précédente ou suivante
    if (nouveau & (B_R | B_DROITE)) { if (!saute(1) && piste < derniere) lit_piste(piste + 1); }
    if (nouveau & (B_L | B_GAUCHE)) {
      if (!saute(-1)) lit_piste((position() < debut + 225 && piste > premiere + 1) ? piste - 1 : piste);
    }
    if (suit_lecture()) {
      if (piste < derniere) lit_piste(piste + 1);
      else { choix = premiere + 1; arreter(); continue; }
    }
    if (osd && osd != 0x7FFFFFFF) osd--;
    ecran_pistes();
  }
}
