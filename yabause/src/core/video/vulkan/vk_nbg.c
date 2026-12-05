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

    Le calcul d'un point suit le manuel du VDP2 (version corrigée « Kronos Team Fixes »)
    et le cœur MiSTer, comme le modèle de référence du banc matériel
    (tests/materiel/modele/vdp2ref.c) : coordonnée affichée = défilement + incrément x
    compteur, partie fractionnaire jetée ; tables par ligne et par colonne lues en VRAM ;
    mosaïque ; fonctions spéciales. Les règles propres à Kronos sur les cycles d'accès à
    la VRAM (plan éteint ou décalé de 8 points) sont gardées, calculées par ligne côté
    processeur (nbg_flags).

    Sortie : les quatre plans d'un coup (quatre cibles), dans le format que lit la
    composition (couleur résolue par la CRAM, bit de calcul de couleur dans le bit bas du
    bleu, rapport et priorité dans l'alpha).

    KRONOS_VDP2_NBG=cpu : ancien tracé des cellules par le processeur (vidcs.c), gardé
    comme référence de comparaison.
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
extern int Vdp2CheckCharAccessPenalty(int char_access, int ptn_access);  /* vidcs.c */

#define NBG_ROW 192u                 /* mots par ligne : 144 registres, 4 de drapeaux, 32 de rotation, fenêtres, couleur de ligne */
#define NBG_LINES 270u
#define NBG_REG_BYTES (NBG_LINES * NBG_ROW * 4u)
#define NBG_REG_AREA 0x40000u        /* zone des registres dans le tampon d'une image */
#define NBG_DATA_CAP 0x200000u       /* blocs de VRAM copiés par image, au plus */
#define NBG_VRAM_SIZE 0x100000u
#define NBG_MAX_FRAMES 8

int vknbg_active(void) {
  static int on = -1;
  if (on < 0) {
    const char* e = getenv("KRONOS_VDP2_NBG");
    on = !(e && !strcmp(e, "cpu"));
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
    "layout(push_constant) uniform Push { uint dbl; float hratio; float sx; float sy; } pc;\n"
    "const uint NW = 192u;\n"
    "uint g_base, g_vmask;\n"
    "int g_row;\n"
    /* registre de la ligne, par adresse matérielle */
    "uint R(uint a) { return regs[g_base + (a >> 1)]; }\n"
    /* VRAM : octets dans l'ordre de la machine */
    "uint v8(uint a) { a &= g_vmask; return (vram[a >> 2] >> ((a & 3u) << 3)) & 0xFFu; }\n"
    "uint v16(uint a) {\n"
    "  a &= g_vmask;\n"
    "  if ((a & 1u) == 0u) { uint w = vram[a >> 2] >> ((a & 2u) << 3); return ((w & 0xFFu) << 8) | ((w >> 8) & 0xFFu); }\n"
    "  return (v8(a) << 8) | v8(a + 1u);\n"
    "}\n"
    "uint v32(uint a) { return (v16(a) << 16) | v16(a + 2u); }\n"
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
       composition. n : écran pour SFSEL, SFPRMD et SFCCMD (0 à 3 NBG, 4 RBG0) ; craof : décalage
       d'adresse de CRAM. */
    "vec4 finish(uint n, uint colors, uint adr, uint idx, uint pal, uint spr, uint scc, uint prio, uint a8, uint tpoff, uint craof) {\n"
    "  uint v, col, dot;\n"
    "  bool rgb = false, vis;\n"
    "  if (colors == 0u) { v = v8(adr + (idx >> 1)); v = (idx & 1u) != 0u ? v & 15u : v >> 4; vis = (v != 0u || tpoff != 0u); col = (pal << 4) | v; dot = v; }\n"
    "  else if (colors == 1u) { v = v8(adr + idx); vis = (v != 0u || tpoff != 0u); col = ((pal >> 4) << 8) | v; dot = v; }\n"
    "  else if (colors == 2u) { v = v16(adr + idx * 2u) & 0x7FFu; vis = (v != 0u || tpoff != 0u); col = v; dot = v; }\n"
    "  else if (colors == 3u) { v = v16(adr + idx * 2u); vis = ((v & 0x8000u) != 0u || tpoff != 0u); col = ((v & 0x1Fu) << 3) | ((v & 0x3E0u) << 6) | ((v & 0x7C00u) << 9); rgb = true; dot = v; }\n"
    "  else { v = v32(adr + idx * 4u); vis = ((v & 0x80000000u) != 0u || tpoff != 0u); col = v & 0xFFFFFFu; rgb = true; dot = v; }\n"
    "  if (!vis) return vec4(0.0);\n"
    "  if (!rgb) col = (col + (craof << 8)) & 0x7FFu;\n"
    "  uint code = (R(0x26u) >> (((R(0x24u) >> n) & 1u) != 0u ? 8u : 0u)) & 0xFFu;\n"
    "  uint match = (code >> ((dot & 0xFu) >> 1)) & 1u;\n"
    "  uint mpr = (R(0xEAu) >> (n * 2u)) & 3u, mcc = (R(0xEEu) >> (n * 2u)) & 3u;\n"
    "  if (mpr == 1u) prio = (prio & 6u) | spr;\n"
    "  else if (mpr == 2u) prio = (prio & 6u) | (spr & match);\n"
    "  if (prio == 0u) return vec4(0.0);\n"
    "  uint cc = 1u;\n"
    "  vec4 cram = vec4(0.0);\n"
    "  if (!rgb) cram = texelFetch(s_color, ivec2(int(col), g_row), 0);\n"
    "  if (mcc == 1u) cc = scc;\n"
    "  else if (mcc == 2u) cc = scc & match;\n"
    "  else if (mcc == 3u) cc = rgb ? ((dot >> (colors == 4u ? 31u : 15u)) & 1u) : (cram.a > 0.0 ? 1u : 0u);\n"
    "  uint a = (a8 & 0xF8u) | prio;\n"
    "  if (rgb) return enc((a << 24) | (cc << 16) | (col & 0xFEFFFFu));\n"
    /* palette : couleur de la CRAM de la ligne, bit de calcul dans le bit bas du bleu */
    "  uint blue = uint(cram.b * 255.0 + 0.5) & 0xFEu;\n"
    "  return vec4(cram.r, cram.g, float(blue | cc) / 255.0, float(a) / 255.0);\n"
    "}\n";

static const char kNbgBody[] =
    "layout(location = 0) out vec4 o0;\n"
    "layout(location = 1) out vec4 o1;\n"
    "layout(location = 2) out vec4 o2;\n"
    "layout(location = 3) out vec4 o3;\n"
    "vec4 nbg(uint n, uint x, uint y) {\n"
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
    /* table 4.x : plans qui ne peuvent plus s'afficher selon les couleurs de NBG0 et NBG1 */
    "  uint c0 = (chctla >> 4) & 7u, c1 = (chctla >> 12) & 3u;\n"
    "  if (n == 1u && (bgon & 1u) != 0u && c0 == 4u) return vec4(0.0);\n"
    "  if (n == 2u && (bgon & 1u) != 0u && c0 >= 2u) return vec4(0.0);\n"
    "  if (n == 3u && (((bgon & 1u) != 0u && c0 == 4u) || ((bgon & 2u) != 0u && c1 >= 2u))) return vec4(0.0);\n"
    "  if (colors > 4u) return vec4(0.0);\n"
    /* cycles d'accès à la VRAM (règles de Kronos) : aucun accès aux motifs, ou aux noms de motif */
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
    /* Kronos : banque réservée à RBG0 sur cette ligne */
    "    if ((bgon & 0x10u) != 0u && ((R(0x0Eu) >> (((((adr >> 16) & 0xFu) >> vr8) >> 1) << 1)) & 3u) != 0u) return vec4(0.0);\n"
    "    uint bmpna = R(0x2Cu) >> (n * 8u);\n"
    "    X %= bl; Y %= bh;\n"
    "    idx = Y * bl + X;\n"
    "    pal = (bmpna & 7u) << 4;\n"
    "    spr = (bmpna >> 5) & 1u; scc = (bmpna >> 4) & 1u;\n"
    "  } else {\n"
    "    uint pw = big != 0u ? 16u : 8u;\n"
    "    if (!lscroll && (fl & 4u) != 0u) {\n"
    /* Kronos : cycles d'accès mal placés, plan décalé de 8 points, premier motif perdu */
    "      if (hpx + (sxi & (pw - 1u)) < 8u) return vec4(0.0);\n"
    "      X -= 8u;\n"
    "    }\n"
    /* 4.7, 4.8 : carte de 2 x 2 plans, plan de 1, 2 ou 4 pages de 512 points */
    "    uint plsz = (R(0x3Au) >> (n * 2u)) & 3u;\n"
    "    if (plsz == 2u) plsz = 0u;\n"
    "    uint pncn = R(0x30u + n * 2u);\n"
    "    uint w = (plsz & 1u) != 0u ? 1024u : 512u, h = (plsz & 2u) != 0u ? 1024u : 512u;\n"
    "    X %= w * 2u; Y %= h * 2u;\n"
    "    uint plane = (X >= w ? 1u : 0u) + (Y >= h ? 2u : 0u);\n"
    "    uint mp = R(0x40u + n * 4u + (plane & 2u));\n"
    "    mp = (plane & 1u) != 0u ? (mp >> 8) & 0x3Fu : mp & 0x3Fu;\n"
    "    mp |= ((R(0x3Cu) >> (n * 4u)) & 7u) << 6;\n"
    "    X %= w; Y %= h;\n"
    "    bool one = (pncn & 0x8000u) != 0u;\n"
    "    uint psize = one ? (big != 0u ? 0x800u : 0x2000u) : (big != 0u ? 0x1000u : 0x4000u);\n"
    "    if ((plsz & 1u) != 0u) mp &= ~1u;\n"
    "    if ((plsz & 2u) != 0u) mp &= ~3u;\n"
    "    uint pn = mp * psize;\n"
    "    pn += ((X >= 512u ? 1u : 0u) + (Y >= 512u ? ((plsz & 1u) != 0u ? 2u : 1u) : 0u)) * psize;\n"
    "    X &= 511u; Y &= 511u;\n"
    "    if (big != 0u) pn += ((Y >> 4) * 32u + (X >> 4)) * (one ? 2u : 4u);\n"
    "    else pn += ((Y >> 3) * 64u + (X >> 3)) * (one ? 2u : 4u);\n"
    "    pn &= g_vmask;\n"
    /* Kronos : banque sans cycle d'accès aux noms de motif */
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
    /* Kronos : banque sans cycle d'accès aux motifs */
    "    if (((fl >> (8u + ((((adr >> 16) & 0xFu) >> vr8) >> 1))) & 1u) == 0u) return vec4(0.0);\n"
    "    idx = cell * 64u + Y * 8u + X;\n"
    "  }\n"
    "  return finish(n, colors, adr, idx, pal, spr, scc, prio, a8, tpoff, (R(0xE4u) >> (n * 4u)) & 7u);\n"
    "}\n"
    "void main() {\n"
    "  uint x = uint(gl_FragCoord.x), y = uint(gl_FragCoord.y);\n"
    "  g_base = (y >> pc.dbl) * NW;\n"
    "  g_vmask = (R(0x06u) & 0x8000u) != 0u ? 0xEFFFFu : 0x7FFFFu;\n"
    "  vec4 cl = texelFetch(s_color_map, ivec2(int(float(y) / pc.hratio), 0), 0);\n"
    "  g_row = (int(cl.g * 255.0 + 0.5) << 8) | int(cl.r * 255.0 + 0.5);\n"
    "  o0 = nbg(0u, x, y);\n"
    "  o1 = nbg(1u, x, y);\n"
    "  o2 = nbg(2u, x, y);\n"
    "  o3 = nbg(3u, x, y);\n"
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
  VkDescriptorSetLayout set_layout;
  VkPipelineLayout layout;
  VkDescriptorPool pool;
  VkDescriptorSet set[NBG_MAX_FRAMES];
  VkRenderPass pass_first, pass_next;
  VkPipeline pipe;
  VkFramebuffer fb_first, fb_next;
  unsigned fb_gen, fb_w, fb_h;
  int have_fb;
} N;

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
  if (vkAllocateMemory(g_vk.device, &mai, NULL, &b->memory) != VK_SUCCESS) return 0;
  vkBindBufferMemory(g_vk.device, b->buffer, b->memory, 0);
  if (host) vkMapMemory(g_vk.device, b->memory, 0, size, 0, &b->mapped);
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
  for (unsigned f = 0; f < nframes; ++f)
    if (!nbg_buffer(&N.stage[f], NBG_REG_AREA + NBG_DATA_CAP + NBG_VRAM_SIZE,
                    VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, 1))
      return 0;
  VkDescriptorSetLayoutBinding b[4] = {
      {0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL},
      {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL},
      {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL},
      {3, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL}};
  VkDescriptorSetLayoutCreateInfo dli = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
  dli.bindingCount = 4;
  dli.pBindings = b;
  if (vkCreateDescriptorSetLayout(g_vk.device, &dli, NULL, &N.set_layout) != VK_SUCCESS) return 0;
  VkPushConstantRange pcr = {VK_SHADER_STAGE_FRAGMENT_BIT, 0, 16};
  VkPipelineLayoutCreateInfo pli = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  pli.setLayoutCount = 1;
  pli.pSetLayouts = &N.set_layout;
  pli.pushConstantRangeCount = 1;
  pli.pPushConstantRanges = &pcr;
  if (vkCreatePipelineLayout(g_vk.device, &pli, NULL, &N.layout) != VK_SUCCESS) return 0;
  VkDescriptorPoolSize ps[2] = {{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 2 * NBG_MAX_FRAMES},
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
    VkDescriptorBufferInfo bi[2] = {{N.vram.buffer, 0, NBG_VRAM_SIZE}, {N.stage[f].buffer, 0, NBG_REG_BYTES}};
    VkWriteDescriptorSet w[2] = {{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET}, {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET}};
    for (int k = 0; k < 2; ++k) {
      w[k].dstSet = N.set[f];
      w[k].dstBinding = (uint32_t)k;
      w[k].descriptorCount = 1;
      w[k].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
      w[k].pBufferInfo = &bi[k];
    }
    vkUpdateDescriptorSets(g_vk.device, 2, w, 0, NULL);
  }
  N.pass_first = nbg_pass(1);
  N.pass_next = nbg_pass(0);
  if (!N.pass_first || !N.pass_next) return 0;

  VkShaderModule vs = kvk_compile_glsl(kNbgVert, VK_SHADER_STAGE_VERTEX_BIT, "plans NBG (sommets)");
  char* src = (char*)malloc(sizeof(kPlaneCommon) + sizeof(kNbgBody));
  strcpy(src, kPlaneCommon);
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
    vkCreateGraphicsPipelines(g_vk.device, VK_NULL_HANDLE, 1, &gpi, NULL, &N.pipe);
  }
  if (vs) vkDestroyShaderModule(g_vk.device, vs, NULL);
  if (fs) vkDestroyShaderModule(g_vk.device, fs, NULL);
  if (!N.pipe) return 0;
  N.need_full = 1;
  N.failed = 0;
  N.ready = 1;
  return 1;
}

static void nbg_drop_fb(void) {
  if (N.fb_first) vkDestroyFramebuffer(g_vk.device, N.fb_first, NULL);
  if (N.fb_next) vkDestroyFramebuffer(g_vk.device, N.fb_next, NULL);
  N.fb_first = N.fb_next = VK_NULL_HANDLE;
  N.have_fb = 0;
}

/* Les cibles des plans vont être détruites (changement de résolution). */
void vknbg_targets_lost(void) {
  if (g_vk.device && N.have_fb) nbg_drop_fb();
}

void vknbg_deinit(void) {
  if (!g_vk.device) return;
  nbg_drop_fb();
  if (N.pipe) vkDestroyPipeline(g_vk.device, N.pipe, NULL);
  if (N.pass_first) vkDestroyRenderPass(g_vk.device, N.pass_first, NULL);
  if (N.pass_next) vkDestroyRenderPass(g_vk.device, N.pass_next, NULL);
  if (N.pool) vkDestroyDescriptorPool(g_vk.device, N.pool, NULL);
  if (N.layout) vkDestroyPipelineLayout(g_vk.device, N.layout, NULL);
  if (N.set_layout) vkDestroyDescriptorSetLayout(g_vk.device, N.set_layout, NULL);
  nbg_buffer_destroy(&N.vram);
  for (int f = 0; f < NBG_MAX_FRAMES; ++f) nbg_buffer_destroy(&N.stage[f]);
  memset(&N, 0, sizeof(N));
}

/* ------------------------------------------------------------------------- */
/* Règles de Kronos sur les cycles d'accès à la VRAM, pour les registres d'une ligne */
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
      /* NBG0 et NBG1 : pas de contrainte si le nom de motif est lu en T0 */
      const int free_t0 = (n < 2) && (ptn_access & 1);
      if (!free_t0 && Vdp2CheckCharAccessPenalty(char_access, ptn_access) != 0) f |= 4;
    }
    out[n] = f;
  }
}

/* ------------------------------------------------------------------------- */
/* Rendu (fil principal, fil VDP2 arrêté)                                     */
/* ------------------------------------------------------------------------- */
int vknbg_render(VkCommandBuffer cmd, unsigned frame, unsigned nframes, const VkNbgTargets* t) {
  if (!vknbg_active() || rec.nband == 0 || !nbg_init(nframes)) return -1;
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
  int mask = 0;
  /* La rangée r de l'image est affichée pendant la ligne r + 1 de l'émulation (la ligne 0
     précède l'image : 225 lignes relevées pour 224 affichées) : elle prend les registres
     relevés à la fin de la ligne r + 1. Vérifié au banc matériel (changements en cours
     d'image, attendus du cœur MiSTer). */
  for (int i = 0; i < nl; ++i) {
    uint32_t* row = rows + (size_t)i * NBG_ROW;
    const Vdp2* r = &vk_Vdp2LinesSnap[i + 1 < nl ? i + 1 : nl - 1];
    if (i > 0 && i + 1 < nl && vk_regs_same(r, r - 1)) {
      memcpy(row, row - NBG_ROW, NBG_ROW * 4);
    } else {
      vk_nbg_pack_regs(r, row);
      nbg_flags(r, row + 144);
      memset(row + 148, 0, (NBG_ROW - 148) * 4);
      if ((r->BGON & 0x30) != 0x30) mask |= r->BGON & 0xF;
    }
  }

  for (int i = nl; i < (int)NBG_LINES; ++i) memcpy(rows + (size_t)i * NBG_ROW, rows + (size_t)(i - 1) * NBG_ROW, NBG_ROW * 4);
  memcpy(stage, rows, sizeof(rows));

  { /* KRONOS_NBG_TRACE=N : registres des plans à l'image N (lignes 0 et 200) */
    static int at = -2; static unsigned fr_ = 0;
    if (at == -2) { const char* e = getenv("KRONOS_NBG_TRACE"); at = e ? atoi(e) : -1; }
    if (at >= 0 && (int)++fr_ == at)
      for (int l = 0; l < nl; l += 200) {
        const uint32_t* q = rows + (size_t)l * NBG_ROW;
        YuiMsg("[nbg] ligne %d BGON %04X CHCTLA %04X CHCTLB %04X PNCN %04X %04X %04X %04X PLSZ %04X MZCTL %04X ZMCTL %04X SCRCTL %04X\n", l, q[0x10], q[0x14], q[0x15], q[0x18], q[0x19], q[0x1A], q[0x1B], q[0x1D], q[0x11], q[0x4C], q[0x4D]);
        YuiMsg("[nbg]   N0 sc %03X.%04X %03X.%04X zm %X.%04X %X.%04X  N1 sc %03X.%04X %03X.%04X zm %X.%04X %X.%04X LSTA %04X%04X %04X%04X VCSTA %04X%04X drapeaux %X %X %X %X\n",
               q[0x38], q[0x39], q[0x3A], q[0x3B], q[0x3C], q[0x3D], q[0x3E], q[0x3F], q[0x40], q[0x41], q[0x42], q[0x43], q[0x44], q[0x45], q[0x46], q[0x47],
               q[0x50], q[0x51], q[0x52], q[0x53], q[0x4E], q[0x4F], q[144], q[145], q[146], q[147]);
      }
  }
  /* VRAM : blocs des bandes, à la suite des registres */
  { static int dbg = -1; if (dbg < 0) dbg = getenv("KRONOS_NBG_FULL") != NULL; if (dbg) N.need_full = 1; }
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
  struct { uint32_t dbl; float hratio, sx, sy; } push = {(uint32_t)dbl, _Ygl->vdp2hdensity > 0.0f ? _Ygl->vdp2hdensity : 1.0f, 1.0f, 1.0f};
  VkViewport vp = {0.0f, 0.0f, (float)t->w, (float)t->h, 0.0f, 1.0f};
  int first = 1;
  for (int k = 0; k < rec.nband; ++k) {
    const NbgBand* b = &rec.band[k];
    /* ce qui est écrit avant la fin de la ligne L vaut à partir de la rangée L - 1 */
    int y0 = (b->line > 0 ? b->line - 1 : 0) << dbl;
    int y1 = (k + 1 < rec.nband ? (rec.band[k + 1].line > 0 ? rec.band[k + 1].line - 1 : 0) : nl) << dbl;
    if (k + 1 == rec.nband || y1 > (int)t->h) y1 = (int)t->h;
    if (y0 > (int)t->h) y0 = (int)t->h;
    const int full = N.need_full && k == 0;
    if (b->count || full) {
      VkMemoryBarrier mb = {VK_STRUCTURE_TYPE_MEMORY_BARRIER};
      mb.srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
      mb.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
      vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
      if (full) {
        VkBufferCopy c = {base, 0, NBG_VRAM_SIZE};
        vkCmdCopyBuffer(cmd, N.stage[frame].buffer, N.vram.buffer, 1, &c);
      }
      if (!N.need_full) {
        VkBufferCopy c[64];
        u32 i = 0;
        while (i < b->count) {
          u32 n = 0;
          for (; n < 64 && i < b->count; ++n, ++i) {
            const NbgRegion* r = &rec.reg[b->first + i];
            c[n].srcOffset = base + r->src;
            c[n].dstOffset = r->off;
            c[n].size = r->size;
          }
          vkCmdCopyBuffer(cmd, N.stage[frame].buffer, N.vram.buffer, n, c);
        }
      }
      mb.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
      mb.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
      vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
    }
    if (N.need_full) {
      /* image entière avec la VRAM de fin d'image */
      y0 = 0;
      y1 = (int)t->h;
    }
    if (y1 > y0) {
      VkRenderPassBeginInfo rbi = {VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
      rbi.renderPass = first ? N.pass_first : N.pass_next;
      rbi.framebuffer = first ? N.fb_first : N.fb_next;
      rbi.renderArea.extent.width = t->w;
      rbi.renderArea.extent.height = t->h;
      vkCmdBeginRenderPass(cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
      VkRect2D sc = {{0, y0}, {t->w, (uint32_t)(y1 - y0)}};
      vkCmdSetViewport(cmd, 0, 1, &vp);
      vkCmdSetScissor(cmd, 0, 1, &sc);
      vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, N.pipe);
      vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, N.layout, 0, 1, &N.set[frame], 0, NULL);
      vkCmdPushConstants(cmd, N.layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
      vkCmdDraw(cmd, 3, 1, 0, 0);
      vkCmdEndRenderPass(cmd);
      first = 0;
    }
    if (N.need_full) break;
  }
  N.need_full = 0;
  return first ? -1 : mask;
}

void vknbg_report(void) {
  if (g_nbg_frames)
    YuiMsg("[temps] plans NBG sur GPU : %llu images, %.2f bandes par image, %.1f Ko de VRAM envoyés par image, %llu images trop écrites\n",
           g_nbg_frames, (double)g_nbg_bands / (double)g_nbg_frames, (double)g_nbg_bytes / (double)g_nbg_frames / 1024.0, g_nbg_overflows);
}
