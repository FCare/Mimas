/*  Rendu « oracle » du VDP2 : voir vdp2_oracle.h et docs/RENDU_ORACLE.md.

    Notations : les numéros de section sont ceux du manuel du VDP2 (ST-058-R2, version corrigée
    « Kronos Team Fixes ») ; « MiSTer » renvoie à rtl/Saturn/VDP2/VDP2.sv et VDP2_pkg.sv du cœur
    Saturn de MiSTer (commit 964714a, copie locale ~/workspace/saturnVulkan-refs/Saturn_MiSTer),
    « Mednafen » à src/ss/vdp2_render.cpp.

    Le calcul est fait point par point, sans chercher la vitesse : c'est une référence. */
#include "vdp2_oracle.h"

#include <stdio.h>
#include <string.h>

const char* const vdp2o_noms[9] = {"NBG0", "NBG1", "NBG2", "NBG3", "RBG0", "RBG1", "sprite", "fond", "éteint"};

/* ------------------------------------------------------------------------------------------ */
/* Contexte d'une ligne                                                                          */
/* ------------------------------------------------------------------------------------------ */
typedef struct {
  int32_t xsp, ysp, xp, yp, dx, dy, kx, ky;  /* 16.16 (MiSTer RotCoord_t) */
  uint32_t kast;                             /* 16.16 non signé */
  int64_t kay;                               /* 19.16 signé */
  int64_t dkax;
} Rot;

typedef struct {
  const Vdp2oEntree* e;
  const uint8_t* vram;
  const uint8_t* cram;
  int L, haute, dbl, y;
  uint8_t nt_ok[4][4], cg_ok[4][4];   /* NBG n, banque : cycles d'accès donnés (Mednafen) */
  uint8_t rnt_ok[2][4], rcg_ok[2][4]; /* RBG0, RBG1 */
  Rot rp[2];                          /* jeux de paramètres A et B de la ligne */
  int coef_par_point;                 /* coefficients lus à chaque point (6.4) */
  uint8_t coef_banque[4];             /* banques réservées aux coefficients */
  uint32_t coef_ligne[2];             /* donnée de coefficient lue en début de ligne */
  int x_sprite;                       /* (diagnostic) */
} Ln;

#define R(a) (ln->e->regs[(a) >> 1])

static inline unsigned v8(const Ln* ln, unsigned a) { return ln->vram[a & 0x7FFFF]; }
static inline unsigned v16(const Ln* ln, unsigned a) { return (v8(ln, a) << 8) | v8(ln, a + 1); }
static inline uint32_t v32(const Ln* ln, unsigned a) { return ((uint32_t)v16(ln, a) << 16) | v16(ln, a + 2); }
static inline unsigned c16(const Ln* ln, unsigned a) { a &= 0xFFE; return (ln->cram[a] << 8) | ln->cram[a + 1]; }
static inline int32_t sext(uint32_t v, int bits) { return (int32_t)(v << (32 - bits)) >> (32 - bits); }

static inline uint32_t rvb15(unsigned c) {   /* Color555To888 (MiSTer) : cinq bits suivis de trois zéros */
  return ((c & 31) << 3) | (((c >> 5) & 31) << 11) | (((c >> 10) & 31) << 19);
}

/* Couleur de la CRAM d'indice i (11 bits, décalage d'adresse compris), et son bit de poids fort
   (MiSTer, « Dots color » : mode 0 sur 1024 couleurs, mode 1 sur 2048, mode 2 et 3 sur 1024
   couleurs de 24 bits, bit de poids fort = bit 15 du premier mot). En mode 0, MiSTer écrit les
   deux moitiés de la CRAM à la fois : lire la moitié basse revient au même tant que le mode ne
   change pas entre l'écriture et la lecture (PROVISOIRE). */
static uint32_t cram_couleur(const Ln* ln, unsigned i, int* msb) {
  const unsigned mode = (R(0x0E) >> 12) & 3;
  if (mode >= 2) {
    const unsigned a = (i & 0x3FF) * 4;
    if (msb) *msb = (ln->cram[a] >> 7) & 1;
    return ((uint32_t)ln->cram[a + 1] << 16) | ((uint32_t)ln->cram[a + 2] << 8) | ln->cram[a + 3];
  }
  const unsigned w = c16(ln, (i & (mode ? 0x7FF : 0x3FF)) * 2);
  if (msb) *msb = (w >> 15) & 1;
  return rvb15(w);
}

/* ------------------------------------------------------------------------------------------ */
/* Fenêtres (chapitre 8)                                                                         */
/* ------------------------------------------------------------------------------------------ */
/* Point (x, y) dans la fenêtre n. Règles hors écran du cœur MiSTer (W0_HIT) reprises du modèle
   du banc : début horizontal >= 360H = bord gauche ; fin >= 360H ou égale à 2ECH : fenêtre
   annulée sur la ligne ; début vertical 1FEH ou fin >= 1FEH : aucune ligne ; fin verticale de
   F0H (100H en 240 lignes) à 1EDH : toutes les lignes (pas en double densité). En double densité
   les coordonnées verticales sont comparées aux rangées de l'image entière (MiSTer). */
static int dans_fenetre(const Ln* ln, int n, int x) {
  unsigned sx = R(0xC0 + n * 8) & 0x3FF, sy = R(0xC2 + n * 8) & 0x1FF, ex = R(0xC4 + n * 8) & 0x3FF, ey = R(0xC6 + n * 8) & 0x1FF;
  const unsigned lw = ((unsigned)R(0xD8 + n * 4) << 16) | R(0xDA + n * 4), ly = (unsigned)ln->y;
  if (!((ly >= sy && ly <= ey && sy != 0x1FE && ey < 0x1FE) ||
        (!ln->dbl && ey >= (((R(0x00) >> 4) & 3) ? 0x100u : 0xF0u) && ey <= 0x1ED)))
    return 0;
  if (lw & 0x80000000u) {
    /* 8.3 : table de fenêtre par ligne, deux mots par rangée */
    const unsigned a = ((lw & 0x7FFFE) << 1) + (unsigned)ln->y * 4;
    sx = v16(ln, a) & 0x3FF;
    ex = v16(ln, a + 2) & 0x3FF;
  }
  if (!ln->haute) ex &= 0x3FE;
  if (ex >= 0x360 || ex == 0x2EC) return 0;
  if (!ln->haute) return ((unsigned)x >= (sx >> 1) || sx >= 0x360) && (unsigned)x <= (ex >> 1);
  return ((unsigned)x >= sx || sx >= 0x360) && (unsigned)x <= ex;
}

/* WinTest (MiSTer) sur l'octet de commande `r` d'un écran (W0A b0, W0E b1, W1A b2, W1E b3,
   SWA b4, SWE b5, LOG b7). La fenêtre de sprites ne compte que si SPCTL.SPWINEN est à 1. Aucune
   fenêtre en service : tout actif en ET, rien en OU (manuel, Mednafen). Rend 1 si le point est dans la zone active (l'écran y est masqué). */
static int fenetre_active(const Ln* ln, unsigned r, int x, int wn) {
  const int w0e = (r >> 1) & 1, w1e = (r >> 3) & 1, swe = ((r >> 5) & 1) && ((R(0xE0) >> 4) & 1);
  /* aucune fenêtre en service : en ET tout l'écran est zone active, en OU aucun point (manuel
     corrigé 8.x, bit xxLOG ; Mednafen d'accord ; MiSTer : jamais actif). Le manuel est clair et
     Mednafen le suit : règle de Francois du 6 décembre 2026, le manuel fait foi. */
  if (!w0e && !w1e && !swe) return (r & 0x80) != 0;
  int et = 1, ou = 0, v;
  if (w0e) { v = dans_fenetre(ln, 0, x) ^ (r & 1); et &= v; ou |= v; }
  if (w1e) { v = dans_fenetre(ln, 1, x) ^ ((r >> 2) & 1); et &= v; ou |= v; }
  if (swe) { v = wn ^ ((r >> 4) & 1); et &= v; ou |= v; }
  return (r & 0x80) ? et : ou;
}

/* ------------------------------------------------------------------------------------------ */
/* Points des écrans                                                                             */
/* ------------------------------------------------------------------------------------------ */
typedef struct {
  int on;          /* point affiché (non transparent, priorité non nulle, pas masqué) */
  int prio;
  int pal;         /* 1 : col est un indice de CRAM sur 11 bits ; 0 : col est une couleur 24 bits */
  uint32_t col;
  int cc;          /* calcul de couleur permis pour ce point (avant le mode 3) */
  int ccm3;        /* calcul de couleur spécial, mode 3 (bit de poids fort de la couleur) */
  int ratio;
  int coen, cosl;  /* décalage de couleur */
  int sd;          /* ombre sur ce point */
  int lcen;        /* écran de couleur de ligne inséré sous ce point */
  int boken;       /* écran désigné pour la gradation */
  int couche;      /* VDP2O_* */
  unsigned lcsd;   /* RBG0 : bits bas de la couleur de ligne tirée des coefficients */
  int klce;
} Pt;

/* Données communes d'un écran (registres de l'écran qui l'affiche). */
typedef struct {
  int n;           /* bits des registres : 0 à 3 NBG, 4 RBG0 */
  unsigned chcn, chsz, pncn, caos, tpon, prin, sprm, sccm, sfcs;
} Ecran;

/* MakeDotData + fonctions spéciales (MiSTer, « Priority » ; 11.2, 12.3). `dcc` : donnée du point
   lue en VRAM (32 bits pour le 16 M de couleurs, 16 sinon), pal : numéro de palette (7 bits). */
static void point_fini(const Ln* ln, const Ecran* s, uint32_t dcc, unsigned pal, unsigned pr, unsigned scc, Pt* p) {
  uint32_t dc;
  int tp;
  switch (s->chcn) {
    case 0: dc = (pal << 4) | (dcc & 0xF); tp = !(dcc & 0xF); p->pal = 1; break;
    case 1: dc = ((pal >> 4) << 8) | (dcc & 0xFF); tp = !(dcc & 0xFF); p->pal = 1; break;
    case 2: dc = dcc & 0x7FF; tp = !(dcc & 0x7FF); p->pal = 1; break;
    case 3: dc = rvb15(dcc); tp = !(dcc & 0x8000); p->pal = 0; break;
    default: dc = dcc & 0xFFFFFF; tp = !(dcc & 0x80000000u); p->pal = 0; break;
  }
  if (tp && !s->tpon) { p->on = 0; return; }
  /* SFCMatch : bits 3 à 1 du point (pour un point RVB, les bits bas du rouge sur 8 bits) */
  const unsigned code = (R(0x26) >> (((R(0x24) >> s->n) & 1) ? 8 : 0)) & 0xFF;
  const unsigned sfc = (code >> ((dc >> 1) & 7)) & 1;
  unsigned prio = s->prin;
  if (s->sprm == 1) prio = (prio & 6) | (pr & 1);
  else if (s->sprm == 2) prio = (prio & 6) | (pr & sfc & 1);
  int cc = 1;
  if (s->sccm == 1) cc = (int)scc;
  else if (s->sccm == 2) cc = (int)(scc & sfc);
  p->ccm3 = s->sccm == 3;
  p->cc &= cc;
  p->prio = (int)prio;
  if (p->pal) dc = (dc + (s->caos << 8)) & 0x7FF;
  p->col = dc;
  p->on = prio != 0;
}

/* Nom de motif (4.6, PNData de MiSTer) : rend la palette, le numéro de motif, les retournements
   et les bits spéciaux. mot2 : second mot (nom sur deux mots). */
static void nom_motif(unsigned pncn, unsigned chsz, unsigned chcn, unsigned mot, unsigned mot2,
                      unsigned* car, unsigned* pal, unsigned* hf, unsigned* vf, unsigned* pr, unsigned* scc) {
  if (pncn & 0x8000) {
    const unsigned scn = pncn & 0x1F, splt = (pncn >> 5) & 7, cnsm = (pncn >> 14) & 1;
    *vf = cnsm ? 0 : (mot >> 11) & 1;
    *hf = cnsm ? 0 : (mot >> 10) & 1;
    *pr = (pncn >> 9) & 1;
    *scc = (pncn >> 8) & 1;
    const unsigned b1110 = cnsm ? (mot >> 10) & 3 : 0;
    if (!chsz) *car = ((scn >> 2) << 12) | ((cnsm ? b1110 : (scn & 3)) << 10) | (mot & 0x3FF);
    else *car = ((scn >> 4) << 14) | ((cnsm ? b1110 : ((scn >> 2) & 3)) << 12) | ((mot & 0x3FF) << 2) | (scn & 3);
    *pal = chcn ? ((mot >> 12) & 7) << 4 : (splt << 4) | (mot >> 12);
  } else {
    *vf = (mot >> 15) & 1;
    *hf = (mot >> 14) & 1;
    *pr = (mot >> 13) & 1;
    *scc = (mot >> 12) & 1;
    *pal = mot & 0x7F;
    *car = mot2 & 0x7FFF;
  }
}

/* Point (X, Y) d'un motif, X et Y dans le motif (0 à 7 ou 0 à 15) ; cg : banques permises. */
static uint32_t lire_motif(const Ln* ln, unsigned car, unsigned chsz, unsigned chcn, unsigned X, unsigned Y,
                           unsigned hf, unsigned vf, const uint8_t* cg) {
  const unsigned m = chsz ? 15 : 7;
  X &= m; Y &= m;
  if (hf) X = m - X;
  if (vf) Y = m - Y;
  const unsigned cell = chsz ? ((Y >> 3) * 2 + (X >> 3)) : 0;
  const unsigned i = cell * 64 + (Y & 7) * 8 + (X & 7);
  const unsigned base = (car * 0x20) & 0x7FFFF;
  unsigned a;
  switch (chcn) {
    case 0: a = base + (i >> 1); break;
    case 1: a = base + i; break;
    case 2: case 3: a = base + i * 2; break;
    default: a = base + i * 4; break;
  }
  if (!cg[(a >> 17) & 3]) return 0;   /* Mednafen : banque sans cycle d'accès aux motifs, motif lu à 0 */
  switch (chcn) {
    case 0: { const unsigned b = v8(ln, a); return (i & 1) ? b & 15 : b >> 4; }
    case 1: return v8(ln, a);
    case 2: case 3: return v16(ln, a);
    default: return v32(ln, a);
  }
}

/* Point d'un bitmap (4.10) de largeur bl, origine base. */
static uint32_t lire_bitmap(const Ln* ln, unsigned base, unsigned bl, unsigned chcn, unsigned X, unsigned Y, const uint8_t* cg) {
  const unsigned i = Y * bl + X;
  unsigned a;
  switch (chcn) {
    case 0: a = base + (i >> 1); break;
    case 1: a = base + i; break;
    case 2: case 3: a = base + i * 2; break;
    default: a = base + i * 4; break;
  }
  a &= 0x7FFFF;
  if (!cg[(a >> 17) & 3]) return 0;
  switch (chcn) {
    case 0: { const unsigned b = v8(ln, a); return (i & 1) ? b & 15 : b >> 4; }
    case 1: return v8(ln, a);
    case 2: case 3: return v16(ln, a);
    default: return v32(ln, a);
  }
}

/* Point d'un plan de noms de motif d'une carte NBG : X et Y dans la carte. */
static void nbg_cellule(const Ln* ln, const Ecran* s, int n, unsigned X, unsigned Y, Pt* p) {
  /* 4.7, 4.8 (NxPNAddr de MiSTer) : carte de 2 x 2 plans de 1 x 1, 2 x 1 ou 2 x 2 pages de 512
     points ; PLSZ = 2 se comporte comme 3 (MiSTer ; le manuel l'interdit). */
  unsigned plsz = (R(0x3A) >> (n * 2)) & 3;
  if (plsz == 2) plsz = 3;
  const unsigned w = (plsz & 1) ? 1024 : 512, h = (plsz & 2) ? 1024 : 512;
  X %= w * 2; Y %= h * 2;
  const unsigned plan = (X >= w ? 1u : 0u) + (Y >= h ? 2u : 0u);
  unsigned mp = R(0x40 + n * 4 + (plan & 2));
  mp = (plan & 1) ? (mp >> 8) & 0x3F : mp & 0x3F;
  mp |= ((R(0x3C) >> (n * 4)) & 7) << 6;
  X %= w; Y %= h;
  const int one = (s->pncn & 0x8000) != 0;
  const unsigned psize = one ? (s->chsz ? 0x800u : 0x2000u) : (s->chsz ? 0x1000u : 0x4000u);
  if (plsz & 1) mp &= ~1u;
  if (plsz & 2) mp &= ~3u;
  unsigned pn = mp * psize;
  pn += ((X >= 512 ? 1u : 0u) + (Y >= 512 ? ((plsz & 1) ? 2u : 1u) : 0u)) * psize;
  const unsigned x9 = X & 511, y9 = Y & 511;
  if (s->chsz) pn += ((y9 >> 4) * 32 + (x9 >> 4)) * (one ? 2u : 4u);
  else pn += ((y9 >> 3) * 64 + (x9 >> 3)) * (one ? 2u : 4u);
  pn &= 0x7FFFF;
  /* Mednafen (TileFetcher) : banque sans cycle d'accès aux noms de motif de cet écran, nom lu à 0
     (PROVISOIRE : MiSTer lit la banque au cycle prévu, non modélisé ici) */
  /* banque sans cycle d'accès aux noms de motif de cet écran : rien n'est affiché (MiSTer, scène
     « CY N0 SANS NOM DE MOTIF » du banc ; Mednafen lit un nom nul et affiche le motif 0) */
  if (!ln->nt_ok[n][(pn >> 17) & 3]) { p->on = 0; return; }
  const unsigned mot = v16(ln, pn), mot2 = one ? 0 : v16(ln, pn + 2);
  unsigned car, pal, hf, vf, pr, scc;
  nom_motif(s->pncn, s->chsz, s->chcn, mot, mot2, &car, &pal, &hf, &vf, &pr, &scc);
  const uint32_t dcc = lire_motif(ln, car, s->chsz, s->chcn, X, Y, hf, vf, ln->cg_ok[n]);
  point_fini(ln, s, dcc, pal, pr, scc, p);
}

/* 11.8 en virgule fixe lu dans une table (défilement par ligne ou par colonne) */
static unsigned fix11(const Ln* ln, unsigned t) { return ((v16(ln, t) & 0x7FF) << 8) | (v16(ln, t + 2) >> 8); }

static void ecran_nbg(const Ln* ln, int n, Ecran* s) {
  const unsigned chctla = R(0x28), chctlb = R(0x2A);
  s->n = n;
  switch (n) {
    case 0: s->chsz = chctla & 1; s->chcn = (chctla >> 4) & 7; break;
    case 1: s->chsz = (chctla >> 8) & 1; s->chcn = (chctla >> 12) & 3; break;
    case 2: s->chsz = chctlb & 1; s->chcn = (chctlb >> 1) & 1; break;
    default: s->chsz = (chctlb >> 4) & 1; s->chcn = (chctlb >> 5) & 1; break;
  }
  if (s->chcn > 4) s->chcn = 4;   /* PROVISOIRE : 5 à 7 lus comme 16 M de couleurs (Mednafen) */
  s->pncn = R(0x30 + n * 2);
  s->caos = (R(0xE4) >> (n * 4)) & 7;
  s->tpon = (R(0x20) >> (8 + n)) & 1;
  s->prin = (R(n < 2 ? 0xF8 : 0xFA) >> ((n & 1) * 8)) & 7;
  s->sprm = (R(0xEA) >> (n * 2)) & 3;
  s->sccm = (R(0xEE) >> (n * 2)) & 3;
}

/* Champs du point qui ne dépendent que de l'écran (calcul de couleur, décalage, ombre...). */
static void champs_ecran(const Ln* ln, int n, Pt* p) {
  /* n : 0 à 3 NBG, 4 RBG0 */
  p->cc = (R(0xEC) >> n) & 1;
  p->ratio = n < 4 ? (R(n < 2 ? 0x108 : 0x10A) >> ((n & 1) * 8)) & 31 : R(0x10C) & 31;
  p->coen = (R(0x110) >> n) & 1;
  p->cosl = (R(0x112) >> n) & 1;
  p->lcen = (R(0xE8) >> n) & 1;
  static const int bokn[5] = {2, 4, 5, 6, 1};
  p->boken = ((R(0xEC) >> 15) & 1) && ((R(0xEC) >> 12) & 7) == (unsigned)bokn[n] && ((R(0x0E) >> 12) & 3) == 0;
}

/* Motifs lus hors de la fenêtre que le manuel autorise après le nom de motif (cycles d'accès à la
   VRAM) : le plan est décalé de 8 points et le premier motif est perdu. Le manuel interdit ces
   réglages sans dire ce qui s'affiche ; MiSTer simulé décale ainsi (vérifié avec vdp2sim sur
   Akumajou Dracula X, écran du nom de la sauvegarde, et Sonic R, « PRESS START »), comme la
   règle de Kronos (Vdp2CheckCharAccessPenalty, reprise ici) ; Mednafen ne décale pas. Fenêtres
   autorisées, nom en Tn : normale T(n+4) à T3 du cycle suivant ; haute résolution (4 accès)
   T0-T2 pour T0, T1-T3, T0/T2/T3, T0/T1/T3, motif pas avant le nom. NBG0 et NBG1 : pas de contrainte
   si un nom est lu en T0. */
static int penalite_cycles(const Ln* ln, int n) {
  unsigned car = 0, nom = 0;
  const unsigned ramctl = R(0x0E);
  for (int bk = 0; bk < 4; ++bk) {
    int src = bk;
    if (bk == 1 && !(ramctl & 0x100)) src = 0;
    if (bk == 3 && !(ramctl & 0x200)) src = 2;
    const unsigned lo = R(0x10 + src * 4), hi = R(0x12 + src * 4);
    for (int j = 0; j < 8; ++j) {
      const unsigned v = ((j < 4 ? lo : hi) >> (12 - 4 * (j & 3))) & 15;
      if (v == 4u + (unsigned)n) car |= 1u << j;
      if (v == (unsigned)n) nom |= 1u << j;
    }
  }
  if (!car || !nom) return 0;
  if (n < 2 && (nom & 1)) return 0;
  if (R(0x00) & 2) {   /* 640 ou 704 points */
    static const unsigned fen[4] = {0x07, 0x0E, 0x0D, 0x0B};
    for (int t = 0; t < 4; ++t)
      if ((nom >> t) & 1) {
        if (car & fen[t]) return car < nom;
      }
    return 1;
  }
  static const unsigned fen[8] = {0xF7, 0xEF, 0xCF, 0x8F, 0x0F, 0x0E, 0x0C, 0x08};
  for (int t = 0; t < 8; ++t)
    if (((nom >> t) & 1) && (car & fen[t])) return 0;
  return 1;
}

/* Écran externe (VDP2 2.5, EXBGEN) : l'image de la carte MPEG à la place de NBG1. Même calcul,
   en entiers, que le programme des plans du rendu Vulkan (vk_nbg.c, exbg) ; correspondance avec
   les points du VDP2 PROVISOIRE (docs/modernisation/CARTE_MPEG.md). */
static int exg(int v, int k) { return v >= 0 ? (v * k) / 8 : -((-v * k) / 8); }
static int exinv(unsigned r) {
  const int A = (int)((r >> 4) & 0x3FF), B = (r & 7) ? (int)(r & 7) : 1, C = (r & 0x8000) != 0, D = (r & 8) != 0;
  if (!C) return D ? (65536 * B) / ((A + 1) * B + 1) : (65536 * B) / ((A + 2) * B - 1);
  return D ? (65536 * (A * B + 1)) / B : (65536 * ((A + 1) * B - 1)) / B;
}
static int clamp255(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }
static void exbg_point(const Ln* ln, int x, Pt* p) {
  const uint32_t* h = ln->e->exbg;
  if (!h || !(h[0] & 1)) return;
  const unsigned prio = (R(0xF8) >> 8) & 7;
  if (!prio) return;
  const unsigned tvmd = R(0x00), vres = (tvmd >> 4) & 3;
  const int sx = (tvmd & 2) ? x >> 1 : x, sy = ln->dbl ? ln->y >> 1 : ln->y;
  const int lv = vres == 2 ? 256 : (vres == 1 ? 240 : 224);
  const int cx = sx + (int)h[11] - 150, cy = sy + (int)h[12] - 38 + ((int)h[18] - lv) / 2;
  const int dpx = (int)h[7], dpy = (int)h[8], dsx = (int)h[9], dsy = (int)h[10];
  int r = 0, g = 0, b = 0, vis = 0;
  if ((h[0] & 2) && cx >= dpx && cx < dpx + dsx && cy >= dpy && cy < dpy + dsy) {
    const int w = (int)h[1], hh = (int)h[2];
    int iu = (int)h[3] + (((cx - dpx) * exinv(h[5])) >> 16);
    int iv = (int)h[4] + (((cy - dpy) * exinv(h[6])) >> 16);
    const unsigned mh = (h[16] >> 8) & 0xFF, mv = h[16] & 0xFF;
    if (mh > 0 && mh < 11) iu -= iu % (1 << mh);
    if (mv > 0 && mv < 11) iv -= iv % (1 << mv);
    if (iu >= 0 && iv >= 0 && iu < w && iv < hh) {
      const uint8_t* pl = (const uint8_t*)(h + 32);
      const unsigned wh = (unsigned)(w * hh), ci = (unsigned)((iv >> 1) * (w >> 1) + (iu >> 1));
      int Y = pl[iv * w + iu], Cb = (int)pl[wh + ci] - 128, Cr = (int)pl[wh + wh / 4 + ci] - 128;
      const unsigned key = h[15] & 3;
      const int tp = key && Y < (key == 1 ? 64 : (key == 2 ? 96 : 128));
      const unsigned fd = (h[14] >> 8) & 0xFF;
      const int gy = (int)(fd & 15) - 8, gc = (int)(fd >> 4) - 8;
      Y = 16 + exg(Y - 16, 8 + gy); Cb = exg(Cb, 8 + gc); Cr = exg(Cr, 8 + gc);
      const int yy = (Y - 16) * 298;
      r = clamp255((yy + 409 * Cr + 128) >> 8);
      g = clamp255((yy - 100 * Cb - 208 * Cr + 128) >> 8);
      b = clamp255((yy + 516 * Cb + 128) >> 8);
      vis = !tp || ((R(0x20) >> 9) & 1);
    }
  } else if (h[13] & 0x8000) {
    r = (int)((h[13] & 0x1F) << 3); g = (int)(((h[13] >> 5) & 0x1F) << 3); b = (int)(((h[13] >> 10) & 0x1F) << 3);
    vis = 1;
  }
  if (!vis) return;
  champs_ecran(ln, 1, p);
  p->couche = 1;
  const unsigned sccm = (R(0xEE) >> 2) & 3;
  if (sccm == 1 || sccm == 2) p->cc = 0;
  p->pal = 0;
  p->col = (uint32_t)r | ((uint32_t)g << 8) | ((uint32_t)b << 16);
  /* nombre de couleurs de NBG1 : comme le rendu Vulkan (vk_nbg.c, exbg), PROVISOIRE */
  {
    const unsigned nc = (R(0x28) >> 12) & 3;
    if (nc != 3) {
      const unsigned w = (unsigned)(r >> 3) | ((unsigned)(g >> 3) << 5) | ((unsigned)(b >> 3) << 10);
      const unsigned v = w & (nc == 0 ? 0xF : (nc == 1 ? 0xFF : 0x7FF));
      if (v == 0 && !((R(0x20) >> 9) & 1)) { p->on = 0; return; }
      p->pal = 1;
      p->col = (v + (((R(0xE4) >> 4) & 7) << 8)) & 0x7FF;
    }
  }
  p->prio = (int)prio;
  p->on = 1;
}

static void nbg_point(const Ln* ln, int n, int x, Pt* p) {
  memset(p, 0, sizeof(*p));
  if (n == 1 && (R(0x02) & 1)) { exbg_point(ln, x, p); return; }
  const unsigned bgon = R(0x20);
  if (!((bgon >> n) & 1) || (bgon & 0x30) == 0x30) return;
  Ecran s;
  ecran_nbg(ln, n, &s);
  /* MiSTer (« Priority », N1ON à N3ON) : écrans qui ne s'affichent plus selon les couleurs et la
     réduction de NBG0 et NBG1 (table 4.x du manuel), que NBG0 et NBG1 soient en service ou non */
  {
    const unsigned c0 = (R(0x28) >> 4) & 7, c1 = (R(0x28) >> 12) & 3, zm = R(0x98);
    const int red0 = ((c0 & 1) && (zm & 1)) || (zm & 2), red1 = ((c1 & 1) && (zm & 0x100)) || (zm & 0x200);
    if (n == 1 && (c0 & 4)) return;
    if (n == 2 && ((c0 & 6) || red0)) return;
    if (n == 3 && ((c0 & 4) || (c1 & 2) || red1)) return;
  }
  champs_ecran(ln, n, p);
  p->couche = n;
  unsigned y = (unsigned)ln->y;
  /* 4.11 mosaïque : tout le pavé prend le point de son coin haut gauche */
  const unsigned mz = R(0x22);
  const int mosaique = (mz >> n) & 1;
  if (mosaique) { x -= x % (int)(((mz >> 8) & 15) + 1); y -= y % (((mz >> 12) & 15) + 1); }
  unsigned X, Y, hpx = (unsigned)x, sxi;
  int lscroll = 0;
  if (n < 2) {
    /* 5.2 : coordonnée affichée = défilement + incrément x compteur, fraction jetée (MiSTer) */
    const unsigned b = n ? 0x80 : 0x70;
    unsigned zx = ((R(b + 8) & 7) << 8) | (R(b + 10) >> 8);
    sxi = R(b) & 0x7FF;
    const unsigned zy = ((R(b + 12) & 7) << 8) | (R(b + 14) >> 8);
    const unsigned sc = (R(0x9A) >> (n * 8)) & 0x3F;
    unsigned sx = ((R(b) & 0x7FF) << 8) | (R(b + 2) >> 8), sy = ((R(b + 4) & 0x7FF) << 8) | (R(b + 6) >> 8);
    unsigned depuis = y;
    lscroll = (sc & 0x0E) != 0;
    if (sc & 0x0E) {
      /* 5.3 : table par ligne lue toutes les 1, 2, 4 ou 8 rangées (X, Y, incrément X) ; entre deux
         lectures de Y la coordonnée avance de l'incrément vertical (MiSTer) */
      const unsigned pas = 1u << ((sc >> 4) & 3), k = y / pas;
      unsigned t = ((((unsigned)R(n ? 0xA4 : 0xA0) << 16) | R(n ? 0xA6 : 0xA2)) & 0x7FFFE) << 1;
      t += k * 4 * (((sc >> 1) & 1) + ((sc >> 2) & 1) + ((sc >> 3) & 1));
      if (sc & 2) { sx += fix11(ln, t); t += 4; }
      if (sc & 4) { sy += fix11(ln, t); t += 4; depuis = y - k * pas; }
      if (sc & 8) zx = ((v16(ln, t) & 7) << 8) | (v16(ln, t + 2) >> 8);
    }
    if ((sc & 1) && !mosaique) {
      /* 5.3 : défilement vertical par colonne, une entrée par cellule du plan, la première pour la
         cellule en partie visible au bord gauche (MiSTer, simulé par le banc) ; deux plans :
         entrées alternées */
      unsigned t = ((((unsigned)R(0x9C) << 16) | R(0x9E)) & 0x7FFFE) << 1;
      const int deux = (R(0x9A) & 0x0101) == 0x0101;
      t += (((unsigned)x + ((sx >> 8) & 7)) >> 3) * (deux ? 8u : 4u) + ((deux && n) ? 4u : 0u);
      sy += fix11(ln, t);
    }
    hpx = (zx * (unsigned)x) >> 8;
    X = (sx + zx * (unsigned)x) >> 8;
    Y = (sy + zy * depuis) >> 8;
  } else {
    sxi = R(n == 2 ? 0x90 : 0x94) & 0x7FF;
    X = (R(n == 2 ? 0x90 : 0x94) & 0x7FF) + (unsigned)x;
    Y = (R(n == 2 ? 0x92 : 0x96) & 0x7FF) + y;
  }
  const int bitmap = n < 2 && ((R(0x28) >> (1 + n * 8)) & 1);
  if (bitmap) {
    /* 4.10 : 512 ou 1024 points sur 256 ou 512, par blocs de 20000H désignés par MPOFN */
    const unsigned bmsz = (R(0x28) >> (2 + n * 8)) & 3, bl = (bmsz & 2) ? 1024 : 512, bh = (bmsz & 1) ? 512 : 256;
    const unsigned base = ((R(0x3C) >> (n * 4)) & 7) * 0x20000, bm = R(0x2C) >> (n * 8);
    X %= bl; Y %= bh;
    const uint32_t dcc = lire_bitmap(ln, base, bl, s.chcn, X, Y, ln->cg_ok[n]);
    point_fini(ln, &s, dcc, (bm & 7) << 4, (bm >> 5) & 1, (bm >> 4) & 1, p);
    return;
  }
  if (!lscroll && penalite_cycles(ln, n)) {
    const unsigned pw = s.chsz ? 16 : 8;
    if (hpx + (sxi & (pw - 1)) < 8) { memset(p, 0, sizeof(*p)); return; }
    X -= 8;
  }
  nbg_cellule(ln, &s, n, X, Y, p);
}

/* ------------------------------------------------------------------------------------------ */
/* Plans de rotation (chapitre 6), arithmétique de MiSTer                                         */
/* ------------------------------------------------------------------------------------------ */
static inline int32_t mult_rc(int32_t a, int32_t b) { return (int32_t)(uint32_t)((uint64_t)((int64_t)a * (int64_t)b) >> 16); }
static inline int32_t rc_if(uint32_t w, int ibits) { return (int32_t)(((uint32_t)sext((w >> 16) & ((1u << ibits) - 1), ibits) << 16) | (w & 0xFFC0)); }
static inline int32_t rc_coord(unsigned w16) { return (int32_t)((uint32_t)sext(w16 & 0x3FFF, 14) << 16); }
static inline int64_t ra_inc(uint32_t w) { return (int64_t)sext((w >> 6) & 0xFFFFF, 20) << 6; }   /* AddrIncToRA */

/* Paramètres de rotation de la ligne, accumulateurs Xst, Yst et KAy comme MiSTer : valeur de la
   table à la première ligne, puis + DXst, DYst, DKAst (de la table de la ligne) à chaque ligne ;
   RPRCTL fait relire la table (manuel corrigé et Mednafen ; MiSTer l'ignore : le manuel fait foi,
   règle de Francois du 6 décembre 2026). */
static void rotation_ligne(Vdp2oContexte* c, Ln* ln) {
  const unsigned rpta = ((((unsigned)R(0xBC) & 7) << 16) | R(0xBE)) << 1;
  for (int s = 0; s < 2; ++s) {
    const unsigned t = (rpta & 0x7FF7C) + (s ? 0x80 : 0);
    const int32_t Xst = rc_if(v32(ln, t), 13), Yst = rc_if(v32(ln, t + 4), 13), Zst = rc_if(v32(ln, t + 8), 13);
    const int32_t DXst = rc_if(v32(ln, t + 0x0C), 3), DYst = rc_if(v32(ln, t + 0x10), 3);
    const int32_t DX = rc_if(v32(ln, t + 0x14), 3), DY = rc_if(v32(ln, t + 0x18), 3);
    const int32_t A = rc_if(v32(ln, t + 0x1C), 4), B = rc_if(v32(ln, t + 0x20), 4), C = rc_if(v32(ln, t + 0x24), 4);
    const int32_t D = rc_if(v32(ln, t + 0x28), 4), E = rc_if(v32(ln, t + 0x2C), 4), F = rc_if(v32(ln, t + 0x30), 4);
    const int32_t Px = rc_coord(v16(ln, t + 0x34)), Py = rc_coord(v16(ln, t + 0x36)), Pz = rc_coord(v16(ln, t + 0x38));
    const int32_t Cx = rc_coord(v16(ln, t + 0x3C)), Cy = rc_coord(v16(ln, t + 0x3E)), Cz = rc_coord(v16(ln, t + 0x40));
    const int32_t Mx = rc_if(v32(ln, t + 0x44), 14), My = rc_if(v32(ln, t + 0x48), 14);
    /* première rangée : table ; ensuite accumulateurs, sauf si RPRCTL demande la relecture
       (manuel corrigé, RxXSTRE, RxYSTRE, RxKASTRE ; Mednafen) */
    const unsigned rprctl = (unsigned)R(0xB2) >> (s ? 8 : 0);
    const int premiere = ln->e->ligne == 0;
    c->xst[s] = (premiere || (rprctl & 1)) ? Xst : (int32_t)((uint32_t)c->xst[s] + (uint32_t)DXst);
    c->yst[s] = (premiere || (rprctl & 2)) ? Yst : (int32_t)((uint32_t)c->yst[s] + (uint32_t)DYst);
    if (premiere || (rprctl & 4)) c->kay[s] = 0;
    else c->kay[s] += ra_inc(v32(ln, t + 0x58));
#define SUB(a, b) ((int32_t)((uint32_t)(a) - (uint32_t)(b)))
#define ADD(a, b) ((int32_t)((uint32_t)(a) + (uint32_t)(b)))
    Rot* r = &ln->rp[s];
    r->dx = ADD(mult_rc(A, DX), mult_rc(B, DY));
    r->dy = ADD(mult_rc(D, DX), mult_rc(E, DY));
    r->xsp = ADD(ADD(mult_rc(A, SUB(c->xst[s], Px)), mult_rc(B, SUB(c->yst[s], Py))), mult_rc(C, SUB(Zst, Pz)));
    r->ysp = ADD(ADD(mult_rc(D, SUB(c->xst[s], Px)), mult_rc(E, SUB(c->yst[s], Py))), mult_rc(F, SUB(Zst, Pz)));
    r->xp = ADD(ADD(ADD(ADD(Cx, mult_rc(A, SUB(Px, Cx))), mult_rc(B, SUB(Py, Cy))), mult_rc(C, SUB(Pz, Cz))), Mx);
    r->yp = ADD(ADD(ADD(ADD(Cy, mult_rc(D, SUB(Px, Cx))), mult_rc(E, SUB(Py, Cy))), mult_rc(F, SUB(Pz, Cz))), My);
#undef SUB
#undef ADD
    r->kx = sext(v32(ln, t + 0x4C) & 0xFFFFFF, 24);
    r->ky = sext(v32(ln, t + 0x50) & 0xFFFFFF, 24);
    r->kast = v32(ln, t + 0x54) & 0xFFFFFFC0u;
    r->kay = c->kay[s];
    r->dkax = ra_inc(v32(ln, t + 0x5C));
  }
}

/* Mot de coefficient : adresse de la table (RxCTAddr de MiSTer) pour le jeu s au point x (KAx = x
   x DKAx en lecture par point, 0 sinon). Rend la donnée sur 32 bits (un mot : dans les 16 bits
   hauts). par_point : lecture par point (une banque non réservée aux coefficients rend 0). */
static uint32_t coef_mot(const Ln* ln, int s, int x, int par_point) {
  const unsigned kt = (R(0xB4) >> (s * 8)) & 0x1F, ktaof = (R(0xB6) >> (s * 8)) & 7, un = (kt >> 1) & 1;
  const Rot* r = &ln->rp[s];
  const int64_t tot = ((int64_t)ktaof << 32) + (int64_t)r->kast + r->kay + (par_point ? (int64_t)x * r->dkax : 0);
  const uint32_t offs = (uint32_t)(tot >> 16) & 0x7FFFF;
  if ((R(0x0E) >> 15) & 1) {
    /* CRKTE : table dans la moitié haute de la CRAM (mode 1) */
    if (un) return (uint32_t)c16(ln, (0x400 + (offs & 0x3FF)) * 2) << 16;
    const unsigned i = 0x400 + ((offs & 0x1FF) << 1);
    return ((uint32_t)c16(ln, i * 2) << 16) | c16(ln, (i + 1) * 2);
  }
  const unsigned a = un ? (offs & 0x7FFFF) * 2 : (offs & 0x3FFFF) * 4;
  if (par_point && !ln->coef_banque[(a >> 17) & 3]) return 0;
  return un ? (uint32_t)v16(ln, a) << 16 : v32(ln, a);
}

/* CTData (MiSTer) : bit de transparence, couleur de ligne, valeur en 16.16. */
static void coef_decode(unsigned kt, uint32_t dw, int* tp, unsigned* lcsd, int32_t* val) {
  const unsigned un = (kt >> 1) & 1, m3 = ((kt >> 2) & 3) == 3;
  *tp = (int)(dw >> 31);
  *lcsd = un ? 0 : (dw >> 24) & 0x7F;
  if (!m3) *val = un ? (int32_t)((uint32_t)sext((dw >> 16) & 0x7FFF, 15) << 6) : sext(dw & 0xFFFFFF, 24);
  else *val = un ? (int32_t)((uint32_t)sext((dw >> 16) & 0x7FFF, 15) << 14) : (int32_t)((dw & 0xFFFFFF) << 8);
}

/* Coordonnées affichées (parties entières sur 16 bits) du jeu s au point x ; rend la donnée de
   coefficient décodée dans *tp, *lcsd. coef : mot de coefficient à utiliser (si la table sert). */
static void rot_coord(const Ln* ln, int s, int x, uint32_t coef, int* X, int* Y, int* tp, unsigned* lcsd) {
  const Rot* r = &ln->rp[s];
  const unsigned kt = (R(0xB4) >> (s * 8)) & 0x1F;
  int32_t kx = r->kx, ky = r->ky, xp = r->xp;
  *tp = 0;
  *lcsd = 0;
  if (kt & 1) {
    int32_t v;
    coef_decode(kt, coef, tp, lcsd, &v);
    switch ((kt >> 2) & 3) {
      case 0: kx = ky = v; break;
      case 1: kx = v; break;
      case 2: ky = v; break;
      /* mode 3 : la donnée remplace Xp (manuel et Mednafen ; MiSTer décode la donnée sans la
         brancher : pas d'arbitre, PROVISOIRE) */
      default: xp = v; break;
    }
  }
  const int32_t xs = (int32_t)((uint32_t)r->xsp + (uint32_t)x * (uint32_t)r->dx);
  const int32_t ys = (int32_t)((uint32_t)r->ysp + (uint32_t)x * (uint32_t)r->dy);
  *X = (int)(int16_t)((uint32_t)(xp + mult_rc(kx, xs)) >> 16);
  *Y = (int)(int16_t)((uint32_t)(r->yp + mult_rc(ky, ys)) >> 16);
}

/* RxScreenOver (MiSTer) */
static int hors_zone(unsigned ovr, int X, int Y, unsigned plsz, int bitmap, unsigned bmsz) {
  const unsigned ux = (unsigned)X & 0xFFFF, uy = (unsigned)Y & 0xFFFF;
  unsigned mx, my;
  if (ovr == 0) return 0;
  if (ovr == 3) mx = my = 0xFE00;
  else if (!bitmap) {
    if (plsz == 0) mx = my = 0xF800;
    else if (plsz == 1) { mx = 0xF000; my = 0xF800; }
    else mx = my = 0xF000;
  } else {
    mx = 0xFE00;
    my = bmsz ? 0xFE00 : 0xFF00;
  }
  return (ux & mx) || (uy & my);
}

/* Point de RBG0 (un = 0) ou de RBG1 (un = 1) au point x de la rangée. */
static void rbg_point(const Ln* ln, int un, int x, int wn, Pt* p) {
  memset(p, 0, sizeof(*p));
  const unsigned bgon = R(0x20);
  if (!(bgon & (un ? 0x20 : 0x10))) return;
  /* RBG1 (6.2) : jeu B, registres de NBG0, place de NBG0 (MiSTer N0ON) */
  Ecran s;
  int jeu;
  const unsigned chctlb = R(0x2A);
  if (un) {
    ecran_nbg(ln, 0, &s);
    champs_ecran(ln, 0, p);
    p->couche = VDP2O_RBG1;
    jeu = 1;
  } else {
    s.n = 4;
    s.chsz = (chctlb >> 8) & 1;
    s.chcn = (chctlb >> 12) & 7;
    if (s.chcn > 4) s.chcn = 4;
    s.pncn = R(0x38);
    s.caos = R(0xE6) & 7;
    s.tpon = (bgon >> 12) & 1;
    s.prin = R(0xFC) & 7;
    s.sprm = (R(0xEA) >> 8) & 3;
    s.sccm = (R(0xEE) >> 8) & 3;
    champs_ecran(ln, 4, p);
    p->couche = VDP2O_RBG0;
    /* 6.x, mode de paramètres : 0 = A, 1 = B, 2 = A puis B là où le coefficient de A a son bit de
       poids fort, 3 = B dans la zone active de la fenêtre de paramètres (WCTLD bas, sans fenêtre
       de sprites : MiSTer RPW_EN, Mednafen) */
    const unsigned rpmd = R(0xB0) & 3;
    jeu = rpmd == 1 || (rpmd == 3 && fenetre_active(ln, R(0xD6) & 0x8F, x << ln->haute, wn));
  }
  /* mosaïque horizontale seulement (4.11 ; MiSTer : NBG0 pour RBG1) */
  const unsigned mz = R(0x22);
  if ((mz >> (un ? 0 : 4)) & 1) x -= x % (int)(((mz >> 8) & 15) + 1);
  int X, Y, tp;
  unsigned lcsd;
  const unsigned rpmd = R(0xB0) & 3;
  uint32_t coef = (un || !ln->coef_par_point) ? ln->coef_ligne[jeu] : coef_mot(ln, jeu, x, 1);
  rot_coord(ln, jeu, x, coef, &X, &Y, &tp, &lcsd);
  /* couleur de ligne tirée des coefficients (KLCE) : jeu choisi pour le point (A en mode 2), que le
     point de RBG0 soit affiché ou non (MiSTer : RPxKLCE_PIPE et RPxLCSD de R0_RP remplacent les 7
     bits bas de la couleur de ligne de chaque point) */
  if (!un && ((R(0xB4) >> (jeu * 8)) & 0x11) == 0x11) { p->klce = 1; p->lcsd = lcsd; }
  if (!un && rpmd == 2 && (R(0xB4) & 1) && tp) {
    /* table 6.4, MiSTer RxCTTP : le coefficient de A est invalidé, B s'affiche avec son propre
       coefficient (celui de la ligne : MiSTer ne lit par point que le jeu choisi, ici A) */
    jeu = 1;
    rot_coord(ln, 1, x, ln->coef_ligne[1], &X, &Y, &tp, &lcsd);
  }
  if (((R(0xB4) >> (jeu * 8)) & 1) && tp) return;   /* point rendu transparent par le coefficient */
  const unsigned plsz0 = (R(0x3A) >> (8 + jeu * 4)) & 3, plsz = plsz0 == 2 ? 3 : plsz0;
  const unsigned ovr = (R(0x3A) >> (10 + jeu * 4)) & 3;
  const int bitmap = !un && ((chctlb >> 9) & 1);
  const unsigned bmsz = (chctlb >> 10) & 1;
  const uint8_t* nt = ln->rnt_ok[un];
  const uint8_t* cg = ln->rcg_ok[un];
  if (!(bitmap && ovr == 1) && hors_zone(ovr, X, Y, plsz, bitmap, bmsz)) {
    if (ovr != 1) return;   /* 2 et 3 : transparent hors de la zone */
    /* 1 : motif de dépassement (OVPNR) lu comme un nom de motif d'un mot complété par PNCNR
       (MiSTer PNData sur OVPNR, Mednafen OverCharCase) ; en bitmap, sans effet (MiSTer : le
       bitmap ne lit pas de nom de motif, le point n'est pas rendu transparent) */
    unsigned car, pal, hf, vf, pr, scc;
    nom_motif(s.pncn | 0x8000, s.chsz, s.chcn, R(jeu ? 0xBA : 0xB8), 0, &car, &pal, &hf, &vf, &pr, &scc);
    const uint32_t dcc = lire_motif(ln, car, s.chsz, s.chcn, (unsigned)X, (unsigned)Y, hf, vf, cg);
    point_fini(ln, &s, dcc, pal, pr, scc, p);
    return;
  }
  if (bitmap) {
    /* RxBMAddr : 512 x 256 ou 512 x 512, origine = décalage de carte du jeu x 20000H */
    const unsigned base = ((R(0x3E) >> (jeu ? 4 : 0)) & 7) * 0x20000, bm = R(0x2E);
    const unsigned bx = (unsigned)X & 511, by = (unsigned)Y & (bmsz ? 511 : 255);
    const uint32_t dcc = lire_bitmap(ln, base, 512, s.chcn, bx, by, cg);
    point_fini(ln, &s, dcc, (bm & 7) << 4, (bm >> 5) & 1, (bm >> 4) & 1, p);
    return;
  }
  /* RxPNAddr : carte de 4 x 4 plans */
  const unsigned w = (plsz & 1) ? 1024 : 512, h = (plsz & 2) ? 1024 : 512;
  const unsigned ux = (unsigned)X % (w * 4), uy = (unsigned)Y % (h * 4);
  const unsigned plan = (uy / h) * 4 + ux / w;
  const unsigned rr = R((jeu ? 0x60 : 0x50) + (plan >> 1) * 2);
  unsigned mp = ((plan & 1) ? (rr >> 8) & 0x3F : rr & 0x3F) | (((R(0x3E) >> (jeu ? 4 : 0)) & 7) << 6);
  const unsigned px = ux % w, py = uy % h;
  const int one = (s.pncn & 0x8000) != 0;
  const unsigned psize = one ? (s.chsz ? 0x800u : 0x2000u) : (s.chsz ? 0x1000u : 0x4000u);
  if (plsz & 1) mp &= ~1u;
  if (plsz & 2) mp &= ~3u;
  unsigned pn = mp * psize + ((px >= 512 ? 1u : 0u) + (py >= 512 ? ((plsz & 1) ? 2u : 1u) : 0u)) * psize;
  if (s.chsz) pn += (((py & 511) >> 4) * 32 + ((px & 511) >> 4)) * (one ? 2u : 4u);
  else pn += (((py & 511) >> 3) * 64 + ((px & 511) >> 3)) * (one ? 2u : 4u);
  pn &= 0x7FFFF;
  unsigned mot = 0, mot2 = 0;
  if (nt[(pn >> 17) & 3]) { mot = v16(ln, pn); if (!one) mot2 = v16(ln, pn + 2); }
  unsigned car, pal, hf, vf, pr, scc;
  nom_motif(s.pncn, s.chsz, s.chcn, mot, mot2, &car, &pal, &hf, &vf, &pr, &scc);
  const uint32_t dcc = lire_motif(ln, car, s.chsz, s.chcn, px, py, hf, vf, cg);
  point_fini(ln, &s, dcc, pal, pr, scc, p);
}

/* ------------------------------------------------------------------------------------------ */
/* Sprites (chapitre 9) : SpriteData de MiSTer                                                    */
/* ------------------------------------------------------------------------------------------ */
typedef struct {
  int tp;          /* transparent comme couleur */
  int wn;          /* bit de fenêtre de sprites */
  int sd;          /* ombre (normale, MSB sur le sprite, MSB transparente) */
  int pal;
  uint32_t col;
  unsigned pr, cc;
} Spr;

static void sprite_donnee(const Ln* ln, unsigned d, Spr* o) {
  const unsigned spctl = R(0xE0), type = spctl & 15, spwinen = (spctl >> 4) & 1, spclmd = (spctl >> 5) & 1;
  const unsigned tpsdsl = (R(0xE2) >> 8) & 1;
  unsigned msb = 0, nsd, tpen, pr, cc, dc;
#define B(i) ((d >> (i)) & 1u)
#define NSDM(hi) (((d & ((2u << (hi)) - 2u)) == ((2u << (hi)) - 2u)) && !(d & 1))
  switch (type) {
    case 0x0: nsd = NSDM(10); tpen = 0; pr = (B(15) << 1) | B(14); cc = (d >> 11) & 7; dc = d & 0x7FF; break;
    case 0x1: nsd = NSDM(10); tpen = 0; pr = (d >> 13) & 7; cc = (d >> 11) & 3; dc = d & 0x7FF; break;
    case 0x2: msb = B(15); nsd = NSDM(10); tpen = B(15); pr = B(14); cc = (d >> 11) & 7; dc = d & 0x7FF; break;
    case 0x3: msb = B(15); nsd = NSDM(10); tpen = B(15); pr = (d >> 13) & 3; cc = (d >> 11) & 3; dc = d & 0x7FF; break;
    case 0x4: msb = B(15); nsd = NSDM(9); tpen = B(15); pr = (d >> 13) & 3; cc = (d >> 10) & 7; dc = d & 0x3FF; break;
    case 0x5: msb = B(15); nsd = NSDM(10); tpen = B(15); pr = (d >> 12) & 7; cc = B(11); dc = d & 0x7FF; break;
    case 0x6: msb = B(15); nsd = NSDM(9); tpen = B(15); pr = (d >> 12) & 7; cc = (d >> 10) & 3; dc = d & 0x3FF; break;
    case 0x7: msb = B(15); nsd = NSDM(8); tpen = B(15); pr = (d >> 12) & 7; cc = (d >> 9) & 7; dc = d & 0x1FF; break;
    case 0x8: nsd = NSDM(6); tpen = 1; pr = B(7); cc = 0; dc = d & 0x7F; break;
    case 0x9: nsd = NSDM(5); tpen = 1; pr = B(7); cc = B(6); dc = d & 0x3F; break;
    case 0xA: nsd = NSDM(5); tpen = 1; pr = (d >> 6) & 3; cc = 0; dc = d & 0x3F; break;
    case 0xB: nsd = NSDM(5); tpen = 1; pr = 0; cc = (d >> 6) & 3; dc = d & 0x3F; break;
    case 0xC: nsd = NSDM(7); tpen = 1; pr = B(7); cc = 0; dc = d & 0xFF; break;
    case 0xD: nsd = NSDM(7); tpen = 1; pr = B(7); cc = B(6); dc = d & 0xFF; break;
    case 0xE: nsd = NSDM(7); tpen = 1; pr = (d >> 6) & 3; cc = 0; dc = d & 0xFF; break;
    default: nsd = NSDM(7); tpen = 1; pr = 0; cc = (d >> 6) & 3; dc = d & 0xFF; break;
  }
#undef B
#undef NSDM
  const int tp = !(((d & 0x7F00) && !(type & 8)) || (d & 0xFF));
  memset(o, 0, sizeof(*o));
  if (spclmd && (d & 0x8000)) {
    o->tp = (type & 8) ? tp : (tp && tpen && spwinen);
    o->col = rvb15(d);
    return;
  }
  const int msd = msb && !tp && !spwinen, tsd = msb && tp && tpsdsl && !spwinen;
  o->pal = 1;
  o->tp = tp || nsd || tsd;
  o->wn = (int)msb;
  o->sd = nsd || msd || tsd;
  o->pr = pr;
  o->cc = cc;
  o->col = dc;
}

/* ------------------------------------------------------------------------------------------ */
/* Cycles d'accès à la VRAM (Mednafen, TileFetcher::Start ; PROVISOIRE)                          */
/* ------------------------------------------------------------------------------------------ */
static void cycles_ligne(Ln* ln) {
  const unsigned ramctl = R(0x0E), bgon = R(0x20), vmode = (ramctl >> 8) & 3, rdbs = ramctl & 0xFF;
  const int nslots = (R(0x00) & 6) ? 4 : 8;
  memset(ln->nt_ok, 0, sizeof(ln->nt_ok));
  memset(ln->cg_ok, 0, sizeof(ln->cg_ok));
  for (int bank = 0; bank < 4; ++bank) {
    const int esb = bank & (2 | ((vmode >> (bank >> 1)) & 1));
    const unsigned rd = (rdbs >> (esb * 2)) & 3;
    /* registres CYCxxL/U : 8 accès par banque, T0 dans les bits hauts */
    unsigned vcp[8];
    const unsigned lo = R(0x10 + esb * 4), hi = R(0x12 + esb * 4);
    for (int k = 0; k < 4; ++k) { vcp[k] = (lo >> (12 - 4 * k)) & 15; vcp[4 + k] = (hi >> (12 - 4 * k)) & 15; }
    for (int n = 0; n < 4; ++n) {
      if ((bgon & 0x20) && (bank & 2)) continue;          /* banques B prises par RBG1 */
      if ((bgon & 0x10) && rd != 0) continue;             /* banque réservée aux RBG */
      for (int k = 0; k < nslots; ++k) {
        if (vcp[k] == (unsigned)(4 + n)) ln->cg_ok[n][bank] = 1;
        if (vcp[k] == (unsigned)n) ln->nt_ok[n][bank] = 1;
      }
    }
    /* RBG : selon RDBS (2 = noms de motif, 3 = motifs) ; avec RBG1, RBG0 garde les banques A et
       RBG1 prend B1 (noms) et B0 (motifs) */
    for (int un = 0; un < 2; ++un) {
      if (!(bgon & 0x20) || !un) {
        ln->rnt_ok[un][bank] = rd == 2 && (bank < 2 || !(bgon & 0x20));
        ln->rcg_ok[un][bank] = rd == 3 && (bank < 2 || !(bgon & 0x20));
      } else {
        ln->rnt_ok[un][bank] = bank == 3;
        ln->rcg_ok[un][bank] = bank == 2;
      }
    }
  }
  /* coefficients (6.4, Mednafen SetupRotVars) : banque réservée par RDBS = 1 ; sans partage de
     la VRAM, A1 suit A0 et B1 suit B0 */
  for (int b = 0; b < 4; ++b) ln->coef_banque[b] = ((rdbs >> (b * 2)) & 3) == 1;
  if (!(vmode & 1)) ln->coef_banque[1] = ln->coef_banque[0];
  if (!(vmode & 2)) ln->coef_banque[3] = ln->coef_banque[2];
  ln->coef_par_point = ((ramctl >> 15) & 1) || ln->coef_banque[0] || ln->coef_banque[1] || ln->coef_banque[2] || ln->coef_banque[3];
}

/* ------------------------------------------------------------------------------------------ */
/* Taille de l'image                                                                            */
/* ------------------------------------------------------------------------------------------ */
void vdp2o_dimensions(const uint16_t* regs, int* w, int* h, int* dbl) {
  static const int largeurs[8] = {320, 352, 640, 704, 320, 352, 640, 704};
  const unsigned tvmd = regs[0];
  const unsigned vres = (tvmd >> 4) & 3;
  const int d = (tvmd & 0xC0) == 0xC0;
  *w = largeurs[tvmd & 7];
  *h = (vres == 2 ? 256 : vres ? 240 : 224) * (d ? 2 : 1);
  if (dbl) *dbl = d;
}

void vdp2o_init(Vdp2oContexte* c) { memset(c, 0, sizeof(*c)); }

/* ------------------------------------------------------------------------------------------ */
/* Composition (MiSTer, « Priority », « Dots color », ColorCalc, ExtColorCalc, ColorOffset)      */
/* ------------------------------------------------------------------------------------------ */
static inline uint32_t demi(uint32_t c) { return (c >> 1) & 0x7F7F7F; }
static inline uint32_t quart(uint32_t c) { return (c >> 2) & 0x3F3F3F; }
static inline unsigned comp(uint32_t c, int k) { return (c >> (k * 8)) & 0xFF; }

int vdp2o_detail_x = -1;
char vdp2o_detail[1024];
void vdp2o_ligne(Vdp2oContexte* c, const Vdp2oEntree* e, Vdp2oSortie* s) {
  Ln lnb, *ln = &lnb;
  memset(ln, 0, sizeof(*ln));
  ln->e = e;
  ln->vram = e->vram;
  ln->cram = e->cram;
  int h;
  vdp2o_dimensions(e->regs, &ln->L, &h, &ln->dbl);
  ln->haute = (R(0x00) & 2) != 0;
  ln->y = e->y;
  s->w = ln->L;
  const unsigned bgon = R(0x20);

  /* 7.2 : écran de fond, une couleur ou une par rangée */
  const unsigned bkta = ((((unsigned)R(0xAC) & 7) << 16) | R(0xAE)) << 1;
  const uint32_t fond = rvb15(v16(ln, bkta + ((R(0xAC) & 0x8000) ? (unsigned)e->y * 2 : 0)));
  if (!(R(0x00) & 0x8000)) {
    /* affichage coupé : couleur du fond si BDCLMD, sinon noir (MiSTer BACK_DC, Mednafen) */
    for (int x = 0; x < ln->L; ++x) { s->rgb[x] = (R(0x00) & 0x100) ? fond : 0; s->couche[x] = VDP2O_ETEINT; }
    return;
  }
  cycles_ligne(ln);
  if (bgon & 0x30) {
    rotation_ligne(c, ln);
    for (int k = 0; k < 2; ++k) ln->coef_ligne[k] = coef_mot(ln, k, 0, 0);
  }
  /* 7.1 : écran de couleur de ligne */
  const unsigned lcta = ((((unsigned)R(0xA8) & 7) << 16) | R(0xAA)) << 1;
  const unsigned lc_pal = v16(ln, lcta + ((R(0xA8) & 0x8000) ? (unsigned)e->y * 2 : 0)) & 0x7FF;

  const unsigned ccctl = R(0xEC), crmd = (R(0x0E) >> 12) & 3;
  const int excc = ((ccctl >> 10) & 1) && !((ccctl >> 15) & 1);
  const int spccen = (ccctl >> 6) & 1, lcccen = (ccctl >> 5) & 1;
  const unsigned spctl = R(0xE0), spcccs = (spctl >> 12) & 3, spccn = (spctl >> 8) & 7;
  uint32_t prev1 = 0, prev2 = 0;
  int bprev1 = 0, bprev2 = 0;

  /* gradation, colonnes 0 et 1 : MiSTer y mêle des valeurs calculées avant le bord gauche, que ni
     le manuel ni ce modèle ne reproduisent (écart connu, PROVISOIRE ; banc : scènes « GRADATION ») */
  for (int x = 0; x < ln->L; ++x) {
    /* sprite */
    Spr sd;
    sprite_donnee(ln, (e->vdp1 && x >= 0) ? e->vdp1[x] : 0, &sd);
    const int wn = sd.wn && ((spctl >> 4) & 1);
    const int ccw = fenetre_active(ln, R(0xD6) >> 8, x, wn);   /* fenêtre de calcul de couleur */
    const unsigned sprin = (R(0xF0 + (sd.pr >> 1) * 2) >> ((sd.pr & 1) * 8)) & 7;
    Pt pile[6];
    int np = 0;
    Pt sp;
    memset(&sp, 0, sizeof(sp));
    sp.on = !sd.tp && sprin && !fenetre_active(ln, R(0xD4) >> 8, x, wn);
    sp.prio = (int)sprin;
    sp.pal = sd.pal;
    sp.col = sd.pal ? (sd.col + ((R(0xE6) >> 4) & 7) * 0x100) & 0x7FF : sd.col;
    sp.cc = spccen && !ccw && (spcccs == 0 ? sprin <= spccn : spcccs == 1 ? sprin == spccn : spcccs == 2 ? sprin >= spccn : 1);
    sp.ccm3 = spcccs == 3;
    sp.ratio = (R(0x100 + (sd.cc >> 1) * 2) >> ((sd.cc & 1) * 8)) & 31;
    sp.coen = (R(0x110) >> 6) & 1;
    sp.cosl = (R(0x112) >> 6) & 1;
    sp.sd = sd.sd;
    sp.lcen = (R(0xE8) >> 5) & 1;
    sp.boken = ((ccctl >> 15) & 1) && ((ccctl >> 12) & 7) == 0 && crmd == 0;
    sp.couche = VDP2O_SPRITE;
    if (sp.on) pile[np++] = sp;
    /* RBG0, puis NBG0 (ou RBG1) à NBG3 */
    Pt r0, n[4];
    rbg_point(ln, 0, x >> ln->haute, wn, &r0);
    if (r0.on && fenetre_active(ln, R(0xD4) & 0xFF, x, wn)) r0.on = 0;
    if (bgon & 0x20) rbg_point(ln, 1, x >> ln->haute, wn, &n[0]);
    else nbg_point(ln, 0, x, &n[0]);
    for (int k = 1; k < 4; ++k) nbg_point(ln, k, x, &n[k]);
    for (int k = 0; k < 4; ++k)
      if (n[k].on && fenetre_active(ln, (R(k < 2 ? 0xD0 : 0xD2) >> ((k & 1) * 8)) & 0xFF, x, wn)) n[k].on = 0;
    /* ombre portée par le sprite sur chaque écran : SDCTL et priorité du sprite >= celle de l'écran */
    r0.sd = ((R(0xE2) >> 4) & 1) && sd.sd && sprin >= (unsigned)r0.prio;
    for (int k = 0; k < 4; ++k) n[k].sd = ((R(0xE2) >> k) & 1) && sd.sd && sprin >= (unsigned)n[k].prio;
    if (r0.on) { r0.cc &= !ccw; pile[np++] = r0; }
    for (int k = 0; k < 4; ++k) if (n[k].on) { n[k].cc &= !ccw; pile[np++] = n[k]; }
    /* tri par priorité décroissante ; à priorité égale l'ordre d'entrée : sprite, RBG0, NBG0... */
    for (int i = 1; i < np; ++i)
      for (int j = i; j > 0 && pile[j].prio > pile[j - 1].prio; --j) { Pt t = pile[j]; pile[j] = pile[j - 1]; pile[j - 1] = t; }
    /* fond : sous tout, et partout où il manque une image (MiSTer : FST, SEC, THD valent le fond) */
    Pt bk;
    memset(&bk, 0, sizeof(bk));
    bk.on = 1;
    bk.col = fond;
    bk.ratio = (R(0x10E) >> 8) & 31;
    bk.coen = (R(0x110) >> 5) & 1;
    bk.cosl = (R(0x112) >> 5) & 1;
    bk.sd = ((R(0xE2) >> 5) & 1) && sd.sd;
    bk.couche = VDP2O_FOND;
    if (x == vdp2o_detail_x) {
      /* diagnostic (KRONOS_ORACLE_POINT) : pile du point, après tri */
      static const char* nm[] = {"NBG0", "NBG1", "NBG2", "NBG3", "RBG0", "RBG1", "sprite", "fond", "éteint"};
      int o = snprintf(vdp2o_detail, sizeof(vdp2o_detail), "sprite mot %04X (tp %d pr %u cc %u sd %d wn %d) ; ccw %d ; pile :",
                       (e->vdp1 && x >= 0) ? e->vdp1[x] : 0, sd.tp, sd.pr, sd.cc, sd.sd, wn, ccw);
      for (int i = 0; i < np && o < (int)sizeof(vdp2o_detail) - 128; ++i)
        o += snprintf(vdp2o_detail + o, sizeof(vdp2o_detail) - o, " [%s prio %d %s %06X cc %d m3 %d ratio %d coen %d cosl %d sd %d lcen %d]",
                      nm[pile[i].couche % 9], pile[i].prio, pile[i].pal ? "pal" : "rvb", pile[i].col, pile[i].cc, pile[i].ccm3, pile[i].ratio,
                      pile[i].coen, pile[i].cosl, pile[i].sd, pile[i].lcen);
      for (int k = 0; k < 4 && o < (int)sizeof(vdp2o_detail) - 64; ++k)
        if (!n[k].on) o += snprintf(vdp2o_detail + o, sizeof(vdp2o_detail) - o, " (NBG%d absent)", k);
    }
    Pt fst = np > 0 ? pile[0] : bk, sec = np > 1 ? pile[1] : bk, thd = np > 2 ? pile[2] : bk, fth;
    /* MiSTer : RBG0 ne va jamais en troisième position (il n'entre qu'en FST ou SEC), mais il n'y
       a que le sprite qui puisse le précéder : sans effet */
    /* écran désigné pour la gradation, puis écran de couleur de ligne (11.3) */
    if (fst.boken) { sec = thd = fth = fst; }
    else if (sec.boken) { thd = fth = sec; }
    else if (fst.lcen) {
      fth = thd;
      thd = sec;
      memset(&sec, 0, sizeof(sec));
      sec.pal = 1;
      sec.col = lc_pal;
      if (r0.klce) sec.col = (lc_pal & ~0x7Fu) | r0.lcsd;
      sec.cc = lcccen && !ccw;
      sec.ratio = R(0x10E) & 31;
      sec.couche = VDP2O_FOND;
    } else {
      memset(&fth, 0, sizeof(fth));
      fth.pal = 0;
      fth.col = 0;
    }
    /* couleurs des quatre images */
    int msb_fst = 0, msb_dummy;
    const uint32_t cfst = fst.pal ? cram_couleur(ln, fst.col, &msb_fst) : fst.col;
    const uint32_t csec_raw = sec.pal ? cram_couleur(ln, sec.col, &msb_dummy) : sec.col;
    const uint32_t cthd_raw = thd.pal ? cram_couleur(ln, thd.col, &msb_dummy) : thd.col;
    const uint32_t cfth_raw = fth.pal ? cram_couleur(ln, fth.col, &msb_dummy) : fth.col;
    uint32_t csec;
    int ccen;
    if (!ln->haute) {
      /* ExtColorCalc : calcul étendu (12.1) et gradation (12.2) */
      const uint32_t cthd = bprev1 ? prev1 : cthd_raw;
      const uint32_t cfth = bprev2 ? prev2 : cfth_raw;
      const int bok = sec.boken && crmd == 0;
      /* sprite en deuxième image : seul SPCCEN compte pour le calcul étendu, pas la condition de calcul
         des sprites (relevé sur console, ticket 812 de Kronos, scène « T812 » du banc ; MiSTer prend la
         condition : l'observation du matériel l'emporte) */
      const int sec_cc = sec.couche == VDP2O_SPRITE ? (spccen && !ccw) : sec.cc;
      const int rtsec = (sec_cc && !(crmd && thd.pal) && excc) || bok;
      const int rtthd = (thd.cc && fst.lcen && excc) || bok;
      if (!rtsec) csec = csec_raw;
      else if (!rtthd) csec = demi(csec_raw) + demi(cthd);
      else csec = demi(csec_raw) + quart(cthd) + quart(cfth);
      prev2 = prev1; bprev2 = bprev1;
      prev1 = csec_raw; bprev1 = sec.boken;
      ccen = fst.ccm3 ? (fst.cc && (msb_fst || !fst.pal)) : fst.cc;
    } else {
      csec = csec_raw;
      ccen = (crmd && sec.pal) ? 0 : fst.ccm3 ? (fst.cc && (msb_fst || !fst.pal)) : fst.cc;
    }
    /* ColorCalc */
    uint32_t col = cfst;
    if (ccen) {
      const int r = ((ccctl >> 9) & 1) ? sec.ratio : fst.ratio;
      col = 0;
      for (int k = 0; k < 3; ++k) {
        unsigned v;
        if ((ccctl >> 8) & 1) { v = comp(cfst, k) + comp(csec, k); if (v > 255) v = 255; }
        else v = (comp(cfst, k) * (unsigned)(31 - r) + comp(csec, k) * (unsigned)(r + 1)) >> 5;
        col |= (uint32_t)v << (k * 8);
      }
    }
    /* ColorOffset puis Shadow */
    if (fst.coen) {
      const unsigned b = fst.cosl ? 0x11A : 0x114;
      uint32_t r = 0;
      for (int k = 0; k < 3; ++k) {
        int v = (int)comp(col, k) + sext(R(b + k * 2) & 0x1FF, 9);
        r |= (uint32_t)(v < 0 ? 0 : v > 255 ? 255 : v) << (k * 8);
      }
      col = r;
    }
    if (fst.sd) col = demi(col);
    if (x < 0) continue;
    s->rgb[x] = col;
    s->couche[x] = (uint8_t)fst.couche;
  }
}
