/* Essais du DSP de la SCU : description d'un essai, tirage, pilote commun.

   Le pilote parle à un « dispositif » abstrait (le modèle de référence ou le DSP du cœur
   MiSTer simulé par Verilator) : il charge l'état de départ, lance le programme par les
   ports comme le ferait le SH-2, répond aux demandes de DMA à la place de la SCU et relève
   l'état à chaque cycle. Les deux dispositifs doivent passer par les mêmes états aux mêmes
   cycles. */
#ifndef ESSAI_H
#define ESSAI_H
#include <stdint.h>
#include <string.h>
#include "dspref.h"

#define I_END 0xF0000000u
#define I_ENDI 0xF8000000u

typedef struct {
  DspRef depart;        /* prog, md et registres ac p rx ry ct top lop s z c v ; pc = adresse de départ */
  int latence;          /* fronts descendants entre une demande de DMA et sa réponse */
  int fin;              /* cycles entre le dernier mot d'un DMA et la fin du transfert */
  int maxc;             /* cycles SH-2 au plus */
  int lecture_a;        /* cycle où le SH-2 lit le port d'état (-1 : jamais avant la fin) */
  int arret_a;          /* cycle où le SH-2 arrête le programme (-1 : jamais) */
  int pause_a, reprise_a; /* cycles de mise en pause et de reprise (-1 : jamais) */
  int pas_a_pas;        /* lancer par ES (un pas) au lieu de EX */
  uint32_t graine_bus;
  uint32_t ra0, wa0;    /* adresses de DMA de départ (registres RA0 et WA0, en mots de 4 octets) */
} Essai;

#define NEV 48
typedef struct {
  DspRef fin;
  uint32_t statut, statut_milieu;
  int cycles;           /* cycle SH-2 où EX et T0 sont retombés (-1 : jamais) */
  int cycle_ex;         /* cycle SH-2 où EX est retombé (-1 : jamais) */
  int nmots, ndma;      /* mots échangés avec les bus, DMA lancés */
  int prg_libre;        /* chargements de programme non suivis d'un MVI vers PC : les mots sont rangés
                           pendant que le programme tourne, là où PC se trouve */
  uint64_t hdonnees;    /* empreinte des mots échangés (même formule que instr.h) */
  uint64_t trace;       /* empreinte des états successifs */
  int nev;
  struct { uint8_t type; uint32_t v; } ev[NEV];   /* 1 RA0, 2 WA0, 3 DMA lancé, 4 mot écrit, 5 mot lu */
  uint64_t hev;
} Resultat;

typedef struct {
  void *ctx;
  void (*reset)(void *);
  void (*charger)(void *, const DspRef *);
  void (*relever)(void *, DspRef *, int avec_ram);
  void (*sorties)(void *, const DspIn *, DspOut *);
  void (*r)(void *, const DspIn *);
  uint32_t (*f)(void *, const DspIn *);
} Dispositif;

static inline uint64_t mel(uint64_t h, uint64_t v) {
  h ^= v + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2);
  h *= 0xBF58476D1CE4E5B9ull;
  return h ^ (h >> 29);
}
static inline uint64_t alea(uint64_t *g) {
  uint64_t z = (*g += 0x9E3779B97F4A7C15ull);
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
  return z ^ (z >> 31);
}
static inline uint32_t mot_bus(uint32_t graine, int n) { return (uint32_t)mel(graine, (uint64_t)n + 1); }

static inline uint64_t empreinte_regs(const DspRegs *r) {
  uint64_t h = 0;
  h = mel(h, r->ac); h = mel(h, r->p); h = mel(h, r->rx); h = mel(h, r->ry);
  h = mel(h, r->ct[0] | r->ct[1] << 8 | r->ct[2] << 16 | (uint32_t)r->ct[3] << 24);
  h = mel(h, r->pc | r->top << 8 | (uint32_t)r->lop << 16);
  h = mel(h, r->ic);
  h = mel(h, r->s | r->z << 1 | r->c << 2 | r->v << 3 | r->e << 4 | r->ex << 5 | r->ep << 6 | r->es << 7 |
             r->t0 << 8 | r->paused << 9 | r->lps_exe << 10 | r->dma_req << 11 | (uint32_t)r->tn0 << 16);
  return h;
}

static inline void evenement(Resultat *res, int type, uint32_t v) {
  if (res->nev < NEV) { res->ev[res->nev].type = (uint8_t)type; res->ev[res->nev].v = v; }
  res->nev++;
  res->hev = mel(res->hev, ((uint64_t)type << 32) | v);
  if (type == 3) res->ndma++;
  if (type == 4 || type == 5) { res->hdonnees = mel(res->hdonnees, ((uint64_t)(type == 4 ? 2 : 1) << 32) | v); res->nmots++; }
}

static inline void executer(const Dispositif *d, const Essai *e, Resultat *res) {
  DspIn in; DspOut out; DspRef etat;
  int ack = 0, fin = 0, att = 0, att_fin = 0, lus = 0, calme = 0, cyc, charge_prg;
  int dernier = e->lecture_a;   /* dernier événement de port : le pilote ne s'arrête pas avant */
  uint32_t dma_di = 0;
  memset(res, 0, sizeof *res);
  res->cycles = -1; res->cycle_ex = -1;
  if (e->arret_a > dernier) dernier = e->arret_a;
  if (e->pause_a > dernier) dernier = e->pause_a;
  if (e->reprise_a > dernier) dernier = e->reprise_a;
  d->reset(d->ctx);
  d->charger(d->ctx, &e->depart);
  for (cyc = 0; cyc < e->maxc; cyc++) {
    memset(&in, 0, sizeof in);
    in.ce = cyc & 1;
    in.dma_ack = ack; in.dma_end = fin; in.dma_di = dma_di;
    if (cyc == 0) { in.we = 1; in.a = 0; in.di = 0x8000u | e->depart.r.pc; }
    else if (cyc == 2) { in.we = 1; in.a = 0; in.di = e->pas_a_pas ? 0x20000u : 0x10000u; }
    else if (cyc == e->arret_a) { in.we = 1; in.a = 0; in.di = 0; }
    else if (cyc == e->pause_a) { in.we = 1; in.a = 0; in.di = 0x2000000u; }
    else if (cyc == e->reprise_a) { in.we = 1; in.a = 0; in.di = 0x4000000u; }
    d->sorties(d->ctx, &in, &out);
    if (out.ra0w) evenement(res, 1, out.dso);
    if (out.wa0w) evenement(res, 2, out.dso);
    if (out.dmaw) evenement(res, 3, out.dso);
    charge_prg = out.dmaw && !(out.dso & 0x1000u) && ((out.dso >> 8) & 7) == 4;
    d->r(d->ctx, &in);
    /* front descendant : la « SCU » du banc sert le DMA */
    ack = 0;
    if (fin && --att_fin <= 0) fin = 0;
    memset(&in, 0, sizeof in);
    in.dma_ack = ack; in.dma_end = fin; in.dma_di = dma_di;
    if (cyc == e->lecture_a) { in.re = 1; in.ra = 0; }
    d->sorties(d->ctx, &in, &out);
    {
      const int sert = out.dma_req && !fin && att >= e->latence;
      const uint32_t lu = d->f(d->ctx, &in);
      if (cyc == e->lecture_a) res->statut_milieu = lu;
      if (out.dma_req && !fin) {
        if (sert) {
          if (out.dma_we) evenement(res, 4, out.dma_do);
          else { dma_di = mot_bus(e->graine_bus, lus++); evenement(res, 5, dma_di); }
          ack = 1; att = 0;
          if (out.dma_last) { fin = 1; att_fin = e->fin + 2; }
        } else att++;
      }
    }
    d->relever(d->ctx, &etat, 0);
    res->trace = mel(res->trace, empreinte_regs(&etat.r));
    if (charge_prg && (etat.r.ic & 0xFC000000u) != 0xB0000000u) res->prg_libre++;
    /* Instruction conditionnelle sur T0 après un DMA : son effet dépend de la durée du transfert. */
    if (res->ndma && (etat.r.ic & 0x02400000u) == 0x02400000u && ((etat.r.ic >> 30) == 2 || (etat.r.ic >> 28) == 13)) res->prg_libre++;
    if (cyc > 3 && !etat.r.ex && !etat.r.es && res->cycle_ex < 0) res->cycle_ex = cyc;
    if (cyc > 3 && !etat.r.ex && !etat.r.es && !etat.r.t0 && !fin && !ack) {
      if (res->cycles < 0) res->cycles = cyc;
      if (++calme >= 4 && cyc > dernier) break;
    } else calme = 0;
  }
  d->relever(d->ctx, &res->fin, 1);
  memset(&in, 0, sizeof in);
  in.re = 1; in.ra = 0;
  res->statut = d->f(d->ctx, &in);
}

/* Compare deux résultats ; rend 0 s'ils sont identiques, sinon écrit ce qui diffère. */
#include <stdio.h>
static inline int comparer(const Resultat *a, const Resultat *b, char *quoi, size_t n) {
  const DspRegs *x = &a->fin.r, *y = &b->fin.r;
  size_t k = 0; int i, j;
  quoi[0] = 0;
#define DIFF(nom, va, vb) do { if ((va) != (vb) && k + 48 < n) k += (size_t)snprintf(quoi + k, n - k, " %s %llX/%llX", nom, (unsigned long long)(va), (unsigned long long)(vb)); } while (0)
  DIFF("AC", x->ac, y->ac); DIFF("P", x->p, y->p); DIFF("RX", x->rx, y->rx); DIFF("RY", x->ry, y->ry);
  DIFF("CT0", x->ct[0], y->ct[0]); DIFF("CT1", x->ct[1], y->ct[1]); DIFF("CT2", x->ct[2], y->ct[2]); DIFF("CT3", x->ct[3], y->ct[3]);
  DIFF("PC", x->pc, y->pc); DIFF("TOP", x->top, y->top); DIFF("LOP", x->lop, y->lop); DIFF("IC", x->ic, y->ic);
  DIFF("S", x->s, y->s); DIFF("Z", x->z, y->z); DIFF("C", x->c, y->c); DIFF("V", x->v, y->v); DIFF("E", x->e, y->e);
  DIFF("EX", x->ex, y->ex); DIFF("EP", x->ep, y->ep); DIFF("T0", x->t0, y->t0); DIFF("PAUSE", x->paused, y->paused);
  DIFF("LPS", x->lps_exe, y->lps_exe); DIFF("TN0", x->tn0, y->tn0);
  DIFF("statut", a->statut, b->statut); DIFF("statut_milieu", a->statut_milieu, b->statut_milieu);
  DIFF("cycles", a->cycles, b->cycles);
  for (i = 0; i < 4; i++) for (j = 0; j < 64; j++) if (a->fin.md[i][j] != b->fin.md[i][j]) {
    if (k + 48 < n) k += (size_t)snprintf(quoi + k, n - k, " MD%d[%d] %X/%X", i, j, a->fin.md[i][j], b->fin.md[i][j]);
    goto fin_md;
  }
fin_md:
  for (i = 0; i < 256; i++) if (a->fin.prog[i] != b->fin.prog[i]) {
    if (k + 48 < n) k += (size_t)snprintf(quoi + k, n - k, " PRG[%02X] %X/%X", i, a->fin.prog[i], b->fin.prog[i]);
    break;
  }
  if (a->nev != b->nev || a->hev != b->hev) {
    for (i = 0; i < NEV && i < a->nev && i < b->nev; i++) if (a->ev[i].type != b->ev[i].type || a->ev[i].v != b->ev[i].v) break;
    if (k + 64 < n) k += (size_t)snprintf(quoi + k, n - k, " evenements(%d/%d, n°%d)", a->nev, b->nev, i);
  }
  if (!k && a->trace != b->trace) k += (size_t)snprintf(quoi + k, n - k, " etats intermediaires");
#undef DIFF
  return k != 0;
}

/* Dispositif « modèle de référence ». */
static void ref_reset(void *c) { dspref_reset((DspRef *)c); }
static void ref_charger(void *c, const DspRef *e) {
  DspRef *m = (DspRef *)c;
  memcpy(m->prog, e->prog, sizeof m->prog); memcpy(m->md, e->md, sizeof m->md);
  m->r.ac = e->r.ac; m->r.p = e->r.p; m->r.rx = e->r.rx; m->r.ry = e->r.ry;
  memcpy(m->r.ct, e->r.ct, 4); m->r.top = e->r.top; m->r.lop = e->r.lop;
  m->r.s = e->r.s; m->r.z = e->r.z; m->r.c = e->r.c; m->r.v = e->r.v;
}
static void ref_relever(void *c, DspRef *e, int avec_ram) {
  const DspRef *m = (const DspRef *)c;
  if (avec_ram) *e = *m; else e->r = m->r;
}
static void ref_sorties(void *c, const DspIn *in, DspOut *out) { dspref_sorties((const DspRef *)c, in, out); }
static void ref_r(void *c, const DspIn *in) { dspref_r((DspRef *)c, in); }
static uint32_t ref_f(void *c, const DspIn *in) { return dspref_f((DspRef *)c, in); }
static inline Dispositif dispositif_ref(DspRef *m) {
  Dispositif d = { m, ref_reset, ref_charger, ref_relever, ref_sorties, ref_r, ref_f };
  return d;
}

#endif
