/*  Tracé exact du VDP1 : port en C de l'automate de tracé du VDP1 du cœur MiSTer Saturn.
    Voir include/vdp1_exact.h et docs/modernisation/VDP1_EXACT.md.

    Les noms (états CMDS_*, registres) sont ceux de VDP1.sv pour qu'on puisse relire l'un à côté
    de l'autre ; les largeurs de registres sont rendues par des masques (m12, m13, m14 …). Une
    affectation non bloquante de Verilog lit les anciennes valeurs : chaque état calcule d'abord
    tout ce qu'il lit, puis écrit. */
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
/* Demi-transparence : (a + b) / 2 par composante, d'après le manuel corrigé (« one half (average)
   the sum ») et Mednafen ; MiSTer prend a/2 + b/2. Règle de Francois : un manuel clair l'emporte
   sur MiSTer seul (tests/materiel/modele/vdp1_mister/adapte.py fait de même pour le banc). */
static inline uint32_t avg5(uint32_t a, uint32_t b) { return RGB((R5(a) + R5(b)) >> 1, (G5(a) + G5(b)) >> 1, (B5(a) + B5(b)) >> 1); }

static uint16_t color_calc(uint16_t orig, uint16_t back, uint32_t cg, int ccb) {
  uint32_t gour = gouraud_add(orig & 0x7FFF, cg);
  uint32_t o = orig & 0x7FFF, bk = back & 0x7FFF, a = 0, b = 0;
  int bm = back >> 15, om = orig >> 15, msb = 0;
  switch (ccb & 7) {
    case 0: a = o; b = 0; msb = om; break;
    case 1: a = 0; b = bm ? half(bk) : bk; msb = bm; break;
    case 2: a = half(o); b = 0; msb = om; break;
    case 3: a = bm ? avg5(o, bk) : o; b = 0; msb = bm | om; break;
    case 4: a = gour; b = 0; msb = om; break;
    case 5: a = 0; b = bk; msb = bm; break;
    case 6: a = half(gour); b = 0; msb = om; break;
    case 7: a = bm ? avg5(gour, bk) : gour; b = 0; msb = bm | om; break;
  }
  return (uint16_t)((msb << 15) | add5(a, b));
}

/* ---- diviseur du Gouraud (VDP1_DIV_24_12) ---- */
static uint32_t div_24_12(uint32_t dvdnt, uint32_t dvsr) {
  uint32_t d = dvdnt & 0x1FFFF, s11 = (dvsr >> 11) & 1;
  int t = !s11, i;
  /* diviseur de 1 à 2047 : le résultat est le quotient entier (vérifié sur tous les cas) */
  if (dvsr >= 1 && dvsr < 2048) return (d / dvsr) & 0x1FFFF;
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

/* =========================================================================================
   Tracé d'une ligne (boucle CMDS_NSPR_DRAW / SSPR_DRAW / LINE_DRAW / AA_DRAW / LINE_END)
   ========================================================================================= */

enum { E_NSPR = 0, E_SSPR = 1, E_LINE = 2, E_AA = 3, E_END = 4, E_FIN = 5 };

/* Motif k de la file d'une ligne : texel de la rangée lu à PAT_CNT = depart + k * pas (à
   l'envers si TEXT_DIRX), réduit par GetSprData. */
static uint16_t texel(const V1xCmd* c, const V1xLigne* l, const V1xMemoire* m, uint32_t k) {
  uint32_t pc = l->tex_depart + k * l->tex_pas, a, w = c->w;
  int cm = (int)((c->pmod >> 3) & 7);
  switch (cm) {
    case 0: case 1: a = !l->tex_dirx ? l->tex_base + (pc >> 2) : l->tex_base + ((w >> 2) - (pc >> 2) - 1); break;
    case 2: case 3: case 4: a = !l->tex_dirx ? l->tex_base + (pc >> 1) : l->tex_base + ((w >> 1) - (pc >> 1) - 1); break;
    default: a = !l->tex_dirx ? l->tex_base + pc : l->tex_base + (w - pc - 1); break;
  }
  return get_spr_data(vram_w(m, mk(a, 18)), cm, (pc & 3) ^ (l->tex_dirx ? 3u : 0u));
}

/* Tête de la file : le motif `pr` s'il a été écrit ; au-delà, la case (pr mod 2) de la mémoire de
   la file, qui garde le motif écrit deux places plus tôt (VDP1_PAT_FIFO a deux mots : son
   paramètre l vaut 1 par défaut), ou celui d'une ligne précédente. */
static uint16_t fifo_tete(const V1xCmd* c, const V1xLigne* l, const V1xMemoire* m, uint32_t pr, const uint16_t perime[2],
                          long* hors_file) {
  if (!l->spr_read || l->tex_total == 0) return 0;
  if (pr < l->tex_total) return texel(c, l, m, pr);
  if (hors_file) (*hors_file)++;
  if (l->tex_total >= 2) return texel(c, l, m, l->tex_total - 2);
  return perime[l->tex_total & 1];
}

/* Mémoire de la file après la ligne : la lecture en VRAM n'a que deux motifs d'avance sur le
   tracé, les deux derniers écrits restent. */
static void fifo_fin(const V1xCmd* c, const V1xLigne* l, const V1xMemoire* m, uint32_t pr, uint16_t perime[2]) {
  uint32_t w = l->tex_total, j;
  if (!l->spr_read) return;
  if (w > pr + 2) w = pr + 2;
  for (j = w > 2 ? w - 2 : 0; j < w; j++) perime[j & 1] = texel(c, l, m, j);
}

uint16_t v1x_appliquer(const V1xCmd* c, const V1xFragment* f, uint16_t fond, V1xEcriture* e) {
  int tvm = (int)(c->tvmr & 7), mon = (int)((c->pmod >> 15) & 1), ccb = (int)(c->pmod & 7);
  uint16_t calc = mon ? fond : !(tvm & 1) ? color_calc(f->orig, fond, f->gour, ccb) : f->orig, d, o = fond;
  uint8_t wb;
  if ((tvm & 1) == 0) {
    d = (uint16_t)(calc | (mon << 15));
    wb = 3;
  } else {
    d = (uint16_t)(((calc & 0xFF) << 8) | (calc & 0xFF) | (mon << 15));
    wb = (uint8_t)(((((f->x & 1) ^ 1) << 1) | (f->x & 1)) | (mon ? 3 : 0));
  }
  if (wb & 2) o = (uint16_t)((o & 0x00FF) | (d & 0xFF00));
  if (wb & 1) o = (uint16_t)((o & 0xFF00) | (d & 0x00FF));
  if (e) { e->adr = f->adr; e->val = d; e->we = wb; }
  return o;
}

/* État de l'étage d'écriture et de la boucle pendant une ligne */
typedef struct {
  uint32_t ax, ay, le, te, aax, aay, aa, pr, rang;
  int ec_find;
  GFP g, gs;
  Pattern draw_pat;
  uint32_t draw_gh;
} T;

/* Écriture d'un point (contrôleur du tampon) : rend 1 et remplit f si le point est écrit. */
static int point(const V1xCmd* c, const T* t, uint32_t x, uint32_t y, V1xFragment* f) {
  int tvm = (int)(c->tvmr & 7), die = (int)((c->fbcr >> 3) & 1);
  uint32_t p = c->pmod;
  int cm = (int)((p >> 3) & 7), spd = (p >> 6) & 1, ecd = (p >> 7) & 1, clip = (p >> 10) & 1, cmod = (p >> 9) & 1;
  uint16_t orig;
  int tp, ec, sclip, uclip;
  uint32_t fy, a;
  if (!(c->comm & 4)) {
    switch (cm) {
      case 0: orig = (uint16_t)((c->colr & 0xFFF0) | (t->draw_pat.c & 0xF)); break;
      case 1: orig = c->clt[t->draw_pat.c & 0xF]; break;
      case 2: orig = (uint16_t)((c->colr & 0xFFC0) | (t->draw_pat.c & 0x3F)); break;
      case 3: orig = (uint16_t)((c->colr & 0xFF80) | (t->draw_pat.c & 0x7F)); break;
      case 4: orig = (uint16_t)((c->colr & 0xFF00) | (t->draw_pat.c & 0xFF)); break;
      default: orig = t->draw_pat.c; break;
    }
    tp = t->draw_pat.tp;
    ec = t->draw_pat.ec;
  } else {
    orig = (uint16_t)c->colr;
    tp = 0;
    ec = 0;
  }
  sclip = !(x >> 10) && (x & 0x3FF) <= (c->sx2 & 0x3FF) && !(y >> 10) && (y & 0x3FF) <= (c->sy2 & 0x3FF);
  uclip = !(x >> 10) && (x & 0x3FF) >= (c->ux1 & 0x3FF) && (x & 0x3FF) <= (c->ux2 & 0x3FF) &&
          !(y >> 10) && (y & 0x3FF) >= (c->uy1 & 0x3FF) && (y & 0x3FF) <= (c->uy2 & 0x3FF);
  if (!((!tp || spd) && (!ec || ecd) && sclip && ((uclip ^ cmod) || !clip))) return 0;
  fy = die ? ((y >> 1) & 0x1FF) : (y & 0x1FF);
  if ((tvm & 1) == 0) a = ((fy & 0xFF) << 9) | (x & 0x1FF);
  else if ((tvm & 3) == 1) a = ((fy & 0xFF) << 9) | ((x >> 1) & 0x1FF);
  else a = ((fy & 0x1FF) << 8) | ((x >> 1) & 0xFF);
  f->adr = a & 0x1FFFF;
  f->x = x;
  f->orig = orig;
  f->gour = (uint16_t)t->draw_gh;
  f->rang = t->rang;
  return 1;
}

uint32_t v1x_tracer_ligne(const V1xCmd* c, const V1xLigne* l, const V1xMemoire* m, uint16_t perime[2],
                          V1xRappelPoint rappel_point, void* ctx, long* hors_file) {
  T t;
  int st = (int)l->etat, i;
  uint32_t p = c->pmod;
  int cm = (int)((p >> 3) & 7), ecd = (p >> 7) & 1, mesh = (p >> 8) & 1, pclp = (p >> 11) & 1;
  int die = (int)((c->fbcr >> 3) & 1), dil = (int)((c->fbcr >> 2) & 1);
  int32_t x1 = S13(l->scx1), x2 = S13(l->scx2), y1 = S13(l->scy1), y2 = S13(l->scy2);
  const uint32_t ix = l->dirx ? 0xFFFu : 1u, iy = l->diry ? 0xFFFu : 1u;
  memset(&t, 0, sizeof(t));
  t.ax = l->ax; t.ay = l->ay; t.le = l->le; t.te = l->te;
  for (i = 0; i < 3; i++) { t.g.v[i] = l->g[i]; t.g.dir[i] = 0; t.gs.v[i] = l->gs[i]; t.gs.dir[i] = l->gdir[i]; }
  for (;;) {
    int lds = 0, txrs = 0, aa_step = 0, pec, ec_old = t.ec_find, fin = 0;
    uint32_t nte = 0, nle = 0, x, y;
    Pattern pat;
    if (st == E_FIN) break;
    if (m->max_pas && t.rang > (uint32_t)m->max_pas) break;
    /* logique combinatoire */
    if (st == E_NSPR) { lds = 1; txrs = 1; }
    else if (st == E_SSPR || st == E_LINE) {
      if (c->comm >= 4) lds = 1;
      else {
        if (!B13(t.te)) {
          uint32_t adj = M14(t.te - l->tea);
          if (B13(adj)) { lds = 1; nte = M14(adj + l->tei); } else nte = adj;
        } else { lds = 1; nte = M14(t.te + l->tei); }
        if (!B13(nte)) txrs = 1;
      }
      if (lds && st == E_LINE) {
        uint32_t inc = M14(t.le + l->lei);
        if (S14(inc) >= 1) { nle = M14(inc + l->lea); aa_step = 1; } else nle = inc;
      }
    } else lds = (int)t.aa;          /* E_AA, E_END */
    pat = get_pattern(fifo_tete(c, l, m, t.pr, perime, hors_file), cm);
    pec = c->comm <= 3 && !ecd && pat.ec && !l->hss_en;
    /* étage d'écriture (FBDS_IDLE) */
    if (st == E_AA || st == E_END) {
      x = M12(c->locx + t.aax);
      y = M12(c->locy + t.aay);
    } else {
      x = (aa_step && l->line_s) ? M12(c->locx + t.ax + ix) : M12(c->locx + t.ax);
      y = (aa_step && !l->line_s) ? M12(c->locy + t.ay + iy) : M12(c->locy + t.ay);
      if (!(txrs && t.ec_find && pec)) { t.draw_pat = pat; t.draw_gh = gfp_to_rgb(&t.g); }
    }
    if (lds && !pec && !(die & (dil ^ (int)(y & 1))) && !(mesh & (int)((x ^ y) & 1))) {
      V1xFragment f;
      if (point(c, &t, x, y, &f)) {
        if (rappel_point) rappel_point(ctx, &f);
        else {
          V1xEcriture e;
          m->fb[f.adr] = v1x_appliquer(c, &f, m->fb[f.adr], &e);
          DBG("  point x %u y %u orig %04x gouraud %04x\n", x, y, f.orig, f.gour);
          if (m->rappel) m->rappel(m->ctx, &e);
        }
        t.rang++;
      }
    }
    /* automate */
    switch (st) {
      case E_NSPR:
      case E_SSPR: {
        if (txrs) { if (pec) t.ec_find = 1; if (t.pr < l->tex_total) t.pr++; }
        t.te = nte;
        if (lds) {
          uint32_t ox = t.ax;
          t.ax = M12(t.ax + ix);
          gfp_step(&t.g, &t.gs, l->dir0);
          if (ox == l->bx) fin = 1;
        }
        if (pec && ec_old && txrs) fin = 1;
        if (fin) st = E_FIN;
        break;
      }
      case E_LINE: {
        int xo = 0, yo = 0, aa_draw = 0;
        int32_t vx = S12(t.ax), vy = S12(t.ay);
        if (txrs) { if (pec) t.ec_find = 1; if (l->spr_read && t.pr < l->tex_total) t.pr++; }
        t.te = nte;
        t.aax = M12(t.ax + l->aaxi);
        t.aay = M12(t.ay + l->aayi);
        if (lds) {
          if (aa_step) {
            if (!l->line_s) t.ay = M12(t.ay + iy); else t.ax = M12(t.ax + ix);
            t.aa = 1;
            aa_draw = 1;
          } else if (!l->line_s) {
            xo = (t.ax == l->bx) || (vx < x1 && l->dirx && !pclp) || (vx > x2 && !l->dirx && !pclp);
            yo = (vy < y1 && l->diry && !pclp) || (vy > y2 && !l->diry && !pclp);
            t.ax = M12(t.ax + ix);
          } else {
            xo = (vx < x1 && l->dirx && !pclp) || (vx > x2 && !l->dirx && !pclp);
            yo = (t.ay == l->by) || (vy < y1 && l->diry && !pclp) || (vy > y2 && !l->diry && !pclp);
            t.ay = M12(t.ay + iy);
          }
          t.le = nle;
          gfp_step(&t.g, &t.gs, l->dir0);
        }
        if (pec && ec_old && txrs) st = aa_draw ? E_END : E_FIN;
        else if ((xo || yo) && lds) st = aa_draw ? E_END : E_FIN;
        else if (aa_draw) st = E_AA;
        break;
      }
      case E_AA: {
        int o;
        t.aa = 0;
        if (!l->line_s) { o = t.ax == l->bx; t.ax = M12(t.ax + ix); }
        else { o = t.ay == l->by; t.ay = M12(t.ay + iy); }
        st = (o && lds) ? E_FIN : E_LINE;
        break;
      }
      default:   /* E_END */
        t.aa = 0;
        st = E_FIN;
        break;
    }
  }
  fifo_fin(c, l, m, t.pr, perime);
  return t.pr;
}

/* =========================================================================================
   Le marcheur : une commande, de CMDS_EDGE_INIT / CMDS_LINE_INIT à CMDS_END
   ========================================================================================= */

enum {
  CMDS_ROW_DRAW, CMDS_NSPR_CALCX, CMDS_SSPR_CALCX, CMDS_SSPR_CALCTX, CMDS_LINE_CALC, CMDS_LINE_CALCTX,
  CMDS_PRE_DRAW, CMDS_GRD_CALC_ROW, CMDS_LINE_NEXT
};

/* Registres de l'automate pendant une commande */
typedef struct {
  uint32_t comm, dir_cmd, srca, w, h, cm;
  uint32_t ax, ay, bx, by, cx, cy, dx_, dy_;          /* sommets, 13 bits */
  int hss, pclp;
  uint32_t lvx, lvy, rvx, rvy;                        /* LEFT_VERT, RIGHT_VERT */
  uint32_t lsx, lsy, rsx, rsy, ldirx, ldiry, rdirx, rdiry;
  uint32_t lh, rh, colh, cold;
  uint32_t lcex, lcey, lcexi, lceyi, lcadj, lcexc, lceyc;
  uint32_t rcex, rcey, rcexi, rceyi, rcadj, rcexc, rceyc;
  uint32_t lde, ldei, ldea, ldec, rde, rdei, rdea, rdec;
  uint32_t tye, tyei, tyea, offsy;
  uint32_t row_w;
  uint32_t poly_s;
  GFP lg, rg, lgs, rgs;
  V1xLigne L;                                         /* ligne en préparation */
} R;

static inline int text_dirx(const R* r) { return (int)((r->dir_cmd & 1) ^ r->L.dir0); }
static inline int text_diry(const R* r) { return (int)((r->dir_cmd >> 1) & 1); }

static int line_over(const R* r) {
  int32_t l = S13(r->lvx), rr = S13(r->rvx), ly = S13(r->lvy), ry = S13(r->rvy);
  int32_t x1 = S13(r->L.scx1), x2 = S13(r->L.scx2), y1 = S13(r->L.scy1), y2 = S13(r->L.scy2);
  return (l < x1 && rr < x1) || (l > x2 && rr > x2) || (ly < y1 && ry < y1) || (ly > y2 && ry > y2);
}

/* Choix des extrémités de la ligne (CMDS_SSPR_CALCX et CMDS_LINE_CALC) ; rend LINE_SWAP */
static int line_ends(const V1xEtat* s, R* r, uint32_t nsx, uint32_t nsy, int with_y) {
  V1xLigne* L = &r->L;
  uint32_t dl1 = M13(r->lvx - L->scx1), dl2 = M13(r->lvx - L->scx2), dr1 = M13(r->rvx - L->scx1), dr2 = M13(r->rvx - L->scx2);
  int eq_l1 = dl1 == 0, eq_l2 = dl2 == 0, eq_r1 = dr1 == 0, eq_r2 = dr2 == 0;
  int lt_l1 = (dl1 >> 12) & 1, lt_l2 = (dl2 >> 12) & 1, lt_r1 = (dr1 >> 12) & 1, lt_r2 = (dr2 >> 12) & 1;
  int gt_l1 = !lt_l1, gt_l2 = !lt_l2, gt_r1 = !lt_r1, gt_r2 = !lt_r2;
  int ch = (int)s->clip_h, swap = 0;
  uint32_t sxs = (nsx >> 12) & 1, sys = (nsy >> 12) & 1;
  uint32_t ax = M12(r->lvx), ay = M12(r->lvy), bx = M12(r->rvx), by = M12(r->rvy);
  L->ax = ax; L->ay = ay; L->bx = bx; L->by = by; L->dirx = sxs; L->diry = sys; L->dir0 = 0;
  if (lt_l1 && gt_r2 && ch) L->bx = M12(L->scx2);
  else if (gt_l2 && lt_r1 && ch) L->bx = M12(L->scx1);
  else if (lt_l1 && (lt_r2 || eq_r2) && ch) swap = 1;
  else if ((lt_l2 || eq_l2) && gt_r1 && ch) { }
  else if (gt_l2 && (gt_r1 || eq_r1) && ch) swap = 1;
  else if ((gt_l1 || eq_l1) && gt_r2 && ch) { }
  if (swap) { L->ax = bx; L->ay = by; L->bx = ax; L->by = ay; L->dirx = !sxs; L->diry = !sys; L->dir0 = 1; }
  if (!with_y) L->diry = 0;
  return swap;
}

/* Pas horizontal de la texture (CMDS_SSPR_CALCTX / CMDS_LINE_CALCTX) */
static void text_x_setup(R* r, int hss_cond) {
  uint32_t W = r->w, RW = r->row_w;
  uint32_t fudge = (!text_dirx(r) || W == 1) ? 0u : 1u;
  V1xLigne* L = &r->L;
  if (hss_cond) {
    if (RW < (W >> 1)) { L->tei = M14(W); L->tea = M14(RW << 1); L->te = M14((W >> 1) - (RW << 1) - fudge); }
    else { L->tei = M14((((W >> 1) - 1) & 0xFF) << 1); L->tea = M14((RW - 1) << 1); L->te = M14(RW - (RW << 1) + fudge); }
    L->hss_en = 1;
  } else {
    if (RW < W) { L->tei = M14(W << 1); L->tea = M14(RW << 1); L->te = M14(W - (RW << 1) - fudge); }
    else { L->tei = M14(((W - 1) & 0x1FF) << 1); L->tea = M14((RW - 1) << 1); L->te = M14(RW - (RW << 1) + fudge); }
    L->hss_en = 0;
  }
}

/* File de motifs de la ligne : PAT_CNT part de {HSS_EN & (EOS ^ TEXT_DIRX)} pris au dernier
   cycle où SPR_READ vaut 0, c'est-à-dire avec le HSS_EN de la ligne d'avant (CALCTX ne l'a
   pas encore changé), puis avance de 1, ou de 2 en HSS. */
static void fifo_setup(const V1xEtat* s, R* r, int hss_avant) {
  V1xLigne* L = &r->L;
  uint32_t eos = (s->fbcr >> 4) & 1, n;
  L->spr_read = 1;
  L->tex_dirx = (uint32_t)text_dirx(r);
  L->tex_depart = (uint32_t)hss_avant & (eos ^ L->tex_dirx);
  L->tex_pas = L->hss_en ? 2u : 1u;
  L->tex_base = spr_addr(r->offsy, r->srca, (int)r->cm);
  n = L->tex_depart < r->w ? (r->w - L->tex_depart + L->tex_pas - 1) / L->tex_pas : 0;
  L->tex_total = n;
}

/* Part de la ligne réellement parcourue (0 à 1) : une ligne s'arrête dès qu'elle sort de la
   zone de découpe dans son sens de marche (LINE_VERTA_X_OVR), un sprite à son extrémité, qui
   peut être ramenée au bord de la zone (CMDS_SSPR_CALCX). Estimation linéaire, pour la durée. */
static double pas_effectifs(const V1xLigne* L, int pclp, uint32_t row_w) {
  double len = row_w > 0 ? row_w - 1.0 : 0.0, k = len;
  double ax = S12(L->ax), ay = S12(L->ay), bx = S12(L->bx), by = S12(L->by);
  if (L->etat != E_LINE) {
    double n = (bx > ax ? bx - ax : ax - bx) + 1.0;
    return n >= row_w ? 1.0 : n / (double)row_w;
  }
  if (!pclp && len > 0) {
    double x1 = S13(L->scx1), x2 = S13(L->scx2), y1 = S13(L->scy1), y2 = S13(L->scy2), t;
    /* x */
    if (bx >= ax) { if (ax > x2) k = 0; else if (bx > x2) { t = (x2 - ax) / (bx - ax) * len + 1; if (t < k) k = t; } }
    else { if (ax < x1) k = 0; else if (bx < x1) { t = (ax - x1) / (ax - bx) * len + 1; if (t < k) k = t; } }
    /* y */
    if (by >= ay) { if (ay > y2) k = 0; else if (by > y2) { t = (y2 - ay) / (by - ay) * len + 1; if (t < k) k = t; } }
    else { if (ay < y1) k = 0; else if (by < y1) { t = (ay - y1) / (ay - by) * len + 1; if (t < k) k = t; } }
  }
  return (k + 1.0) / (len + 1.0);
}

/* Part de la ligne lue avant le deuxième code de fin (ECD = 0, sans HSS) : la ligne s'arrête là.
   Pour la durée seulement ; la rangée est lue en VRAM (dernier résultat gardé : les lignes
   d'un sprite agrandi relisent la même rangée). */
static double fin_par_code(const V1xCmd* c, const V1xLigne* L, const V1xMemoire* m) {
  static uint32_t cle[7];
  static double res = 1.0;
  uint32_t k, n = 0, ec;
  int cm = (int)((c->pmod >> 3) & 7);
  if (!L->spr_read || (c->pmod & 0x80) || L->hss_en || c->comm > 3 || L->tex_total == 0) return 1.0;
  if (cle[0] == L->tex_base + 1 && cle[1] == L->tex_depart && cle[2] == L->tex_pas && cle[3] == L->tex_dirx &&
      cle[4] == (uint32_t)cm && cle[5] == c->w && cle[6] == L->tex_total) return res;
  ec = cm <= 1 ? 0xF : cm <= 4 ? 0xFF : 0x7FFF;
  res = 1.0;
  for (k = 0; k < L->tex_total; k++)
    if (texel(c, L, m, k) == ec && ++n == 2) { res = (k + 1.0) / L->tex_total; break; }
  cle[0] = L->tex_base + 1; cle[1] = L->tex_depart; cle[2] = L->tex_pas; cle[3] = L->tex_dirx;
  cle[4] = (uint32_t)cm; cle[5] = c->w; cle[6] = L->tex_total;
  return res;
}

/* Durée estimée (PROVISOIRE) : voir v1x_commande. */
static long cout_ligne(const R* r, int textured) {
  (void)textured;
  return 40 + 2 * (long)r->row_w;
}

static long trace(V1xEtat* s, const V1xMemoire* m, const V1xCmd* c, R* r) {
  long cyc = 0, n = 0;
  int st;
  V1xLigne* L = &r->L;
  int clip = (c->pmod >> 10) & 1, cmod = (c->pmod >> 9) & 1;
  int hss_en = s->hss_en;
  uint16_t perime[2];
  perime[0] = s->fifo[0]; perime[1] = s->fifo[1];
  /* découpe en coordonnées locales (SYS_CLIP_X1…, recalculée en continu par MiSTer) */
  if (clip && !cmod) {
    L->scx1 = M13(s->ux1 - sx((uint32_t)s->locx, 12)); L->scy1 = M13(s->uy1 - sx((uint32_t)s->locy, 12));
    L->scx2 = M13(s->ux2 - sx((uint32_t)s->locx, 12)); L->scy2 = M13(s->uy2 - sx((uint32_t)s->locy, 12));
  } else {
    L->scx1 = M13(0 - sx((uint32_t)s->locx, 12)); L->scy1 = M13(0 - sx((uint32_t)s->locy, 12));
    L->scx2 = M13(s->sx2 - sx((uint32_t)s->locx, 12)); L->scy2 = M13(s->sy2 - sx((uint32_t)s->locy, 12));
  }
  L->dir0 = 0;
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
    int32_t x1 = S13(L->scx1), x2 = S13(L->scx2);
    r->lvx = r->ax; r->lvy = r->ay; r->rvx = r->bx; r->rvy = r->by;
    r->lsx = abs13(nlsx); r->lsy = abs13(nlsy); r->rsx = abs13(nrsx); r->rsy = abs13(nrsy);
    r->ldirx = (nlsx >> 12) & 1; r->ldiry = (nlsy >> 12) & 1; r->rdirx = (nrsx >> 12) & 1; r->rdiry = (nrsy >> 12) & 1;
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
      if (c1 <= ((H - 1) & 0xFF)) { r->tyei = M14(H << 1); r->tyea = M14(c1 << 1); r->tye = M14(H - ((c1 << 1) + fudge)); }
      else { r->tyei = M14(((H - 1) & 0xFF) << 1); r->tyea = M14((c1 - 1) << 1); r->tye = M14(c1 - ((c1 << 1) - fudge)); }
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
    cyc += 60;
    st = CMDS_ROW_DRAW;
  }

  for (;;) {
    if (m->max_pas && ++n > m->max_pas) { s->hss_en = hss_en; return -1; }
    switch (st) {
      case CMDS_ROW_DRAW: {
        int col_draw = 0, tyrs = 0;
        uint32_t next = 0;
        if (r->comm >= 4) col_draw = 1;
        else if (!B13(r->tye)) {
          uint32_t adj = M14(r->tye - r->tyea);
          if (!B13(adj)) next = adj; else { col_draw = 1; next = M14(adj + r->tyei); }
          tyrs = 1;
        } else { col_draw = 1; next = M14(r->tye + r->tyei); }
        if (tyrs) r->offsy = mk(text_diry(r) ? r->offsy - ((r->w >> 3) & 0x3F) : r->offsy + ((r->w >> 3) & 0x3F), 14);
        r->tye = next;
        cyc += 1;
        s->stat[7]++;
        if (col_draw) st = r->comm == 0 ? CMDS_NSPR_CALCX : r->comm == 1 ? CMDS_SSPR_CALCX : CMDS_LINE_CALC;
        break;
      }
      case CMDS_NSPR_CALCX: {
        uint32_t nsx = M13(r->rvx - r->lvx);
        L->ax = M12(r->lvx); L->ay = M12(r->lvy); L->bx = M12(r->rvx); L->by = M12(r->rvy);
        L->dirx = 0; L->diry = 0; L->dir0 = 0;
        hss_en = 0;
        r->row_w = M12(abs13(nsx) + 1);
        st = CMDS_SSPR_CALCTX;
        break;
      }
      case CMDS_SSPR_CALCX: {
        uint32_t nsx = M13(r->rvx - r->lvx);
        line_ends(s, r, nsx, 0, 0);
        r->row_w = M12(abs13(nsx) + 1);
        st = CMDS_SSPR_CALCTX;
        break;
      }
      case CMDS_SSPR_CALCTX: {
        int hss_avant = hss_en;
        text_x_setup(r, r->row_w < r->w && r->hss);
        hss_en = (int)L->hss_en;
        if (line_over(r) && !r->pclp) { st = CMDS_LINE_NEXT; cyc += 8; s->stat[6]++; }
        else { fifo_setup(s, r, hss_avant); st = CMDS_PRE_DRAW; }
        break;
      }
      case CMDS_LINE_CALC: {
        uint32_t nsx = M13(r->rvx - r->lvx), nsy = M13(r->rvy - r->lvy);
        uint32_t asx = abs13(nsx), asy = abs13(nsy);
        int swap = line_ends(s, r, nsx, nsy, 1);
        uint32_t sxs = ((nsx >> 12) & 1) ^ (uint32_t)swap, sys = ((nsy >> 12) & 1) ^ (uint32_t)swap;
        if (asy > asx) {
          L->lei = M14(asx << 1); L->lea = M14(-(int32_t)(asy << 1)); L->le = M14((asy - (asy << 1)) - (asx << 1));
          L->line_s = 1;
          L->aaxi = sys ? (sxs ? 0xFFFu : 0u) : (sxs ? 0u : 1u);
          L->aayi = sys ? (sxs ? 1u : 0u) : (sxs ? 0u : 0xFFFu);
          r->row_w = M12(asy + 1);
        } else {
          L->lei = M14(asy << 1); L->lea = M14(-(int32_t)(asx << 1)); L->le = M14((asx - (asx << 1)) - (asy << 1));
          L->line_s = 0;
          L->aaxi = sxs ? (sys ? 0u : 1u) : (sys ? 0xFFFu : 0u);
          L->aayi = sxs ? (sys ? 0u : 1u) : (sys ? 0xFFFu : 0u);
          r->row_w = M12(asx + 1);
        }
        st = CMDS_LINE_CALCTX;
        break;
      }
      case CMDS_LINE_CALCTX: {
        int hss_avant = hss_en;
        text_x_setup(r, r->row_w <= ((r->w - 1) & 0x1FF) && r->hss && !(r->comm & 4));
        hss_en = (int)L->hss_en;
        if (line_over(r) && !r->pclp) { st = CMDS_LINE_NEXT; cyc += 8; s->stat[6]++; }
        else {
          if (!(r->comm & 4)) fifo_setup(s, r, hss_avant);
          else { L->spr_read = 0; L->tex_total = 0; }
          st = CMDS_PRE_DRAW;
        }
        break;
      }
      case CMDS_PRE_DRAW: {
        /* même calcul que le premier pas de tracé, gardé si TEXT_ERROR[12] est nul */
        if (!((L->te >> 12) & 1)) {
          uint32_t nte = 0;
          if (r->comm < 4) {
            if (!B13(L->te)) { uint32_t adj = M14(L->te - L->tea); nte = B13(adj) ? M14(adj + L->tei) : adj; }
            else nte = M14(L->te + L->tei);
          }
          L->te = nte;
        }
        st = CMDS_GRD_CALC_ROW;
        break;
      }
      case CMDS_GRD_CALC_ROW: {
        GFP st_g = grd_calc(gfp_to_rgb(&r->lg), gfp_to_rgb(&r->rg), r->row_w);
        const GFP* g0 = L->dir0 ? &r->rg : &r->lg;
        int i;
        for (i = 0; i < 3; i++) { L->g[i] = g0->v[i]; L->gs[i] = st_g.v[i]; L->gdir[i] = st_g.dir[i]; }
        L->etat = r->comm == 0 ? E_NSPR : r->comm == 1 ? E_SSPR : E_LINE;
        L->perime[0] = perime[0]; L->perime[1] = perime[1];
        DBG("ligne A(%d,%d) B(%d,%d) larg %u dir0 %u te %04x tei %x tea %x motifs %u\n", S12(L->ax), S12(L->ay), S12(L->bx),
            S12(L->by), r->row_w, L->dir0, L->te, L->tei, L->tea, L->tex_total);
        if (m->ligne) {
          /* marcheur seul : la mémoire de la file est estimée en supposant la ligne lue en
             entier (PROVISOIRE : une ligne arrêtée tôt par un code de fin ou la découpe en
             garde d'autres motifs ; seule une rangée de moins de deux motifs la relit) */
          m->ligne(m->ctx_ligne, c, L);
          fifo_fin(c, L, m, L->tex_total, perime);
        } else {
          long hf = 0;
          v1x_tracer_ligne(c, L, m, perime, NULL, NULL, &hf);
          s->hors_file += hf;
        }
        cyc += cout_ligne(r, L->spr_read != 0);
        {
          double rw = r->row_w, aa = 0, tx = L->spr_read ? L->tex_total : 0, f = pas_effectifs(L, r->pclp, r->row_w);
          double fe = fin_par_code(c, L, m);
          if (fe < f) f = fe;
          if (L->etat == E_LINE) {
            uint32_t dx = abs13(M13(r->rvx - r->lvx)), dy = abs13(M13(r->rvy - r->lvy));
            aa = dx < dy ? dx : dy;
          }
          rw *= f; aa *= f; tx *= f;
          s->stat[5]++; s->stat[8] += rw; s->stat[9] += aa; s->stat[10] += tx;
          s->stat[11] += (rw + aa) > 1.5 * tx ? (rw + aa) : 1.5 * tx;
          if ((c->pmod & 1) || (c->pmod & 0x8000)) s->stat[12] += rw + aa;
          if (tx > rw) s->stat[14] += tx - rw;
          if (L->spr_read) s->stat[15]++;
        }
        st = CMDS_LINE_NEXT;
        break;
      }
      case CMDS_LINE_NEXT: {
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
          if (r->cold == 0) goto fin;
          r->cold = M12(r->cold - 1);
          st = CMDS_ROW_DRAW;   /* (CMDS_ROW_CLIP d'abord si PCLP = 0 : un cycle, sans effet sur les points) */
        } else if (r->comm == 5 || r->comm == 7) {
          switch (r->poly_s) {
            case 0: r->lvx = r->bx; r->lvy = r->by; r->rvx = r->cx; r->rvy = r->cy;
                    r->lg = gfp_from_rgb(s->grd[1] & 0x7FFF); r->rg = gfp_from_rgb(s->grd[2] & 0x7FFF); break;
            case 1: r->lvx = r->cx; r->lvy = r->cy; r->rvx = r->dx_; r->rvy = r->dy_;
                    r->lg = gfp_from_rgb(s->grd[2] & 0x7FFF); r->rg = gfp_from_rgb(s->grd[3] & 0x7FFF); break;
            case 2: r->lvx = r->dx_; r->lvy = r->dy_; r->rvx = r->ax; r->rvy = r->ay;
                    r->lg = gfp_from_rgb(s->grd[3] & 0x7FFF); r->rg = gfp_from_rgb(s->grd[0] & 0x7FFF); break;
            default: goto fin;
          }
          r->poly_s = (r->poly_s + 1) & 3;
          st = CMDS_ROW_DRAW;
        } else goto fin;
        break;
      }
    }
  }
fin:
  s->hss_en = hss_en;
  s->fifo[0] = perime[0]; s->fifo[1] = perime[1];
  return cyc;
}

/* Coûts en cycles d'horloge du système par grandeur et par type de commande (COMM 0 à 7),
   calés par moindres carrés sur 15 000 commandes du VDP1 de MiSTer simulé (tests/vdp1/temps.py :
   écart médian par commande de 1 à 5 %, 90e centile de 8 à 22 %). Fixés, d'après l'étage d'écriture
   de MiSTer : un point écrit coûte 2 cycles pour les polygones et les lignes, un point lu puis écrit
   3 de plus pour les déformés, polygones et lignes (le calage libre les sous-estimait de 20 % sur
   les grandes figures : banc matériel, « D POLYGONES DEMI TRANSP »). PROVISOIRE : la simulation sert
   la VRAM et le tampon sans attente. Colonnes : commande, table de couleurs, Gouraud, lignes
   tracées, lignes sautées, pas de rangée, points, anticrénelage, motifs, points lus-écrits,
   motifs sautés. */
static const float v1x_couts[8][11] = {
  {144.098f, 48.737f, -12.421f, 14.184f, -4.589f, 9.595f, 1.616f, 0.000f, 1.616f, 1.698f, 0.000f},
  {141.585f, 48.828f, -12.498f, 24.022f, 4.022f, 1.011f, 2.359f, 0.000f, 0.704f, 1.972f, 1.982f},
  {141.029f, 37.277f, -13.281f, 31.140f, 4.009f, 1.014f, 1.795f, 1.713f, 0.478f, 3.000f, 1.925f},
  {142.056f, 50.002f, -13.672f, 28.779f, 4.042f, 0.989f, 1.852f, 2.006f, -0.144f, 3.000f, 2.923f},
  {96.446f, 0.000f, 14.209f, 16.771f, -5.888f, 10.883f, 2.000f, 0.888f, 0.000f, 3.000f, 0.000f},
  {6.059f, 0.000f, 13.411f, 22.320f, 1.917f, 18.178f, 2.000f, 1.726f, 0.000f, 3.000f, 0.000f},
  {44.835f, 0.000f, 12.989f, 33.122f, 11.713f, 0.000f, 2.000f, 1.375f, 0.000f, 3.000f, 0.000f},
  {6.093f, 0.000f, 13.654f, 22.568f, 1.804f, 18.279f, 2.000f, 1.633f, 0.000f, 3.000f, 0.000f},
};

void v1x_etat_init(V1xEtat* s) {
  memset(s, 0, sizeof(*s));
}

/* Lecture d'une commande (CMD_POS 0 à 15, VDP1.sv:2296 et suivantes) puis exécution. */
long v1x_commande(V1xEtat* s, const V1xMemoire* m, uint32_t adr) {
  uint32_t wa = (adr >> 1) & 0x3FFF0u, i;
  uint16_t w[16];
  R r;
  V1xCmd c;
  double avant[16];
  for (i = 0; i < 16; i++) w[i] = vram_w(m, wa + i);
  s->adr_commande = adr;
  memset(&r, 0, sizeof(r));
  r.comm = w[0] & 0xF;
  r.dir_cmd = (w[0] >> 4) & 3;
  r.srca = w[4];
  r.w = (((w[5] >> 8) & 0x3F) << 3) | (((w[5] >> 8) & 0x3F) == 0);
  r.h = (w[5] & 0xFF) | ((w[5] & 0xFF) == 0);
  r.cm = (w[2] >> 3) & 7;
  r.hss = (w[2] >> 12) & 1;
  r.pclp = (w[2] >> 11) & 1;
  switch (r.comm) {
    case 0: {
      uint32_t x = M13(w[6]), y = M13(w[7]);
      uint32_t tx = M13(x + r.w - 1), ty = M13(y + r.h - 1);
      r.ax = x; r.bx = tx; r.cx = tx; r.dx_ = x;
      r.ay = y; r.by = y; r.cy = ty; r.dy_ = ty;
      break;
    }
    case 1: {
      uint32_t zp = (w[0] >> 8) & 0xF, ax, ay, bx, by, cx, cy, dx, dy;
      ax = bx = cx = dx = M13(w[6]);
      ay = by = cy = dy = M13(w[7]);
      switch (zp & 3) {          /* CMD_POS 8 */
        case 1: bx = M13(ax + w[8]); cx = bx; break;
        case 2: { uint32_t a0 = ax; ax = M13(a0 - sdiv2(M13(w[8]))); bx = M13(a0 + sdiv2(M13(w[8] + 1))); cx = bx; dx = ax; break; }
        case 3: ax = M13(ax - w[8]); dx = ax; break;
        default: break;
      }
      switch ((zp >> 2) & 3) {   /* CMD_POS 9 */
        case 1: cy = M13(ay + w[9]); dy = cy; break;
        case 2: { uint32_t a0 = ay; ay = M13(a0 - sdiv2(M13(w[9]))); by = ay; cy = M13(a0 + sdiv2(M13(w[9] + 1))); dy = cy; break; }
        case 3: ay = M13(ay - w[9]); by = ay; break;
        default: break;
      }
      if ((zp & 3) == 0) { bx = M13(w[10]); cx = bx; }          /* CMD_POS A */
      if (((zp >> 2) & 3) == 0) { cy = M13(w[11]); dy = cy; }   /* CMD_POS B */
      r.ax = ax; r.ay = ay; r.bx = bx; r.by = by; r.cx = cx; r.cy = cy; r.dx_ = dx; r.dy_ = dy;
      break;
    }
    case 2: case 3: case 4: case 5: case 6: case 7:
      r.ax = M13(w[6]); r.ay = M13(w[7]); r.bx = M13(w[8]); r.by = M13(w[9]);
      r.cx = M13(w[10]); r.cy = M13(w[11]); r.dx_ = M13(w[12]); r.dy_ = M13(w[13]);
      break;
    case 8: case 0xB:   /* (durée des commandes sans tracé : 51 cycles chez MiSTer simulé) */
      s->ux1 = (int16_t)(w[6] & 0x3FF); s->uy1 = (int16_t)(w[7] & 0x3FF);
      s->ux2 = (int16_t)(w[10] & 0x3FF); s->uy2 = (int16_t)(w[11] & 0x3FF);
      s->stat[13]++;
      return 51;
    case 9:
      s->sx2 = (int16_t)(w[10] & 0x3FF); s->sy2 = (int16_t)(w[11] & 0x3FF);
      s->ux2 = s->sx2; s->uy2 = s->sy2;
      s->stat[13]++;
      return 51;
    case 0xA:
      s->locx = (int16_t)(w[6] & 0xFFF); s->locy = (int16_t)(w[7] & 0xFFF);
      s->stat[13]++;
      return 51;
    default:
      return 51;
  }
  /* tables lues au début de la commande */
  if (w[2] & 4) for (i = 0; i < 4; i++) s->grd[i] = vram_w(m, (((uint32_t)w[14]) << 2) + i);
  if (r.comm <= 3 && r.cm == 1) for (i = 0; i < 16; i++) s->clt[i] = vram_w(m, ((((uint32_t)w[3]) >> 2) << 4) + i);
  /* relevé avant les compteurs de la commande : sa part fixe (commande, table de couleurs, Gouraud)
     entre dans la durée comme celle des lignes et des points */
  memcpy(avant, s->stat, sizeof(avant));
  s->stat[0]++;
  if (r.comm <= 3) s->stat[1]++;
  if (r.comm <= 3 && r.cm == 1) s->stat[2]++;
  if (w[2] & 4) s->stat[3]++;
  if (r.comm <= 4) s->stat[4]++;
  c.comm = r.comm; c.pmod = w[2]; c.colr = w[3]; c.w = r.w;
  c.tvmr = s->tvmr; c.fbcr = s->fbcr;
  c.sx2 = (uint32_t)s->sx2 & 0x3FF; c.sy2 = (uint32_t)s->sy2 & 0x3FF;
  c.ux1 = (uint32_t)s->ux1 & 0x3FF; c.uy1 = (uint32_t)s->uy1 & 0x3FF;
  c.ux2 = (uint32_t)s->ux2 & 0x3FF; c.uy2 = (uint32_t)s->uy2 & 0x3FF;
  c.locx = (uint32_t)s->locx & 0xFFF; c.locy = (uint32_t)s->locy & 0xFFF;
  memcpy(c.clt, s->clt, sizeof(c.clt));
  {
    /* durée : grandeurs relevées par le marcheur pendant la commande, pondérées par les coûts
       calés sur le VDP1 de MiSTer simulé (tests/vdp1/temps.py) */
    static const int col[11] = {0, 2, 3, 5, 6, 7, 8, 9, 10, 12, 14};
    double d = 0;
    int k;
    if (trace(s, m, &c, &r) < 0) return -1;
    for (k = 0; k < 11; k++) d += v1x_couts[r.comm & 7][k] * (s->stat[col[k]] - avant[col[k]]);
    if (r.comm <= 4 && (w[2] & 4)) {
      /* Quadrilatère avec Gouraud : un tiers de la durée du polygone sans texture de même forme en plus.
         Sega (DevelopMental, avril 1996, DTS) a mesuré le temps de tracé de plusieurs centaines de
         polygones sans texture avec et sans Gouraud ; décisions de Francois (27 décembre 2026) : cette
         mesure prime sur MiSTer (7 cycles du VDP1 par figure), et le Gouraud coûte autant de cycles à
         tous les quadrilatères, sprites compris. PROVISOIRE : la note ne dit pas si le surcoût est par
         point, par ligne ou par figure ; il est pris en proportion de la durée du polygone, sans les
         lectures du tampon. À mesurer sur console (tests/vdp1/disques). Lignes et polylignes : MiSTer. */
      const float* p = v1x_couts[4];
      double lignes = s->stat[5] - avant[5], sautees = s->stat[6] - avant[6];
      double polygone = p[0] + p[3] * lignes + p[4] * sautees + p[5] * (lignes + sautees)
                      + p[6] * (s->stat[8] - avant[8]) + p[7] * (s->stat[9] - avant[9]);
      d += polygone / 3.0 - v1x_couts[r.comm][2];
    }
    return d < 16 ? 16 : (long)(d + 0.5);
  }
}

int v1x_liste(V1xEtat* s, const V1xMemoire* m, long max_commandes) {
  uint32_t adr = 0, ret = 0;
  int sub = 0;
  long n;
  for (n = 0; !max_commandes || n < max_commandes; n++) {
    uint16_t ctrl = vram_w(m, adr);
    uint32_t next = mk(adr + 0x10, 18);
    if (!((ctrl >> 14) & 1) && !(ctrl >> 15)) {
      if ((ctrl & 0xF) >= 0xC) return -1;   /* MiSTer relit la commande sans fin */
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
