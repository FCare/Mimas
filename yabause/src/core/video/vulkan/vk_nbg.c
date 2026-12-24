/*  Plans NBG0 à NBG3 du VDP2 calculés par le GPU, ligne par ligne.

    Chaque point d'un plan est calculé par un programme de fragment qui lit, comme le
    VDP2, les registres de sa ligne et la VRAM telle qu'elle était à cette ligne :

    - registres : une rangée par ligne (ceux que l'émulation a relevés à la fin de la
      ligne, vk_vdp2_snap.c), rangés par adresse matérielle (vk_nbg_regs.inc) ; un
      changement de registre en cours d'image ne coûte rien ;
    - VRAM : une copie dans la mémoire de la carte. Les écritures des SH-2 sont suivies
      par blocs de 256 octets ; à chaque fin de ligne, les blocs modifiés ferment une
      « bande » de lignes. Au rendu, chaque bande est tracée après la copie de ses
      blocs : chaque ligne voit la VRAM de son moment ;
    - CRAM : la table par ligne déjà utilisée par la composition.

    Le calcul d'un point suit le manuel du VDP2 (version corrigée « Mimas Team Fixes »)
    et le cœur MiSTer, comme le modèle de référence du banc matériel
    (tests/materiel/modele/vdp2ref.c) : coordonnée affichée = défilement + incrément x
    compteur, partie fractionnaire jetée ; tables par ligne et par colonne lues en VRAM ;
    mosaïque ; fonctions spéciales. Les règles propres à Mimas sur les cycles d'accès à
    la VRAM (plan éteint ou décalé de 8 points) sont gardées, calculées par ligne côté
    processeur (nbg_flags).

    Sortie : les quatre plans d'un coup (quatre cibles), dans le format que lit la
    composition (couleur résolue par la CRAM, bit de calcul de couleur dans le bit bas du
    bleu, rapport et priorité dans l'alpha).

    Les anciens calculs par le processeur ont été retirés : tracé des cellules des NBG en
    7cdae5e85 (comparer avec 7cc2e4720), calcul des RBG en compute ensuite (comparer avec
    f73a85b40 et MIMAS_VDP2_RBG=cpu).
*/
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include "vk_core.h"
#include "vk_nbg.h"
#include "ygl.h"
#include "yui.h"
#include "vdp2.h"
#include "yabause.h"

#include "vk_nbg_regs.inc"

extern Ygl* _Ygl;
extern u8* vk_Vdp2RamSnap;          /* VRAM du fil VDP2 (vk_vdp2_snap.c) */
extern Vdp2 vk_Vdp2LinesSnap[270];  /* registres par ligne du fil VDP2 */
extern u32 vk_cap_win[2][512], vk_cap_lcraw[512], vk_cap_bkraw[512];  /* vidcs.c : fenêtres et mot de couleur de ligne relevés par rangée */

#define NBG_ROW 192u                 /* mots par ligne : 144 registres, 4 de drapeaux, 32 de rotation, fenêtres, couleur de ligne */
#define NBG_LINES 270u
#define NBG_REG_AREA 0x40000u        /* zone des registres dans le tampon d'une image */
#define NBG_DATA_CAP 0x200000u       /* blocs de VRAM copiés par image, au plus */
#define NBG_VRAM_SIZE 0x100000u
#define NBG_MAX_FRAMES 8
/* Écran externe (EXBG) : image de la carte MPEG, après la VRAM dans le tampon d'une image ; lue par
   le programme des plans à travers le tampon des registres (binding 1). 32 mots d'en-tête puis les
   plans Y, Cb, Cr octet par octet. */
#define NBG_EX_OFF (NBG_REG_AREA + NBG_DATA_CAP + NBG_VRAM_SIZE)
#define NBG_EX_BYTES (128u + 768u * 576u * 3u / 2u)
#define EXW_STR "851968"   /* NBG_EX_OFF / 4 */
_Static_assert(NBG_EX_OFF / 4u == 851968u, "EXW_STR");

#include "mpeg_carte.h"

/* Écran externe : copie de la sortie de la carte MPEG prise à chaque fin d'image par le fil
   principal (vk_vdp2_frame_end), quatre emplacements, celui de l'image que le fil VDP2 rend. */
static u8* exbg_slot[4];
static int exbg_cur = -1;
static unsigned exbg_n;
int vknbg_exbg_capture(void) {
  const MpegSortie* so;
  if (!MpegCartePresente()) return -1;
  so = MpegCarteSortie();
  if (!so->actif) return -1;
  int k = (int)(exbg_n++ & 3u);
  if (!exbg_slot[k]) exbg_slot[k] = (u8*)malloc(NBG_EX_BYTES);
  if (!exbg_slot[k]) return -1;
  uint32_t* h = (uint32_t*)exbg_slot[k];
  memset(h, 0, 128);
  h[0] = 1u | (so->image ? 2u : 0u);
  h[3] = so->fen[0][0]; h[4] = so->fen[0][1];
  h[5] = so->fen[1][0]; h[6] = so->fen[1][1];
  h[7] = so->fen[2][0]; h[8] = so->fen[2][1];
  h[9] = so->fen[3][0]; h[10] = so->fen[3][1];
  h[11] = so->fen[4][0]; h[12] = so->fen[4][1];
  h[13] = so->bord;
  h[14] = so->controle;
  h[15] = so->effets[0]; h[16] = so->effets[1]; h[17] = so->effets[2];
  h[18] = yabsys.IsPal ? 288u : 240u;
  if (so->image) {
    const int w = so->image->largeur, hh = so->image->hauteur;
    h[1] = (uint32_t)w; h[2] = (uint32_t)hh;
    u8* d = exbg_slot[k] + 128;
    memcpy(d, so->image->y, (size_t)w * hh);
    memcpy(d + (size_t)w * hh, so->image->cb, (size_t)w * hh / 4);
    memcpy(d + (size_t)w * hh + (size_t)w * hh / 4, so->image->cr, (size_t)w * hh / 4);
  }
  return k;
}
void vknbg_exbg_set(int k) { exbg_cur = k; }
/* Pour l'oracle (vk_oracle.c) : sortie de la carte de l'image en cours, ou NULL */
const uint32_t* vknbg_exbg_courant(void) { return (exbg_cur >= 0 && exbg_slot[exbg_cur]) ? (const uint32_t*)exbg_slot[exbg_cur] : NULL; }
/* Passe unique (VRAM versionnée) : table d'historique, en mots de 32 bits */
#define NBG_HIST_ROWS 4096u          /* bande de chaque rangée : plans NBG, puis plans RBG */
#define NBG_HIST_HEAD (2u * NBG_HIST_ROWS)            /* par bloc de 256 octets : début << 16 | nombre */
#define NBG_HIST_ENT (NBG_HIST_HEAD + 4096u)          /* entrées : bande << 16 | bloc dans les données */
#define NBG_HIST_WORDS (NBG_HIST_ENT + NBG_DATA_CAP / 256u)


/* Composition exacte (vk_compose_exacte.inc, d'après le cœur MiSTer) : 1 par défaut ;
   MIMAS_VDP2_COMPOSE=ancienne garde l'ancienne composition et l'ancien format des cibles des
   plans. */
int vk_compo_exacte(void) {
  static int on = -1;
  if (on < 0) {
    const char* e = getenv("MIMAS_VDP2_COMPOSE");
    on = !(e && !strcmp(e, "ancienne"));
  }
  return on;
}

/* ------------------------------------------------------------------------- */
/* Relevé des écritures en VRAM (fil VDP2)                                    */
/* ------------------------------------------------------------------------- */
typedef struct { u32 off, size, src; } NbgRegion;
typedef struct { int line; u32 first, count; } NbgBand;
static struct {
  u64 dirty[64];  /* 4096 blocs de 256 octets */
  int any;
  NbgRegion* reg;
  u32 nreg, cap_reg;
  NbgBand band[NBG_LINES + 2];
  int nband;
  u8* data;
  u32 used;
  int consumed;   /* le rendu a envoyé ces bandes au GPU */
  int overflow;
} rec;
unsigned long long g_nbg_bands, g_nbg_bytes, g_nbg_frames, g_nbg_overflows;

void vknbg_rec_write(u32 addr, int size) {
  const u32 b0 = (addr & (NBG_VRAM_SIZE - 1)) >> 8, b1 = ((addr + (u32)size - 1) & (NBG_VRAM_SIZE - 1)) >> 8;
  for (u32 b = b0; b <= b1; ++b) rec.dirty[b >> 6] |= 1ull << (b & 63);
  rec.any = 1;
}

void vknbg_rec_all(void) {
  memset(rec.dirty, 0xFF, sizeof(rec.dirty));
  rec.any = 1;
}

/* Blocs modifiés copiés à la suite ; blocs voisins réunis en une région. */
static void rec_flush(int line) {
  NbgBand* b = &rec.band[rec.nband++];
  b->line = line;
  b->first = rec.nreg;
  b->count = 0;
  if (!rec.any) return;
  if (!rec.data) rec.data = (u8*)malloc(NBG_DATA_CAP);
  u32 blk = 0;
  rec.any = 0;
  while (blk < 4096) {
    if (rec.dirty[blk >> 6] == 0) { blk = (blk | 63) + 1; continue; }
    if (!((rec.dirty[blk >> 6] >> (blk & 63)) & 1)) { ++blk; continue; }
    u32 end = blk;
    while (end < 4096 && ((rec.dirty[end >> 6] >> (end & 63)) & 1)) ++end;
    const u32 off = blk << 8;
    u32 size = (end - blk) << 8;
    if (rec.used + size > NBG_DATA_CAP) {
      /* trop d'écritures pour une image : le reste partira avec l'image suivante */
      if (!rec.overflow) g_nbg_overflows++;
      rec.overflow = 1;
      rec.any = 1;
      return;
    }
    if (rec.nreg == rec.cap_reg) {
      rec.cap_reg = rec.cap_reg ? rec.cap_reg * 2 : 256;
      rec.reg = (NbgRegion*)realloc(rec.reg, rec.cap_reg * sizeof(NbgRegion));
    }
    memcpy(rec.data + rec.used, vk_Vdp2RamSnap + off, size);
    NbgRegion* r = &rec.reg[rec.nreg++];
    r->off = off;
    r->size = size;
    r->src = rec.used;
    rec.used += size;
    b->count++;
    for (u32 k = blk; k < end; ++k) rec.dirty[k >> 6] &= ~(1ull << (k & 63));
    blk = end;
  }
}

/* Fin de la ligne `line` (HBlankIN) : ce qui a été écrit depuis la fin de la ligne
   précédente vaut pour cette ligne et les suivantes. */
void vknbg_rec_line(int line) {
  if (line == 0) {
    if (!rec.consumed)  /* image jamais rendue : ses blocs sont à renvoyer */
      for (u32 i = 0; i < rec.nreg; ++i) vknbg_rec_write(rec.reg[i].off, (int)rec.reg[i].size);
    rec.nreg = 0;
    rec.nband = 0;
    rec.used = 0;
    rec.consumed = 0;
    rec.overflow = 0;
    rec_flush(0);
    return;
  }
  if (rec.nband == 0 || !rec.any || rec.overflow || line >= (int)NBG_LINES) return;
  rec_flush(line);
}

/* ------------------------------------------------------------------------- */
/* Paramètres de rotation de chaque ligne (fil VDP2)                          */
/* ------------------------------------------------------------------------- */
/* Comme le VDP2 (cœur MiSTer, VDP2.sv, « Rotation parameters ») : la table est relue à chaque
   ligne ; Xst, Yst et KAy sont des accumulateurs (valeur de la table à la première ligne,
   puis + DXst, DYst, DKAst à chaque ligne) ; tout est en virgule fixe 16.16 sur 32 bits,
   chaque produit tronqué à 16 bits de fraction (MultRC). Par jeu de paramètres (A, B), 16
   mots : Xsp, Ysp, Xp, Yp, dX, dY, kx, ky, KAst, KAy (bas, haut), DKAx. */
int32_t vk_rot_rows[NBG_LINES][32];
static inline uint32_t snap32(uint32_t a) {
  const u8* m = vk_Vdp2RamSnap;
  a &= 0x7FFFF;
  return ((uint32_t)m[a] << 24) | ((uint32_t)m[(a + 1) & 0x7FFFF] << 16) | ((uint32_t)m[(a + 2) & 0x7FFFF] << 8) | m[(a + 3) & 0x7FFFF];
}
static inline int32_t sext(uint32_t v, int bits) { return (int32_t)(v << (32 - bits)) >> (32 - bits); }
static inline int32_t rc_int_frac(uint32_t w, int int_bits) { return (int32_t)(((uint32_t)sext((w >> 16) & ((1u << int_bits) - 1), int_bits) << 16) | (w & 0xFFC0)); }
static inline int32_t rc_coord(uint32_t w16) { return (int32_t)((uint32_t)sext(w16 & 0x3FFF, 14) << 16); }
static inline int32_t mult_rc(int32_t a, int32_t b) { return (int32_t)(((int64_t)a * (int64_t)b) >> 16); }
static struct { int32_t xst, yst; int64_t kay; } rot_acc[2];

static void rot_row(int row, const Vdp2* r);
static int rot_disp;   /* affichage en service (MiSTer DISP_INT : pas de lecture des paramètres sinon) */
void vknbg_rot_line(int L) {
  if (L <= 0 || L >= (int)NBG_LINES || !vk_Vdp2RamSnap) return;
  const Vdp2* r = &vk_Vdp2LinesSnap[L];
  if (L == 1) rot_disp = (vk_Vdp2LinesSnap[0].TVMD & 0x8000) != 0;
  if (!(r->TVMD & 0x8000)) rot_disp = 0;
  if (!rot_disp) return;
  if (!(r->BGON & 0x30)) return;
  rot_row(L - 1, r);  /* la ligne L de l'émulation affiche la rangée L - 1 */
}
/* Fin d'image (VBlankIN) : dernière rangée, avec les registres de la dernière ligne et la VRAM de
   ce moment, accumulateurs avancés d'une ligne de plus (elle gardait les paramètres d'une image
   précédente ; écart relevé par l'oracle). */
void vknbg_fin_image(int nl) {
  if (nl <= 0 || nl > (int)NBG_LINES) return;
  vknbg_rec_line(nl);   /* écritures de la dernière ligne : bande de la dernière rangée */
  if (!vk_Vdp2RamSnap) return;
  const Vdp2* r = &vk_Vdp2LinesSnap[nl - 1];
  /* seulement si la rangée est affichée : en NTSC 224 lignes (VBlankLineCount = 225), la ligne 224
     a déjà rendu la rangée 223 ; calculer la rangée 224 avançait les accumulateurs d'une ligne de
     trop, faux si RBG0 s'allume en cours d'image suivante (écart relevé par l'oracle au banc) */
  const unsigned vres = (vk_Vdp2LinesSnap[0].TVMD >> 4) & 3;
  const int rangees = vres == 2 ? 256 : vres ? 240 : 224;
  if (nl - 1 >= rangees) return;
  if (rot_disp && (r->BGON & 0x30)) rot_row(nl - 1, r);
}
static void rot_row(int row, const Vdp2* r) {
  for (int s = 0; s < 2; ++s) {
    const uint32_t t = ((((uint32_t)(r->RPTA.part.U & 7) << 16) | r->RPTA.part.L) << 1 & 0x7FF7C) + (s ? 0x80 : 0);
    const int32_t Xst = rc_int_frac(snap32(t), 13), Yst = rc_int_frac(snap32(t + 4), 13), Zst = rc_int_frac(snap32(t + 8), 13);
    const int32_t DXst = rc_int_frac(snap32(t + 0x0C), 3), DYst = rc_int_frac(snap32(t + 0x10), 3);
    const int32_t DX = rc_int_frac(snap32(t + 0x14), 3), DY = rc_int_frac(snap32(t + 0x18), 3);
    const int32_t A = rc_int_frac(snap32(t + 0x1C), 4), B = rc_int_frac(snap32(t + 0x20), 4), C = rc_int_frac(snap32(t + 0x24), 4);
    const int32_t D = rc_int_frac(snap32(t + 0x28), 4), E = rc_int_frac(snap32(t + 0x2C), 4), F = rc_int_frac(snap32(t + 0x30), 4);
    const uint32_t pxy = snap32(t + 0x34), pz = snap32(t + 0x38), cxy = snap32(t + 0x3C), cz = snap32(t + 0x40);
    const int32_t Px = rc_coord(pxy >> 16), Py = rc_coord(pxy), Pz = rc_coord(pz >> 16);
    const int32_t Cx = rc_coord(cxy >> 16), Cy = rc_coord(cxy), Cz = rc_coord(cz >> 16);
    const int32_t Mx = rc_int_frac(snap32(t + 0x44), 14), My = rc_int_frac(snap32(t + 0x48), 14);
    const int32_t kx = sext(snap32(t + 0x4C) & 0xFFFFFF, 24), ky = sext(snap32(t + 0x50) & 0xFFFFFF, 24);
    const uint32_t KAst = snap32(t + 0x54) & 0xFFFFFFC0;
    const int32_t DKAst = rc_int_frac(snap32(t + 0x58), 10), DKAx = rc_int_frac(snap32(t + 0x5C), 10);
    /* première rangée : table ; ensuite accumulateurs, sauf si RPRCTL demande la relecture
       (manuel corrigé, RxXSTRE, RxYSTRE, RxKASTRE ; Mednafen ; vdp2.c remet le registre à 0) */
    const unsigned rprctl = (unsigned)r->RPRCTL >> (s ? 8 : 0);
    rot_acc[s].xst = (row == 0 || (rprctl & 1)) ? Xst : (int32_t)((uint32_t)rot_acc[s].xst + (uint32_t)DXst);
    rot_acc[s].yst = (row == 0 || (rprctl & 2)) ? Yst : (int32_t)((uint32_t)rot_acc[s].yst + (uint32_t)DYst);
    if (row == 0 || (rprctl & 4)) rot_acc[s].kay = 0;
    else rot_acc[s].kay += DKAst;
    const int32_t xs = rot_acc[s].xst, ys = rot_acc[s].yst;
    int32_t* o = &vk_rot_rows[row][s * 16];
#define ADD3(a, b, c) ((int32_t)((uint32_t)(a) + (uint32_t)(b) + (uint32_t)(c)))
#define SUB(a, b) ((int32_t)((uint32_t)(a) - (uint32_t)(b)))
    o[0] = ADD3(mult_rc(A, SUB(xs, Px)), mult_rc(B, SUB(ys, Py)), mult_rc(C, SUB(Zst, Pz)));
    o[1] = ADD3(mult_rc(D, SUB(xs, Px)), mult_rc(E, SUB(ys, Py)), mult_rc(F, SUB(Zst, Pz)));
    o[2] = ADD3(ADD3(Cx, mult_rc(A, SUB(Px, Cx)), mult_rc(B, SUB(Py, Cy))), mult_rc(C, SUB(Pz, Cz)), Mx);
    o[3] = ADD3(ADD3(Cy, mult_rc(D, SUB(Px, Cx)), mult_rc(E, SUB(Py, Cy))), mult_rc(F, SUB(Pz, Cz)), My);
    o[4] = ADD3(mult_rc(A, DX), mult_rc(B, DY), 0);
    o[5] = ADD3(mult_rc(D, DX), mult_rc(E, DY), 0);
#undef ADD3
#undef SUB
    o[6] = kx;
    o[7] = ky;
    o[8] = (int32_t)KAst;
    o[9] = (int32_t)(uint32_t)(rot_acc[s].kay & 0xFFFFFFFF);
    o[10] = (int32_t)(rot_acc[s].kay >> 32);
    o[11] = DKAx;
    o[12] = o[13] = o[14] = o[15] = 0;
  }
}

/* ------------------------------------------------------------------------- */
/* Programme de fragment                                                      */
/* ------------------------------------------------------------------------- */
static const char* kNbgVert =
    "#version 450\n"
    "void main() {\n"
    "  vec2 p = vec2(float((gl_VertexIndex << 1) & 2), float(gl_VertexIndex & 2));\n"
    "  gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);\n"
    "}\n";

static const char kPlaneCommon[] =
    "#version 450\n"
    "layout(std430, set = 0, binding = 0) readonly buffer Vram { uint vram[]; };\n"
    "layout(std430, set = 0, binding = 1) readonly buffer Regs { uint regs[]; };\n"
    "layout(set = 0, binding = 2) uniform sampler2D s_color;\n"
    "layout(set = 0, binding = 3) uniform sampler2D s_color_map;\n"
    "layout(std430, set = 0, binding = 4) readonly buffer Hist { uint hist[]; };\n"
    "layout(std430, set = 0, binding = 5) readonly buffer Delta { uint delta[]; };\n"
    "layout(push_constant) uniform Push { uint dbl; float hratio; float sx; float sy; uint hist_rows; } pc;\n"
    "const uint NW = 192u;\n"
    "uint g_base, g_vmask;\n"
    "int g_row;\n"
    /* VRAM versionnée : la VRAM du début de l'image, plus pour chaque bloc de 256 octets écrit en
       cours d'image son contenu à la fin de chaque bande qui l'a écrit ; une rangée lit la dernière
       version d'une bande qui n'est pas après la sienne (g_band). hist_rows = 0xFFFFFFFF : aucune
       écriture après la première bande, VRAM seule. */
    "uint g_band = 0u;\n"
    "uint vw(uint i) {\n"
    "  if (pc.hist_rows != 0xFFFFFFFFu) {\n"
    "    uint h = hist[8192u + (i >> 6)];\n"
    "    uint n = h & 0xFFFFu, s = (h >> 16) + 12288u, best = 0xFFFFFFFFu;\n"
    "    for (uint k = 0u; k < n; ++k) { uint e = hist[s + k]; if ((e >> 16) > g_band) break; best = e & 0xFFFFu; }\n"
    "    if (best != 0xFFFFFFFFu) return delta[(best << 6) | (i & 63u)];\n"
    "  }\n"
    "  return vram[i];\n"
    "}\n"
    /* registre de la ligne, par adresse matérielle */
    "uint R(uint a) { return regs[g_base + (a >> 1)]; }\n"
    /* VRAM : octets dans l'ordre de la machine */
    "uint v8(uint a) { a &= g_vmask; return (vw(a >> 2) >> ((a & 3u) << 3)) & 0xFFu; }\n"
    "uint v16(uint a) {\n"
    "  a &= g_vmask;\n"
    "  if ((a & 1u) == 0u) { uint w = vw(a >> 2) >> ((a & 2u) << 3); return ((w & 0xFFu) << 8) | ((w >> 8) & 0xFFu); }\n"
    "  return (v8(a) << 8) | v8(a + 1u);\n"
    "}\n"
    "uint v32(uint a) { return (v16(a) << 16) | v16(a + 2u); }\n"
    /* RBG : banques de la VRAM que RAMCTL (RDBS) donne aux noms de motif (chr faux) ou aux motifs
       (chr vrai) de RBG0 (un = 0) ou RBG1 (un = 1) ; avec RBG1, RBG0 garde les banques A et RBG1 prend
       B1 (noms) et B0 (motifs). Une lecture dans une autre banque rend 0 (Mednafen ; même règle que
       l'oracle, vdp2_oracle.c cycles_ligne ; PROVISOIRE). */
    "bool rbank(uint un, uint a, bool chr) {\n"
    "  uint ramctl = R(0x0Eu), vmode = (ramctl >> 8) & 3u, bank = (a >> 17) & 3u;\n"
    "  uint esb = bank & (2u | ((vmode >> (bank >> 1)) & 1u));\n"
    "  uint rd = (ramctl >> (esb * 2u)) & 3u;\n"
    "  bool r1 = (R(0x20u) & 0x20u) != 0u;\n"
    "  if (un == 0u || !r1) return rd == (chr ? 3u : 2u) && (bank < 2u || !r1);\n"
    "  return bank == (chr ? 2u : 3u);\n"
    "}\n"
    /* lecture d'un point de motif : g_gate 0 à 3, NBG n (banques permises par les cycles d'accès,
       drapeaux fl de vidcs.c, à l'adresse du point et non plus du début du motif : un grand motif en
       16 M de couleurs déborde dans la banque suivante ; banc P N0 16MC 2M0 2X2 PL0) ; 4 et 5, RBG0 et
       RBG1 (rbank) ; -1 : sans filtre. Banque refusée : point lu à 0, comme l'oracle. */
    "int g_gate = -1;\n"
    "uint g_fl = 0u;\n"
    "bool gate_ok(uint a) {\n"
    "  if (g_gate < 0) return true;\n"
    "  if (g_gate >= 4) return rbank(uint(g_gate - 4), a & 0x7FFFFu, true);\n"
    "  uint vr8 = (R(0x06u) >> 15) & 1u;\n"
    /* banque de l'adresse réellement lue (après repli sur la taille de la VRAM, comme v8) */
    "  a &= g_vmask;\n"
    "  return ((g_fl >> (8u + ((((a >> 16) & 0xFu) >> vr8) >> 1))) & 1u) != 0u;\n"
    "}\n"
    "uint rv8(uint a) { return gate_ok(a) ? v8(a) : 0u; }\n"
    "uint rv16(uint a) { return gate_ok(a) ? v16(a) : 0u; }\n"
    "uint rv32(uint a) { return gate_ok(a) ? v32(a) : 0u; }\n"
    "vec4 enc(uint p) { return vec4(float(p & 0xFFu), float((p >> 8) & 0xFFu), float((p >> 16) & 0xFFu), float(p >> 24)) / 255.0; }\n"
    /* 11.8 en virgule fixe lu dans une table de la VRAM */
    "uint fix11(uint t) { return ((v16(t) & 0x7FFu) << 8) | (v16(t + 2u) >> 8); }\n"
    /* nom de motif (4.6) : numéro de motif, palette, retournements, bits spéciaux */
    "void pname(uint pncn, uint big, uint colors, bool one, uint mot, uint mot2, out uint car, out uint pal, out uint hf, out uint vf, out uint spr, out uint scc) {\n"
    "  if (one) {\n"
    "    uint scn = pncn & 0x1Fu, splt = (pncn >> 5) & 7u;\n"
    "    if ((pncn & 0x4000u) != 0u) {\n"
    "      hf = 0u; vf = 0u;\n"
    "      car = big != 0u ? (((scn & 0x10u) << 10) | ((mot & 0xFFFu) << 2) | (scn & 3u)) : (((scn & 0x1Cu) << 10) | (mot & 0xFFFu));\n"
    "    } else {\n"
    "      hf = (mot >> 10) & 1u; vf = (mot >> 11) & 1u;\n"
    "      car = big != 0u ? (((scn & 0x1Cu) << 10) | ((mot & 0x3FFu) << 2) | (scn & 3u)) : ((scn << 10) | (mot & 0x3FFu));\n"
    "    }\n"
    "    pal = colors != 0u ? ((mot >> 12) & 7u) << 4 : (splt << 4) | (mot >> 12);\n"
    "    spr = (pncn >> 9) & 1u; scc = (pncn >> 8) & 1u;\n"
    "  } else {\n"
    "    vf = (mot >> 15) & 1u; hf = (mot >> 14) & 1u; spr = (mot >> 13) & 1u; scc = (mot >> 12) & 1u;\n"
    "    pal = mot & 0x7Fu; car = mot2 & 0x7FFFu;\n"
    "  }\n"
    "}\n"
    /* 4.3 : point du motif ou du bitmap, fonctions spéciales (11.2, 12.3), puis format de la
       composition exacte (vk_compose_exacte.inc) : rouge, vert, bleu = couleur sur 24 bits (point
       RVB) ou indice de CRAM sur 11 bits, décalage compris (point en palette) ; alpha = priorité
       (bits 7-5), calcul de couleur permis par les fonctions spéciales (bit 4), palette (bit 3),
       point présent (bit 0). n : écran pour SFSEL, SFPRMD et SFCCMD (0 à 3 NBG, 4 RBG0) ;
       craof : décalage d'adresse de CRAM. MiSTer : MakeDotData, SFCMatch (bits 3 à 1 du point, la
       couleur sur 24 bits pour un point RVB), priorité et calcul de couleur spéciaux. */
    "vec4 finish(uint n, uint colors, uint adr, uint idx, uint pal, uint spr, uint scc, uint prio, uint a8, uint tpoff, uint craof) {\n"
    "  uint v, col, dot;\n"
    "  bool rgb = false, vis;\n"
    "  if (colors == 0u) { v = rv8(adr + (idx >> 1)); v = (idx & 1u) != 0u ? v & 15u : v >> 4; vis = (v != 0u || tpoff != 0u); col = (pal << 4) | v; dot = v; }\n"
    "  else if (colors == 1u) { v = rv8(adr + idx); vis = (v != 0u || tpoff != 0u); col = ((pal >> 4) << 8) | v; dot = v; }\n"
    "  else if (colors == 2u) { v = rv16(adr + idx * 2u) & 0x7FFu; vis = (v != 0u || tpoff != 0u); col = v; dot = v; }\n"
    "  else if (colors == 3u) { v = rv16(adr + idx * 2u); vis = ((v & 0x8000u) != 0u || tpoff != 0u); col = ((v & 0x1Fu) << 3) | ((v & 0x3E0u) << 6) | ((v & 0x7C00u) << 9); rgb = true; dot = col; }\n"
    "  else { v = rv32(adr + idx * 4u); vis = ((v & 0x80000000u) != 0u || tpoff != 0u); col = v & 0xFFFFFFu; rgb = true; dot = col; }\n"
    "  if (!vis) return vec4(0.0);\n"
    "  if (!rgb) col = (col + (craof << 8)) & 0x7FFu;\n"
    "  uint code = (R(0x26u) >> (((R(0x24u) >> n) & 1u) != 0u ? 8u : 0u)) & 0xFFu;\n"
    "  uint match = (code >> ((dot & 0xFu) >> 1)) & 1u;\n"
    "  uint mpr = (R(0xEAu) >> (n * 2u)) & 3u, mcc = (R(0xEEu) >> (n * 2u)) & 3u;\n"
    "  if (mpr == 1u) prio = (prio & 6u) | spr;\n"
    "  else if (mpr == 2u) prio = (prio & 6u) | (spr & match);\n"
    "  if (prio == 0u) return vec4(0.0);\n"
    "#ifdef COMPO_ANCIENNE\n"
    /* ancien format (MIMAS_VDP2_COMPOSE=ancienne) : couleur résolue par la CRAM de la ligne, bit de
       calcul dans le bit bas du bleu, rapport et priorité dans l'alpha */
    "  uint cc = 1u;\n"
    "  vec4 cram = vec4(0.0);\n"
    "  if (!rgb) cram = texelFetch(s_color, ivec2(int(col), g_row), 0);\n"
    "  if (mcc == 1u) cc = scc;\n"
    "  else if (mcc == 2u) cc = scc & match;\n"
    "  else if (mcc == 3u) cc = rgb ? ((v >> (colors == 4u ? 31u : 15u)) & 1u) : (cram.a > 0.0 ? 1u : 0u);\n"
    "  uint a = (a8 & 0xF8u) | prio;\n"
    "  if (rgb) return enc((a << 24) | (cc << 16) | (col & 0xFEFFFFu));\n"
    "  uint blue = uint(cram.b * 255.0 + 0.5) & 0xFEu;\n"
    "  return vec4(cram.r, cram.g, float(blue | cc) / 255.0, float(a) / 255.0);\n"
    "#else\n"
    "  uint cc = 1u;\n"
    "  if (mcc == 1u) cc = scc;\n"
    "  else if (mcc == 2u) cc = scc & match;\n"
    "  uint a = (prio << 5) | (cc << 4) | (rgb ? 0u : 8u) | 1u;\n"
    "  return vec4(float(col & 0xFFu), float((col >> 8) & 0xFFu), float((col >> 16) & 0xFFu), float(a)) / 255.0;\n"
    "#endif\n"
    "}\n";

static const char kNbgBody[] =
    "layout(location = 0) out vec4 o0;\n"
    "layout(location = 1) out vec4 o1;\n"
    "layout(location = 2) out vec4 o2;\n"
    "layout(location = 3) out vec4 o3;\n"
    /* 4.7, 4.8 : adresse du nom de motif du point (X, Y) du plan n (carte de 2 x 2 plans, plans de 1, 2
       ou 4 pages de 512 points) */
    "uint pnadr(uint n, uint X, uint Y, uint big, uint pncn) {\n"
    "  uint plsz = (R(0x3Au) >> (n * 2u)) & 3u;\n"
    "  if (plsz == 2u) plsz = 0u;\n"
    "  uint w = (plsz & 1u) != 0u ? 1024u : 512u, h = (plsz & 2u) != 0u ? 1024u : 512u;\n"
    "  X %= w * 2u; Y %= h * 2u;\n"
    "  uint plane = (X >= w ? 1u : 0u) + (Y >= h ? 2u : 0u);\n"
    "  uint mp = R(0x40u + n * 4u + (plane & 2u));\n"
    "  mp = (plane & 1u) != 0u ? (mp >> 8) & 0x3Fu : mp & 0x3Fu;\n"
    "  mp |= ((R(0x3Cu) >> (n * 4u)) & 7u) << 6;\n"
    "  X %= w; Y %= h;\n"
    "  bool one = (pncn & 0x8000u) != 0u;\n"
    "  uint psize = one ? (big != 0u ? 0x800u : 0x2000u) : (big != 0u ? 0x1000u : 0x4000u);\n"
    "  if ((plsz & 1u) != 0u) mp &= ~1u;\n"
    "  if ((plsz & 2u) != 0u) mp &= ~3u;\n"
    "  uint pn = mp * psize;\n"
    "  pn += ((X >= 512u ? 1u : 0u) + (Y >= 512u ? ((plsz & 1u) != 0u ? 2u : 1u) : 0u)) * psize;\n"
    "  X &= 511u; Y &= 511u;\n"
    "  if (big != 0u) pn += ((Y >> 4) * 32u + (X >> 4)) * (one ? 2u : 4u);\n"
    "  else pn += ((Y >> 3) * 64u + (X >> 3)) * (one ? 2u : 4u);\n"
    "  pn &= g_vmask;\n"
    "  return pn;\n"
    "}\n"
    /* Écran externe (VDP2 2.5, EXBGEN) : l'image de la carte MPEG remplace NBG1 et en prend les
       réglages (priorité, transparence, calcul de couleur ; fenêtres dans la composition). Position
       de l'image d'après les fenêtres de la carte (guide Sega, CD MPEG part 6.1, CDC_MpSetWin*) ;
       correspondance avec les points du VDP2 PROVISOIRE (non mesurée). */
    "const uint EXW = " EXW_STR "u;\n"
    "uint exh(uint k) { return regs[EXW + k]; }\n"
    "uint exb(uint off) { uint w = regs[EXW + 32u + (off >> 2)]; return (w >> ((off & 3u) << 3)) & 0xFFu; }\n"
    /* inverse de l'agrandissement (guide, CDC_MpSetWinFrat), en 16.16 ; calcul entier, comme
       l'oracle (vdp2_oracle.c, exbg_point) */
    /* v x k / 8 arrondi vers zéro, sans division de négatifs (non définie en GLSL) */
    "int exg(int v, int k) { return v >= 0 ? (v * k) / 8 : -((-v * k) / 8); }\n"
    "int exinv(uint r) {\n"
    "  int A = int((r >> 4) & 0x3FFu), B = int(max(r & 7u, 1u));\n"
    "  bool C = (r & 0x8000u) != 0u, D = (r & 8u) != 0u;\n"
    "  if (!C) return D ? (65536 * B) / ((A + 1) * B + 1) : (65536 * B) / ((A + 2) * B - 1);\n"
    "  return D ? (65536 * (A * B + 1)) / B : (65536 * ((A + 1) * B - 1)) / B;\n"
    "}\n"
    "vec4 exbg(uint x, uint y) {\n"
    "  uint h0 = exh(0u);\n"
    "  if ((h0 & 1u) == 0u) return vec4(0.0);\n"
    "  uint prio = (R(0xF8u) >> 8) & 7u;\n"
    "  if (prio == 0u) return vec4(0.0);\n"
    "  uint tvmd = R(0x00u), vres = (tvmd >> 4) & 3u;\n"
    "  int sx = int(((tvmd & 2u) != 0u) ? x >> 1 : x), sy = int(y >> pc.dbl);\n"
    "  int lv = vres == 2u ? 256 : (vres == 1u ? 240 : 224);\n"
    "  int cx = sx + int(exh(11u)) - 150, cy = sy + int(exh(12u)) - 38 + (int(exh(18u)) - lv) / 2;\n"
    "  int dpx = int(exh(7u)), dpy = int(exh(8u)), dsx = int(exh(9u)), dsy = int(exh(10u));\n"
    "  int r = 0, g = 0, b = 0;\n"
    "  uint cc = 1u;\n"
    "  bool vis = false;\n"
    "  if ((h0 & 2u) != 0u && cx >= dpx && cx < dpx + dsx && cy >= dpy && cy < dpy + dsy) {\n"
    "    int w = int(exh(1u)), h = int(exh(2u));\n"
    "    int iu = int(exh(3u)) + (((cx - dpx) * exinv(exh(5u))) >> 16);\n"
    "    int iv = int(exh(4u)) + (((cy - dpy) * exinv(exh(6u))) >> 16);\n"
    /* mosaïque (A4H : octets de CR3, puissance de 2) */
    "    uint mz = exh(16u), mh = (mz >> 8) & 0xFFu, mv = mz & 0xFFu;\n"
    "    if (mh > 0u && mh < 11u) iu -= iu % (1 << mh);\n"
    "    if (mv > 0u && mv < 11u) iv -= iv % (1 << mv);\n"
    "    if (iu >= 0 && iv >= 0 && iu < w && iv < h) {\n"
    "      uint wh = uint(w * h);\n"
    "      int Y = int(exb(uint(iv * w + iu)));\n"
    "      uint ci = uint((iv >> 1) * (w >> 1) + (iu >> 1));\n"
    "      int Cb = int(exb(wh + ci)) - 128, Cr = int(exb(wh + wh / 4u + ci)) - 128;\n"
    /* clé de luminance (A4H, octet bas de CR2) : transparent sous 64, 96 ou 128 */
    "      uint key = exh(15u) & 3u;\n"
    "      bool tp = key != 0u && Y < (key == 1u ? 64 : (key == 2u ? 96 : 128));\n"
    /* fondu (A3H) : gains de -8 à 7 huitièmes, dans l'octet haut du mot de contrôle */
    "      uint fd = (exh(14u) >> 8) & 0xFFu;\n"
    "      int gy = int(fd & 15u) - 8, gc = int(fd >> 4) - 8;\n"
    "      Y = 16 + exg(Y - 16, 8 + gy); Cb = exg(Cb, 8 + gc); Cr = exg(Cr, 8 + gc);\n"
    /* BT.601 plage réduite, entiers (comme MpegCarteLitRGB) */
    "      int yy = (Y - 16) * 298;\n"
    "      r = clamp((yy + 409 * Cr + 128) >> 8, 0, 255);\n"
    "      g = clamp((yy - 100 * Cb - 208 * Cr + 128) >> 8, 0, 255);\n"
    "      b = clamp((yy + 516 * Cb + 128) >> 8, 0, 255);\n"
    "      vis = !tp || ((R(0x20u) >> 9) & 1u) != 0u;\n"
    "    }\n"
    "  } else if ((exh(13u) & 0x8000u) != 0u) {\n"
    /* bord (A2H) : RVB 555, bit 15 pour l'afficher */
    "    uint bc = exh(13u);\n"
    "    r = int((bc & 0x1Fu) << 3); g = int(((bc >> 5) & 0x1Fu) << 3); b = int(((bc >> 10) & 0x1Fu) << 3);\n"
    "    vis = true;\n"
    "  }\n"
    "  if (!vis) return vec4(0.0);\n"
    "  uint mcc = (R(0xEEu) >> 2u) & 3u;\n"
    "  if (mcc == 1u || mcc == 2u) cc = 0u;\n"
    /* nombre de couleurs de NBG1 (CHCTLA bits 12-13), qui s'applique à l'écran externe (manuel VDP2,
       table 2.2) : seul 32 768 couleurs montre l'image ; sinon le mot RVB 555 de la carte est lu comme
       un point en palette (4, 8 ou 11 bits bas, décalage de CRAM de NBG1). Relevé sur console le 19
       décembre : CHCTLA à 0 donne du bruit coloré. PROVISOIRE : quels bits du mot servent d'indice. */
    "  uint nc = (R(0x28u) >> 12) & 3u;\n"
    "  uint pidx = 0u;\n"
    "  if (nc != 3u) {\n"
    "    uint w = uint(r >> 3) | (uint(g >> 3) << 5) | (uint(b >> 3) << 10);\n"
    "    uint v = w & (nc == 0u ? 0xFu : (nc == 1u ? 0xFFu : 0x7FFu));\n"
    "    if (v == 0u && ((R(0x20u) >> 9) & 1u) == 0u) return vec4(0.0);\n"
    "    pidx = (v + (((R(0xE4u) >> 4) & 7u) << 8)) & 0x7FFu;\n"
    "  }\n"
    "#ifdef COMPO_ANCIENNE\n"
    "  return vec4(0.0);\n"
    "#else\n"
    "  if (nc != 3u) return vec4(float(pidx & 0xFFu), float(pidx >> 8), 0.0, float((prio << 5) | (cc << 4) | 8u | 1u)) / 255.0;\n"
    "  uint a = (prio << 5) | (cc << 4) | 1u;\n"
    "  return vec4(float(r), float(g), float(b), float(a)) / 255.0;\n"
    "#endif\n"
    "}\n"
    "vec4 nbg(uint n, uint x, uint y) {\n"
    "  if (n == 1u && (R(0x02u) & 1u) != 0u) return exbg(x, y);\n"
    "  uint bgon = R(0x20u);\n"
    /* 4.1 : plan éteint ; R0ON et R1ON ensemble : plus de plan normal */
    "  if (((bgon >> n) & 1u) == 0u || (bgon & 0x30u) == 0x30u) return vec4(0.0);\n"
    "  uint fl = regs[g_base + 144u + n];\n"
    "  uint chctla = R(0x28u), chctlb = R(0x2Au);\n"
    "  uint big, colors, bitmap = 0u, bmsz = 0u;\n"
    "  if (n == 0u) { big = chctla & 1u; colors = (chctla >> 4) & 7u; bitmap = (chctla >> 1) & 1u; bmsz = (chctla >> 2) & 3u; }\n"
    "  else if (n == 1u) { big = (chctla >> 8) & 1u; colors = (chctla >> 12) & 3u; bitmap = (chctla >> 9) & 1u; bmsz = (chctla >> 10) & 3u; }\n"
    "  else if (n == 2u) { big = chctlb & 1u; colors = (chctlb >> 1) & 1u; }\n"
    "  else { big = (chctlb >> 4) & 1u; colors = (chctlb >> 5) & 1u; }\n"
    /* table 4.x : plans qui ne peuvent plus s'afficher selon les couleurs et la réduction de NBG0 et
       NBG1, en service ou non (MiSTer, N1ON à N3ON, N0_REDUCE, N1_REDUCE) */
    "  uint c0 = (chctla >> 4) & 7u, c1 = (chctla >> 12) & 3u, zm = R(0x98u);\n"
    "  bool red0 = ((c0 & 1u) != 0u && (zm & 1u) != 0u) || (zm & 2u) != 0u, red1 = ((c1 & 1u) != 0u && (zm & 0x100u) != 0u) || (zm & 0x200u) != 0u;\n"
    "  if (n == 1u && (c0 & 4u) != 0u) return vec4(0.0);\n"
    "  if (n == 2u && ((c0 & 6u) != 0u || red0)) return vec4(0.0);\n"
    "  if (n == 3u && ((c0 & 4u) != 0u || (c1 & 2u) != 0u || red1)) return vec4(0.0);\n"
    "  if (colors > 4u) return vec4(0.0);\n"
    /* cycles d'accès à la VRAM (règles de Mimas) : aucun accès aux motifs, ou aux noms de motif */
    "  if ((fl & 1u) == 0u) return vec4(0.0);\n"
    "  if (bitmap == 0u && (fl & 2u) == 0u) return vec4(0.0);\n"
    "  uint prio = (R(n < 2u ? 0xF8u : 0xFAu) >> ((n & 1u) * 8u)) & 7u;\n"
    "  if (prio == 0u) return vec4(0.0);\n"
    /* 4.11 mosaïque : tout le pavé prend la couleur de son coin haut gauche */
    "  uint mz = R(0x22u);\n"
    "  bool mosaic = ((mz >> n) & 1u) != 0u;\n"
    "  if (mosaic) { x -= x % (((mz >> 8) & 15u) + 1u); y -= y % (((mz >> 12) & 15u) + 1u); }\n"
    "  uint X, Y, hpx = x, sxi;\n"
    "  bool lscroll = false;\n"
    "  if (n < 2u) {\n"
    /* 5.2 : coordonnée affichée = incrément x compteur + défilement (8 bits de fraction) */
    "    uint b = (n == 0u) ? 0x70u : 0x80u;\n"
    "    uint zx = ((R(b + 8u) & 7u) << 8) | (R(b + 10u) >> 8);\n"
    "    uint zy = ((R(b + 12u) & 7u) << 8) | (R(b + 14u) >> 8);\n"
    "    if (zx == 0u || zy == 0u) return vec4(0.0);\n"
    "    uint sc = (R(0x9Au) >> (n * 8u)) & 0x3Fu;\n"
    "    uint sx = ((R(b) & 0x7FFu) << 8) | (R(b + 2u) >> 8);\n"
    "    uint sy = ((R(b + 4u) & 0x7FFu) << 8) | (R(b + 6u) >> 8);\n"
    "    uint since = y;\n"
    "    sxi = sx >> 8;\n"
    "    if ((sc & 0x0Eu) != 0u) {\n"
    /* 5.3 : table par ligne (défilement X, défilement Y, incrément X), lue toutes les 1, 2, 4 ou 8 lignes */
    "      lscroll = true;\n"
    "      uint step = 1u << ((sc >> 4) & 3u), k = y / step;\n"
    "      uint t = (((R(n == 0u ? 0xA0u : 0xA4u) << 16) | R(n == 0u ? 0xA2u : 0xA6u)) & 0x7FFFEu) << 1;\n"
    "      t += k * 4u * (((sc >> 1) & 1u) + ((sc >> 2) & 1u) + ((sc >> 3) & 1u));\n"
    "      if ((sc & 2u) != 0u) { sx += fix11(t); t += 4u; }\n"
    "      if ((sc & 4u) != 0u) { sy += fix11(t); t += 4u; since = y - k * step; }\n"
    "      if ((sc & 8u) != 0u) { zx = ((v16(t) & 7u) << 8) | (v16(t + 2u) >> 8); }\n"
    "    }\n"
    "    if ((sc & 1u) != 0u && !mosaic) {\n"
    /* 5.3 : défilement vertical par colonne de 8 points, colonnes alignées sur les cellules du plan */
    "      uint t = (((R(0x9Cu) << 16) | R(0x9Eu)) & 0x7FFFEu) << 1;\n"
    "      bool two = (R(0x9Au) & 0x0101u) == 0x0101u;\n"
    "      t += ((x + ((sx >> 8) & 7u)) >> 3) * (two ? 8u : 4u) + ((two && n == 1u) ? 4u : 0u);\n"
    "      sy += fix11(t);\n"
    "    }\n"
    "    hpx = (zx * x) >> 8;\n"
    "    X = (sx + zx * x) >> 8;\n"
    "    Y = (sy + zy * since) >> 8;\n"
    "  } else {\n"
    "    sxi = R(n == 2u ? 0x90u : 0x94u) & 0x7FFu;\n"
    "    X = sxi + x;\n"
    "    Y = (R(n == 2u ? 0x92u : 0x96u) & 0x7FFu) + y;\n"
    "  }\n"
    "  uint a8 = ((~(R(n < 2u ? 0x108u : 0x10Au) >> ((n & 1u) * 8u))) & 0x1Fu) << 3;\n"
    "  uint vr8 = (R(0x06u) >> 15) & 1u;\n"
    "  uint tpoff = (bgon >> (8u + n)) & 1u;\n"
    "  uint spr = 0u, scc = 0u, adr, idx, pal;\n"
    "  if (bitmap != 0u) {\n"
    /* 4.10 : bitmap de 512 ou 1024 points sur 256 ou 512, par blocs de 20000H */
    "    uint bl = (bmsz & 2u) != 0u ? 1024u : 512u, bh = (bmsz & 1u) != 0u ? 512u : 256u;\n"
    "    adr = ((R(0x3Cu) >> (n * 4u)) & 7u) * 0x20000u;\n"
    /* Mimas : banque réservée à RBG0 sur cette ligne */
    "    if ((bgon & 0x10u) != 0u && ((R(0x0Eu) >> (((((adr >> 16) & 0xFu) >> vr8) >> 1) << 1)) & 3u) != 0u) return vec4(0.0);\n"
    "    uint bmpna = R(0x2Cu) >> (n * 8u);\n"
    "    X %= bl; Y %= bh;\n"
    "    idx = Y * bl + X;\n"
    "    pal = (bmpna & 7u) << 4;\n"
    "    spr = (bmpna >> 5) & 1u; scc = (bmpna >> 4) & 1u;\n"
    /* banque sans cycle d'accès aux motifs (codes 4 à 7 de CYCxx) : point lu à 0, comme pour les
       cellules (oracle lire_bitmap, Mednafen TileFetcher : banques permises selon CYCxx). Konami
       Antiques : NBG0 et NBG1 en bitmap de 1024 x 512 qui débordent chacun dans la banque de l'autre ;
       le menu des jeux n'est juste que si chaque plan ne lit que sa banque. */
    "    g_gate = int(n); g_fl = fl;\n"
    "  } else {\n"
    "    uint pw = big != 0u ? 16u : 8u;\n"
    "    if (!lscroll && (fl & 4u) != 0u) {\n"
    /* Mimas : cycles d'accès mal placés, plan décalé de 8 points, premier motif perdu */
    "      if (hpx + (sxi & (pw - 1u)) < 8u) return vec4(0.0);\n"
    "      X -= 8u;\n"
    "    }\n"
    /* 4.7, 4.8 : carte de 2 x 2 plans, plan de 1, 2 ou 4 pages de 512 points */
    "    uint pncn = R(0x30u + n * 2u);\n"
    "    bool one = (pncn & 0x8000u) != 0u;\n"
    "    uint pn = pnadr(n, X, Y, big, pncn);\n"
    /* Mimas : banque sans cycle d'accès aux noms de motif */
    "    if (((fl >> (4u + ((((pn >> 16) & 0xFu) >> vr8) >> 1))) & 1u) == 0u) return vec4(0.0);\n"
    "    uint mot = v16(pn), mot2 = 0u, car, hf, vf;\n"
    "    if (!one) mot2 = v16(pn + 2u);\n"
    "    pname(pncn, big, colors, one, mot, mot2, car, pal, hf, vf, spr, scc);\n"
    "    uint pm = pw - 1u;\n"
    "    X &= pm; Y &= pm;\n"
    "    if (hf != 0u) X = pm - X;\n"
    "    if (vf != 0u) Y = pm - Y;\n"
    "    uint cell = big != 0u ? ((Y >> 3) * 2u + (X >> 3)) : 0u;\n"
    "    X &= 7u; Y &= 7u;\n"
    "    adr = (car * 0x20u) & g_vmask;\n"
    "    idx = cell * 64u + Y * 8u + X;\n"
    /* Mimas : banque sans cycle d'accès aux motifs, à l'adresse de chaque point (gate_ok) */
    "    g_gate = int(n); g_fl = fl;\n"
    "  }\n"
    "  vec4 res = finish(n, colors, adr, idx, pal, spr, scc, prio, a8, tpoff, (R(0xE4u) >> (n * 4u)) & 7u);\n"
    "  g_gate = -1;\n"
    "  return res;\n"
    "}\n"
    "void main() {\n"
    "  uint x = uint(gl_FragCoord.x), y = uint(gl_FragCoord.y);\n"
    "  if (pc.hist_rows != 0xFFFFFFFFu) g_band = hist[pc.hist_rows + min(y, 4095u)];\n"
    "  g_base = (y >> pc.dbl) * NW;\n"
    "  g_vmask = (R(0x06u) & 0x8000u) != 0u ? 0xEFFFFu : 0x7FFFFu;\n"
    "  vec4 cl = texelFetch(s_color_map, ivec2(int(float(y) / pc.hratio), 0), 0);\n"
    "  g_row = (int(cl.g * 255.0 + 0.5) << 8) | int(cl.r * 255.0 + 0.5);\n"
    "  { vec4 cs = texelFetch(s_color_map, ivec2(int(float(y) / pc.hratio), 1), 0);\n"
    "    uint sp = (uint(cs.a * 255.0 + 0.5) << 8) | uint(cs.b * 255.0 + 0.5);\n"
    "    if (x < sp) g_row = (int(cs.g * 255.0 + 0.5) << 8) | int(cs.r * 255.0 + 0.5); }\n"
    "  o0 = nbg(0u, x, y);\n"
    "  o1 = nbg(1u, x, y);\n"
    "  o2 = nbg(2u, x, y);\n"
    "  o3 = nbg(3u, x, y);\n"
    "}\n";

/* RBG0 et RBG1 (chapitre 6), d'après le cœur MiSTer : coordonnées en 16.16, X = Xp + kx (Xsp + dX x),
   coefficients par ligne ou par point (6.4), modes de paramètres 0 à 3, hors zone (4.7), bitmap,
   couleur de ligne tirée des coefficients. Sorties : RBG0, RBG1, puis leurs couleurs de ligne. */
static const char kRbgBody[] =
    "layout(location = 0) out vec4 o0;\n"
    "layout(location = 1) out vec4 o1;\n"
    "layout(location = 2) out vec4 o2;\n"
    "layout(location = 3) out vec4 o3;\n"
    "int RI(uint i) { return int(regs[g_base + i]); }\n"
    "int mulrc(int a, int b) { int hi; uint lo; imulExtended(a, b, hi, lo); return (hi << 16) | int(lo >> 16); }\n"
    /* mot de CRAM (15 bits et bit de poids fort) reconstitué depuis la table de couleurs de la ligne */
    "uint cramw(uint i) {\n"
    "  vec4 c = texelFetch(s_color, ivec2(int(i & 0x7FFu), g_row), 0);\n"
    "  return (uint(c.r * 255.0 + 0.5) >> 3) | ((uint(c.g * 255.0 + 0.5) >> 3) << 5) | ((uint(c.b * 255.0 + 0.5) >> 3) << 10) | (c.a > 0.0 ? 0x8000u : 0u);\n"
    "}\n"
    "struct Coef { uint tp; uint lcsd; int v; };\n"
    /* 6.4 : donnée de coefficient du jeu s au point x ; kt : octet de KTCTL du jeu */
    "Coef coef(uint s, uint x, uint kt) {\n"
    "  uint b = 152u + s * 16u;\n"
    "  bool one = (kt & 2u) != 0u;\n"
    "  bool m3 = ((kt >> 2) & 3u) == 3u;\n"
    "  uint ramctl = R(0x0Eu);\n"
    "  bool crkte = (ramctl & 0x8000u) != 0u;\n"
    "  bool perdot = crkte || (ramctl & 3u) == 1u || ((ramctl >> 2) & 3u) == 1u || ((ramctl >> 4) & 3u) == 1u || ((ramctl >> 6) & 3u) == 1u;\n"
    /* adresse = KTAOF : KAst + KAy (+ DKAx par point), sur 64 bits */
    "  uint lo = regs[g_base + b + 9u];\n"
    "  int hi = RI(b + 10u);\n"
    "  if (perdot) {\n"
    "    int ph; uint pl;\n"
    "    imulExtended(int(x), RI(b + 11u), ph, pl);\n"
    "    uint l2 = lo + pl;\n"
    "    hi += ph + (l2 < lo ? 1 : 0);\n"
    "    lo = l2;\n"
    "  }\n"
    "  uint kast = regs[g_base + b + 8u];\n"
    "  uint l3 = kast + lo;\n"
    "  uint h3 = ((R(0xB6u) >> (s * 8u)) & 7u) + uint(hi) + (l3 < kast ? 1u : 0u);\n"
    "  uint offs = ((h3 << 16) | (l3 >> 16)) & 0x7FFFFu;\n"
    "  uint dw;\n"
    "  if (crkte) {\n"
    "    if (one) dw = cramw(0x400u + (offs & 0x3FFu)) << 16;\n"
    "    else { uint i = 0x400u + ((offs & 0x1FFu) << 1); dw = (cramw(i) << 16) | cramw(i + 1u); }\n"
    "  } else {\n"
    "    uint adr = one ? (offs & 0x7FFFFu) * 2u : (offs & 0x3FFFFu) * 4u;\n"
    "    if (perdot && ((ramctl >> (((adr >> 17) & 3u) * 2u)) & 3u) != 1u) dw = 0u;\n"
    "    else dw = one ? v16(adr) << 16 : v32(adr);\n"
    "  }\n"
    "  Coef c;\n"
    "  c.tp = dw >> 31;\n"
    "  c.lcsd = one ? 0u : (dw >> 24) & 0x7Fu;\n"
    "  if (!m3) c.v = one ? ((int(dw << 1) >> 17) << 6) : (int(dw << 8) >> 8);\n"
    /* mode 3 sur un mot : 1.12.2 d'après le manuel (le cœur MiSTer range autrement les deux bits de fraction) */
    "  else c.v = one ? ((int(dw << 1) >> 17) << 14) : int(dw << 8);\n"
    "  return c;\n"
    "}\n"
    /* coordonnées affichées (16 bits de partie entière) du jeu s ; renvoie la donnée de coefficient */
    "Coef rot(uint s, uint x, int xf, out int X, out int Y) {\n"
    "  uint b = 152u + s * 16u;\n"
    "  uint kt = (R(0xB4u) >> (s * 8u)) & 0x1Fu;\n"
    "  int xsp = RI(b) + mulrc(RI(b + 4u), xf), ysp = RI(b + 1u) + mulrc(RI(b + 5u), xf);\n"
    "  int xp = RI(b + 2u), yp = RI(b + 3u), kx = RI(b + 6u), ky = RI(b + 7u);\n"
    "  Coef c = Coef(0u, 0u, 0);\n"
    "  if ((kt & 1u) != 0u) {\n"
    "    c = coef(s, x, kt);\n"
    "    uint md = (kt >> 2) & 3u;\n"
    "    if (md == 0u) { kx = c.v; ky = c.v; }\n"
    "    else if (md == 1u) kx = c.v;\n"
    "    else if (md == 2u) ky = c.v;\n"
    "    else xp = c.v;\n"
    "  }\n"
    "  X = (xp + mulrc(kx, xsp)) >> 16;\n"
    "  Y = (yp + mulrc(ky, ysp)) >> 16;\n"
    "  return c;\n"
    "}\n"
    "bool inwin(uint w, uint x) { return x >= (w & 0xFFFFu) && x <= (w >> 16); }\n"
    "vec4 g_lncl;\n"
    "vec4 rbg(uint un, uint x, int xf) {\n"
    "  g_lncl = vec4(0.0);\n"
    "  uint bgon = R(0x20u);\n"
    "  if ((bgon & (un != 0u ? 0x20u : 0x10u)) == 0u) return vec4(0.0);\n"
    "  uint chctla = R(0x28u), chctlb = R(0x2Au), mz = R(0x22u);\n"
    /* 4.11 : mosaïque horizontale seulement */
    "  if ((mz & (un != 0u ? 0x01u : 0x10u)) != 0u) { uint q = x % (((mz >> 8) & 15u) + 1u); x -= q; xf -= int(q) << 16; }\n"
    /* 6.x : jeu de paramètres. RBG1 : toujours B. RBG0 : A, B, B là où le coefficient de A a son bit de
       poids fort (mode 2), B dans la zone active de la fenêtre de paramètres (mode 3). */
    "  uint rpmd = R(0xB0u) & 3u;\n"
    "  uint s = (un != 0u || rpmd == 1u) ? 1u : 0u;\n"
    "  if (un == 0u && rpmd == 3u) {\n"
    "    uint wc = R(0xD6u) & 0xFFu;\n"
    "    bool h0 = inwin(regs[g_base + 184u], x) != ((wc & 1u) != 0u), h1 = inwin(regs[g_base + 185u], x) != ((wc & 4u) != 0u);\n"
    "    bool e0 = (wc & 2u) != 0u, e1 = (wc & 8u) != 0u, res;\n"
    "    if ((wc & 0x80u) != 0u) res = (e0 || e1) && (!e0 || h0) && (!e1 || h1);\n"
    "    else res = (e0 && h0) || (e1 && h1);\n"
    "    s = res ? 1u : 0u;\n"
    "  }\n"
    "  int X, Y;\n"
    "  Coef c = rot(s, x, xf, X, Y);\n"
    "  uint kte = (R(0xB4u) >> (s * 8u)) & 1u;\n"
    /* couleur de ligne tirée du coefficient (KLCE) : jeu choisi pour le point (A en mode 2), que le
       point soit affiché ou non (MiSTer, RPxKLCE et RPxLCSD de R0_RP) ; la composition remplace les
       7 bits bas de la couleur de ligne */
    "#ifndef COMPO_ANCIENNE\n"
    "  if (un == 0u && ((R(0xB4u) >> (s * 8u)) & 0x11u) == 0x11u) g_lncl = vec4(float(c.lcsd), 0.0, 0.0, 1.0) / 255.0;\n"
    "#endif\n"
    "  if (un == 0u && rpmd == 2u && c.tp != 0u) {\n"
    "    s = 1u;\n"
    "    c = rot(1u, x, xf, X, Y);\n"
    "    kte = (R(0xB4u) >> 8) & 1u;\n"
    "  }\n"
    "  if ((c.tp & kte) != 0u) return vec4(0.0);\n"
    "#ifdef COMPO_ANCIENNE\n"
    "  if (kte != 0u && ((R(0xB4u) >> (s * 8u)) & 0x10u) != 0u) {\n"
    "    uint flag = ((R(0x0Eu) >> 12) & 3u) == 1u ? 0x780u : 0x380u;\n"
    "    uint w = cramw((regs[g_base + 186u] & flag) | c.lcsd);\n"
    "    g_lncl = vec4(float(w & 0x1Fu) / 31.0, float((w >> 5) & 0x1Fu) / 31.0, float((w >> 10) & 0x1Fu) / 31.0, 0.0);\n"
    "  }\n"
    "#endif\n"

    "  uint ux = uint(X) & 0xFFFFu, uy = uint(Y) & 0xFFFFu;\n"
    "  uint plszr = R(0x3Au) >> (8u + s * 4u);\n"
    "  uint plsz = plszr & 3u, over = (plszr >> 2) & 3u;\n"
    "  bool bitmap = un == 0u && (chctlb & 0x0200u) != 0u;\n"
    "  uint bmsz = (chctlb >> 10) & 1u;\n"
    /* 4.7 : hors de la zone d'affichage */
    "  uint mx, my;\n"
    "  if (over == 3u) { mx = 0xFE00u; my = 0xFE00u; }\n"
    "  else if (!bitmap) { mx = plsz == 0u ? 0xF800u : 0xF000u; my = plsz >= 2u ? 0xF000u : 0xF800u; }\n"
    "  else { mx = 0xFE00u; my = bmsz != 0u ? 0xFE00u : 0xFF00u; }\n"
    "  bool out_ = over != 0u && (((ux & mx) | (uy & my)) != 0u);\n"
    "  if (out_ && over >= 2u) return vec4(0.0);\n"
    "  uint colors = un != 0u ? (chctla >> 4) & 7u : (chctlb >> 12) & 7u;\n"
    "  if (colors > 4u) return vec4(0.0);\n"
    "  uint prio = (un != 0u ? R(0xF8u) : R(0xFCu)) & 7u;\n"
    "  if (prio == 0u) return vec4(0.0);\n"
    "  uint a8 = ((~(un != 0u ? R(0x108u) : R(0x10Cu))) & 0x1Fu) << 3;\n"
    "  uint tpoff = (bgon >> (un != 0u ? 8u : 12u)) & 1u;\n"
    "  uint mp = (R(0x3Eu) >> (s * 4u)) & 7u;\n"
    "  uint spr, scc, adr, idx, pal;\n"
    "  uint X12 = ux & 0xFFFu, Y12 = uy & 0xFFFu;\n"
    "  if (bitmap) {\n"
    "    uint bmpnb = R(0x2Eu);\n"
    "    adr = mp * 0x20000u;\n"
    "    idx = (bmsz != 0u ? (Y12 & 511u) : (Y12 & 255u)) * 512u + (X12 & 511u);\n"
    "    pal = (bmpnb & 7u) << 4;\n"
    "    spr = (bmpnb >> 5) & 1u; scc = (bmpnb >> 4) & 1u;\n"
    "  } else {\n"
    "    uint big = un != 0u ? chctla & 1u : (chctlb >> 8) & 1u;\n"
    "    uint pncn = R(un != 0u ? 0x30u : 0x38u);\n"
    "    bool one = (pncn & 0x8000u) != 0u;\n"
    /* 4.8 : carte de 4 x 4 plans */
    "    uint mi, ma;\n"
    "    if (plsz == 0u) mi = (((Y12 >> 9) & 3u) << 2) | ((X12 >> 9) & 3u);\n"
    "    else if (plsz == 1u) mi = (((Y12 >> 9) & 3u) << 2) | ((X12 >> 10) & 3u);\n"
    "    else mi = (((Y12 >> 10) & 3u) << 2) | ((X12 >> 10) & 3u);\n"
    "    uint mr = R((s != 0u ? 0x60u : 0x50u) + (mi >> 1) * 2u);\n"
    "    mr = (mi & 1u) != 0u ? (mr >> 8) & 0x3Fu : mr & 0x3Fu;\n"
    "    if (plsz == 0u) ma = (mp << 6) | mr;\n"
    "    else if (plsz == 1u) ma = (mp << 6) | (mr & 0x3Eu) | ((X12 >> 9) & 1u);\n"
    "    else ma = (mp << 6) | (mr & 0x3Cu) | (((Y12 >> 9) & 1u) << 1) | ((X12 >> 9) & 1u);\n"
    "    uint pn;\n"
    "    if (!one) pn = big != 0u ? (((ma & 0xFFu) << 10) | (((Y12 >> 4) & 31u) << 5) | ((X12 >> 4) & 31u)) * 4u\n"
    "                             : (((ma & 0x3Fu) << 12) | (((Y12 >> 3) & 63u) << 6) | ((X12 >> 3) & 63u)) * 4u;\n"
    "    else pn = big != 0u ? (((ma & 0x1FFu) << 10) | (((Y12 >> 4) & 31u) << 5) | ((X12 >> 4) & 31u)) * 2u\n"
    "                        : (((ma & 0x7Fu) << 12) | (((Y12 >> 3) & 63u) << 6) | ((X12 >> 3) & 63u)) * 2u;\n"
    "    uint mot, mot2 = 0u, car, hf, vf;\n"
    "    bool one_ = one;\n"
    "    if (out_) { mot = R(0xB8u + s * 2u); one_ = true; }   /* motif de dépassement (OVPNR) */\n"
    "    else if (rbank(un, pn & 0x7FFFFu, false)) { mot = v16(pn); if (!one) mot2 = v16(pn + 2u); }\n"
    "    else { mot = 0u; mot2 = 0u; }\n"
    "    pname(pncn | (one_ ? 0x8000u : 0u), big, colors, one_, mot, mot2, car, pal, hf, vf, spr, scc);\n"
    "    uint pm = big != 0u ? 15u : 7u;\n"
    "    uint cx = X12 & pm, cy = Y12 & pm;\n"
    "    if (hf != 0u) cx = pm - cx;\n"
    "    if (vf != 0u) cy = pm - cy;\n"
    "    uint cell = big != 0u ? ((cy >> 3) * 2u + (cx >> 3)) : 0u;\n"
    "    adr = (car * 0x20u) & g_vmask;\n"
    "    idx = cell * 64u + (cy & 7u) * 8u + (cx & 7u);\n"
    "  }\n"
    "  g_gate = 4 + int(un);\n"
    "  vec4 res = finish(un != 0u ? 0u : 4u, colors, adr, idx, pal, spr, scc, prio, a8, tpoff, (un != 0u ? R(0xE4u) : R(0xE6u)) & 7u);\n"
    "  g_gate = -1;\n"
    "  return res;\n"
    "}\n"
    "void main() {\n"
    "  uint x = uint(gl_FragCoord.x / pc.sx), y = uint(gl_FragCoord.y / pc.sy);\n"
    "  if (pc.hist_rows != 0xFFFFFFFFu) g_band = hist[pc.hist_rows + min(uint(gl_FragCoord.y), 4095u)];\n"
    "  int xf = pc.sx == 1.0 ? int(x) << 16 : int(floor(gl_FragCoord.x) * 65536.0 / pc.sx);\n"
    "  g_base = (y >> pc.dbl) * NW;\n"
    "  g_vmask = (R(0x06u) & 0x8000u) != 0u ? 0xEFFFFu : 0x7FFFFu;\n"
    "  vec4 cl = texelFetch(s_color_map, ivec2(int(float(y) / pc.hratio), 0), 0);\n"
    "  g_row = (int(cl.g * 255.0 + 0.5) << 8) | int(cl.r * 255.0 + 0.5);\n"
    "  { vec4 cs = texelFetch(s_color_map, ivec2(int(float(y) / pc.hratio), 1), 0);\n"
    "    uint sp = (uint(cs.a * 255.0 + 0.5) << 8) | uint(cs.b * 255.0 + 0.5);\n"
    "    if (x < sp) g_row = (int(cs.g * 255.0 + 0.5) << 8) | int(cs.r * 255.0 + 0.5); }\n"
    /* haute résolution (640 ou 704 points) : RBG calculés sur 320 ou 352 points, chaque point
       doublé (Mednafen, vdp2_render.cpp : rbg_w et Doubleize ; l'oracle prend aussi x >> 1).
       Athlete Kings, départ du 100 m : sol deux fois trop serré en largeur. */
    "  if ((R(0x00u) & 2u) != 0u) { x >>= 1; xf = pc.sx == 1.0 ? int(x) << 16 : (xf >> 1); }\n"
    "  o0 = rbg(0u, x, xf);\n"
    "  o2 = g_lncl;\n"
    "  o1 = rbg(1u, x, xf);\n"
    "  o3 = g_lncl;\n"
    "}\n";

/* ------------------------------------------------------------------------- */
/* Objets Vulkan                                                              */
/* ------------------------------------------------------------------------- */
typedef struct {
  VkBuffer buffer;
  VkDeviceMemory memory;
  void* mapped;
} NbgBuffer;

static struct {
  int ready, failed;
  int need_full;  /* toute la VRAM est à envoyer (premier rendu, contexte recréé) */
  NbgBuffer vram;
  NbgBuffer stage[NBG_MAX_FRAMES];
  NbgBuffer delta, hist;                 /* passe unique : blocs des bandes et table d'historique (carte) */
  NbgBuffer hist_stage[NBG_MAX_FRAMES];  /* table d'historique, montée par le processeur */
  VkDescriptorSetLayout set_layout;
  VkPipelineLayout layout;
  VkDescriptorPool pool;
  VkDescriptorSet set[NBG_MAX_FRAMES];
  VkRenderPass pass_first, pass_next;
  VkPipeline pipe;
  VkFramebuffer fb_first, fb_next;
  unsigned fb_gen, fb_w, fb_h;
  int have_fb;
  /* RBG : même passe (quatre cibles : RBG0, RBG1 et leurs couleurs de ligne) */
  VkPipeline rbg_pipe;
  KvkImage lncl[2];
  VkFramebuffer rfb_first, rfb_next;
  unsigned rfb_w, rfb_h;
  int have_rfb;
} N;

VkImageView vknbg_lncl_view(int k) { return N.lncl[k & 1].view; }
/* Tampon des registres par rangée de l'image `frame` (lu aussi par la composition exacte). */
VkBuffer vknbg_regs_buffer(unsigned frame) { return frame < NBG_MAX_FRAMES ? N.stage[frame].buffer : VK_NULL_HANDLE; }

static int nbg_buffer(NbgBuffer* b, VkDeviceSize size, VkBufferUsageFlags usage, int host) {
  memset(b, 0, sizeof(*b));
  VkBufferCreateInfo bci = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
  bci.size = size;
  bci.usage = usage;
  if (vkCreateBuffer(g_vk.device, &bci, NULL, &b->buffer) != VK_SUCCESS) return 0;
  VkMemoryRequirements req;
  vkGetBufferMemoryRequirements(g_vk.device, b->buffer, &req);
  VkMemoryAllocateInfo mai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
  mai.allocationSize = req.size;
  mai.memoryTypeIndex = kvk_memory_type(req.memoryTypeBits, host ? (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)
                                                                 : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  if (mai.memoryTypeIndex == KVK_NO_MEMORY_TYPE || vkAllocateMemory(g_vk.device, &mai, NULL, &b->memory) != VK_SUCCESS) return 0;
  vkBindBufferMemory(g_vk.device, b->buffer, b->memory, 0);
  if (host && vkMapMemory(g_vk.device, b->memory, 0, size, 0, &b->mapped) != VK_SUCCESS) return 0;
  return 1;
}

static void nbg_buffer_destroy(NbgBuffer* b) {
  if (!b->buffer) return;
  vkDestroyBuffer(g_vk.device, b->buffer, NULL);
  vkFreeMemory(g_vk.device, b->memory, NULL);
  memset(b, 0, sizeof(*b));
}

static VkRenderPass nbg_pass(int first) {
  VkAttachmentDescription att[4];
  VkAttachmentReference ref[4];
  for (int i = 0; i < 4; ++i) {
    memset(&att[i], 0, sizeof(att[i]));
    att[i].format = VK_FORMAT_R8G8B8A8_UNORM;
    att[i].samples = VK_SAMPLE_COUNT_1_BIT;
    /* première bande de l'image : rien à garder ; les suivantes complètent */
    att[i].loadOp = first ? VK_ATTACHMENT_LOAD_OP_DONT_CARE : VK_ATTACHMENT_LOAD_OP_LOAD;
    att[i].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    att[i].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    att[i].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    att[i].initialLayout = first ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    att[i].finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    ref[i].attachment = (uint32_t)i;
    ref[i].layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
  }
  VkSubpassDescription sub = {0};
  sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
  sub.colorAttachmentCount = 4;
  sub.pColorAttachments = ref;
  VkSubpassDependency dep[2] = {{0}};
  dep[0].srcSubpass = VK_SUBPASS_EXTERNAL;
  dep[0].dstSubpass = 0;
  dep[0].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT |
                        VK_PIPELINE_STAGE_TRANSFER_BIT;
  dep[0].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT;
  dep[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
  dep[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT;
  dep[1].srcSubpass = 0;
  dep[1].dstSubpass = VK_SUBPASS_EXTERNAL;
  dep[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  dep[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
  dep[1].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT |
                        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  dep[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT |
                         VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
  VkRenderPassCreateInfo rpi = {VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
  rpi.attachmentCount = 4;
  rpi.pAttachments = att;
  rpi.subpassCount = 1;
  rpi.pSubpasses = &sub;
  rpi.dependencyCount = 2;
  rpi.pDependencies = dep;
  VkRenderPass rp = VK_NULL_HANDLE;
  vkCreateRenderPass(g_vk.device, &rpi, NULL, &rp);
  return rp;
}

static int nbg_init(unsigned nframes) {
  if (N.ready) return 1;
  if (N.failed) return 0;
  N.failed = 1;
  if (nframes > NBG_MAX_FRAMES) nframes = NBG_MAX_FRAMES;
  if (!nbg_buffer(&N.vram, NBG_VRAM_SIZE, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, 0)) return 0;
  if (!nbg_buffer(&N.delta, NBG_DATA_CAP, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, 0) ||
      !nbg_buffer(&N.hist, NBG_HIST_WORDS * 4u, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, 0))
    return 0;
  for (unsigned f = 0; f < nframes; ++f)
    if (!nbg_buffer(&N.hist_stage[f], NBG_HIST_WORDS * 4u, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, 1)) return 0;
  for (unsigned f = 0; f < nframes; ++f)
    if (!nbg_buffer(&N.stage[f], NBG_EX_OFF + NBG_EX_BYTES,
                    VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, 1))
      return 0;
  VkDescriptorSetLayoutBinding b[6] = {
      {0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL},
      {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL},
      {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL},
      {3, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL},
      {4, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL},
      {5, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL}};
  VkDescriptorSetLayoutCreateInfo dli = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
  dli.bindingCount = 6;
  dli.pBindings = b;
  if (vkCreateDescriptorSetLayout(g_vk.device, &dli, NULL, &N.set_layout) != VK_SUCCESS) return 0;
  VkPushConstantRange pcr = {VK_SHADER_STAGE_FRAGMENT_BIT, 0, 20};
  VkPipelineLayoutCreateInfo pli = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  pli.setLayoutCount = 1;
  pli.pSetLayouts = &N.set_layout;
  pli.pushConstantRangeCount = 1;
  pli.pPushConstantRanges = &pcr;
  if (vkCreatePipelineLayout(g_vk.device, &pli, NULL, &N.layout) != VK_SUCCESS) return 0;
  VkDescriptorPoolSize ps[2] = {{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 4 * NBG_MAX_FRAMES},
                                {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2 * NBG_MAX_FRAMES}};
  VkDescriptorPoolCreateInfo dpi = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
  dpi.maxSets = NBG_MAX_FRAMES;
  dpi.poolSizeCount = 2;
  dpi.pPoolSizes = ps;
  if (vkCreateDescriptorPool(g_vk.device, &dpi, NULL, &N.pool) != VK_SUCCESS) return 0;
  VkDescriptorSetAllocateInfo dai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
  dai.descriptorPool = N.pool;
  dai.descriptorSetCount = 1;
  dai.pSetLayouts = &N.set_layout;
  for (unsigned f = 0; f < nframes; ++f) {
    if (vkAllocateDescriptorSets(g_vk.device, &dai, &N.set[f]) != VK_SUCCESS) return 0;
    VkDescriptorBufferInfo bi[4] = {{N.vram.buffer, 0, NBG_VRAM_SIZE}, {N.stage[f].buffer, 0, NBG_EX_OFF + NBG_EX_BYTES},
                                    {N.hist.buffer, 0, NBG_HIST_WORDS * 4u}, {N.delta.buffer, 0, NBG_DATA_CAP}};
    VkWriteDescriptorSet w[4] = {{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET}, {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET},
                                 {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET}, {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET}};
    for (int k = 0; k < 4; ++k) {
      w[k].dstSet = N.set[f];
      w[k].dstBinding = (uint32_t)(k < 2 ? k : k + 2);
      w[k].descriptorCount = 1;
      w[k].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
      w[k].pBufferInfo = &bi[k];
    }
    vkUpdateDescriptorSets(g_vk.device, 4, w, 0, NULL);
  }
  N.pass_first = nbg_pass(1);
  N.pass_next = nbg_pass(0);
  if (!N.pass_first || !N.pass_next) return 0;

  VkShaderModule vs = kvk_compile_glsl(kNbgVert, VK_SHADER_STAGE_VERTEX_BIT, "plans NBG (sommets)");
  VkShaderModule rfs = VK_NULL_HANDLE;
  {
    char* rsrc = (char*)malloc(sizeof(kPlaneCommon) + sizeof(kRbgBody) + 64);
    strcpy(rsrc, "#version 450\n");
    if (!vk_compo_exacte()) strcat(rsrc, "#define COMPO_ANCIENNE\n");
    strcat(rsrc, kPlaneCommon + 13);
    strcat(rsrc, kRbgBody);
    rfs = kvk_compile_glsl(rsrc, VK_SHADER_STAGE_FRAGMENT_BIT, "plans RBG");
    free(rsrc);
  }
  char* src = (char*)malloc(sizeof(kPlaneCommon) + sizeof(kNbgBody) + 64);
  strcpy(src, "#version 450\n");
  if (!vk_compo_exacte()) strcat(src, "#define COMPO_ANCIENNE\n");
  strcat(src, kPlaneCommon + 13);
  strcat(src, kNbgBody);
  VkShaderModule fs = kvk_compile_glsl(src, VK_SHADER_STAGE_FRAGMENT_BIT, "plans NBG");
  free(src);
  if (vs && fs) {
    VkPipelineShaderStageCreateInfo st[2] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                             {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
    st[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    st[0].module = vs;
    st[0].pName = "main";
    st[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    st[1].module = fs;
    st[1].pName = "main";
    VkPipelineVertexInputStateCreateInfo vi = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo vp = {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vp.viewportCount = 1;
    vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs = {VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = VK_CULL_MODE_NONE;
    rs.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo ms = {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState cba[4];
    memset(cba, 0, sizeof(cba));
    for (int i = 0; i < 4; ++i) cba[i].colorWriteMask = 0xF;
    VkPipelineColorBlendStateCreateInfo cb = {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cb.attachmentCount = 4;
    cb.pAttachments = cba;
    VkDynamicState dyn[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo ds = {VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    ds.dynamicStateCount = 2;
    ds.pDynamicStates = dyn;
    VkGraphicsPipelineCreateInfo gpi = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    gpi.stageCount = 2;
    gpi.pStages = st;
    gpi.pVertexInputState = &vi;
    gpi.pInputAssemblyState = &ia;
    gpi.pViewportState = &vp;
    gpi.pRasterizationState = &rs;
    gpi.pMultisampleState = &ms;
    gpi.pColorBlendState = &cb;
    gpi.pDynamicState = &ds;
    gpi.layout = N.layout;
    gpi.renderPass = N.pass_first;
    if (vkCreateGraphicsPipelines(g_vk.device, g_vk.pcache, 1, &gpi, NULL, &N.pipe) == VK_SUCCESS) kvk_pipeline_created();
    if (rfs) {
      st[1].module = rfs;
      if (vkCreateGraphicsPipelines(g_vk.device, g_vk.pcache, 1, &gpi, NULL, &N.rbg_pipe) == VK_SUCCESS) kvk_pipeline_created();
    }
  }
  if (rfs) vkDestroyShaderModule(g_vk.device, rfs, NULL);
  if (vs) vkDestroyShaderModule(g_vk.device, vs, NULL);
  if (fs) vkDestroyShaderModule(g_vk.device, fs, NULL);
  if (!N.pipe) return 0;
  N.need_full = 1;
  N.failed = 0;
  N.ready = 1;
  return 1;
}

/* Création anticipée (YglInit) : mêmes objets qu'au premier rendu. */
void vknbg_prechauffer(unsigned nframes) { nbg_init(nframes); }

static void nbg_drop_fb(void) {
  if (N.fb_first) vkDestroyFramebuffer(g_vk.device, N.fb_first, NULL);
  if (N.fb_next) vkDestroyFramebuffer(g_vk.device, N.fb_next, NULL);
  if (N.rfb_first) vkDestroyFramebuffer(g_vk.device, N.rfb_first, NULL);
  if (N.rfb_next) vkDestroyFramebuffer(g_vk.device, N.rfb_next, NULL);
  N.fb_first = N.fb_next = N.rfb_first = N.rfb_next = VK_NULL_HANDLE;
  N.have_fb = N.have_rfb = 0;
}

/* Les cibles des plans vont être détruites (changement de résolution). */
void vknbg_targets_lost(void) {
  if (g_vk.device && (N.have_fb || N.have_rfb)) nbg_drop_fb();
}

void vknbg_deinit(void) {
  if (!g_vk.device) return;
  nbg_drop_fb();
  kvk_image_destroy(&N.lncl[0]);
  kvk_image_destroy(&N.lncl[1]);
  if (N.rbg_pipe) vkDestroyPipeline(g_vk.device, N.rbg_pipe, NULL);
  if (N.pipe) vkDestroyPipeline(g_vk.device, N.pipe, NULL);
  if (N.pass_first) vkDestroyRenderPass(g_vk.device, N.pass_first, NULL);
  if (N.pass_next) vkDestroyRenderPass(g_vk.device, N.pass_next, NULL);
  if (N.pool) vkDestroyDescriptorPool(g_vk.device, N.pool, NULL);
  if (N.layout) vkDestroyPipelineLayout(g_vk.device, N.layout, NULL);
  if (N.set_layout) vkDestroyDescriptorSetLayout(g_vk.device, N.set_layout, NULL);
  nbg_buffer_destroy(&N.vram);
  nbg_buffer_destroy(&N.delta);
  nbg_buffer_destroy(&N.hist);
  for (int f = 0; f < NBG_MAX_FRAMES; ++f) {
    nbg_buffer_destroy(&N.stage[f]);
    nbg_buffer_destroy(&N.hist_stage[f]);
  }
  memset(&N, 0, sizeof(N));
}

/* ------------------------------------------------------------------------- */
/* Règles de Mimas sur les cycles d'accès à la VRAM, pour les registres d'une ligne */
/* ------------------------------------------------------------------------- */
/* bit 0 : accès aux motifs ; bit 1 : accès aux noms de motif ; bit 2 : plan décalé de
   8 points ; bits 4 à 7 : banques avec accès aux noms de motif ; bits 8 à 11 : banques
   avec accès aux motifs. Mêmes règles que Vdp2DrawNBG0..3 (vidcs.c). */
static void nbg_flags(const Vdp2* r, uint32_t out[4]) {
  u8 ac[4][8];
  const u16 cyc[4][2] = {{r->CYCA0L, r->CYCA0U}, {r->CYCA1L, r->CYCA1U}, {r->CYCB0L, r->CYCB0U}, {r->CYCB1L, r->CYCB1U}};
  for (int bk = 0; bk < 4; ++bk) {
    /* banque non partagée (RAMCTL) : la seconde moitié suit les cycles de la première */
    int src = bk;
    if (bk == 1 && !(r->RAMCTL & 0x100)) src = 0;
    if (bk == 3 && !(r->RAMCTL & 0x200)) src = 2;
    for (int j = 0; j < 4; ++j) {
      ac[bk][j] = (cyc[src][0] >> (12 - 4 * j)) & 0xF;
      ac[bk][4 + j] = (cyc[src][1] >> (12 - 4 * j)) & 0xF;
    }
  }
  for (int n = 0; n < 4; ++n) {
    int char_access = 0, ptn_access = 0;
    uint32_t f = 0;
    for (int bk = 0; bk < 4; ++bk)
      for (int j = 0; j < 8; ++j) {
        if (ac[bk][j] == 0x04 + n) { f |= 1u << (8 + bk); char_access |= 1 << j; }
        if (ac[bk][j] == n) { f |= 1u << (4 + bk); ptn_access |= 1 << j; }
      }
    if (char_access) f |= 1;
    if (ptn_access) f |= 2;
    if (char_access && ptn_access) {
      /* Motifs lus hors de la fenêtre que le manuel autorise après le nom de motif : plan décalé de
         8 points, premier motif perdu (règle de Mimas, confirmée par MiSTer simulé sur Akumajou
         Dracula X et Sonic R ; oracle : penalite_cycles). NBG0 et NBG1 : pas de contrainte si le nom
         de motif est lu en T0. Haute résolution d'après le TVMD de la ligne (et non _Ygl->rwidth,
         en retard d'une image au changement de résolution). */
      const int free_t0 = (n < 2) && (ptn_access & 1);
      int pen = 0;
      if (!free_t0) {
        if (r->TVMD & 2) {
          static const int fen[4] = {0x07, 0x0E, 0x0D, 0x0B};
          pen = 1;
          for (int t = 0; t < 4; ++t)
            if (((ptn_access >> t) & 1) && (char_access & fen[t])) { pen = char_access < ptn_access; break; }
        } else {
          static const int fen[8] = {0xF7, 0xEF, 0xCF, 0x8F, 0x0F, 0x0E, 0x0C, 0x08};
          pen = 1;
          for (int t = 0; t < 8; ++t)
            if (((ptn_access >> t) & 1) && (char_access & fen[t])) { pen = 0; break; }
        }
      }
      if (pen) f |= 4;
    }
    out[n] = f;
  }
}

/* ------------------------------------------------------------------------- */
/* Rendu (fil principal, fil VDP2 arrêté)                                     */
/* ------------------------------------------------------------------------- */
int vknbg_render(VkCommandBuffer cmd, unsigned frame, unsigned nframes, const VkNbgTargets* t) {
  if (rec.nband == 0 || !nbg_init(nframes)) return -1;
  if (frame >= nframes || frame >= NBG_MAX_FRAMES) frame = 0;
  if (!N.have_fb || N.fb_gen != t->gen || N.fb_w != t->w || N.fb_h != t->h) {
    nbg_drop_fb();
    VkFramebufferCreateInfo fci = {VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    fci.attachmentCount = 4;
    fci.pAttachments = t->layer;
    fci.width = t->w;
    fci.height = t->h;
    fci.layers = 1;
    fci.renderPass = N.pass_first;
    vkCreateFramebuffer(g_vk.device, &fci, NULL, &N.fb_first);
    fci.renderPass = N.pass_next;
    vkCreateFramebuffer(g_vk.device, &fci, NULL, &N.fb_next);
    if (!N.fb_first || !N.fb_next) return -1;
    N.fb_gen = t->gen;
    N.fb_w = t->w;
    N.fb_h = t->h;
    N.have_fb = 1;
  }
  {
    VkDescriptorImageInfo ii[2] = {{t->sampler, t->cram, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                                   {t->sampler, t->cmap, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}};
    VkWriteDescriptorSet w[2] = {{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET}, {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET}};
    for (int k = 0; k < 2; ++k) {
      w[k].dstSet = N.set[frame];
      w[k].dstBinding = (uint32_t)(2 + k);
      w[k].descriptorCount = 1;
      w[k].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
      w[k].pImageInfo = &ii[k];
    }
    vkUpdateDescriptorSets(g_vk.device, 2, w, 0, NULL);
  }

  /* Registres et drapeaux de chaque ligne */
  /* table montée en mémoire ordinaire puis copiée d'un bloc : on ne relit jamais la mémoire
     partagée avec la carte (très lente en lecture) */
  u8* stage = (u8*)N.stage[frame].mapped;
  static uint32_t rows[NBG_LINES * NBG_ROW];
  int nl = yabsys.VBlankLineCount < (int)NBG_LINES ? yabsys.VBlankLineCount : (int)NBG_LINES;
  if (nl < 1) nl = 1;
  int mask = 0, rbg_mask = 0;
  const int rbg_on = N.rbg_pipe && t->rbg[0] && t->rbg[1] && t->rw && t->rh;
  const int rsh = (_Ygl->rheight > 256) ? 1 : 0;
  /* La rangée r de l'image est affichée pendant la ligne r + 1 de l'émulation (la ligne 0
     précède l'image : 225 lignes relevées pour 224 affichées) : elle prend les registres
     relevés à la fin de la ligne r + 1. Vérifié au banc matériel (changements en cours
     d'image, attendus du cœur MiSTer). */
  /* Affichage (TVMD.DISP) : coupé aussitôt, rétabli seulement au retour vertical suivant (MiSTer
     DISP_INT, Mednafen InternalVB) : l'état d'entrée est celui de la ligne 0 (après le retour
     vertical), puis une rangée dont la ligne coupe l'affichage le coupe jusqu'à la fin de l'image.
     Écart relevé par l'oracle au banc matériel (scènes mises en place affichage coupé). */
  int disp_int = (vk_Vdp2LinesSnap[0].TVMD & 0x8000) != 0;
  for (int i = 0; i < nl; ++i) {
    uint32_t* row = rows + (size_t)i * NBG_ROW;
    const Vdp2* r = &vk_Vdp2LinesSnap[i + 1 < nl ? i + 1 : nl - 1];
    if (!(r->TVMD & 0x8000)) disp_int = 0;
    if (i > 0 && i + 1 < nl && vk_regs_same(r, r - 1)) {
      memcpy(row, row - NBG_ROW, NBG_ROW * 4);
    } else {
      vk_nbg_pack_regs(r, row);
      nbg_flags(r, row + 144);
      memset(row + 148, 0, (NBG_ROW - 148) * 4);
      if ((r->BGON & 0x30) != 0x30) mask |= r->BGON & 0xF;
      if ((r->EXTEN & 1) && exbg_cur >= 0) mask |= 2;   /* écran externe à la place de NBG1 */
      rbg_mask |= r->BGON & 0x30;
    }
    {
      /* fenêtres, mot de l'écran de couleur de ligne et du fond de la rangée (de ses deux rangées
         d'image en double densité : 184 à 187, puis 188 à 191) */
      const int p = (i << rsh) < 512 ? (i << rsh) : 511, q = p + rsh < 512 ? p + rsh : 511;
      row[184] = vk_cap_win[0][p];
      row[185] = vk_cap_win[1][p];
      row[186] = vk_cap_lcraw[p];
      row[187] = vk_cap_bkraw[p];
      row[188] = vk_cap_win[0][q];
      row[189] = vk_cap_win[1][q];
      row[190] = vk_cap_lcraw[q];
      row[191] = vk_cap_bkraw[q];
    }
    if (rbg_on && (r->BGON & 0x30)) memcpy(row + 152, vk_rot_rows[i], 32 * 4);   /* paramètres de rotation */
    row[0] = disp_int ? (row[0] | 0x8000u) : (row[0] & ~0x8000u);
  }
  if (!rbg_on) rbg_mask = 0;

  for (int i = nl; i < (int)NBG_LINES; ++i) memcpy(rows + (size_t)i * NBG_ROW, rows + (size_t)(i - 1) * NBG_ROW, NBG_ROW * 4);
  memcpy(stage, rows, sizeof(rows));
  if (exbg_cur >= 0 && exbg_slot[exbg_cur]) {
    const uint32_t* h = (const uint32_t*)exbg_slot[exbg_cur];
    memcpy(stage + NBG_EX_OFF, exbg_slot[exbg_cur], 128 + (size_t)h[1] * h[2] * 3 / 2);
  } else {
    memset(stage + NBG_EX_OFF, 0, 4);
  }

  { /* MIMAS_NBG_TRACE=N : registres des plans à l'image N (lignes 0 et 200) */
    static int at = -2; static unsigned fr_ = 0;
    if (at == -2) { const char* e = getenv("MIMAS_NBG_TRACE"); at = e ? atoi(e) : -1; }
    if (at >= 0 && (int)++fr_ == at)
      for (int l = 0; l < nl; l += 200) {
        const uint32_t* q = rows + (size_t)l * NBG_ROW;
        for (int k0 = 0; k0 < 144; k0 += 8) {
          char buf[200]; int o = 0;
          for (int k = k0; k < k0 + 8; ++k) o += snprintf(buf + o, sizeof(buf) - o, " %03X=%04X", k * 2, q[k] & 0xFFFF);
          YuiMsg("[nbg] ligne %d :%s\n", l, buf);
        }
        YuiMsg("[nbg] ligne %d BGON %04X CHCTLA %04X CHCTLB %04X PNCN %04X %04X %04X %04X PLSZ %04X MZCTL %04X ZMCTL %04X SCRCTL %04X\n", l, q[0x10], q[0x14], q[0x15], q[0x18], q[0x19], q[0x1A], q[0x1B], q[0x1D], q[0x11], q[0x4C], q[0x4D]);
        YuiMsg("[nbg]   N0 sc %03X.%04X %03X.%04X zm %X.%04X %X.%04X  N1 sc %03X.%04X %03X.%04X zm %X.%04X %X.%04X LSTA %04X%04X %04X%04X VCSTA %04X%04X drapeaux %X %X %X %X\n",
               q[0x38], q[0x39], q[0x3A], q[0x3B], q[0x3C], q[0x3D], q[0x3E], q[0x3F], q[0x40], q[0x41], q[0x42], q[0x43], q[0x44], q[0x45], q[0x46], q[0x47],
               q[0x50], q[0x51], q[0x52], q[0x53], q[0x4E], q[0x4F], q[144], q[145], q[146], q[147]);
      }
  }
  { /* MIMAS_VDP2_DUMP=N:fichier : état de la N-ième image rendue au format du modèle de
       référence du banc (tests/materiel/modele/vdp2ref.c, « KBE1 ») ; tampon de sprites vide.
       Outil de débogage : comparer une scène de jeu au modèle du manuel. */
    static int at = -2; static unsigned fr2 = 0; static char path[256];
    if (at == -2) {
      const char* e = getenv("MIMAS_VDP2_DUMP");
      at = -1;
      if (e && strchr(e, ':')) { at = atoi(e); snprintf(path, sizeof(path), "%s", strchr(e, ':') + 1); }
    }
    if (at >= 0 && (int)++fr2 == at) {
      extern u8* vk_Vdp2ColorRamSnap;
      static u8 st[0xC2000];
      uint32_t regs[VK_NBG_NREGS];
      memset(st, 0, sizeof(st));
      memcpy(st, "KBE1", 4);
      vk_nbg_pack_regs(&vk_Vdp2LinesSnap[nl > 1 ? 1 : 0], regs);
      for (int k = 0; k < VK_NBG_NREGS; ++k) { st[4 + k * 2] = (u8)(regs[k] >> 8); st[5 + k * 2] = (u8)regs[k]; }
      for (int k = 0; k < 0x1000; ++k) st[0x200 + k] = T2ReadByte(vk_Vdp2ColorRamSnap, (u32)k);
      memcpy(st + 0x42000, vk_Vdp2RamSnap, 0x80000);
      FILE* f = fopen(path, "wb");
      if (f) { fwrite(st, 1, sizeof(st), f); fclose(f); YuiMsg("[nbg] état écrit dans %s\n", path); }
    }
  }
  /* VRAM : blocs des bandes, à la suite des registres */
  if (N.need_full && !rec.overflow && rec.nband > 0) {
    /* VRAM du GPU à remplir (premier rendu, chargement d'état) : si la bande de la ligne 0
       contient déjà toute la VRAM (relevé complet demandé à la ligne 0), les bandes suffisent
       et l'image garde la VRAM de chaque ligne au lieu de celle de fin d'image. */
    u32 tot = 0;
    for (u32 i = 0; i < rec.band[0].count; ++i) tot += rec.reg[rec.band[0].first + i].size;
    if (tot >= NBG_VRAM_SIZE) N.need_full = 0;
  }
  { static int dbg = -1; if (dbg < 0) dbg = getenv("MIMAS_NBG_FULL") != NULL; if (dbg) N.need_full = 1; }
  u32 base = NBG_REG_AREA;
  if (N.need_full) {
    /* tout renvoyer : l'état de fin d'image pour cette fois */
    memcpy(stage + base, vk_Vdp2RamSnap, NBG_VRAM_SIZE);
  } else if (rec.used) {
    memcpy(stage + base, rec.data, rec.used);
  }
  rec.consumed = 1;
  g_nbg_frames++;
  g_nbg_bands += (unsigned)rec.nband;
  g_nbg_bytes += rec.used;

  const int dbl = (_Ygl->interlace == DOUBLE_INTERLACE) ? 1 : 0;
  struct { uint32_t dbl; float hratio, sx, sy; uint32_t hist_rows; } push = {(uint32_t)dbl, _Ygl->vdp2hdensity > 0.0f ? _Ygl->vdp2hdensity : 1.0f, 1.0f, 1.0f, 0xFFFFFFFFu};
  VkViewport vp = {0.0f, 0.0f, (float)t->w, (float)t->h, 0.0f, 1.0f};
  int first = 1;
  /* RBG : cibles à la taille de rendu (agrandissement interne), mêmes bandes */
  int rfirst = 1;
  if (rbg_mask) {
    if (!N.lncl[0].image || N.lncl[0].width != t->rw || N.lncl[0].height != t->rh) {
      vkDeviceWaitIdle(g_vk.device);
      if (N.rfb_first) vkDestroyFramebuffer(g_vk.device, N.rfb_first, NULL);
      if (N.rfb_next) vkDestroyFramebuffer(g_vk.device, N.rfb_next, NULL);
      N.rfb_first = N.rfb_next = VK_NULL_HANDLE;
      N.have_rfb = 0;
      for (int k = 0; k < 2; ++k) {
        kvk_image_destroy(&N.lncl[k]);
        if (!kvk_image_create(&N.lncl[k], t->rw, t->rh, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT)) rbg_mask = 0;
      }
    }
    if (rbg_mask && !N.have_rfb) {
      VkImageView av[4] = {t->rbg[0], t->rbg[1], N.lncl[0].view, N.lncl[1].view};
      VkFramebufferCreateInfo fci = {VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
      fci.attachmentCount = 4;
      fci.pAttachments = av;
      fci.width = t->rw;
      fci.height = t->rh;
      fci.layers = 1;
      fci.renderPass = N.pass_first;
      vkCreateFramebuffer(g_vk.device, &fci, NULL, &N.rfb_first);
      fci.renderPass = N.pass_next;
      vkCreateFramebuffer(g_vk.device, &fci, NULL, &N.rfb_next);
      N.have_rfb = N.rfb_first && N.rfb_next;
      if (!N.have_rfb) rbg_mask = 0;
    }
  }
  const float rsx = (float)t->rw / (float)t->w, rsy = (float)t->rh / (float)t->h;
  /* Passe unique (VRAM versionnée) : au lieu d'une passe de rendu par bande, précédée de la copie
     de ses blocs, les blocs des bandes 1 et suivantes vont d'un coup dans un tampon de versions,
     avec une table « bande de chaque rangée » et, par bloc, ses versions dans l'ordre des bandes ;
     chaque point lit la dernière version d'une bande qui n'est pas après la sienne (vw, kPlaneCommon).
     Mêmes octets lus qu'avec une passe par bande, donc même image. La VRAM de la carte reçoit ces
     blocs après la passe, pour l'image suivante. La bande 0 (écritures d'avant la ligne 0) est
     copiée avant la passe, comme avant. (Arm, guides Mali : éviter les passes sérialisées par des
     barrières ; chaque passe recharge et réécrit ses cibles sur un GPU à tuiles.) */
  const VkViewport rvp = {0.0f, 0.0f, (float)t->rw, (float)t->rh, 0.0f, 1.0f};
  struct { uint32_t dbl; float hratio, sx, sy; uint32_t hist_rows; } rpush = {push.dbl, push.hratio, rsx, rsy, 0xFFFFFFFFu};
  /* rangées de chaque bande, plans NBG puis RBG (mêmes bornes qu'une passe par bande) */
  int ny0 = -1, ny1 = -1, ry0m = -1, ry1m = -1;
  int hist_on = 0;
  uint32_t* hs = N.hist_stage[frame].mapped ? (uint32_t*)N.hist_stage[frame].mapped : NULL;
  for (int k = 1; k < rec.nband && !N.need_full; ++k)
    if (rec.band[k].count) hist_on = 1;
  if (!hs) hist_on = 0;
  static uint32_t hrows[2 * NBG_HIST_ROWS];
  if (hist_on) memset(hrows, 0, sizeof(hrows));
  for (int k = 0; k < rec.nband; ++k) {
    const NbgBand* b = &rec.band[k];
    /* ce qui est écrit avant la fin de la ligne L vaut à partir de la rangée L - 1 */
    int y0 = (b->line > 0 ? b->line - 1 : 0) << dbl;
    int y1 = (k + 1 < rec.nband ? (rec.band[k + 1].line > 0 ? rec.band[k + 1].line - 1 : 0) : nl) << dbl;
    if (k + 1 == rec.nband || y1 > (int)t->h) y1 = (int)t->h;
    if (y0 > (int)t->h) y0 = (int)t->h;
    if (N.need_full) {
      /* image entière avec la VRAM de fin d'image */
      y0 = 0;
      y1 = (int)t->h;
    }
    if (y1 > y0) {
      if (ny0 < 0) ny0 = y0;
      ny1 = y1;
      if (hist_on)
        for (int y = y0; y < y1 && y < (int)NBG_HIST_ROWS; ++y) hrows[y] = (uint32_t)k;
      if (rbg_mask) {
        int ry0 = (int)((float)y0 * rsy + 0.5f), ry1 = (int)((float)y1 * rsy + 0.5f);
        if (y1 >= (int)t->h || ry1 > (int)t->rh) ry1 = (int)t->rh;
        if (ry1 > ry0) {
          if (ry0m < 0) ry0m = ry0;
          ry1m = ry1;
          if (hist_on)
            for (int y = ry0; y < ry1 && y < (int)NBG_HIST_ROWS; ++y) hrows[NBG_HIST_ROWS + y] = (uint32_t)k;
        }
      }
    }
    if (N.need_full) break;
  }
  /* copie des blocs d'une bande dans la VRAM de la carte */
  #define NBG_COPY_BAND(bb)                                                         \
    do {                                                                            \
      VkBufferCopy c[64];                                                           \
      u32 i = 0;                                                                    \
      while (i < (bb)->count) {                                                     \
        u32 n = 0;                                                                  \
        for (; n < 64 && i < (bb)->count; ++n, ++i) {                               \
          const NbgRegion* r = &rec.reg[(bb)->first + i];                           \
          c[n].srcOffset = base + r->src;                                           \
          c[n].dstOffset = r->off;                                                  \
          c[n].size = r->size;                                                      \
        }                                                                           \
        vkCmdCopyBuffer(cmd, N.stage[frame].buffer, N.vram.buffer, n, c);           \
      }                                                                             \
    } while (0)
  VkMemoryBarrier mb = {VK_STRUCTURE_TYPE_MEMORY_BARRIER};
  if ((rec.nband > 0 && rec.band[0].count) || N.need_full || hist_on) {
    mb.srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
    mb.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
    if (N.need_full) {
      VkBufferCopy c = {base, 0, NBG_VRAM_SIZE};
      vkCmdCopyBuffer(cmd, N.stage[frame].buffer, N.vram.buffer, 1, &c);
    } else if (rec.nband > 0) {
      NBG_COPY_BAND(&rec.band[0]);
    }
    if (hist_on) {
      /* table d'historique : rangées, puis par bloc ses versions (bandes 1 et suivantes, dans l'ordre) */
      static uint32_t cnt[4096];
      memset(cnt, 0, sizeof(cnt));
      uint32_t nent = 0;
      for (int k = 1; k < rec.nband; ++k)
        for (u32 i = 0; i < rec.band[k].count; ++i) {
          const NbgRegion* r = &rec.reg[rec.band[k].first + i];
          for (u32 blk = r->off >> 8; blk < (r->off + r->size) >> 8; ++blk) { cnt[blk & 4095u]++; nent++; }
        }
      memcpy(hs, hrows, sizeof(hrows));
      uint32_t* head = hs + NBG_HIST_HEAD;
      uint32_t* ent = hs + NBG_HIST_ENT;
      static uint32_t pos[4096];
      uint32_t acc = 0;
      for (u32 blk = 0; blk < 4096; ++blk) {
        head[blk] = (acc << 16) | cnt[blk];
        pos[blk] = acc;
        acc += cnt[blk];
      }
      for (int k = 1; k < rec.nband; ++k)
        for (u32 i = 0; i < rec.band[k].count; ++i) {
          const NbgRegion* r = &rec.reg[rec.band[k].first + i];
          for (u32 blk = r->off >> 8, src = r->src >> 8; blk < (r->off + r->size) >> 8; ++blk, ++src)
            ent[pos[blk & 4095u]++] = ((uint32_t)k << 16) | src;
        }
      VkBufferCopy hc = {0, 0, (VkDeviceSize)(NBG_HIST_ENT + nent) * 4u};
      vkCmdCopyBuffer(cmd, N.hist_stage[frame].buffer, N.hist.buffer, 1, &hc);
      VkBufferCopy dc = {base, 0, rec.used};
      vkCmdCopyBuffer(cmd, N.stage[frame].buffer, N.delta.buffer, 1, &dc);
      push.hist_rows = 0;
      rpush.hist_rows = NBG_HIST_ROWS;
    }
    mb.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    mb.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
  }
  if (ny1 > ny0 && ny0 >= 0) {
    VkRenderPassBeginInfo rbi = {VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    rbi.renderPass = N.pass_first;
    rbi.framebuffer = N.fb_first;
    rbi.renderArea.extent.width = t->w;
    rbi.renderArea.extent.height = t->h;
    vkCmdBeginRenderPass(cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
    VkRect2D sc = {{0, ny0}, {t->w, (uint32_t)(ny1 - ny0)}};
    vkCmdSetViewport(cmd, 0, 1, &vp);
    vkCmdSetScissor(cmd, 0, 1, &sc);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, N.pipe);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, N.layout, 0, 1, &N.set[frame], 0, NULL);
    vkCmdPushConstants(cmd, N.layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
    vkCmdDraw(cmd, 3, 1, 0, 0);
    vkCmdEndRenderPass(cmd);
    first = 0;
    if (rbg_mask && ry1m > ry0m && ry0m >= 0) {
      VkRect2D rsc = {{0, ry0m}, {t->rw, (uint32_t)(ry1m - ry0m)}};
      rbi.renderPass = N.pass_first;
      rbi.framebuffer = N.rfb_first;
      rbi.renderArea.extent.width = t->rw;
      rbi.renderArea.extent.height = t->rh;
      vkCmdBeginRenderPass(cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
      vkCmdSetViewport(cmd, 0, 1, &rvp);
      vkCmdSetScissor(cmd, 0, 1, &rsc);
      vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, N.rbg_pipe);
      vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, N.layout, 0, 1, &N.set[frame], 0, NULL);
      vkCmdPushConstants(cmd, N.layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(rpush), &rpush);
      vkCmdDraw(cmd, 3, 1, 0, 0);
      vkCmdEndRenderPass(cmd);
      rfirst = 0;
    }
  }
  if (hist_on) {
    /* VRAM de la carte à jour pour l'image suivante */
    mb.srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
    mb.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
    VkMemoryBarrier cb = {VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    cb.srcAccessMask = cb.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    for (int k = 1; k < rec.nband; ++k) {
      if (!rec.band[k].count) continue;
      /* un même bloc peut changer dans plusieurs bandes : sans barrière, l'ordre des copies est libre */
      if (k > 1) vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &cb, 0, NULL, 0, NULL);
      NBG_COPY_BAND(&rec.band[k]);
    }
    mb.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    mb.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
  }
  #undef NBG_COPY_BAND
  N.need_full = 0;
  return first ? -1 : (mask | (rfirst ? 0 : rbg_mask));
}

void vknbg_report(void) {
  if (g_nbg_frames)
    YuiMsg("[temps] plans NBG sur GPU : %llu images, %.2f bandes par image, %.1f Ko de VRAM envoyés par image, %llu images trop écrites\n",
           g_nbg_frames, (double)g_nbg_bands / (double)g_nbg_frames, (double)g_nbg_bytes / (double)g_nbg_frames / 1024.0, g_nbg_overflows);
}
