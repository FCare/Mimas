// Modèle de référence de la sortie du VDP2, écrit d'après le manuel (ST-058-R2, version
// corrigée « Kronos Team Fixes » v1.0). Aucun émulateur n'a servi de modèle.
//
//   vdp2ref <état de scène> <image.ppm>
//
// L'état est celui que le programme de test range en mémoire de travail basse avant chaque
// scène « à modèle » (tests/materiel/rom/banc.h, BM_ETAT) : les registres tels qu'il les a
// écrits, la CRAM et la VRAM relues, et le contenu du tampon de sprites présenté.
// Le modèle rend l'image que le manuel annonce pour cet état, en 320 x 224.
//
// Il ne couvre qu'une partie du VDP2 ; tout réglage qu'il ne sait pas traiter le fait sortir
// avec le code 2 et le nom de ce réglage, plutôt que de rendre une image fausse.
// Code de retour : 0 image écrite, 1 erreur de fichier, 2 réglage hors du modèle.
//
// Couvert : NBG0 à NBG3 en cellules (4.2 à 4.9 : motifs 1x1 et 2x2, 16 et 256 couleurs, nom
// de motif sur 1 ou 2 mots, tailles de plan, cartes, défilement entier), transparence du
// point 0, sprites de types 0 à 7 sur tampon 16 bits (9.1), priorités (11.1), fenêtres de
// transparence W0, W1 et de sprites (8), écran de fond d'une couleur, CRAM mode 0, décalages
// d'adresse CRAM.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define L 320
#define H 224
enum { O_REGS = 4, O_CRAM = 0x200, O_TAMPON = 0x2000, O_VRAM = 0x42000, TAILLE = 0xC2000 };

static uint8_t e[TAILLE];
static unsigned reg(unsigned a) { return (e[O_REGS + a] << 8) | e[O_REGS + a + 1]; }
static unsigned vram8(unsigned a) { return e[O_VRAM + (a & 0x7FFFF)]; }
static unsigned vram16(unsigned a) { return (vram8(a) << 8) | vram8(a + 1); }
static unsigned cram(unsigned i) { i &= 0x3FF; return ((e[O_CRAM + i * 2] << 8) | e[O_CRAM + i * 2 + 1]) & 0x7FFF; }   // mode 0 : 1024 couleurs
static unsigned tampon(int x, int y) { unsigned p = O_TAMPON + (y * 512 + x) * 2; return (e[p] << 8) | e[p + 1]; }

static void hors_modele(const char *quoi) {
  fprintf(stderr, "hors du modèle : %s\n", quoi);
  exit(2);
}

// ---- fenêtres (chapitre 8) -------------------------------------------------------------
static int dans_fenetre(int n, int x, int y) {
  unsigned sx = reg(0xC0 + n * 8) & 0x3FF, sy = reg(0xC2 + n * 8) & 0x1FF, ex = reg(0xC4 + n * 8) & 0x3FF, ey = reg(0xC6 + n * 8) & 0x1FF;
  unsigned lw = (reg(0xD8 + n * 4) << 16) | reg(0xDA + n * 4);
  if (sy > ey || (unsigned)y < sy || (unsigned)y > ey) return 0;
  if (lw & 0x80000000) {
    unsigned a = ((lw & 0x7FFFE) << 1) + (unsigned)y * 4;
    sx = vram16(a) & 0x3FF;
    ex = vram16(a + 2) & 0x3FF;
  }
  sx >>= 1; ex >>= 1;                       // mode normal : le bit 0 est sans effet (table 8.1)
  return sx <= ex && (unsigned)x >= sx && (unsigned)x <= ex;
}
static int transparent_par_fenetre(unsigned r, int x, int y, int bit_sw) {
  int ou = 0, et = 1, v;
  if (r & 0x02) { v = dans_fenetre(0, x, y) ^ (r & 1); ou |= v; et &= v; }
  if (r & 0x08) { v = dans_fenetre(1, x, y) ^ ((r >> 2) & 1); ou |= v; et &= v; }
  if (r & 0x20) { v = bit_sw ^ ((r >> 4) & 1); ou |= v; et &= v; }
  return (r & 0x80) ? et : ou;
}

// ---- plans NBG en cellules (chapitre 4) ------------------------------------------------
struct point { int visible; unsigned couleur; int priorite; };

static struct point nbg(int n, int x, int y) {
  static const unsigned a_pncn[4] = {0x30, 0x32, 0x34, 0x36};
  struct point p = {0, 0, 0};
  unsigned chctla = reg(0x28), chctlb = reg(0x2A), bgon = reg(0x20);
  unsigned grand, couleurs, pncn = reg(a_pncn[n]), plsz = (reg(0x3A) >> (n * 2)) & 3;
  unsigned X, Y, largeur, hauteur, plan, carte, mpof, unite, adr, mot, mot2 = 0, car, palette, hf, vf, cx, cy, point, cellule, taille_page;
  if (!(bgon & (1u << n))) return p;
  switch (n) {
    case 0: grand = chctla & 1; couleurs = (chctla >> 4) & 7; if (chctla & 2) hors_modele("NBG0 en bitmap"); break;
    case 1: grand = (chctla >> 8) & 1; couleurs = (chctla >> 12) & 3; if (chctla & 0x200) hors_modele("NBG1 en bitmap"); break;
    case 2: grand = chctlb & 1; couleurs = (chctlb >> 1) & 1; break;
    default: grand = (chctlb >> 4) & 1; couleurs = (chctlb >> 5) & 1; break;
  }
  if (couleurs > 1) hors_modele("plus de 256 couleurs");
  // défilement (4.11) : partie entière seulement
  if (n == 0) { X = reg(0x70); Y = reg(0x74); if (reg(0x72) || reg(0x76)) hors_modele("défilement fractionnaire"); }
  else if (n == 1) { X = reg(0x80); Y = reg(0x84); if (reg(0x82) || reg(0x86)) hors_modele("défilement fractionnaire"); }
  else if (n == 2) { X = reg(0x90); Y = reg(0x92); }
  else { X = reg(0x94); Y = reg(0x96); }
  X = (X & 0x7FF) + (unsigned)x;
  Y = (Y & 0x7FF) + (unsigned)y;
  // plan : 1 ou 2 pages de 512 points dans chaque sens ; carte : 2 x 2 plans (4.7, 4.8)
  largeur = (plsz & 1) ? 1024 : 512;
  hauteur = (plsz & 2) ? 1024 : 512;
  X %= largeur * 2;
  Y %= hauteur * 2;
  plan = (X >= largeur ? 1 : 0) + (Y >= hauteur ? 2 : 0);
  carte = reg(0x40 + n * 4 + (plan & 2));
  carte = (plan & 1) ? (carte >> 8) & 0x3F : carte & 0x3F;
  mpof = (reg(0x3C) >> (n * 4)) & 7;
  carte |= mpof << 6;
  // table 4.8 : adresse du plan selon la taille du nom de motif, du motif et du plan
  taille_page = (pncn & 0x8000) ? (grand ? 0x800 : 0x2000) : (grand ? 0x1000 : 0x4000);
  unite = taille_page;
  if (plsz & 1) { carte &= ~1u; }
  if (plsz & 2) { carte &= ~3u; }                // 2 x 2 pages : bits 1 et 0 ignorés (2 x 1 : bit 0)
  if (plsz == 2) hors_modele("taille de plan interdite (1 x 2)");
  adr = carte * unite;
  X %= largeur; Y %= hauteur;
  // pages rangées côte à côte puis en dessous (figure 4.13)
  adr += ((X >= 512 ? 1 : 0) + (Y >= 512 ? ((plsz & 1) ? 2 : 1) : 0)) * taille_page;
  X &= 511; Y &= 511;
  if (grand) { cx = X >> 4; cy = Y >> 4; adr += (cy * 32 + cx) * ((pncn & 0x8000) ? 2 : 4); }
  else { cx = X >> 3; cy = Y >> 3; adr += (cy * 64 + cx) * ((pncn & 0x8000) ? 2 : 4); }
  mot = vram16(adr);
  if (pncn & 0x8000) {
    // nom de motif sur un mot (4.6, figures 4.9 à 4.12) complété par PNCN
    unsigned scn = pncn & 0x1F, splt = (pncn >> 5) & 7;
    if (pncn & 0x4000) {                         // 12 bits de numéro, pas de retournement
      hf = vf = 0;
      car = grand ? (((scn & 0x10) << 10) | ((mot & 0xFFF) << 2) | (scn & 3)) : (((scn & 0x1C) << 10) | (mot & 0xFFF));
    } else {                                     // 10 bits de numéro, bits 10 et 11 : retournements
      hf = (mot >> 10) & 1;
      vf = (mot >> 11) & 1;
      car = grand ? (((scn & 0x1C) << 10) | ((mot & 0x3FF) << 2) | (scn & 3)) : ((scn << 10) | (mot & 0x3FF));
    }
    palette = couleurs ? ((mot >> 12) & 7) << 4 : (splt << 4) | (mot >> 12);
  } else {
    mot2 = vram16(adr + 2);
    vf = (mot >> 15) & 1;
    hf = (mot >> 14) & 1;
    palette = mot & 0x7F;
    car = mot2 & 0x7FFF;
  }
  // point dans le motif
  X &= grand ? 15 : 7; Y &= grand ? 15 : 7;
  if (hf) X = (grand ? 15 : 7) - X;
  if (vf) Y = (grand ? 15 : 7) - Y;
  cellule = grand ? ((Y >> 3) * 2 + (X >> 3)) : 0;   // motif 2 x 2 : quatre cellules de suite
  X &= 7; Y &= 7;
  adr = car * 0x20;
  if (couleurs) {
    point = vram8(adr + cellule * 64 + Y * 8 + X);
    if (!point && !(bgon & (0x100u << n))) return p;
    p.couleur = ((palette >> 4) << 8) | point;
  } else {
    unsigned o = vram8(adr + cellule * 32 + Y * 4 + (X >> 1));
    point = (X & 1) ? (o & 15) : (o >> 4);
    if (!point && !(bgon & (0x100u << n))) return p;
    p.couleur = (palette << 4) | point;
  }
  p.couleur += ((reg(0xE4) >> (n * 4)) & 7) << 8;   // CRAOFA
  p.priorite = (reg(n < 2 ? 0xF8 : 0xFA) >> ((n & 1) * 8)) & 7;
  p.visible = p.priorite != 0;                      // priorité 0 : non affiché (11.1)
  return p;
}

// ---- sprites (chapitre 9) --------------------------------------------------------------
static struct point sprite(int x, int y, int *bit_sw) {
  static const struct { int pr_bits, pr_dec, dc_bits; } t[8] = {{2, 14, 11}, {3, 13, 11}, {1, 14, 11}, {2, 13, 11}, {2, 13, 10}, {3, 12, 11}, {3, 12, 10}, {3, 12, 9}};
  struct point p = {0, 0, 0};
  unsigned spctl = reg(0xE0), type = spctl & 15, v = tampon(x, y), pr, dc;
  *bit_sw = 0;
  if (type > 7) hors_modele("type de sprite 8 bits");
  if (spctl & 0x20) hors_modele("sprites RVB et palette mêlés");
  if ((spctl & 0x10) && type >= 2) { *bit_sw = (v >> 15) & 1; v &= 0x7FFF; }
  else if (type >= 2 && (v & 0x8000)) hors_modele("ombre MSB");
  pr = (v >> t[type].pr_dec) & ((1u << t[type].pr_bits) - 1);
  dc = v & ((1u << t[type].dc_bits) - 1);
  if (!dc) return p;
  if (dc == ((1u << t[type].dc_bits) - 2)) hors_modele("ombre normale");
  p.couleur = dc + (((reg(0xE6) >> 4) & 7) << 8);
  p.priorite = (reg(0xF0 + (pr >> 1) * 2) >> ((pr & 1) * 8)) & 7;
  p.visible = p.priorite != 0;
  return p;
}

int main(int argc, char **argv) {
  FILE *f;
  int x, y, n;
  static uint8_t image[L * H * 3];
  if (argc < 3 || !(f = fopen(argv[1], "rb")) || fread(e, 1, TAILLE, f) != TAILLE || memcmp(e, "KBE1", 4)) {
    fprintf(stderr, "usage : vdp2ref <état de scène> <image.ppm>\n");
    return 1;
  }
  fclose(f);
  // réglages que ce modèle ne traite pas
  if ((reg(0x00) & 0x00F7) != 0) hors_modele("mode d'écran autre que 320 x 224 non entrelacé");
  if (reg(0x0E) & 0x3000) hors_modele("CRAM modes 1 ou 2");
  if (reg(0x20) & 0x0030) hors_modele("RBG0 ou RBG1");
  if (reg(0x22)) hors_modele("mosaïque");
  if (reg(0x78) != 1 || reg(0x7A) || reg(0x7C) != 1 || reg(0x7E) || reg(0x88) != 1 || reg(0x8A) || reg(0x8C) != 1 || reg(0x8E)) hors_modele("zoom");
  if (reg(0x98)) hors_modele("réduction (ZMCTL)");
  if (reg(0x9A)) hors_modele("défilement par ligne ou par colonne");
  if (reg(0xE2)) hors_modele("ombres");
  if (reg(0xE8)) hors_modele("écran de ligne");
  if (reg(0xEA)) hors_modele("priorité spéciale");
  if (reg(0xEC)) hors_modele("calcul de couleur");
  if (reg(0xD4) & 0x00FF) hors_modele("fenêtre sur RBG0");
  if (reg(0xD6)) hors_modele("fenêtres de rotation ou de calcul de couleur");
  if (reg(0x110)) hors_modele("décalage de couleur");
  if (reg(0xAC) & 0x8000) hors_modele("fond par ligne");
  for (y = 0; y < H; y++)
    for (x = 0; x < L; x++) {
      int sw;
      struct point s = sprite(x, y, &sw), meilleur = {0, 0, 0};
      unsigned c;
      if (s.visible && !transparent_par_fenetre(reg(0xD4) >> 8, x, y, sw)) meilleur = s;
      // à priorité égale : sprite, puis NBG0, NBG1, NBG2, NBG3 (table 11.1)
      for (n = 0; n < 4; n++) {
        struct point p = nbg(n, x, y);
        unsigned r = (reg(n < 2 ? 0xD0 : 0xD2) >> ((n & 1) * 8)) & 0xFF;
        if (p.visible && p.priorite > meilleur.priorite && !transparent_par_fenetre(r, x, y, sw)) meilleur = p;
      }
      if (meilleur.visible) c = cram(meilleur.couleur);
      else c = vram16((((reg(0xAC) & 7) << 16) | reg(0xAE)) << 1) & 0x7FFF;   // écran de fond (BKTA)
      image[(y * L + x) * 3] = (uint8_t)((c & 31) << 3);
      image[(y * L + x) * 3 + 1] = (uint8_t)(((c >> 5) & 31) << 3);
      image[(y * L + x) * 3 + 2] = (uint8_t)(((c >> 10) & 31) << 3);
    }
  if (!(f = fopen(argv[2], "wb"))) return 1;
  fprintf(f, "P6\n%d %d\n255\n", L, H);
  fwrite(image, 1, sizeof image, f);
  fclose(f);
  return 0;
}
