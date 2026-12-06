/*  Tracé exact du VDP1 : port en C de l'automate de tracé du VDP1 du cœur MiSTer Saturn.
    Voir include/vdp1_exact.h et docs/modernisation/VDP1_EXACT.md.

    Les noms (états CMDS_*, registres) sont ceux de VDP1.sv pour qu'on puisse relire l'un à côté
    de l'autre ; les largeurs de registres sont rendues par des masques (m12, m13, m14 …). Une
    affectation non bloquante de Verilog lit les anciennes valeurs : chaque état calcule d'abord
    tout ce qu'il lit, puis écrit. */
#include <stdlib.h>
#include <string.h>
#include "vdp1_exact.h"

/* -DV1X_DEBUG : traces sur la sortie d'erreur quand V1X_DEBUG est posée dans l'environnement */
#ifdef V1X_DEBUG
#include <stdio.h>
#include <stdlib.h>
#define DBG(...) do { static int on = -1; if (on < 0) on = getenv("V1X_DEBUG") != NULL; if (on) fprintf(stderr, __VA_ARGS__); } while (0)
#else
#define DBG(...) do { } while (0)
#endif

/* ---- largeurs ---- */
static inline uint32_t mk(uint32_t v, int b) { return v & ((1u << b) - 1u); }
static inline int32_t sx(uint32_t v, int b) { return (int32_t)(v << (32 - b)) >> (32 - b); }
#define M12(v) mk((uint32_t)(v), 12)
#define M13(v) mk((uint32_t)(v), 13)
#define M14(v) mk((uint32_t)(v), 14)
#define S12(v) sx((uint32_t)(v), 12)
#define S13(v) sx((uint32_t)(v), 13)
#define S14(v) sx((uint32_t)(v), 14)
#define B13(v) (((uint32_t)(v) >> 13) & 1u)

/* Abs() de VDP1_pkg.sv : valeur absolue d'un 13 bits signé, sur 12 bits */
static inline uint32_t abs13(uint32_t c) {
  int32_t v = S13(c);
  return M12(v >= 0 ? v : -v);
}
/* SDiv2() : division par deux signée d'un 13 bits (décalage arithmétique) */
static inline uint32_t sdiv2(uint32_t c) { return M13((c >> 1) | (c & 0x1000)); }

/* ---- mémoire ---- */
static inline uint16_t vram_w(const V1xMemoire* m, uint32_t wadr) {
  const uint8_t* p = m->vram + ((wadr & 0x3FFFFu) << 1);
  return (uint16_t)((p[0] << 8) | p[1]);
}

/* ---- couleur (VDP1_pkg.sv) ---- */
#define R5(c) ((c) & 0x1F)
#define G5(c) (((c) >> 5) & 0x1F)
#define B5(c) (((c) >> 10) & 0x1F)
#define RGB(r, g, b) ((uint32_t)(((r) & 0x1F) | (((g) & 0x1F) << 5) | (((b) & 0x1F) << 10)))

static uint32_t gouraud_add(uint32_t co, uint32_t cg) {
  int c, r[3];
  for (c = 0; c < 3; c++) {
    uint32_t s = mk(((co >> (5 * c)) & 0x1F) + ((cg >> (5 * c)) & 0x1F) - 0x10, 7);
    uint32_t h = (s >> 5) & 3;
    r[c] = h == 3 ? 0 : h == 1 ? 0x1F : (int)(s & 0x1F);
  }
  return RGB(r[0], r[1], r[2]);
}
static inline uint32_t half(uint32_t c) { return RGB(R5(c) >> 1, G5(c) >> 1, B5(c) >> 1); }
static inline uint32_t add5(uint32_t a, uint32_t b) { return RGB(R5(a) + R5(b), G5(a) + G5(b), B5(a) + B5(b)); }

static uint16_t color_calc(uint16_t orig, uint16_t back, uint32_t cg, int ccb) {
  uint32_t gour = gouraud_add(orig & 0x7FFF, cg);
  uint32_t o = orig & 0x7FFF, bk = back & 0x7FFF, a = 0, b = 0;
  int bm = back >> 15, om = orig >> 15, msb = 0;
  switch (ccb & 7) {
    case 0: a = o; b = 0; msb = om; break;
    case 1: a = 0; b = bm ? half(bk) : bk; msb = bm; break;
    case 2: a = half(o); b = 0; msb = om; break;
    case 3: a = bm ? half(o) : o; b = bm ? half(bk) : 0; msb = bm | om; break;
    case 4: a = gour; b = 0; msb = om; break;
    case 5: a = 0; b = bk; msb = bm; break;
    case 6: a = half(gour); b = 0; msb = om; break;
    case 7: a = bm ? half(gour) : gour; b = bm ? half(bk) : 0; msb = bm | om; break;
  }
  return (uint16_t)((msb << 15) | add5(a, b));
}

/* ---- diviseur du Gouraud (VDP1_DIV_24_12) ---- */
static uint32_t div_24_12(uint32_t dvdnt, uint32_t dvsr) {
  uint32_t d = dvdnt & 0x1FFFF, s11 = (dvsr >> 11) & 1;
  int t = !s11, i;
  for (i = 0; i < 18; i++) {
    uint32_t sum = mk(t ? d - (dvsr << 17) : d + (dvsr << 17), 29);
    uint32_t q = !(((sum >> 28) & 1) ^ s11);
    d = mk((sum << 1) | q, 29);
    t = (int)q;
  }
  return d & 0x1FFFF;
}

/* Couleur de Gouraud en virgule fixe : par composante un sens (pour un pas) et 17 bits 5.12 */
typedef struct { uint32_t dir[3], v[3]; } GFP;
static GFP gfp_from_rgb(uint32_t c) {
  GFP g; int i;
  for (i = 0; i < 3; i++) { g.dir[i] = 0; g.v[i] = ((c >> (5 * i)) & 0x1F) << 12; }
  return g;
}
static uint32_t gfp_to_rgb(const GFP* g) {
  return RGB(g->v[0] >> 12, g->v[1] >> 12, g->v[2] >> 12);
}
/* {INT,FRAC} += ({INT,FRAC} du pas ^ {17{d ^ DIR}}) + (d ^ DIR) */
static void gfp_step(GFP* g, const GFP* st, uint32_t d) {
  int i;
  for (i = 0; i < 3; i++) {
    uint32_t n = d ^ st->dir[i];
    g->v[i] = mk(g->v[i] + (n ? (~st->v[i] & 0x1FFFF) : st->v[i]) + n, 17);
  }
}
/* GRD_CALC_* : pas de c1 à c2 sur s points (division 5.12, sens dans DIR) */
static GFP grd_calc(uint32_t c1, uint32_t c2, uint32_t s) {
  GFP st; int i;
  for (i = 0; i < 3; i++) {
    uint32_t a = (c1 >> (5 * i)) & 0x1F, b = (c2 >> (5 * i)) & 0x1F;
    uint32_t da = b >= a ? (b - a) : (a - b);
    st.dir[i] = b >= a ? 0 : 1;
    st.v[i] = div_24_12(mk(da, 5) << 12, M12(s));
  }
  return st;
}

/* ---- motifs ---- */
typedef struct { uint16_t c; int tp, ec; } Pattern;
static Pattern get_pattern(uint16_t d, int cm) {
  Pattern p;
  switch (cm) {
    case 0: case 1: p.c = d & 0xF; p.tp = (d & 0xF) == 0; p.ec = (d & 0xF) == 0xF; break;
    case 2: case 3: case 4: p.c = d & 0xFF; p.tp = (d & 0xFF) == 0; p.ec = (d & 0xFF) == 0xFF; break;
    default: p.c = d; p.tp = !(d >> 15); p.ec = d == 0x7FFF; break;
  }
  return p;
}
static uint16_t get_spr_data(uint16_t d, int cm, uint32_t offsx) {
  switch (cm) {
    case 0: case 1: return (uint16_t)((d >> (12 - 4 * (offsx & 3))) & 0xF);
    case 2: case 3: case 4: return (uint16_t)((offsx & 1) ? (d & 0xFF) : (d >> 8));
    default: return d;
  }
}
static uint32_t spr_addr(uint32_t offsy, uint32_t srca, int cm) {
  switch (cm) {
    case 0: case 1: return mk((srca << 2) + (offsy << 1), 18);
    case 2: case 3: case 4: return mk((srca << 2) + (offsy << 2), 18);
    default: return mk(((srca & 0xFFFE) << 2) + (offsy << 3), 18);
  }
}

enum {
  CMDS_ROW_DRAW, CMDS_NSPR_CALCX, CMDS_SSPR_CALCX, CMDS_SSPR_CALCTX, CMDS_LINE_CALC, CMDS_LINE_CALCTX,
  CMDS_PRE_DRAW, CMDS_GRD_CALC_ROW, CMDS_NSPR_DRAW, CMDS_SSPR_DRAW, CMDS_LINE_DRAW, CMDS_AA_DRAW,
  CMDS_LINE_END, CMDS_LINE_NEXT, CMDS_END
};

/* Registres de l'automate pendant une commande */
typedef struct {
  /* commande */
  uint32_t comm, dir_cmd, pmod, colr, srca;
  uint32_t w, h;                      /* ORIG_WIDTH (9 bits), ORIG_HEIGHT (8 bits) */
  uint32_t ax, ay, bx, by, cx, cy, dx_, dy_;   /* sommets, 13 bits */
  int spd, ecd, mesh, clip, cmod, pclp, hss, mon, cm, ccb;
  /* découpe en coordonnées locales (13 bits) */
  uint32_t scx1, scy1, scx2, scy2;
  /* arêtes */
  uint32_t lvx, lvy, rvx, rvy;        /* LEFT_VERT, RIGHT_VERT (13 bits) */
  uint32_t lsx, lsy, rsx, rsy, ldirx, ldiry, rdirx, rdiry;
  uint32_t lh, rh, colh, cold;
  uint32_t lcex, lcey, lcexi, lceyi, lcadj, lcexc, lceyc;
  uint32_t rcex, rcey, rcexi, rceyi, rcadj, rcexc, rceyc;
  uint32_t lde, ldei, ldea, ldec, rde, rdei, rdea, rdec;
  uint32_t dir0;                      /* DIR[0] (DIR[1] reste à 0) */
  /* texture verticale */
  uint32_t tye, tyei, tyea;           /* TEXT_Y_ERROR… */
  uint32_t offsy;                     /* SPR_OFFSY, 14 bits */
  /* ligne */
  uint32_t lax, lay, lbx, lby;        /* LINE_VERTA, LINE_VERTB (12 bits) */
  uint32_t ldirx_l, ldiry_l, line_s;
  uint32_t le, lei, lea;              /* LINE_ERROR… */
  uint32_t te, tei, tea;              /* TEXT_ERROR… */
  uint32_t row_w;                     /* ROW_WIDTH */
  uint32_t aaxi, aayi, aax, aay, aa;
  int hss_en, ec_find;
  uint32_t poly_s;
  /* Gouraud */
  GFP lg, rg, lineg, lgs, rgs, lines;
  /* file de motifs de la ligne */
  int spr_read;
  uint32_t pat_total, praddr;         /* motifs écrits dans la file, pointeur de lecture */
  int fifo_null;
  uint16_t tex[512];                  /* motifs de la rangée, dans l'ordre de lecture */
  /* dernier point retenu par l'étage d'écriture */
  Pattern draw_pat;
  uint32_t draw_gh;
} R;

static inline int text_dirx(const R* r) { return (int)((r->dir_cmd & 1) ^ r->dir0); }
static inline int text_diry(const R* r) { return (int)((r->dir_cmd >> 1) & 1); }

/* La file de motifs d'une ligne : les motifs de la rangée, lus dans l'ordre (PAT_CNT de 0, ou
   de 1 en HSS selon EOS, par pas de 1 ou 2) et rangés à la suite dans une mémoire de 256 mots
   jamais effacée. La tête de file est le motif d'indice `praddr` ; au-delà du dernier motif
   écrit, la lecture rend l'ancien contenu de la case (ou 0 si rien n'a été écrit). */
static void fifo_fill(V1xEtat* s, const V1xMemoire* m, R* r, int eos, int hss_avant) {
  /* PAT_CNT part de {HSS_EN & (EOS ^ TEXT_DIRX)} pris au dernier cycle où SPR_READ vaut 0,
     c'est-à-dire avec le HSS_EN de la ligne d'avant (CALCTX ne l'a pas encore changé) */
  uint32_t start = (uint32_t)(hss_avant & (eos ^ text_dirx(r)));
  uint32_t stp = r->hss_en ? 2u : 1u, pc, n = 0;
  uint32_t base = spr_addr(r->offsy, r->srca, r->cm);
  int dirx = text_dirx(r);
  r->fifo_null = 1;
  for (pc = start; pc < r->w; pc += stp, n++) {
    uint32_t a;
    switch (r->cm) {
      case 0: case 1: a = !dirx ? base + (pc >> 2) : base + ((r->w >> 2) - (pc >> 2) - 1); break;
      case 2: case 3: case 4: a = !dirx ? base + (pc >> 1) : base + ((r->w >> 1) - (pc >> 1) - 1); break;
      default: a = !dirx ? base + pc : base + (r->w - pc - 1); break;
    }
    a = mk(a, 18);
    r->tex[n & 511] = get_spr_data(vram_w(m, a), r->cm, (pc & 3) ^ (dirx ? 3u : 0u));
    r->fifo_null = 0;
  }
  r->pat_total = n;
  r->praddr = 0;
}
static inline uint16_t fifo_q(V1xEtat* s, const R* r) {
  if (r->fifo_null) return 0;
  if (r->praddr < r->pat_total) return r->tex[r->praddr & 511];
  /* au-delà du dernier motif : la case (pointeur de lecture mod 2) garde le motif écrit deux
     places plus tôt, ou celui d'une ligne précédente */
  s->hors_file++;
  if (r->pat_total >= 2) return r->tex[(r->pat_total - 2) & 511];
  DBG("  lecture au-delà de la file : case %u = %x\n", r->pat_total & 1, s->fifo[r->pat_total & 1]);
  return s->fifo[r->pat_total & 1];
}
/* Fin de ligne (SPR_READ retombe) : la mémoire de la file (deux mots, VDP1_PAT_FIFO avec son
   paramètre l = 1 par défaut) garde les deux derniers motifs écrits ; la lecture en VRAM n'a
   que deux motifs d'avance sur le tracé. */
static void fifo_commit(V1xEtat* s, R* r) {
  uint32_t w = r->pat_total, j;
  if (!r->spr_read) return;
  if (w > r->praddr + 2) w = r->praddr + 2;
  DBG("  fin de file : %u motifs, %u lus, %u écrits\n", r->pat_total, r->praddr, w);
  for (j = w > 2 ? w - 2 : 0; j < w; j++) s->fifo[j & 1] = r->tex[j & 511];
}
static inline void fifo_pop(R* r) {
  if (r->praddr < r->pat_total) r->praddr++;
}

/* Étage d'écriture (FBD_ST, contrôleur du tampon) : un point aux coordonnées d'écran x, y
   (12 bits), avec le motif et la couleur de Gouraud retenus. */
static void fb_point(V1xEtat* s, const V1xMemoire* m, const R* r, uint32_t x, uint32_t y) {
  int tvm = s->tvmr & 7, die = (s->fbcr >> 3) & 1;
  uint16_t orig;
  int tp, ec;
  if (!(r->comm & 4)) {
    switch (r->cm) {
      case 0: orig = (uint16_t)((r->colr & 0xFFF0) | (r->draw_pat.c & 0xF)); break;
      case 1: orig = s->clt[r->draw_pat.c & 0xF]; break;
      case 2: orig = (uint16_t)((r->colr & 0xFFC0) | (r->draw_pat.c & 0x3F)); break;
      case 3: orig = (uint16_t)((r->colr & 0xFF80) | (r->draw_pat.c & 0x7F)); break;
      case 4: orig = (uint16_t)((r->colr & 0xFF00) | (r->draw_pat.c & 0xFF)); break;
      default: orig = r->draw_pat.c; break;
    }
    tp = r->draw_pat.tp;
    ec = r->draw_pat.ec;
  } else {
    orig = (uint16_t)r->colr;
    tp = 0;
    ec = 0;
  }
  {
    int sclip = !(x >> 10) && (x & 0x3FF) <= ((uint32_t)s->sx2 & 0x3FF) && !(y >> 10) && (y & 0x3FF) <= ((uint32_t)s->sy2 & 0x3FF);
    int uclip = !(x >> 10) && (x & 0x3FF) >= ((uint32_t)s->ux1 & 0x3FF) && (x & 0x3FF) <= ((uint32_t)s->ux2 & 0x3FF) &&
                !(y >> 10) && (y & 0x3FF) >= ((uint32_t)s->uy1 & 0x3FF) && (y & 0x3FF) <= ((uint32_t)s->uy2 & 0x3FF);
    int we = (!tp || r->spd) && (!ec || r->ecd) && sclip && ((uclip ^ r->cmod) || !r->clip);
    uint32_t fy, a;
    uint16_t back, calc, d;
    uint8_t wb;
    if (!we) return;
    fy = die ? ((y >> 1) & 0x1FF) : (y & 0x1FF);
    if ((tvm & 1) == 0) a = ((fy & 0xFF) << 9) | (x & 0x1FF);
    else if ((tvm & 3) == 1) a = ((fy & 0xFF) << 9) | ((x >> 1) & 0x1FF);
    else a = ((fy & 0x1FF) << 8) | ((x >> 1) & 0xFF);
    a &= 0x1FFFF;
    back = m->fb[a];
    DBG("  point x %u y %u orig %04x fond %04x gouraud %04x motif %x\n", x, y, orig, back, r->draw_gh, r->draw_pat.c);
    calc = r->mon ? back : !(tvm & 1) ? color_calc(orig, back, r->draw_gh, r->ccb) : orig;
    if ((tvm & 1) == 0) {
      d = (uint16_t)(calc | (r->mon << 15));
      wb = 3;
    } else {
      d = (uint16_t)(((calc & 0xFF) << 8) | (calc & 0xFF) | (r->mon << 15));
      wb = (uint8_t)(((((x & 1) ^ 1) << 1) | (x & 1)) | (r->mon ? 3 : 0));
    }
    {
      uint16_t o = m->fb[a];
      if (wb & 2) o = (uint16_t)((o & 0x00FF) | (d & 0xFF00));
      if (wb & 1) o = (uint16_t)((o & 0xFF00) | (d & 0x00FF));
      m->fb[a] = o;
    }
    if (m->rappel) {
      V1xEcriture e;
      e.adr = a; e.val = d; e.we = wb;
      m->rappel(m->ctx, &e);
    }
  }
}

/* Un pas de l'étage d'écriture dans un état de tracé (FBDS_IDLE) : position, motif retenu,
   décision d'écrire. Rend 1 si le point est envoyé au tampon. */
static void fbd_idle(V1xEtat* s, const V1xMemoire* m, R* r, int st, int lds, int line_aa_step, int txrs, int is_pat_ec,
                     Pattern pat) {
  uint32_t x, y;
  int die = (s->fbcr >> 3) & 1, dil = (s->fbcr >> 2) & 1;
  if (st == CMDS_AA_DRAW || st == CMDS_LINE_END) {
    x = M12((uint32_t)s->locx + r->aax);
    y = M12((uint32_t)s->locy + r->aay);
  } else {
    if (line_aa_step && r->line_s) x = M12((uint32_t)s->locx + r->lax + (r->ldirx_l ? 0xFFFu : 1u));
    else x = M12((uint32_t)s->locx + r->lax);
    if (line_aa_step && !r->line_s) y = M12((uint32_t)s->locy + r->lay + (r->ldiry_l ? 0xFFFu : 1u));
    else y = M12((uint32_t)s->locy + r->lay);
    if (!(txrs && r->ec_find && is_pat_ec)) {
      r->draw_pat = pat;
      r->draw_gh = gfp_to_rgb(&r->lineg);
    }
  }
  {
    int di_not = die & (dil ^ (int)(y & 1));
    int mesh_not = r->mesh & (int)((x ^ y) & 1);
    if (lds && !is_pat_ec && !di_not && !mesh_not) fb_point(s, m, r, x, y);
  }
}

/* Comparaisons de la ligne en cours avec la découpe (LINE_DIFF_*) */
typedef struct { int lt_l1, lt_l2, gt_l1, gt_l2, eq_l1, eq_l2, lt_r1, lt_r2, gt_r1, gt_r2, eq_r1, eq_r2; } Cmp;
static Cmp clip_cmp(const R* r) {
  Cmp c;
  uint32_t dl1 = M13(r->lvx - r->scx1), dl2 = M13(r->lvx - r->scx2), dr1 = M13(r->rvx - r->scx1), dr2 = M13(r->rvx - r->scx2);
  c.eq_l1 = dl1 == 0; c.eq_l2 = dl2 == 0; c.eq_r1 = dr1 == 0; c.eq_r2 = dr2 == 0;
  c.gt_l1 = !((dl1 >> 12) & 1); c.gt_l2 = !((dl2 >> 12) & 1); c.gt_r1 = !((dr1 >> 12) & 1); c.gt_r2 = !((dr2 >> 12) & 1);
  c.lt_l1 = (dl1 >> 12) & 1; c.lt_l2 = (dl2 >> 12) & 1; c.lt_r1 = (dr1 >> 12) & 1; c.lt_r2 = (dr2 >> 12) & 1;
  return c;
}
static int line_over(const R* r) {
  int32_t l = S13(r->lvx), rr = S13(r->rvx), ly = S13(r->lvy), ry = S13(r->rvy);
  int32_t x1 = S13(r->scx1), x2 = S13(r->scx2), y1 = S13(r->scy1), y2 = S13(r->scy2);
  return (l < x1 && rr < x1) || (l > x2 && rr > x2) || (ly < y1 && ry < y1) || (ly > y2 && ry > y2);
}

/* Choix des extrémités de la ligne (CMDS_SSPR_CALCX et CMDS_LINE_CALC) ; rend LINE_SWAP */
static int line_ends(const V1xEtat* s, R* r, uint32_t nsx, uint32_t nsy, int with_y) {
  Cmp c = clip_cmp(r);
  int ch = (int)s->clip_h, swap = 0;
  uint32_t sxs = (nsx >> 12) & 1, sys = (nsy >> 12) & 1;
  uint32_t ax = M12(r->lvx), ay = M12(r->lvy), bx = M12(r->rvx), by = M12(r->rvy);
  if (c.lt_l1 && c.gt_r2 && ch) {
    r->lax = ax; r->lay = ay; r->lbx = M12(r->scx2); r->lby = by; r->ldirx_l = sxs; r->ldiry_l = sys; r->dir0 = 0;
  } else if (c.gt_l2 && c.lt_r1 && ch) {
    r->lax = ax; r->lay = ay; r->lbx = M12(r->scx1); r->lby = by; r->ldirx_l = sxs; r->ldiry_l = sys; r->dir0 = 0;
  } else if (c.lt_l1 && (c.lt_r2 || c.eq_r2) && ch) {
    r->lax = bx; r->lay = by; r->lbx = ax; r->lby = ay; r->ldirx_l = !sxs; r->ldiry_l = !sys; r->dir0 = 1; swap = 1;
  } else if ((c.lt_l2 || c.eq_l2) && c.gt_r1 && ch) {
    r->lax = ax; r->lay = ay; r->lbx = bx; r->lby = by; r->ldirx_l = sxs; r->ldiry_l = sys; r->dir0 = 0;
  } else if (c.gt_l2 && (c.gt_r1 || c.eq_r1) && ch) {
    r->lax = bx; r->lay = by; r->lbx = ax; r->lby = ay; r->ldirx_l = !sxs; r->ldiry_l = !sys; r->dir0 = 1; swap = 1;
  } else if ((c.gt_l1 || c.eq_l1) && c.gt_r2 && ch) {
    r->lax = ax; r->lay = ay; r->lbx = bx; r->lby = by; r->ldirx_l = sxs; r->ldiry_l = sys; r->dir0 = 0;
  } else {
    r->lax = ax; r->lay = ay; r->lbx = bx; r->lby = by; r->ldirx_l = sxs; r->ldiry_l = sys; r->dir0 = 0;
  }
  if (!with_y) r->ldiry_l = 0;
  return swap;
}

/* Pas horizontal de la texture (CMDS_SSPR_CALCTX / CMDS_LINE_CALCTX) */
static void text_x_setup(R* r, int hss_cond) {
  uint32_t W = r->w, RW = r->row_w;
  uint32_t fudge = (!text_dirx(r) || W == 1) ? 0u : 1u;
  if (hss_cond) {
    if (RW < (W >> 1)) {
      r->tei = M14(W);
      r->tea = M14(RW << 1);
      r->te = M14((W >> 1) - (RW << 1) - fudge);
    } else {
      r->tei = M14((((W >> 1) - 1) & 0xFF) << 1);
      r->tea = M14((RW - 1) << 1);
      r->te = M14(RW - (RW << 1) + fudge);
    }
    r->hss_en = 1;
  } else {
    if (RW < W) {
      r->tei = M14(W << 1);
      r->tea = M14(RW << 1);
      r->te = M14(W - (RW << 1) - fudge);
    } else {
      r->tei = M14(((W - 1) & 0x1FF) << 1);
      r->tea = M14((RW - 1) << 1);
      r->te = M14(RW - (RW << 1) + fudge);
    }
    r->hss_en = 0;
  }
}

/* Logique combinatoire des états de tracé : LINE_DRAW_STEP, TEXT_X_READ_STEP, LINE_AA_STEP */
typedef struct { int lds, txrs, aa_step; uint32_t next_te, next_le; } Comb;
static Comb comb_draw(const R* r, int st) {
  Comb c;
  memset(&c, 0, sizeof(c));
  if (st == CMDS_NSPR_DRAW) {
    c.lds = 1; c.txrs = 1;
  } else if (st == CMDS_PRE_DRAW || st == CMDS_SSPR_DRAW || st == CMDS_LINE_DRAW) {
    if (r->comm >= 4) {
      c.lds = 1; c.txrs = 0;
    } else {
      uint32_t adj;
      if (!B13(r->te)) {
        adj = M14(r->te - r->tea);
        if (B13(adj)) { c.lds = 1; c.next_te = M14(adj + r->tei); }
        else c.next_te = adj;
      } else {
        c.lds = 1;
        c.next_te = M14(r->te + r->tei);
      }
      if (!B13(c.next_te)) c.txrs = 1;
    }
    if (c.lds && st == CMDS_LINE_DRAW) {
      uint32_t inc = M14(r->le + r->lei);
      if (S14(inc) >= 1) { c.next_le = M14(inc + r->lea); c.aa_step = 1; }
      else c.next_le = inc;
    }
  } else if (st == CMDS_AA_DRAW || st == CMDS_LINE_END) {
    c.lds = (int)r->aa;
  }
  return c;
}

static inline int is_pat_ec(const R* r, Pattern pat) {
  return r->comm <= 3 && !r->ecd && pat.ec && !r->hss_en;
}

/* Une commande de tracé (COMM 0 à 7), de CMDS_EDGE_INIT / CMDS_LINE_INIT à CMDS_END. */
static long trace_in(V1xEtat* s, const V1xMemoire* m, R* r);
static long trace(V1xEtat* s, const V1xMemoire* m, R* r) {
  long n;
  r->hss_en = s->hss_en;
  n = trace_in(s, m, r);
  s->hss_en = r->hss_en;
  return n;
}
static long trace_in(V1xEtat* s, const V1xMemoire* m, R* r) {
  long pas = 0;
  int st, eos = (s->fbcr >> 4) & 1;
  /* découpe en coordonnées locales (SYS_CLIP_X1…, recalculée en continu par MiSTer) */
  if (r->clip && !r->cmod) {
    r->scx1 = M13(s->ux1 - sx((uint32_t)s->locx, 12)); r->scy1 = M13(s->uy1 - sx((uint32_t)s->locy, 12));
    r->scx2 = M13(s->ux2 - sx((uint32_t)s->locx, 12)); r->scy2 = M13(s->uy2 - sx((uint32_t)s->locy, 12));
  } else {
    r->scx1 = M13(0 - sx((uint32_t)s->locx, 12)); r->scy1 = M13(0 - sx((uint32_t)s->locy, 12));
    r->scx2 = M13(s->sx2 - sx((uint32_t)s->locx, 12)); r->scy2 = M13(s->sy2 - sx((uint32_t)s->locy, 12));
  }
  r->spr_read = 0;
  r->ec_find = 0;
  r->aa = 0;
  r->dir0 = 0;
  r->fifo_null = 1;
  r->pat_total = 0;
  r->praddr = 0;

  if (r->comm == 5 || r->comm == 6 || r->comm == 7) {
    /* CMDS_LINE_INIT */
    r->lvx = r->ax; r->lvy = r->ay; r->rvx = r->bx; r->rvy = r->by;
    r->poly_s = 0;
    r->lg = gfp_from_rgb(s->grd[0] & 0x7FFF);
    r->rg = gfp_from_rgb(s->grd[1] & 0x7FFF);
    st = CMDS_LINE_CALC;
  } else {
    /* CMDS_EDGE_INIT */
    uint32_t nlsx = M13(r->dx_ - r->ax), nlsy = M13(r->dy_ - r->ay), nrsx = M13(r->cx - r->bx), nrsy = M13(r->cy - r->by);
    int32_t x1 = S13(r->scx1), x2 = S13(r->scx2);
    r->lvx = r->ax; r->lvy = r->ay; r->rvx = r->bx; r->rvy = r->by;
    r->lsx = abs13(nlsx); r->lsy = abs13(nlsy); r->rsx = abs13(nrsx); r->rsy = abs13(nrsy);
    r->ldirx = (nlsx >> 12) & 1; r->ldiry = (nlsy >> 12) & 1; r->rdirx = (nrsx >> 12) & 1; r->rdiry = (nrsy >> 12) & 1;
    r->dir0 = 0;
    s->clip_h = 0;
    if ((S13(r->ax) < x1 && S13(r->dx_) < x1) || (S13(r->bx) < x1 && S13(r->cx) < x1) ||
        (S13(r->ax) > x2 && S13(r->dx_) > x2) || (S13(r->bx) > x2 && S13(r->cx) > x2))
      s->clip_h = !r->pclp;
    /* CMDS_POLYGON_CALCE, CALCH */
    r->lh = r->lsx >= r->lsy ? r->lsx : r->lsy;
    r->rh = r->rsx >= r->rsy ? r->rsx : r->rsy;
    r->colh = r->lh >= r->rh ? r->lh : r->rh;
    /* CMDS_POLYGON_CALCTY */
    {
      uint32_t c1 = M13(r->colh + 1), H = r->h;
      uint32_t fudge = (!text_diry(r) || H == 1) ? 0u : 1u;
      if (c1 <= ((H - 1) & 0xFF)) {
        r->tyei = M14(H << 1);
        r->tyea = M14(c1 << 1);
        r->tye = M14(H - ((c1 << 1) + fudge));
      } else {
        r->tyei = M14(((H - 1) & 0xFF) << 1);
        r->tyea = M14((c1 - 1) << 1);
        r->tye = M14(c1 - ((c1 << 1) - fudge));
      }
    }
    r->lcexi = M14(r->lsx << 1); r->lceyi = M14(r->lsy << 1); r->lcadj = M14(-(int32_t)(r->lh << 1));
    r->lcex = M14(~r->lh); r->lcey = M14(~r->lh); r->lcexc = r->ldiry; r->lceyc = r->ldirx;
    r->ldei = M14(r->lh << 1); r->ldea = M14(-(int32_t)(r->colh << 1)); r->lde = M14(~r->colh);
    r->ldec = r->lsy > r->lsx ? r->ldiry : r->ldirx;
    r->rcexi = M14(r->rsx << 1); r->rceyi = M14(r->rsy << 1); r->rcadj = M14(-(int32_t)(r->rh << 1));
    r->rcex = M14(~r->rh); r->rcey = M14(~r->rh); r->rcexc = r->rdiry; r->rceyc = r->rdirx;
    r->rdei = M14(r->rh << 1); r->rdea = M14(-(int32_t)(r->colh << 1)); r->rde = M14(~r->colh);
    r->rdec = r->rsy > r->rsx ? r->rdiry : r->rdirx;
    r->cold = r->colh;
    r->offsy = text_diry(r) ? mk(((r->h - 1) & 0xFF) * ((r->w >> 3) & 0x3F), 14) : 0;
    /* CMDS_GRD_CALC_COL, LEFT, RIGHT */
    r->lg = gfp_from_rgb(s->grd[0] & 0x7FFF);
    r->rg = gfp_from_rgb(s->grd[1] & 0x7FFF);
    r->lgs = grd_calc(s->grd[0] & 0x7FFF, s->grd[3] & 0x7FFF, M12(r->colh + 1));
    r->rgs = grd_calc(s->grd[1] & 0x7FFF, s->grd[2] & 0x7FFF, M12(r->colh + 1));
    st = CMDS_ROW_DRAW;
  }

  for (;;) {
    if (m->max_pas && ++pas > m->max_pas) return -1;
    switch (st) {
      case CMDS_ROW_DRAW: {
        int col_draw = 0, tyrs = 0;
        uint32_t next = 0;
        if (r->comm >= 4) col_draw = 1;
        else {
          if (!B13(r->tye)) {
            uint32_t adj = M14(r->tye - r->tyea);
            if (!B13(adj)) next = adj;
            else { col_draw = 1; next = M14(adj + r->tyei); }
            tyrs = 1;
          } else {
            col_draw = 1;
            next = M14(r->tye + r->tyei);
          }
        }
        if (tyrs) r->offsy = mk(text_diry(r) ? r->offsy - ((r->w >> 3) & 0x3F) : r->offsy + ((r->w >> 3) & 0x3F), 14);
        r->tye = next;
        if (col_draw) st = r->comm == 0 ? CMDS_NSPR_CALCX : r->comm == 1 ? CMDS_SSPR_CALCX : CMDS_LINE_CALC;
        break;
      }
      case CMDS_NSPR_CALCX: {
        uint32_t nsx = M13(r->rvx - r->lvx);
        r->lax = M12(r->lvx); r->lay = M12(r->lvy); r->lbx = M12(r->rvx); r->lby = M12(r->rvy);
        r->ldirx_l = 0; r->ldiry_l = 0; r->dir0 = 0;
        r->ec_find = 0;
        r->hss_en = 0;
        r->row_w = M12(abs13(nsx) + 1);
        st = CMDS_SSPR_CALCTX;
        break;
      }
      case CMDS_SSPR_CALCX: {
        uint32_t nsx = M13(r->rvx - r->lvx);
        line_ends(s, r, nsx, 0, 0);
        r->ec_find = 0;
        r->row_w = M12(abs13(nsx) + 1);
        st = CMDS_SSPR_CALCTX;
        break;
      }
      case CMDS_SSPR_CALCTX: {
        int hss_avant = r->hss_en;
        text_x_setup(r, r->row_w < r->w && r->hss);
        if (line_over(r) && !r->pclp) st = CMDS_LINE_NEXT;
        else { r->spr_read = 1; fifo_fill(s, m, r, eos, hss_avant); st = CMDS_PRE_DRAW; }
        break;
      }
      case CMDS_LINE_CALC: {
        uint32_t nsx = M13(r->rvx - r->lvx), nsy = M13(r->rvy - r->lvy);
        uint32_t asx = abs13(nsx), asy = abs13(nsy);
        int swap = line_ends(s, r, nsx, nsy, 1);
        uint32_t sxs = ((nsx >> 12) & 1) ^ (uint32_t)swap, sys = ((nsy >> 12) & 1) ^ (uint32_t)swap;
        if (asy > asx) {
          r->lei = M14(asx << 1);
          r->lea = M14(-(int32_t)(asy << 1));
          r->le = M14((asy - (asy << 1)) - (asx << 1));
          r->line_s = 1;
          r->aaxi = sys ? (sxs ? 0xFFFu : 0u) : (sxs ? 0u : 1u);
          r->aayi = sys ? (sxs ? 1u : 0u) : (sxs ? 0u : 0xFFFu);
          r->row_w = M12(asy + 1);
        } else {
          r->lei = M14(asy << 1);
          r->lea = M14(-(int32_t)(asx << 1));
          r->le = M14((asx - (asx << 1)) - (asy << 1));
          r->line_s = 0;
          r->aaxi = sxs ? (sys ? 0u : 1u) : (sys ? 0xFFFu : 0u);
          r->aayi = sxs ? (sys ? 0u : 1u) : (sys ? 0xFFFu : 0u);
          r->row_w = M12(asx + 1);
        }
        st = CMDS_LINE_CALCTX;
        break;
      }
      case CMDS_LINE_CALCTX: {
        int hss_avant = r->hss_en;
        text_x_setup(r, r->row_w <= ((r->w - 1) & 0x1FF) && r->hss && !(r->comm & 4));
        r->ec_find = 0;
        r->aa = 0;
        if (line_over(r) && !r->pclp) st = CMDS_LINE_NEXT;
        else {
          r->spr_read = !(r->comm & 4);
          if (r->spr_read) fifo_fill(s, m, r, eos, hss_avant);
          else { r->fifo_null = 1; r->pat_total = 0; r->praddr = 0; }
          st = CMDS_PRE_DRAW;
        }
        break;
      }
      case CMDS_PRE_DRAW: {
        Comb c = comb_draw(r, st);
        if (!((r->te >> 12) & 1)) r->te = c.next_te;
        st = CMDS_GRD_CALC_ROW;
        break;
      }
      case CMDS_GRD_CALC_ROW: {
        r->lineg = r->dir0 ? r->rg : r->lg;
        r->lines = grd_calc(gfp_to_rgb(&r->lg), gfp_to_rgb(&r->rg), r->row_w);
        DBG("ligne G(%d,%d) D(%d,%d) A(%d,%d) B(%d,%d) larg %u dir0 %u gG %05x gD %05x pas %x%05x reste %u te %04x tei %x tea %x\n",
            S13(r->lvx), S13(r->lvy), S13(r->rvx), S13(r->rvy), S12(r->lax), S12(r->lay), S12(r->lbx), S12(r->lby), r->row_w, r->dir0,
            r->lg.v[0], r->rg.v[0], r->lines.dir[0], r->lines.v[0], r->cold, r->te, r->tei, r->tea);
        st = r->comm == 0 ? CMDS_NSPR_DRAW : r->comm == 1 ? CMDS_SSPR_DRAW : CMDS_LINE_DRAW;
        break;
      }
      case CMDS_NSPR_DRAW:
      case CMDS_SSPR_DRAW: {
        Comb c = comb_draw(r, st);
        Pattern pat = get_pattern(fifo_q(s, r), r->cm);
        int pec = is_pat_ec(r, pat);
        int ec_find_old = r->ec_find;
        fbd_idle(s, m, r, st, c.lds, 0, c.txrs, pec, pat);
        if (c.txrs) { if (pec) r->ec_find = 1; fifo_pop(r); }
        r->te = c.next_te;
        if (c.lds) {
          uint32_t oldx = r->lax;
          r->lax = M12(r->lax + (r->ldirx_l ? 0xFFFu : 1u));
          gfp_step(&r->lineg, &r->lines, r->dir0);
          if (oldx == r->lbx) { fifo_commit(s, r); r->spr_read = 0; st = CMDS_LINE_NEXT; break; }
        }
        if (pec && ec_find_old && c.txrs) { fifo_commit(s, r); r->spr_read = 0; st = CMDS_LINE_NEXT; }
        break;
      }
      case CMDS_LINE_DRAW: {
        Comb c = comb_draw(r, st);
        Pattern pat = get_pattern(r->spr_read ? fifo_q(s, r) : 0, r->cm);
        int pec = is_pat_ec(r, pat);
        int ec_find_old = r->ec_find, xo = 0, yo = 0, aa_draw = 0;
        int32_t vx = S12(r->lax), vy = S12(r->lay);
        int32_t x1 = S13(r->scx1), x2 = S13(r->scx2), y1 = S13(r->scy1), y2 = S13(r->scy2);
        fbd_idle(s, m, r, st, c.lds, c.aa_step, c.txrs, pec, pat);
        if (c.txrs) { if (pec) r->ec_find = 1; if (r->spr_read) fifo_pop(r); }
        r->te = c.next_te;
        r->aax = M12(r->lax + r->aaxi);
        r->aay = M12(r->lay + r->aayi);
        if (c.lds) {
          if (c.aa_step) {
            if (!r->line_s) r->lay = M12(r->lay + (r->ldiry_l ? 0xFFFu : 1u));
            else r->lax = M12(r->lax + (r->ldirx_l ? 0xFFFu : 1u));
            r->aa = 1;
            aa_draw = 1;
          } else {
            int pc = r->pclp;
            if (!r->line_s) {
              xo = (r->lax == r->lbx) || (vx < x1 && r->ldirx_l && !pc) || (vx > x2 && !r->ldirx_l && !pc);
              yo = (vy < y1 && r->ldiry_l && !pc) || (vy > y2 && !r->ldiry_l && !pc);
              r->lax = M12(r->lax + (r->ldirx_l ? 0xFFFu : 1u));
            } else {
              xo = (vx < x1 && r->ldirx_l && !pc) || (vx > x2 && !r->ldirx_l && !pc);
              yo = (r->lay == r->lby) || (vy < y1 && r->ldiry_l && !pc) || (vy > y2 && !r->ldiry_l && !pc);
              r->lay = M12(r->lay + (r->ldiry_l ? 0xFFFu : 1u));
            }
          }
          r->le = c.next_le;
          gfp_step(&r->lineg, &r->lines, r->dir0);
        }
        if (pec && ec_find_old && c.txrs) st = aa_draw ? CMDS_LINE_END : CMDS_LINE_NEXT;
        else if ((xo || yo) && c.lds) st = aa_draw ? CMDS_LINE_END : CMDS_LINE_NEXT;
        else if (aa_draw) st = CMDS_AA_DRAW;
        break;
      }
      case CMDS_AA_DRAW: {
        Comb c = comb_draw(r, st);
        Pattern pat = get_pattern(r->spr_read ? fifo_q(s, r) : 0, r->cm);
        int pec = is_pat_ec(r, pat), xo = 0, yo = 0;
        fbd_idle(s, m, r, st, c.lds, 0, 0, pec, pat);
        r->aa = 0;
        if (!r->line_s) { xo = r->lax == r->lbx; r->lax = M12(r->lax + (r->ldirx_l ? 0xFFFu : 1u)); }
        else { yo = r->lay == r->lby; r->lay = M12(r->lay + (r->ldiry_l ? 0xFFFu : 1u)); }
        st = ((xo || yo) && c.lds) ? CMDS_LINE_NEXT : CMDS_LINE_DRAW;
        break;
      }
      case CMDS_LINE_END: {
        Comb c = comb_draw(r, st);
        Pattern pat = get_pattern(r->spr_read ? fifo_q(s, r) : 0, r->cm);
        fbd_idle(s, m, r, st, c.lds, 0, 0, is_pat_ec(r, pat), pat);
        r->aa = 0;
        st = CMDS_LINE_NEXT;
        break;
      }
      case CMDS_LINE_NEXT: {
        fifo_commit(s, r);
        r->spr_read = 0;
        if (r->comm <= 4) {
          /* pas des arêtes (logique combinatoire de CMDS_LINE_NEXT) */
          uint32_t nlde, nlx = r->lcex, nly = r->lcey, nrde, nrx = r->rcex, nry = r->rcey;
          int lxs = 0, lys = 0, rxs = 0, rys = 0;
          uint32_t t = M14(r->lde + r->ldei);
          if (S14(t) >= (r->ldec ? -1 : 0)) {
            uint32_t u;
            nlde = M14(t + r->ldea);
            u = M14(r->lcex + r->lcexi);
            if (S14(u) >= (r->lcexc ? -1 : 0)) { nlx = M14(u + r->lcadj); lxs = 1; } else nlx = u;
            u = M14(r->lcey + r->lceyi);
            if (S14(u) >= (r->lceyc ? -1 : 0)) { nly = M14(u + r->lcadj); lys = 1; } else nly = u;
          } else nlde = t;
          t = M14(r->rde + r->rdei);
          if (S14(t) >= (r->rdec ? -1 : 0)) {
            uint32_t u;
            nrde = M14(t + r->rdea);
            u = M14(r->rcex + r->rcexi);
            if (S14(u) >= (r->rcexc ? -1 : 0)) { nrx = M14(u + r->rcadj); rxs = 1; } else nrx = u;
            u = M14(r->rcey + r->rceyi);
            if (S14(u) >= (r->rceyc ? -1 : 0)) { nry = M14(u + r->rcadj); rys = 1; } else nry = u;
          } else nrde = t;
          if (lxs) r->lvx = M13(r->lvx + (r->ldirx ? 0x1FFFu : 1u));
          if (lys) r->lvy = M13(r->lvy + (r->ldiry ? 0x1FFFu : 1u));
          if (rxs) r->rvx = M13(r->rvx + (r->rdirx ? 0x1FFFu : 1u));
          if (rys) r->rvy = M13(r->rvy + (r->rdiry ? 0x1FFFu : 1u));
          r->lde = nlde; r->lcex = nlx; r->lcey = nly;
          r->rde = nrde; r->rcex = nrx; r->rcey = nry;
          gfp_step(&r->lg, &r->lgs, 0);
          gfp_step(&r->rg, &r->rgs, 0);
          if (r->cold == 0) return pas;
          r->cold = M12(r->cold - 1);
          st = CMDS_ROW_DRAW;   /* (CMDS_ROW_CLIP d'abord si PCLP = 0 : un cycle, sans effet sur les points) */
        } else if (r->comm == 5 || r->comm == 7) {
          switch (r->poly_s) {
            case 0: r->lvx = r->bx; r->lvy = r->by; r->rvx = r->cx; r->rvy = r->cy;
                    r->lg = gfp_from_rgb(s->grd[1] & 0x7FFF); r->rg = gfp_from_rgb(s->grd[2] & 0x7FFF); st = CMDS_ROW_DRAW; break;
            case 1: r->lvx = r->cx; r->lvy = r->cy; r->rvx = r->dx_; r->rvy = r->dy_;
                    r->lg = gfp_from_rgb(s->grd[2] & 0x7FFF); r->rg = gfp_from_rgb(s->grd[3] & 0x7FFF); st = CMDS_ROW_DRAW; break;
            case 2: r->lvx = r->dx_; r->lvy = r->dy_; r->rvx = r->ax; r->rvy = r->ay;
                    r->lg = gfp_from_rgb(s->grd[3] & 0x7FFF); r->rg = gfp_from_rgb(s->grd[0] & 0x7FFF); st = CMDS_ROW_DRAW; break;
            default: return pas;
          }
          r->poly_s = (r->poly_s + 1) & 3;
        } else {
          return pas;
        }
        break;
      }
      default:
        return pas;
    }
  }
}

void v1x_etat_init(V1xEtat* s) {
  memset(s, 0, sizeof(*s));
  s->fifo_null = 1;
}

/* Lecture d'une commande (CMD_POS 0 à 15, VDP1.sv:2296 et suivantes) puis exécution. */
long v1x_commande(V1xEtat* s, const V1xMemoire* m, uint32_t adr) {
  uint32_t wa = (adr >> 1) & 0x3FFF0u, i;
  uint16_t c[16];
  R r;
  for (i = 0; i < 16; i++) c[i] = vram_w(m, wa + i);
  s->adr_commande = adr;
  memset(&r, 0, sizeof(r));
  r.comm = c[0] & 0xF;
  r.dir_cmd = (c[0] >> 4) & 3;
  r.pmod = c[2];
  r.colr = c[3];
  r.srca = c[4];
  r.w = (((c[5] >> 8) & 0x3F) << 3) | (((c[5] >> 8) & 0x3F) == 0);
  r.h = (c[5] & 0xFF) | ((c[5] & 0xFF) == 0);
  r.mon = (r.pmod >> 15) & 1; r.hss = (r.pmod >> 12) & 1; r.pclp = (r.pmod >> 11) & 1;
  r.clip = (r.pmod >> 10) & 1; r.cmod = (r.pmod >> 9) & 1; r.mesh = (r.pmod >> 8) & 1;
  r.ecd = (r.pmod >> 7) & 1; r.spd = (r.pmod >> 6) & 1; r.cm = (r.pmod >> 3) & 7; r.ccb = r.pmod & 7;
  switch (r.comm) {
    case 0: {
      uint32_t x = M13(c[6]), y = M13(c[7]);
      uint32_t tx = M13(x + r.w - 1), ty = M13(y + r.h - 1);
      r.ax = x; r.bx = tx; r.cx = tx; r.dx_ = x;
      r.ay = y; r.by = y; r.cy = ty; r.dy_ = ty;
      break;
    }
    case 1: {
      uint32_t zp = (c[0] >> 8) & 0xF, ax, ay, bx, by, cx, cy, dx, dy;
      ax = bx = cx = dx = M13(c[6]);
      ay = by = cy = dy = M13(c[7]);
      switch (zp & 3) {          /* CMD_POS 8 */
        case 1: bx = M13(ax + c[8]); cx = M13(ax + c[8]); break;
        case 2: { uint32_t a0 = ax; ax = M13(a0 - sdiv2(M13(c[8]))); bx = M13(a0 + sdiv2(M13(c[8] + 1))); cx = bx; dx = ax; break; }
        case 3: { uint32_t a0 = ax; ax = M13(a0 - c[8]); dx = ax; break; }
        default: break;
      }
      switch ((zp >> 2) & 3) {   /* CMD_POS 9 */
        case 1: cy = M13(ay + c[9]); dy = M13(ay + c[9]); break;
        case 2: { uint32_t a0 = ay; ay = M13(a0 - sdiv2(M13(c[9]))); by = ay; cy = M13(a0 + sdiv2(M13(c[9] + 1))); dy = cy; break; }
        case 3: { uint32_t a0 = ay; ay = M13(a0 - c[9]); by = ay; break; }
        default: break;
      }
      if ((zp & 3) == 0) { bx = M13(c[10]); cx = M13(c[10]); }          /* CMD_POS A */
      if (((zp >> 2) & 3) == 0) { cy = M13(c[11]); dy = M13(c[11]); }   /* CMD_POS B */
      r.ax = ax; r.ay = ay; r.bx = bx; r.by = by; r.cx = cx; r.cy = cy; r.dx_ = dx; r.dy_ = dy;
      break;
    }
    case 2: case 3: case 4: case 5: case 6: case 7:
      r.ax = M13(c[6]); r.ay = M13(c[7]); r.bx = M13(c[8]); r.by = M13(c[9]);
      r.cx = M13(c[10]); r.cy = M13(c[11]); r.dx_ = M13(c[12]); r.dy_ = M13(c[13]);
      break;
    case 8: case 0xB:
      s->ux1 = (int16_t)(c[6] & 0x3FF); s->uy1 = (int16_t)(c[7] & 0x3FF);
      s->ux2 = (int16_t)(c[10] & 0x3FF); s->uy2 = (int16_t)(c[11] & 0x3FF);
      return 0;
    case 9:
      s->sx2 = (int16_t)(c[10] & 0x3FF); s->sy2 = (int16_t)(c[11] & 0x3FF);
      s->ux2 = s->sx2; s->uy2 = s->sy2;
      return 0;
    case 0xA:
      s->locx = (int16_t)(c[6] & 0xFFF); s->locy = (int16_t)(c[7] & 0xFFF);
      return 0;
    default:
      return 0;
  }
  /* tables lues au début de la commande */
  if (r.ccb & 4) for (i = 0; i < 4; i++) s->grd[i] = vram_w(m, (((uint32_t)c[14]) << 2) + i);
  if (r.comm <= 3 && r.cm == 1) for (i = 0; i < 16; i++) s->clt[i] = vram_w(m, ((((uint32_t)c[3]) >> 2) << 4) + i);
  return trace(s, m, &r);
}

int v1x_liste(V1xEtat* s, const V1xMemoire* m, long max_commandes) {
  uint32_t adr = 0, ret = 0;
  int sub = 0;
  long n;
  for (n = 0; !max_commandes || n < max_commandes; n++) {
    uint16_t ctrl = vram_w(m, adr);
    uint32_t next = mk(adr + 0x10, 18);
    if (!((ctrl >> 14) & 1) && !(ctrl >> 15)) {
      uint32_t comm = ctrl & 0xF;
      if (comm >= 0xC) return -1;   /* MiSTer relit la commande sans fin */
      if (v1x_commande(s, m, adr << 1) < 0) return -1;
    }
    switch ((ctrl >> 12) & 3) {
      case 0: adr = next; break;
      case 1: adr = mk(((uint32_t)vram_w(m, adr + 1) & 0xFFFC) << 2, 18); break;
      case 2: if (!sub) ret = next; sub = 1; adr = mk(((uint32_t)vram_w(m, adr + 1) & 0xFFFC) << 2, 18); break;
      case 3: adr = sub ? ret : next; sub = 0; break;
    }
    if (ctrl >> 15) return 0;
  }
  return -1;
}
