// Modèle de référence de la sortie du VDP2, écrit d'après le manuel (ST-058-R2, version
// corrigée « Kronos Team Fixes » v1.0). Aucun émulateur n'a servi de modèle.
//
//   vdp2ref <état de scène> <image.ppm>
//
// L'état est celui que le programme de test range en mémoire de travail basse avant chaque
// scène « à modèle » (tests/materiel/rom/banc.h, BM_ETAT) : les registres tels qu'il les a
// écrits, la CRAM et la VRAM relues, et le contenu du tampon de sprites présenté ; en option
// (en 130H, « KBL1 ») une liste de registres, de mots de CRAM ou de VRAM changés à une ligne.
// Le modèle rend l'image que le manuel annonce pour cet état, à la taille que fixe TVMD.
//
// Il ne couvre qu'une partie du VDP2 ; tout réglage qu'il ne sait pas traiter le fait sortir
// avec le code 2 et le nom de ce réglage, plutôt que de rendre une image fausse.
// Code de retour : 0 image écrite, 1 erreur de fichier, 2 réglage hors du modèle.
//
// Couvert : NBG0 à NBG3 en cellules (4.2 à 4.9 : motifs 1x1 et 2x2, de 16 à 16 M de couleurs, nom
// de motif sur 1 ou 2 mots, tailles de plan, cartes), défilement entier et fractionnaire,
// agrandissement et réduction de NBG0 et NBG1 (5.2), défilement et zoom par ligne, défilement
// vertical par colonne (5.3), mosaïque (4.11), transparence du
// point 0, sprites de types 0 à 7 sur tampon 16 bits (9.1), priorités (11.1), fenêtres de
// transparence W0, W1 et de sprites (8), écran de fond d'une couleur, bitmaps de NBG0 et NBG1
// (4.10), CRAM modes 0, 1 et 2 (chapitre 10), décalages d'adresse CRAM, calcul de couleur
// par rapport ou par addition, rapport pris dessus ou dessous, calcul étendu, fenêtre de
// calcul (chapitre 12), fonctions spéciales de priorité (11.2) et de calcul de couleur (12.3),
// décalage de couleur (13), ombres normale et MSB (14), RBG0 en cellules avec les paramètres
// de rotation A ou B, tables de coefficients en VRAM, modes de paramètres 0 à 3 (chapitre 6),
// RBG0 en bitmap, RBG1 (6.2), sprites de types 8 à F et RVB et palette mêlés (9.1), écran de
// couleur de ligne inséré (7.1, 11.3), fond par ligne (7.2), gradation (12.2), modes d'écran de 320,
// 352, 640 et 704 points sur 224 ou 240 lignes, non entrelacés, entrelacés simples ou en double densité (2.1, 3.1). Pour RBG0 le manuel donne les
// formules mais pas la précision des calculs intermédiaires : le modèle n'accepte que les
// paramètres dont tous les produits tombent juste sur 10 bits de fraction.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// taille de l'image : TVMD (3.1), 320 ou 352 points (normal), 640 ou 704 (haute résolution) ; 224 ou 240 lignes
static int L = 320, H = 224, haute, double_densite;
#define LMAX 704
#define HMAX 512
enum { O_REGS = 4, O_CRAM = 0x200, O_TAMPON = 0x2000, O_VRAM = 0x42000, TAILLE = 0xC2000 };

static uint8_t e[TAILLE];
static unsigned reg(unsigned a) { return (e[O_REGS + a] << 8) | e[O_REGS + a + 1]; }
static unsigned vram8(unsigned a) { return e[O_VRAM + (a & 0x7FFFF)]; }
static unsigned vram16(unsigned a) { return (vram8(a) << 8) | vram8(a + 1); }
static unsigned vram32(unsigned a) { return (vram8(a) << 24) | (vram8(a + 1) << 16) | (vram8(a + 2) << 8) | vram8(a + 3); }
static unsigned rvb15(unsigned c) { return ((c & 31) << 3) | (((c >> 5) & 31) << 11) | (((c >> 10) & 31) << 19); }   // vers 24 bits, rouge en bas
// Couleur de la CRAM sur 24 bits. Mode 0 : 1024 couleurs de 15 bits ; mode 1 : 2048 de 15 bits ;
// mode 2 : 1024 de 24 bits, un mot long par couleur (chapitre 10).
static unsigned cram(unsigned i) {
  unsigned mode = (e[O_REGS + 0x0E] >> 4) & 3;
  if (mode == 2) { i &= 0x3FF; return ((e[O_CRAM + i * 4 + 1] << 16) | (e[O_CRAM + i * 4 + 2] << 8) | e[O_CRAM + i * 4 + 3]); }
  i &= mode == 1 ? 0x7FF : 0x3FF;
  return rvb15((e[O_CRAM + i * 2] << 8) | e[O_CRAM + i * 2 + 1]);
}
static unsigned tampon(int x, int y) {
  unsigned p;
  if (double_densite) {                          // tampon d'une seule trame : seul un tampon vide est modélisé
    p = O_TAMPON + ((y >> 1) * 512 + x) * 2;
    if (e[p] | e[p + 1]) { fprintf(stderr, "hors du modèle : sprites en double densité\n"); exit(2); }
    return 0;
  }
  // haute résolution : tampon de 1024 x 256 points de 8 bits (VDP1, TVM) ; le VDP1 envoie l'octet avec un octet
  // haut à FFH (cœur MiSTer, VDP1.sv, VOUTO), ce que voient les types de sprites de 16 bits
  if (haute) return 0xFF00u | e[O_TAMPON + y * 1024 + x];
  p = O_TAMPON + (y * 512 + x) * 2;
  return (e[p] << 8) | e[p + 1];
}

static void hors_modele(const char *quoi) {
  fprintf(stderr, "hors du modèle : %s\n", quoi);
  exit(2);
}

// ---- fenêtres (chapitre 8) -------------------------------------------------------------
static int dans_fenetre(int n, int x, int y) {
  // Hors de l'écran, règles du cœur MiSTer (référence prioritaire, VDP2.sv W0_HIT) : début horizontal
  // >= 360H = bord gauche ; fin >= 360H ou égale à 2ECH : fenêtre annulée sur la ligne ; début
  // vertical 1FEH ou fin >= 1FEH : aucune ligne ; fin verticale de F0H (100H en 240 lignes) à 1EDH :
  // toutes les lignes (pas en double densité).
  unsigned sx = reg(0xC0 + n * 8) & 0x3FF, sy = reg(0xC2 + n * 8) & 0x1FF, ex = reg(0xC4 + n * 8) & 0x3FF, ey = reg(0xC6 + n * 8) & 0x1FF;
  unsigned lw = (reg(0xD8 + n * 4) << 16) | reg(0xDA + n * 4), ly = (unsigned)y;
  // table 8.2 : en double densité, le bit 0 vertical serait sans effet ; le cœur MiSTer (référence prioritaire)
  // compare pourtant les coordonnées aux lignes de l'image entière, bit 0 compris
  if (!((ly >= sy && ly <= ey && sy != 0x1FE && ey < 0x1FE) ||
        (!double_densite && ey >= (((reg(0x00) >> 4) & 3) ? 0x100u : 0xF0u) && ey <= 0x1ED))) return 0;
  if (lw & 0x80000000) {
    unsigned a = ((lw & 0x7FFFE) << 1) + (unsigned)y * 4;
    sx = vram16(a) & 0x3FF;
    ex = vram16(a + 2) & 0x3FF;
  }
  if (!haute) ex &= 0x3FE;
  if (ex >= 0x360 || ex == 0x2EC) return 0;
  if (!haute) { return ((unsigned)x >= (sx >> 1) || sx >= 0x360) && (unsigned)x <= (ex >> 1); }   // mode normal : bit 0 sans effet (table 8.1)
  return ((unsigned)x >= sx || sx >= 0x360) && (unsigned)x <= ex;
}
static int transparent_par_fenetre(unsigned r, int x, int y, int bit_sw) {
  int ou = 0, et = 1, v;
  if (r & 0x02) { v = dans_fenetre(0, x, y) ^ (r & 1); ou |= v; et &= v; }
  if (r & 0x08) { v = dans_fenetre(1, x, y) ^ ((r >> 2) & 1); ou |= v; et &= v; }
  if (r & 0x20) { v = bit_sw ^ ((r >> 4) & 1); ou |= v; et &= v; }
  return (r & 0x80) ? et : ou;
}

// ---- plans NBG en cellules (chapitre 4) ------------------------------------------------
struct point { int visible; unsigned couleur; int priorite; int rvb; int cc; unsigned rapport; int ecran; int ombre_msb; unsigned point; };
// rvb : couleur directe sur 24 bits, sinon indice de CRAM ; cc : calcul de couleur demandé pour ce point ;
// ecran : 0 à 3 NBG, 5 fond, 6 sprites (bits de CCCTL, CLOFEN, SDCTL)

// Lit le point numéro `i` d'un motif ou d'un bitmap qui commence en `adr` (4.3, 4.10).
// couleurs : 0 = 16, 1 = 256, 2 = 2048, 3 = 32 768 (RVB), 4 = 16 M (RVB). palette : numéro sur 7 bits.
// Transparence (4.3 « Transparent Dots ») : en palette, point à 0 ; en RVB, bit de poids fort à 0 ;
// sans effet si la transparence de l'écran est coupée (tpon).
static void point_de(struct point *p, unsigned couleurs, unsigned adr, unsigned i, unsigned palette, unsigned tpon) {
  unsigned v;
  p->visible = 1;
  p->rvb = 0;
  p->point = 0x100;                     // 0x100 : format RVB, pas de code de point
  switch (couleurs) {
    case 0: v = vram8(adr + (i >> 1)); v = (i & 1) ? v & 15 : v >> 4; if (!v && !tpon) p->visible = 0; p->couleur = (palette << 4) | v; p->point = v & 15; break;
    case 1: v = vram8(adr + i); if (!v && !tpon) p->visible = 0; p->couleur = ((palette >> 4) << 8) | v; p->point = v & 15; break;
    case 2: v = vram16(adr + i * 2) & 0x7FF; if (!v && !tpon) p->visible = 0; p->couleur = v; p->point = v & 15; break;
    case 3: v = vram16(adr + i * 2); if (!(v & 0x8000) && !tpon) p->visible = 0; p->couleur = rvb15(v); p->rvb = 1; break;
    default: v = vram32(adr + i * 4); if (!(v & 0x80000000) && !tpon) p->visible = 0; p->couleur = v & 0xFFFFFF; p->rvb = 1; break;
  }
}

// Lit le point (X, Y) d'un plan de noms de motif : `carte` est le numéro de plan tiré des
// registres de carte (avec ses bits hauts), X et Y sont déjà ramenés dans le plan.
static void dans_plan(struct point *p, unsigned carte, unsigned plsz, unsigned X, unsigned Y, unsigned pncn, unsigned grand,
                      unsigned couleurs, unsigned tpon, unsigned *spr, unsigned *scc) {
  unsigned unite, adr, mot, mot2 = 0, car, palette, hf, vf, cx, cy, cellule, taille_page;
  // table 4.8 : adresse du plan selon la taille du nom de motif, du motif et du plan
  taille_page = (pncn & 0x8000) ? (grand ? 0x800 : 0x2000) : (grand ? 0x1000 : 0x4000);
  unite = taille_page;
  if (plsz & 1) { carte &= ~1u; }
  if (plsz & 2) { carte &= ~3u; }                // 2 x 2 pages : bits 1 et 0 ignorés (2 x 1 : bit 0)
  if (plsz == 2) hors_modele("taille de plan interdite (1 x 2)");
  adr = carte * unite;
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
    *spr = (pncn >> 9) & 1;                     // bits complémentaires de PNCN, communs à tout le plan
    *scc = (pncn >> 8) & 1;
  } else {
    mot2 = vram16(adr + 2);
    vf = (mot >> 15) & 1;
    hf = (mot >> 14) & 1;
    *spr = (mot >> 13) & 1;
    *scc = (mot >> 12) & 1;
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
  // cellules d'un motif 2 x 2 rangées de suite ; une cellule tient 64 points
  point_de(p, couleurs, adr, cellule * 64 + Y * 8 + X, palette, tpon);
}

// Fonctions spéciales (11.2, 12.3). spr et scc : bits du nom de motif (ou de BMPNA pour un bitmap).
// Mode 0 : par écran ; 1 : par motif ; 2 : par point, pour les points dont les 4 bits bas
// correspondent au code de fonction spéciale choisi par SFSEL (10.3) ; 3 (calcul de couleur
// seulement) : bit de poids fort de la couleur en CRAM.
static void speciales(struct point *p, int n, unsigned spr, unsigned scc) {
  unsigned code = (reg(0x26) >> (((reg(0x24) >> n) & 1) ? 8 : 0)) & 0xFF;
  unsigned accord = p->point < 16 && ((code >> (p->point >> 1)) & 1);
  unsigned mp = (reg(0xEA) >> (n * 2)) & 3, mc = (reg(0xEE) >> (n * 2)) & 3;
  if (mp == 3) hors_modele("mode de priorité spéciale interdit");
  if ((mp == 2 || mc == 2) && p->point >= 16) hors_modele("fonction spéciale par point sur un plan RVB");
  if (mp == 1) p->priorite = (p->priorite & 6) | (int)spr;
  if (mp == 2) p->priorite = (p->priorite & 6) | (int)(spr && accord);
  if (mc == 1) p->cc = p->cc && scc;
  if (mc == 2) p->cc = p->cc && scc && accord;
  if (mc == 3) {
    if (p->rvb || ((reg(0x0E) >> 12) & 3) == 2) hors_modele("calcul de couleur par le bit de poids fort hors palette 15 bits");
    p->cc = p->cc && ((e[O_CRAM + (p->couleur & 0x7FF) * 2] >> 7) & 1);
  }
}

static struct point nbg(int n, int x, int y) {
  static const unsigned a_pncn[4] = {0x30, 0x32, 0x34, 0x36};
  struct point p = {0, 0, 0, 0, 0, 0, 0, 0, 0};
  unsigned chctla = reg(0x28), chctlb = reg(0x2A), bgon = reg(0x20);
  unsigned bitmap = 0, bmsz = 0;
  unsigned grand, couleurs, pncn = reg(a_pncn[n]), plsz = (reg(0x3A) >> (n * 2)) & 3;
  unsigned X, Y, largeur, hauteur, plan, carte, mpof, spr = 0, scc = 0;
  if (!(bgon & (1u << n))) return p;
  switch (n) {
    case 0: grand = chctla & 1; couleurs = (chctla >> 4) & 7; bitmap = (chctla >> 1) & 1; bmsz = (chctla >> 2) & 3; break;
    case 1: grand = (chctla >> 8) & 1; couleurs = (chctla >> 12) & 3; bitmap = (chctla >> 9) & 1; bmsz = (chctla >> 10) & 3; break;
    case 2: grand = chctlb & 1; couleurs = (chctlb >> 1) & 1; break;
    default: grand = (chctlb >> 4) & 1; couleurs = (chctlb >> 5) & 1; break;
  }
  if (couleurs > 4) hors_modele("nombre de couleurs interdit");
  // mosaïque (4.11) : tous les points d'un pavé prennent la couleur de son coin haut gauche
  if (reg(0x22) & (1u << n)) {
    x -= x % (int)(((reg(0x22) >> 8) & 15) + 1);
    y -= y % (int)(((reg(0x22) >> 12) & 15) + 1);
  }
  // 5.2 : coordonnée affichée = incrément x compteur + défilement, partie fractionnaire jetée.
  // Incréments et défilements ont 8 bits de fraction ; NBG2 et NBG3 ont un incrément fixe de 1.
  if (n < 2) {
    unsigned b = n ? 0x80 : 0x70, zx = ((reg(b + 8) & 7) << 8) | (reg(b + 10) >> 8), zy = ((reg(b + 12) & 7) << 8) | (reg(b + 14) >> 8);
    unsigned zmctl = (reg(0x98) >> (n * 8)) & 3, limite = (zmctl & 2) ? 0x400 : (zmctl & 1) ? 0x200 : 0x100;
    if (zx > limite) hors_modele("réduction horizontale au-delà de ce que ZMCTL permet");
    if ((zmctl & 2) && couleurs > 0) hors_modele("réduction au quart avec plus de 16 couleurs");
    if ((zmctl & 1) && couleurs > 1) hors_modele("réduction à la moitié avec plus de 256 couleurs");
    {
      // 5.3 : table par ligne (valeurs relatives, ajoutées aux registres), lue toutes les 1, 2, 4 ou 8
      // lignes, dans l'ordre défilement X, défilement Y, incrément X ; entre deux lectures la
      // coordonnée verticale avance de l'incrément vertical. Table par colonne de 8 points pour Y.
      unsigned sc = (reg(0x9A) >> (n * 8)) & 0x3F, sx = ((reg(b) & 0x7FF) << 8) | (reg(b + 2) >> 8), sy = ((reg(b + 4) & 0x7FF) << 8) | (reg(b + 6) >> 8);
      unsigned depuis = (unsigned)y;                 // lignes écoulées depuis la dernière lecture de Y
      if (sc & 0x0E) {
        unsigned pas = 1u << ((sc >> 4) & 3), k = (unsigned)y / pas;
        unsigned t = (((reg(n ? 0xA4 : 0xA0) << 16) | reg(n ? 0xA6 : 0xA2)) & 0x7FFFE) << 1;
        t += k * 4 * (((sc >> 1) & 1) + ((sc >> 2) & 1) + ((sc >> 3) & 1));
        if (sc & 2) { sx += ((vram16(t) & 0x7FF) << 8) | (vram16(t + 2) >> 8); t += 4; }
        if (sc & 4) { sy += ((vram16(t) & 0x7FF) << 8) | (vram16(t + 2) >> 8); t += 4; depuis = (unsigned)y - k * pas; }
        if (sc & 8) {
          zx = ((vram16(t) & 7) << 8) | (vram16(t + 2) >> 8);
          if (zx > limite) hors_modele("incrément par ligne au-delà de ce que ZMCTL permet");
        }
      }
      if ((sc & 1) && !(reg(0x22) & (1u << n))) {   // la mosaïque a priorité sur le défilement par colonne
        unsigned t = (((reg(0x9C) << 16) | reg(0x9E)) & 0x7FFFE) << 1, deux = (reg(0x9A) & 0x0101) == 0x0101;
        // colonnes alignées sur les cellules du plan (cœur MiSTer, référence prioritaire) : la première entrée
        // sert à la cellule en partie visible au bord gauche, puis une entrée par cellule ; les deux plans :
        // entrées alternées
        t += (((unsigned)x + ((sx >> 8) & 7)) >> 3) * (deux ? 8 : 4) + (deux && n ? 4 : 0);
        sy += ((vram16(t) & 0x7FF) << 8) | (vram16(t + 2) >> 8);
      }
      X = (sx + zx * (unsigned)x) >> 8;
      Y = (sy + zy * depuis) >> 8;
    }
  } else {
    X = (reg(n == 2 ? 0x90 : 0x94) & 0x7FF) + (unsigned)x;
    Y = (reg(n == 2 ? 0x92 : 0x96) & 0x7FF) + (unsigned)y;
  }
  p.priorite = (reg(n < 2 ? 0xF8 : 0xFA) >> ((n & 1) * 8)) & 7;
  p.ecran = n;
  p.cc = (reg(0xEC) >> n) & 1;
  p.rapport = (reg(n < 2 ? 0x108 : 0x10A) >> ((n & 1) * 8)) & 31;
  if (bitmap) {
    // 4.10 : bitmap de 512 ou 1024 points sur 256 ou 512, par blocs de 20000H désignés par MPOFN ;
    // la palette vient de BMPNA (trois bits, par pas de 256 couleurs)
    unsigned bl = (bmsz & 2) ? 1024 : 512, bh = (bmsz & 1) ? 512 : 256, base = ((reg(0x3C) >> (n * 4)) & 7) * 0x20000;
    unsigned pal = (reg(0x2C) >> (n * 8)) & 7;
    X %= bl; Y %= bh;
    point_de(&p, couleurs, base, Y * bl + X, pal << 4, bgon & (0x100u << n));
    if (p.visible && !p.rvb) p.couleur += ((reg(0xE4) >> (n * 4)) & 7) << 8;
    if (p.visible) speciales(&p, n, (reg(0x2C) >> (n * 8 + 5)) & 1, (reg(0x2C) >> (n * 8 + 4)) & 1);
    p.visible = p.visible && p.priorite != 0;
    return p;
  }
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
  X %= largeur; Y %= hauteur;
  dans_plan(&p, carte, plsz, X, Y, pncn, grand, couleurs, bgon & (0x100u << n), &spr, &scc);
  if (!p.visible) return p;
  if (!p.rvb) p.couleur += ((reg(0xE4) >> (n * 4)) & 7) << 8;   // CRAOFA
  speciales(&p, n, spr, scc);
  p.visible = p.priorite != 0;                      // priorité 0 : non affiché (11.1)
  return p;
}

// ---- RBG0 (chapitre 6) -----------------------------------------------------------------
typedef long long fixe;   // virgule fixe, 10 bits de fraction
static fixe signe(unsigned v, int bits) { return (v & (1u << (bits - 1))) ? (fixe)v - ((fixe)1 << bits) : (fixe)v; }
static fixe p32(unsigned a, int bits_entiers) {      // mot haut : signe et partie entière ; mot bas : 10 bits de fraction en haut
  return signe(vram16(a) & ((1u << bits_entiers) - 1), bits_entiers) * 1024 + (vram16(a + 2) >> 6);
}
static fixe p16(unsigned a) { return signe(vram16(a) & 0x3FFF, 14) * 1024; }
static fixe exact(fixe v, int bits) {                // ramène un produit à 10 bits de fraction, s'il tombe juste
  if (v & (((fixe)1 << bits) - 1)) hors_modele("RBG0 : produit qui ne tombe pas juste (précision non documentée)");
  return v >> bits;
}

// Coordonnée affichée (Xi, Yi) du point d'écran (x, y) pour le jeu de paramètres `jeu` (0 : A, 1 : B),
// formules de la page 147. *msb : bit de poids fort de la donnée de coefficient lue (6.4), 0 sans table.
static void rot_coord(int jeu, int x, int y, long long *Xi, long long *Yi, int *msb) {
  unsigned t = (((((reg(0xBC) & 7) << 16) | reg(0xBE)) << 1) & 0x7FF7C) + (jeu ? 0x80 : 0);
  unsigned kt = (reg(0xB4) >> (jeu * 8)) & 0x1F;
  fixe xst, yst, zst, dxst, dyst, dx, dy, A, B, C, D, E, F, px, py, pz, cx, cy, cz, mx, my, kx, ky, xsp, ysp, xp, yp, ddx, ddy;
  // 6.x : adresse de la table = valeur du registre x 2, comme les autres tables (l'exemple du manuel :
  // 00170H ou 00130H donnent 00260H pour A et 002E0H pour B) ; le bit 7 de l'adresse choisit A ou B
  xst = p32(t, 13); yst = p32(t + 4, 13); zst = p32(t + 8, 13);
  dxst = p32(t + 0x0C, 3); dyst = p32(t + 0x10, 3); dx = p32(t + 0x14, 3); dy = p32(t + 0x18, 3);
  A = p32(t + 0x1C, 4); B = p32(t + 0x20, 4); C = p32(t + 0x24, 4); D = p32(t + 0x28, 4); E = p32(t + 0x2C, 4); F = p32(t + 0x30, 4);
  px = p16(t + 0x34); py = p16(t + 0x36); pz = p16(t + 0x38);
  cx = p16(t + 0x3C); cy = p16(t + 0x3E); cz = p16(t + 0x40);
  mx = p32(t + 0x44, 14); my = p32(t + 0x48, 14);
  kx = signe(vram16(t + 0x4C) & 0xFF, 8) * 65536 + vram16(t + 0x4E);   // 16 bits de fraction
  ky = signe(vram16(t + 0x50) & 0xFF, 8) * 65536 + vram16(t + 0x52);
  xsp = exact(A * ((xst + dxst * y) - px) + B * ((yst + dyst * y) - py) + C * (zst - pz), 10);
  ysp = exact(D * ((xst + dxst * y) - px) + E * ((yst + dyst * y) - py) + F * (zst - pz), 10);
  xp = exact(A * (px - cx) + B * (py - cy) + C * (pz - cz), 10) + cx + mx;
  yp = exact(D * (px - cx) + E * (py - cy) + F * (pz - cz), 10) + cy + my;
  ddx = exact(A * dx + B * dy, 10);
  ddy = exact(D * dx + E * dy, 10);
  *msb = 0;
  if (kt & 1) {
    // 6.4 : table de coefficients. Adresse = KAst + dKAst x V (+ dKAx x H si une banque de VRAM est
    // réservée aux coefficients : lecture par point ; sinon une lecture par ligne), partie entière
    // x 4 (deux mots) ou x 2 (un mot), plus le décalage de KTAOF.
    unsigned ramctl = reg(0x0E), par_point = 0, k, ktaof = (reg(0xB6) >> (jeu * 8)) & 7, adr, mode = (kt >> 2) & 3;
    fixe ka = (fixe)vram16(t + 0x54) * 1024 + (vram16(t + 0x56) >> 6);
    fixe dkast = signe(vram16(t + 0x58) & 0x3FF, 10) * 1024 + (vram16(t + 0x5A) >> 6), dkax = signe(vram16(t + 0x5C) & 0x3FF, 10) * 1024 + (vram16(t + 0x5E) >> 6);
    fixe v16;                                            // donnée en virgule fixe à 16 bits de fraction (modes 0 à 2)
    if (ramctl & 0x8000) hors_modele("table de coefficients en CRAM");
    if (kt & 0x10) hors_modele("couleur de ligne tirée des coefficients");
    for (k = 0; k < 8; k += 2) if (((ramctl >> k) & 3) == 1) par_point = 1;
    ka += dkast * y + (par_point ? dkax * x : 0);
    if (kt & 2) {
      unsigned w;
      adr = (ktaof * 0x20000 + (unsigned)(ka >> 10) * 2) & 0x7FFFF;
      w = vram16(adr);
      *msb = (int)(w >> 15);
      v16 = signe(w & 0x7FFF, 15) * 64;                  // 1.4.10, étendu à 16 bits de fraction
      if (mode == 3) xp = signe(w & 0x7FFF, 15) * 256;   // 1.12.2 vers 10 bits de fraction
    } else {
      unsigned w;
      adr = ((ktaof & 3) * 0x40000 + (unsigned)(ka >> 10) * 4) & 0x7FFFF;
      w = vram32(adr);
      *msb = (int)(w >> 31);
      v16 = signe(w & 0xFFFFFF, 24);                     // 1.7.16
      if (mode == 3) xp = signe(w & 0xFFFFFF, 24) * 4;   // 1.15.8 vers 10 bits de fraction
    }
    if (mode == 0) kx = ky = v16;
    if (mode == 1) kx = v16;
    if (mode == 2) ky = v16;
  }
  *Xi = (exact(kx * (xsp + ddx * x), 16) + xp) >> 10;    // coordonnée affichée : partie entière
  *Yi = (exact(ky * (ysp + ddy * x), 16) + yp) >> 10;
}

// RBG0 (un = 0) ou RBG1 (un = 1). RBG1 (6.2) : toujours le jeu de paramètres B, en cellules, et il prend
// les registres de NBG0 (caractères, nom de motif, transparence, mosaïque, priorité, calcul de couleur,
// décalage de couleur, fenêtres, fonctions spéciales), et sa place dans l'ordre des écrans (table 11.1).
static struct point rbg(int un, int x, int y, int sw) {
  struct point p = {0, 0, 0, 0, 0, 0, un ? 0 : 4, 0, 0};
  unsigned bgon = reg(0x20), chctlb = reg(0x2A), mode = un ? 1 : reg(0xB0) & 3, b, plsz, over, grand, couleurs, largeur, hauteur, carte, spr = 0, scc = 0;
  long long Xi, Yi;
  int jeu, msb;
  if (!(bgon & (un ? 0x20 : 0x10))) return p;
  if (un) {
    if (!(bgon & 0x10)) hors_modele("RBG1 sans RBG0 (interdit, 6.2)");
    if ((reg(0xB0) & 3) != 0) hors_modele("RBG1 avec un mode de paramètres autre que 0 (interdit, 6.4)");
    if (reg(0x28) & 0x0002) hors_modele("RBG1 en bitmap (le manuel ne le prévoit pas)");
  }
  if (reg(0x22) & (un ? 0x01 : 0x10)) x -= x % (int)(((reg(0x22) >> 8) & 15) + 1);   // mosaïque : horizontale seulement (4.11)
  // 6.x, mode de paramètres : 0 = A, 1 = B, 2 = B là où le bit de poids fort du coefficient de A vaut 1,
  // 3 = B dans la zone active de la fenêtre de paramètres (8.2)
  jeu = mode == 1;
  if (mode == 3) jeu = transparent_par_fenetre(reg(0xD6) & 0xFF, x, y, sw);
  rot_coord(jeu, x, y, &Xi, &Yi, &msb);
  if (mode == 2) {
    if (!(reg(0xB4) & 1)) hors_modele("mode de paramètres 2 sans table de coefficients pour A");
    if (msb) { jeu = 1; rot_coord(1, x, y, &Xi, &Yi, &msb); }           // table 6.4 : le coefficient de A est invalidé, B s'affiche
  }
  if (msb) return p;                                                      // table 6.4 : point rendu transparent (par le coefficient du jeu affiché)
  b = jeu ? 8 : 0;
  mode = (unsigned)jeu;
  if (!un && (chctlb & 0x0200)) {
    // RBG0 en bitmap (4.10, 4.7) : 512 points sur 256 ou 512 (R0BMSZ), début = décalage de carte du jeu
    // (RAMP ou RBMP) x 20000H, palette et bits spéciaux dans BMPNB. Hors de la zone : répétition à la
    // taille du bitmap (0), transparent (2), zone 0 <= X, Y < 512 (3, borne exclue comme dans MiSTer).
    unsigned bh = (chctlb & 0x0400) ? 512 : 256, base = ((reg(0x3E) >> (jeu ? 4 : 0)) & 7) * 0x20000, bm = reg(0x2E);
    over = (reg(0x3A) >> (10 + b / 2)) & 3;
    if (over == 1) hors_modele("RBG0 en bitmap avec le motif de dépassement (interdit, 4.7)");
    if (over == 3) { if (Xi < 0 || Xi >= 512 || Yi < 0 || Yi >= 512) return p; }
    else if (over == 2) { if (Xi < 0 || Xi >= 512 || Yi < 0 || Yi >= (long long)bh) return p; }
    Xi = ((Xi % 512) + 512) % 512;
    Yi = ((Yi % (long long)bh) + bh) % bh;
    couleurs = (chctlb >> 12) & 7;
    if (couleurs > 4) hors_modele("nombre de couleurs interdit");
    p.priorite = reg(0xFC) & 7;
    p.cc = (reg(0xEC) >> 4) & 1;
    p.rapport = reg(0x10C) & 31;
    point_de(&p, couleurs, base, (unsigned)(Yi * 512 + Xi), (bm & 7) << 4, bgon & 0x1000);
    if (!p.visible) return p;
    if (!p.rvb) p.couleur += (reg(0xE6) & 7) << 8;
    speciales(&p, 4, (bm >> 5) & 1, (bm >> 4) & 1);
    p.visible = p.priorite != 0;
    return p;
  }
  // carte de 4 x 4 plans (4.8), taille de plan et traitement hors de la zone (PLSZ)
  plsz = (reg(0x3A) >> (8 + b / 2)) & 3;
  over = (reg(0x3A) >> (10 + b / 2)) & 3;
  largeur = (plsz & 1) ? 1024 : 512;
  hauteur = (plsz & 2) ? 1024 : 512;
  if (plsz == 2) hors_modele("taille de plan interdite (1 x 2)");
  if (over == 1) hors_modele("RBG0 : motif de dépassement (OVPNR)");
  // mode 3 : le manuel écrit la zone « 0 <= X <= 512, 0 <= Y <= 512 » ; le cœur MiSTer (référence
  // prioritaire) exclut la borne 512
  if (over == 3) { if (Xi < 0 || Xi >= 512 || Yi < 0 || Yi >= 512) return p; }
  else if (over == 2) { if (Xi < 0 || Xi >= (long long)largeur * 4 || Yi < 0 || Yi >= (long long)hauteur * 4) return p; }
  Xi = ((Xi % ((long long)largeur * 4)) + (long long)largeur * 4) % ((long long)largeur * 4);
  Yi = ((Yi % ((long long)hauteur * 4)) + (long long)hauteur * 4) % ((long long)hauteur * 4);
  {
    unsigned plan = (unsigned)(Yi / hauteur) * 4 + (unsigned)(Xi / largeur), r = reg((mode ? 0x60 : 0x50) + (plan >> 1) * 2);
    carte = ((plan & 1) ? (r >> 8) & 0x3F : r & 0x3F) | (((reg(0x3E) >> (mode ? 4 : 0)) & 7) << 6);
  }
  grand = un ? reg(0x28) & 1 : (chctlb >> 8) & 1;
  couleurs = un ? (reg(0x28) >> 4) & 7 : (chctlb >> 12) & 7;
  if (couleurs > 4) hors_modele("nombre de couleurs interdit");
  p.priorite = un ? reg(0xF8) & 7 : reg(0xFC) & 7;
  p.cc = (reg(0xEC) >> (un ? 0 : 4)) & 1;
  p.rapport = un ? reg(0x108) & 31 : reg(0x10C) & 31;
  dans_plan(&p, carte, plsz, (unsigned)(Xi % largeur), (unsigned)(Yi % hauteur), reg(un ? 0x30 : 0x38), grand, couleurs, bgon & (un ? 0x100 : 0x1000), &spr, &scc);
  if (!p.visible) return p;
  if (!p.rvb) p.couleur += (un ? reg(0xE4) & 7 : reg(0xE6) & 7) << 8;   // CRAOFA (NBG0) pour RBG1, CRAOFB pour RBG0
  speciales(&p, un ? 0 : 4, spr, scc);
  p.visible = p.priorite != 0;
  return p;
}

// ---- sprites (chapitre 9) --------------------------------------------------------------
// *ombre : 0 rien, sinon 1 + numéro du registre de priorité d'un point d'ombre (normale ou MSB transparente)
static struct point sprite(int x, int y, int *bit_sw, int *ombre) {
  // 9.1 : types 0 à 7 sur 16 bits, types 8 à F sur 8 bits (bits de priorité, de rapport, de couleur)
  static const struct { int pr_bits, pr_dec, cc_bits, cc_dec, dc_bits; } t[16] = {
    {2, 14, 3, 11, 11}, {3, 13, 2, 11, 11}, {1, 14, 3, 11, 11}, {2, 13, 2, 11, 11}, {2, 13, 3, 10, 10}, {3, 12, 1, 11, 11}, {3, 12, 2, 10, 10}, {3, 12, 3, 9, 9},
    {1, 7, 0, 0, 7}, {1, 7, 1, 6, 6}, {2, 6, 0, 0, 6}, {0, 0, 2, 6, 6}, {1, 7, 0, 0, 8}, {1, 7, 1, 6, 8}, {2, 6, 0, 0, 8}, {0, 0, 2, 6, 8}};
  struct point p = {0, 0, 0, 0, 0, 0, 6, 0, 0};
  unsigned spctl = reg(0xE0), type = spctl & 15, v = tampon(x, y), pr, cc, dc, msb = 0, n, cond = (spctl >> 12) & 3;
  unsigned a_msb = type >= 2 && type < 8;                              // types dont le bit 15 sert à l'ombre ou à la fenêtre
  *bit_sw = 0;
  *ombre = 0;
  if (type > 7) {
    // Le tampon du VDP1 reste ici sur 16 bits : seul l'octet bas est lu (selon le cœur MiSTer, le manuel
    // ne décrit ces types qu'avec un tampon de 8 bits).
    if (spctl & 0x20) hors_modele("sprites RVB et palette mêlés avec un type 8 bits");
    v &= 0xFF;
  }
  n = (spctl >> 8) & 7;
  if (spctl & 0x20) {
    // 9.1, SPCLMD = 1 : bit 15 à 1 = point RVB, sans bits de priorité, de rapport ni d'ombre (registres 0) ;
    // bit 15 à 0 = point en palette, traité comme si ce bit valait 0
    if (v & 0x8000) {
      p.rvb = 1;
      p.couleur = rvb15(v);
      p.priorite = reg(0xF0) & 7;
      p.visible = p.priorite != 0;
      // bulletin SOA-7 : avec la condition « bit de poids fort », tous les points RVB sont calculés
      p.cc = cond == 0 ? (unsigned)p.priorite <= n : cond == 1 ? (unsigned)p.priorite == n : cond == 2 ? (unsigned)p.priorite >= n : 1;
      p.cc = p.cc && ((reg(0xEC) >> 6) & 1);
      p.rapport = reg(0x100) & 31;
      if (v == 0x8000 && (spctl & 0x10) && a_msb) p.visible = 0;       // selon le cœur MiSTer : transparent seulement avec la fenêtre de sprites
      return p;
    }
  } else if (a_msb) { msb = (v >> 15) & 1; v &= 0x7FFF; }
  if ((spctl & 0x10) && a_msb) { *bit_sw = (int)msb; msb = 0; }       // bit 15 = fenêtre de sprites, plus d'ombre MSB (8.1)
  pr = (v >> t[type].pr_dec) & ((1u << t[type].pr_bits) - 1);         // bits absents : poids forts à 0 (9.2)
  cc = (v >> t[type].cc_dec) & ((1u << t[type].cc_bits) - 1);
  dc = v & ((1u << t[type].dc_bits) - 1);
  p.priorite = (reg(0xF0 + (pr >> 1) * 2) >> ((pr & 1) * 8)) & 7;
  // 14 : ombre normale = couleur toute à 1 sauf le bit 0 ; ombre MSB transparente = bit 15 seul
  if (dc == ((1u << t[type].dc_bits) - 2)) { *ombre = 1 + (int)pr; return p; }
  // Point transparent : tous les bits à 0, sans compter le bit 15 (types 0 à 7) ou l'octet haut (types 8 à F).
  // Le manuel ne dit pas ce que devient un point de couleur 0 dont les bits de priorité ou de rapport
  // ne sont pas nuls : selon le cœur MiSTer il est affiché, avec la couleur 0 de la palette.
  if (!(v & 0x7FFF)) { if (msb && (reg(0xE2) & 0x100)) *ombre = 1 + (int)pr; return p; }
  p.ombre_msb = (int)msb;                                              // ombre MSB sur le sprite lui-même
  p.couleur = dc + (((reg(0xE6) >> 4) & 7) << 8);
  p.visible = p.priorite != 0;
  // 9.2 : calcul de couleur des sprites selon SPCCEN et la condition SPCCCS / SPCCN
  switch (cond) {
    case 0: p.cc = (unsigned)p.priorite <= n; break;
    case 1: p.cc = (unsigned)p.priorite == n; break;
    case 2: p.cc = (unsigned)p.priorite >= n; break;
    default: {
      // le bit de poids fort de la couleur de la palette décide (9.2, bulletin SOA-7) ; le rapport reste celui
      // que choisissent les bits du point (cœur MiSTer, référence prioritaire ; SOA-7 dit le registre 0)
      unsigned mode = (reg(0x0E) >> 12) & 3;
      if (mode == 2) hors_modele("condition de calcul de couleur des sprites par le bit de poids fort en CRAM 24 bits");
      p.cc = (e[O_CRAM + (p.couleur & (mode == 1 ? 0x7FF : 0x3FF)) * 2] >> 7) & 1;
    }
  }
  p.cc = p.cc && ((reg(0xEC) >> 6) & 1);
  p.rapport = (reg(0x100 + (cc >> 1) * 2) >> ((cc & 1) * 8)) & 31;
  return p;
}

static unsigned melange(unsigned a, unsigned b, unsigned pa, unsigned pb) {   // (a * pa + b * pb) / 32 par composante
  unsigned c, r = 0;
  for (c = 0; c < 24; c += 8) r |= ((((a >> c) & 255) * pa + ((b >> c) & 255) * pb) / 32) << c;
  return r;
}
static unsigned somme(unsigned a, unsigned b) {
  unsigned c, r = 0;
  for (c = 0; c < 24; c += 8) { unsigned v = ((a >> c) & 255) + ((b >> c) & 255); r |= (v > 255 ? 255 : v) << c; }
  return r;
}

int main(int argc, char **argv) {
  FILE *f;
  int x, y, n;
  static uint8_t image[LMAX * HMAX * 3];
  if (argc < 3 || !(f = fopen(argv[1], "rb")) || fread(e, 1, TAILLE, f) != TAILLE || memcmp(e, "KBE1", 4)) {
    fprintf(stderr, "usage : vdp2ref <état de scène> <image.ppm>\n");
    return 1;
  }
  fclose(f);
  // réglages que ce modèle ne traite pas
  {
    // 3.1, TVMD : HRESO (bits 2-0), VRESO (5-4), LSMD (7-6). Les modes « moniteur exclusif »,
    // 256 lignes (PAL) et entrelacés ne sont pas modélisés.
    static const int largeurs[4] = {320, 352, 640, 704};
    unsigned tvmd = reg(0x00);
    if (tvmd & 4) hors_modele("mode moniteur exclusif");
    if (((tvmd >> 4) & 3) == 3) hors_modele("VRESO = 3 (interdit)");
    if (((tvmd >> 4) & 3) == 2 && !(reg(0x04) & 1)) hors_modele("256 lignes hors PAL");
    // Entrelacé simple (LSMD = 2) : la même image dans les deux trames (2.1), rendue comme le mode non
    // entrelacé. Double densité (LSMD = 3) : deux fois plus de lignes, chacune une ligne du plan ; bit 0
    // des coordonnées verticales des fenêtres sans effet (table 8.2). Pas modélisés en entrelacé :
    // mosaïque, tables par ligne de l'entrelacé simple, rotation, sprites non vides en double densité.
    if ((tvmd & 0xC0) == 0x40) hors_modele("LSMD = 1 (interdit)");
    double_densite = (tvmd & 0xC0) == 0xC0;
    if ((tvmd & 0x80) && (reg(0x22) & 0x1F)) hors_modele("mosaïque en entrelacé");
    if ((tvmd & 0x80) && (reg(0x20) & 0x30)) hors_modele("rotation en entrelacé");
    if ((tvmd & 0xC0) == 0x80 && ((reg(0x9A) & 0x3F3F) || (reg(0xD8) & 0x8000) || (reg(0xDC) & 0x8000) || (reg(0xA8) & 0x8000) || (reg(0xAC) & 0x8000)))
      hors_modele("tables par ligne en entrelacé simple");
    L = largeurs[tvmd & 3];
    H = (((tvmd >> 4) & 3) == 2 ? 256 : ((tvmd >> 4) & 3) ? 240 : 224) * (double_densite ? 2 : 1);
    haute = (tvmd & 2) != 0;
    if (haute && (reg(0x20) & 0x30)) hors_modele("RBG0 ou RBG1 en haute résolution");
    if (haute && (reg(0xEC) & 0x8420)) hors_modele("calcul étendu, gradation ou écran de ligne en haute résolution (12.1, 12.2)");
    if (haute && reg(0xE8)) hors_modele("écran de ligne en haute résolution");
  }
  if ((reg(0x0E) & 0x3000) == 0x3000) hors_modele("CRAM mode 3");
  if ((reg(0xEC) & 0x8000) && (reg(0xE8) & 0x3F)) hors_modele("gradation et écran de ligne ensemble (interdit, 11.3)");
  if ((reg(0xEC) & 0x8000) && (((reg(0xEC) >> 12) & 7) == 3 || ((reg(0xEC) >> 12) & 7) == 7)) hors_modele("gradation sur un écran inexistant");
  // changements en cours d'image (rom/scenes.c, sc_modele_coupe) : à partir de la ligne `ligne`, les
  // registres, la CRAM ou la VRAM listés prennent leur nouvelle valeur
  // « KBL2 » (sc_modele_coupes) : chaque changement porte sa ligne (mot en +4), la valeur en +6
  // « KBL3 » (sc_modele_milieu) : entrées de 12 octets, adresse, ligne, point, valeur : le changement prend
  // effet au point `point` de la ligne `ligne`
  int coupe = -1, nc = 0, multi = !memcmp(e + 0x130, "KBL2", 4), milieu = !memcmp(e + 0x130, "KBL3", 4);
  if (milieu) { nc = (e[0x136] << 8) | e[0x137]; if (nc > 8) nc = 8; }
  if (!memcmp(e + 0x130, "KBL1", 4) || multi) { coupe = (e[0x134] << 8) | e[0x135]; nc = (e[0x136] << 8) | e[0x137]; if (nc > 25) nc = 25; }
  for (y = 0; y < H; y++) {
    // 3.1 (TVMD, DISP = 0) : écran éteint ; BDCLMD = 1 : l'écran entier prend la couleur de l'écran de fond
    // (celle de la ligne si BKCLMD), BDCLMD = 0 : noir
    if (!(reg(0x00) & 0x8000)) {
      unsigned c = (reg(0x00) & 0x0100) ? rvb15(vram16(((((reg(0xAC) & 7) << 16) | reg(0xAE)) << 1) + ((reg(0xAC) & 0x8000) ? (unsigned)y * 2 : 0))) : 0;
      for (x = 0; x < L; x++) { image[(y * L + x) * 3] = (uint8_t)c; image[(y * L + x) * 3 + 1] = (uint8_t)(c >> 8); image[(y * L + x) * 3 + 2] = (uint8_t)(c >> 16); }
      continue;
    }
    if (y == coupe || multi)
      for (n = 0; n < nc; n++) {
        const uint8_t *q = e + 0x138 + n * 8;
        unsigned adr = ((unsigned)q[0] << 24) | (q[1] << 16) | (q[2] << 8) | q[3], o;
        if (multi && ((q[4] << 8) | q[5]) != y) continue;
        o = adr < 0x200 ? O_REGS + adr : adr >= 0x100000 ? O_CRAM + ((adr - 0x100000) & 0xFFF) : O_VRAM + (adr & 0x7FFFF);
        e[o] = q[6]; e[o + 1] = q[7];
      }
    for (x = 0; x < L; x++) {
      int sw, ombre, nb = 0, i, j;
      if (milieu)
        for (n = 0; n < nc; n++) {
          const uint8_t *q = e + 0x138 + n * 12;
          unsigned adr = ((unsigned)q[0] << 24) | (q[1] << 16) | (q[2] << 8) | q[3], o;
          if (((q[4] << 8) | q[5]) != y || ((q[6] << 8) | q[7]) != x) continue;
          o = adr < 0x200 ? O_REGS + adr : adr >= 0x100000 ? O_CRAM + ((adr - 0x100000) & 0xFFF) : O_VRAM + (adr & 0x7FFFF);
          e[o] = q[8]; e[o + 1] = q[9];
        }
      struct point pile[9], r0, s = sprite(x, y, &sw, &ombre), fond = {1, 0, 0, 1, 0, 0, 5, 0, 0};
      unsigned c, ccctl = reg(0xEC), cram_mode = (reg(0x0E) >> 12) & 3;
      int palette[9];
      static unsigned grad1, grad2;   // gradation : couleur de l'écran désigné aux deux points précédents
      static int grad1_ok, grad2_ok;
      // écrans visibles en ce point, fenêtres de transparence appliquées, rangés par priorité ;
      // à priorité égale : sprite, puis NBG0 à NBG3 (table 11.1)
      if (s.visible && !transparent_par_fenetre(reg(0xD4) >> 8, x, y, sw)) pile[nb++] = s;
      r0 = rbg(0, x, y, sw);                           // à priorité égale RBG0 passe après les sprites, avant NBG0
      if (r0.visible && !transparent_par_fenetre(reg(0xD4) & 0xFF, x, y, sw)) pile[nb++] = r0;
      for (n = 0; n < 4; n++) {
        // RBG1 prend la place de NBG0 ; les NBG ne s'affichent plus (6.2), le modèle refuse de les combiner
        struct point p = (n == 0 && (reg(0x20) & 0x20)) ? rbg(1, x, y, sw) : nbg(n, x, y);
        if ((reg(0x20) & 0x20) && (reg(0x20) & 0x0F)) hors_modele("RBG1 avec un NBG en service (interdit, 4.1)");
        unsigned r = (reg(n < 2 ? 0xD0 : 0xD2) >> ((n & 1) * 8)) & 0xFF;
        if (p.visible && !transparent_par_fenetre(r, x, y, sw)) pile[nb++] = p;
      }
      for (i = 1; i < nb; i++)
        for (j = i; j > 0 && pile[j].priorite > pile[j - 1].priorite; j--) { struct point t = pile[j]; pile[j] = pile[j - 1]; pile[j - 1] = t; }
      // 7.2 : écran de fond (BKTA), une couleur ou une par ligne (BKCLMD)
      fond.couleur = rvb15(vram16(((((reg(0xAC) & 7) << 16) | reg(0xAE)) << 1) + ((reg(0xAC) & 0x8000) ? (unsigned)y * 2 : 0)));
      fond.rapport = (reg(0x10E) >> 8) & 31;
      pile[nb++] = fond;
      // 11.3 : écran de couleur de ligne inséré en deuxième image sous l'image du dessus si l'écran de
      // celle-ci a son bit de LNCLEN (ecran : 0 à 3 NBG, 4 RBG0, 6 sprites) ; table de LCTA, une couleur
      // ou une par ligne (LCCLMD) ; rapport LCCCRT ; calcul étendu selon LCCCEN (12.1)
      {
        int e0 = pile[0].ecran, b = e0 == 6 ? 5 : e0;
        if (e0 != 5 && !(ccctl & 0x8000) && ((reg(0xE8) >> b) & 1)) {
          struct point lc = {1, 0, 0, 0, 0, 0, 7, 0, 0x100};
          unsigned t = ((((reg(0xA8) & 7) << 16) | reg(0xAA)) << 1) + ((reg(0xA8) & 0x8000) ? (unsigned)y * 2 : 0);
          lc.couleur = vram16(t) & 0x7FF;                    // la CRAM ignore le bit de poids fort en modes 0 et 2
          lc.cc = (ccctl >> 5) & 1;
          lc.rapport = reg(0x10E) & 31;
          for (i = nb; i > 1; i--) pile[i] = pile[i - 1];
          pile[1] = lc;
          nb++;
        }
      }
      while (nb < 4) pile[nb++] = fond;                      // en dessous du fond : encore le fond (cœur MiSTer)
      for (i = 0; i < nb; i++) {
        palette[i] = !pile[i].rvb;
        if (!pile[i].rvb) { pile[i].couleur = cram(pile[i].couleur); pile[i].rvb = 1; }
      }
      // 12.2, gradation (CRAM mode 0 seulement) : là où l'écran désigné (BOKN) est la première ou la
      // deuxième image, la deuxième image devient (2 points à gauche + 1 point à gauche + 2 x ce point) / 4
      // de cet écran ; à gauche d'un point qui n'appartient pas à l'écran désigné, le point lui-même (cœur
      // MiSTer), chaque quart tronqué. Les deux premières colonnes de l'écran dépendent de ce que le cœur a
      // calculé avant le bord : les scènes de gradation prennent leur attendu de la simulation.
      if (x == 0) grad1_ok = grad2_ok = 0;
      if ((ccctl & 0x8000) && cram_mode == 0) {
        static const int ecran_de[8] = {6, 4, 0, -1, 1, 2, 3, -1};
        int g = ecran_de[(ccctl >> 12) & 7], k = pile[0].ecran == g ? 0 : pile[1].ecran == g ? 1 : -1;
        if (k >= 0) {
          unsigned cur = pile[k].couleur, p1 = grad1_ok ? grad1 : cur, p2 = grad2_ok ? grad2 : cur, r = 0, q;
          for (q = 0; q < 24; q += 8)
            r |= ((((cur >> q) & 255) >> 1) + (((p1 >> q) & 255) >> 2) + (((p2 >> q) & 255) >> 2)) << q;
          if (k == 0) { pile[1] = pile[0]; }
          pile[1].couleur = r;
          grad2 = grad1; grad2_ok = grad1_ok; grad1 = cur; grad1_ok = 1;
        } else { grad2 = grad1; grad2_ok = grad1_ok; grad1_ok = 0; }
      } else if ((ccctl & 0x0400) && !(ccctl & 0x8000)) {   // gradation demandée : jamais de calcul étendu (12.2)
        // 12.1, calcul étendu (table 12.2, arrondis du cœur MiSTer : moitiés et quarts tronqués) :
        // la deuxième image se mêle à la troisième si elle a son bit de calcul (pour l'écran de ligne,
        // LCCCEN ; jamais pour le fond), et, sous un écran de ligne, la troisième à la quatrième si elle a le sien. En CRAM modes 1 et 2, pas de mélange si la
        // troisième image est en palette.
        // Le bit de calcul de chaque image est celui que l'écran a en ce point (cœur MiSTer, référence
        // prioritaire : fonctions spéciales et fenêtre de calcul comprises), pas le seul bit de CCCTL ; sauf
        // pour un sprite (ci-dessous).
        int e2 = pile[1].ecran, fen = transparent_par_fenetre(reg(0xD6) >> 8, x, y, sw);
        // sprite en deuxième image : seul SPCCEN compte, pas la condition de calcul des sprites (manuel corrigé,
        // 12.1 p. 236 ; Mednafen ; ticket 812 relevé sur console ; MiSTer prend la condition : non suivi)
        int cc2 = e2 == 6 ? (int)((reg(0xEC) >> 6) & 1) : pile[1].cc;
        int rt2 = e2 != 5 && cc2 && !fen && !(cram_mode && palette[2]);
        int rt3 = e2 == 7 && pile[2].ecran != 5 && pile[2].cc && !fen;
        if (rt2) {
          unsigned r = 0, q, a2 = pile[1].couleur, a3 = pile[2].couleur, a4 = pile[3].couleur;
          for (q = 0; q < 24; q += 8)
            r |= ((((a2 >> q) & 255) >> 1) + (rt3 ? (((a3 >> q) & 255) >> 2) + (((a4 >> q) & 255) >> 2) : ((a3 >> q) & 255) >> 1)) << q;
          pile[1].couleur = r;
        }
      }
      c = pile[0].couleur;
      // calcul de couleur : décidé par l'image du dessus (12.1), sauf dans la zone active de la fenêtre de calcul (8.2)
      if (pile[0].cc && nb >= 2 && !transparent_par_fenetre(reg(0xD6) >> 8, x, y, sw)) {
        if (ccctl & 0x0100) c = somme(pile[0].couleur, pile[1].couleur);
        else {
          unsigned r = (ccctl & 0x0200) ? pile[1].rapport : pile[0].rapport;   // rapport de l'image du dessus ou de la deuxième
          c = melange(pile[0].couleur, pile[1].couleur, 31 - r, r + 1);
        }
      }
      // 13 : décalage de couleur de l'écran du dessus, appliqué au résultat
      if ((reg(0x110) >> pile[0].ecran) & 1) {
        unsigned b = ((reg(0x112) >> pile[0].ecran) & 1) ? 0x11A : 0x114, k, r = 0;
        for (k = 0; k < 3; k++) {
          int d = (int)(reg(b + k * 2) & 0x1FF), v;
          if (d & 0x100) d -= 0x200;
          v = (int)((c >> (k * 8)) & 255) + d;
          r |= (unsigned)(v < 0 ? 0 : v > 255 ? 255 : v) << (k * 8);
        }
        c = r;
      }
      // 14 : ombre, appliquée en dernier, après le décalage de couleur (le manuel ne donne pas l'ordre :
      // c'est celui du cœur MiSTer). Un point d'ombre de sprite, s'il est au moins aussi prioritaire que l'image du
      // dessus, divise par deux la luminosité de celle-ci si son écran accepte l'ombre (SDCTL) ;
      // un sprite marqué par le bit 15 est lui-même assombri.
      if (ombre) {
        int po = (reg(0xF0 + ((ombre - 1) >> 1) * 2) >> (((ombre - 1) & 1) * 8)) & 7;
        // sur le fond, l'ombre joue quelle que soit sa priorité
        if ((pile[0].ecran == 5 || po >= pile[0].priorite) && ((reg(0xE2) >> pile[0].ecran) & 1)) c = (c >> 1) & 0x7F7F7F;
      }
      if (pile[0].ecran == 6 && pile[0].ombre_msb) c = (c >> 1) & 0x7F7F7F;
      image[(y * L + x) * 3] = (uint8_t)c;
      image[(y * L + x) * 3 + 1] = (uint8_t)(c >> 8);
      image[(y * L + x) * 3 + 2] = (uint8_t)(c >> 16);
    }
  }
  if (!(f = fopen(argv[2], "wb"))) return 1;
  fprintf(f, "P6\n%d %d\n255\n", L, H);
  fwrite(image, 1, (size_t)(L * H * 3), f);
  fclose(f);
  return 0;
}
