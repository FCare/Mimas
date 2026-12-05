/* Modèle de référence du DSP de la SCU. Voir dspref.h et LISEZMOI.md.

   Chaque registre prend sa nouvelle valeur à partir de l'état d'avant le front, comme une
   bascule : on lit dans m->r, on écrit dans n, on recopie à la fin. Quand deux règles
   écrivent le même registre au même front, la dernière écrite ici l'emporte ; l'ordre est
   celui du cœur MiSTer. */
#include "dspref.h"
#include <string.h>

#define M48 0xFFFFFFFFFFFFull
#define BIT(v, n) (((v) >> (n)) & 1u)

typedef struct {
  int alu;
  struct { int ramr, rams, muls, rxw, pw, cti; } x;
  struct { int ramr, rams, acs, ryw, acw, cti; } y;
  struct { int imms, immt, alus, ramr, rams, rxw, pw, ra0w, wa0w, lopw, topw, pcw, dmaw, ramw, ctw, cti, dcti; } d1;
  int jpcw;
  DspDma dma;
  struct { int btm, lps, end, ei; } ctl;
} Dec;

/* Condition des instructions conditionnelles (manuel 4.3, « Jump commands ») : bit 24 = sens,
   bits 22..19 = T0, C, S, Z. Sens 1 : vrai si l'un des drapeaux désignés est à 1. Sens 0 : vrai
   si tous les drapeaux désignés sont à 0. */
static int condition(uint32_t ic, const DspRegs *r) {
  const int t = BIT(ic, 22) & r->t0, c = BIT(ic, 21) & r->c, s = BIT(ic, 20) & r->s, z = BIT(ic, 19) & r->z;
  return BIT(ic, 24) ? (t | c | s | z) : !(t | c | s | z);
}

static void decode(uint32_t ic, int cond, Dec *d) {
  memset(d, 0, sizeof *d);
  switch (ic >> 28) {
    case 0: case 1: case 2: case 3: {          /* commandes d'opération */
      const unsigned xop = (ic >> 23) & 7, yop = (ic >> 17) & 7, dop = (ic >> 12) & 3;
      d->alu = ((ic >> 26) & 15) != 0;
      d->x.muls = !BIT(ic, 23); d->x.rxw = BIT(ic, 25); d->x.pw = BIT(ic, 24);
      d->x.rams = (ic >> 20) & 3;
      if (xop >= 3) { d->x.ramr = 1; d->x.cti = BIT(ic, 22) << d->x.rams; }
      d->y.acs = (ic >> 17) & 3; d->y.ryw = BIT(ic, 19); d->y.acw = d->y.acs != 0;
      d->y.rams = (ic >> 14) & 3;
      if (yop >= 3) { d->y.ramr = 1; d->y.cti = BIT(ic, 16) << d->y.rams; }
      d->d1.imms = dop == 1;
      d->d1.alus = dop == 3 && ((ic & 15) == 9 || (ic & 15) == 10);
      if (dop & 1) {
        const unsigned dst = (ic >> 8) & 15;
        switch (dst) {
          case 0: case 1: case 2: case 3: d->d1.ramw = 1 << dst; break;
          case 4: d->d1.rxw = 1; break;
          case 5: d->d1.pw = 1; break;
          case 6: d->d1.ra0w = 1; break;
          case 7: d->d1.wa0w = 1; break;
          case 10: d->d1.lopw = 1; break;
          case 11: d->d1.topw = 1; break;
          case 12: case 13: case 14: case 15: d->d1.ctw = 1 << (dst - 12); break;
          default: break;
        }
        if (dst < 4) d->d1.dcti = 1 << dst;
      }
      d->d1.ramr = dop == 3 && !BIT(ic, 3);
      d->d1.rams = ic & 3;
      if (dop == 3 && ((ic >> 2) & 3) == 1) d->d1.cti = 1 << (ic & 3);
      break;
    }
    case 8: case 9: case 10: case 11: {        /* chargement immédiat */
      const int actif = !BIT(ic, 25) || cond;
      const unsigned dst = (ic >> 26) & 15;
      d->d1.imms = 1; d->d1.immt = 2 | BIT(ic, 25);
      if (actif) switch (dst) {
        case 0: case 1: case 2: case 3: d->d1.ramw = 1 << dst; d->d1.cti = 1 << dst; break;
        case 4: d->d1.rxw = 1; break;
        case 5: d->d1.pw = 1; break;
        case 6: d->d1.ra0w = 1; break;
        case 7: d->d1.wa0w = 1; break;
        case 10: d->d1.lopw = 1; break;
        case 12: d->d1.pcw = 1; break;
        default: break;
      }
      break;
    }
    case 12: {                                 /* DMA */
      const unsigned ram = (ic >> 8) & 7;
      d->dma.st = 1; d->dma.dir = BIT(ic, 12);
      if (!d->dma.dir) { if (ram < 4) d->dma.ramw = 1 << ram; else if (ram == 4) d->dma.prgw = 1; }
      else if (ram < 4) d->dma.ramr = 1 << ram;
      d->dma.rams = ram & 3;
      d->dma.cntm = BIT(ic, 13); d->dma.cnts = ic & 3;
      if (BIT(ic, 13) && BIT(ic, 2)) d->dma.cti = 1 << (ic & 3);
      d->d1.dmaw = 1;
      break;
    }
    case 13: d->jpcw = !BIT(ic, 25) || cond; break;
    case 14: d->ctl.btm = !BIT(ic, 27); d->ctl.lps = BIT(ic, 27); break;
    case 15: d->ctl.end = 1; d->ctl.ei = BIT(ic, 27); break;
    default: break;                            /* 4 à 7 : aucun effet */
  }
}

static uint32_t immediat(uint32_t ic, int mode) {
  if (mode == 2) return (uint32_t)((int32_t)(ic << 7) >> 7);     /* 25 bits */
  if (mode == 3) return (uint32_t)((int32_t)(ic << 13) >> 13);   /* 19 bits */
  return (uint32_t)(int32_t)(int8_t)ic;                           /* 8 bits */
}

static uint64_t sext48(uint32_t v) { return (uint64_t)(int64_t)(int32_t)v & M48; }

/* ALU : résultat sur 48 bits et retenue. Les opérations sur 32 bits laissent les 16 bits hauts. */
static uint64_t alu(uint32_t ic, uint64_t ac, uint64_t p, int *c) {
  const uint32_t al = (uint32_t)ac, pl = (uint32_t)p;
  const uint64_t haut = ac & ~0xFFFFFFFFull;
  uint64_t t;
  *c = 0;
  switch ((ic >> 26) & 15) {
    case 1: return haut | (al & pl);
    case 2: return haut | (al | pl);
    case 3: return haut | (al ^ pl);
    case 4: t = (uint64_t)al + pl; *c = (int)(t >> 32) & 1; return haut | (uint32_t)t;
    case 5: t = (uint64_t)al - pl; *c = (int)(t >> 32) & 1; return haut | (uint32_t)t;
    case 6: t = ac + p; *c = (int)(t >> 48) & 1; return t & M48;
    case 8: *c = al & 1; return haut | (uint32_t)((int32_t)al >> 1);
    case 9: *c = al & 1; return haut | ((al >> 1) | (al << 31));
    case 10: *c = al >> 31; return haut | (uint32_t)(al << 1);
    case 11: *c = al >> 31; return haut | ((al << 1) | (al >> 31));
    case 15: *c = (al >> 24) & 1; return haut | ((al << 8) | (al >> 24));
    default: return ac;
  }
}

void dspref_reset(DspRef *m) {
  const uint8_t vieux = m->r.dma_end_old;
  memset(&m->r, 0, sizeof m->r);
  m->r.dma_end_old = vieux;
}

static int run_de(const DspRegs *r) { return (r->ex || r->es) && !r->ep && !r->paused; }
static uint32_t ramq(const DspRef *m, int i) {
  const DspRegs *r = &m->r;
  return m->md[i][(run_de(r) || r->t0) ? r->ct[i] : (r->data_trans_addr & 63)];
}

static uint32_t d1bus_de(const DspRef *m, const Dec *d, uint64_t alu_q) {
  if (d->d1.imms) return immediat(m->r.ic, d->d1.immt);
  if (d->d1.alus) return (d->d1.rams & 1) ? (uint32_t)alu_q : (uint32_t)(alu_q >> 16);
  if (d->d1.ramr) return ramq(m, d->d1.rams);
  return 0xFFFFFFFFu;
}

void dspref_sorties(const DspRef *m, const DspIn *in, DspOut *out) {
  const DspRegs *r = &m->r;
  Dec d; int c;
  const int run = run_de(r);
  decode(r->ic, condition(r->ic, r), &d);
  out->dma_req = r->dma_req;
  out->dma_we = r->dmai.dir;
  out->dma_run = r->t0;
  out->dma_last = (uint8_t)(r->tn0 - 1) == 0;
  out->dma_do = ramq(m, r->dmai.rams);
  out->dso = d.dma.st ? r->ic : d1bus_de(m, &d, alu(r->ic, r->ac, r->p, &c));
  out->ra0w = d.d1.ra0w && run && in->ce;
  out->wa0w = d.d1.wa0w && run && in->ce;
  out->dmaw = d.dma.st && run && in->ce;
  out->irq = r->e;
}

void dspref_r(DspRef *m, const DspIn *in) {
  const DspRegs *r = &m->r;
  DspRegs n = *r;
  Dec d; int alu_c, i;
  const int run = run_de(r);
  const int ce = in->ce;
  const int dma_en = r->t0 && in->dma_ack;
  const int le_ecrit = in->we && in->a == 0 && BIT(in->di, 15);
  const uint32_t di = in->we ? in->di : r->di_tenu;
  uint32_t q[4];
  const uint32_t prg_q = m->prog[r->pc];
  uint64_t alu_q;
  uint32_t d1bus, xbus, ybus;

  decode(r->ic, condition(r->ic, r), &d);
  for (i = 0; i < 4; i++) q[i] = ramq(m, i);
  alu_q = alu(r->ic, r->ac, r->p, &alu_c);
  d1bus = d1bus_de(m, &d, alu_q);
  xbus = q[d.x.rams]; ybus = q[d.y.rams];
  if (in->we) n.di_tenu = in->di;

  /* instruction en cours */
  if (ce) {
    if (run) n.ic = prg_q;
    if (r->dmai.prgw && d.d1.pcw && r->t0) n.ic = 0;
  }
  if (le_ecrit && !r->ex) n.ic = 0;

  /* drapeaux */
  if (run && ce && d.alu) {
    const int s31 = BIT(alu_q, 31), s47 = BIT(alu_q, 47);
    const int zl = (uint32_t)alu_q == 0, zh = (alu_q >> 32) == 0;
    const int a31 = BIT(r->ac, 31), p31 = BIT(r->p, 31), a47 = BIT(r->ac, 47), p47 = BIT(r->p, 47);
    switch ((r->ic >> 26) & 15) {
      case 1: case 2: case 3: case 8: case 9: case 10: case 11: case 15:
        n.s = s31; n.z = zl; n.c = alu_c; break;
      case 4: n.s = s31; n.z = zl; n.c = alu_c; n.v |= (!(a31 ^ p31)) & (a31 ^ s31); break;
      case 5: n.s = s31; n.z = zl; n.c = alu_c; n.v |= (a31 ^ p31) & (a31 ^ s31); break;
      case 6: n.s = s47; n.z = zl & zh; n.c = alu_c; n.v |= (!(a47 ^ p47)) & (a47 ^ s47); break;
      default: break;
    }
  }

  /* RX, RY, AC, P */
  if (run && ce) {
    if (d.x.rxw) n.rx = xbus; else if (d.d1.rxw) n.rx = d1bus;
    if (d.y.ryw) n.ry = ybus;
    switch (d.y.acs) {
      case 1: n.ac = 0; break;
      case 2: n.ac = alu_q; break;
      case 3: n.ac = sext48(ybus); break;
      default: break;
    }
    if (d.x.pw) n.p = d.x.muls ? (uint64_t)((int64_t)(int32_t)r->rx * (int32_t)r->ry) & M48 : sext48(xbus);
    else if (d.d1.pw) n.p = sext48(d1bus);
  }

  /* pointeurs CT0 à CT3 */
  {
    const int conflit_rx = d.d1.rxw && d.x.rxw;
    for (i = 0; i < 4; i++) {
      const int b = 1 << i;
      if (run && ce) {
        const int lu = (d.x.ramr && d.x.rams == i) || (d.y.ramr && d.y.rams == i) || (d.d1.ramr && d.d1.rams == i);
        if ((d.x.cti & b) || (d.y.cti & b) ||
            ((d.d1.cti & b) && !(d.d1.dcti & b) && !conflit_rx) ||
            ((d.d1.dcti & b) && !lu && !conflit_rx) ||
            (d.dma.cti & b))
          n.ct[i] = (r->ct[i] + 1) & 63;
        if (d.d1.ctw & b) n.ct[i] = d1bus & 63;
      }
      if (dma_en && ((r->dmai.ramw | r->dmai.ramr) & b)) n.ct[i] = (r->ct[i] + 1) & 63;
    }
  }

  /* PC, LOP, TOP */
  if (run && ce) {
    n.pc = r->pc + 1;
    if (d.ctl.lps) {
      if (r->lop) { n.lps_exe = 1; n.pc = r->pc; }
      n.lop = (r->lop - 1) & 0xFFF;
    } else if (r->lps_exe) {
      if (r->lop) n.pc = r->pc; else n.lps_exe = 0;
      n.lop = (r->lop - 1) & 0xFFF;
    }
    if (d.ctl.btm) {
      if (r->lop) n.pc = r->top;
      n.lop = (r->lop - 1) & 0xFFF;
    }
    if (d.d1.lopw) n.lop = d1bus & 0xFFF;
    if (d.d1.pcw) { n.pc = (uint8_t)d1bus; n.top = r->pc; }
    if (d.jpcw) n.pc = (uint8_t)r->ic;
    if (d.d1.topw) n.top = (uint8_t)d1bus;
  }
  if (ce && r->dma_end_pend && r->dmai.prgw) n.pc = r->top;
  if (dma_en && r->dmai.prgw) n.pc = r->pc + 1;
  if (!r->ex) {
    if (r->prg_trans_we) n.pc = r->pc + 1;
    if (le_ecrit) n.pc = (uint8_t)in->di;
  }

  /* DMA */
  if (ce) {
    if (run) {
      if (d.dma.st && !r->t0) {
        n.t0 = 1;
        n.tn0 = d.dma.cntm ? (uint8_t)q[d.dma.cnts] : (uint8_t)r->ic;
        n.dmai = d.dma;
        n.dma_req = 1;
      }
      if (r->dmai.prgw && d.d1.pcw && r->t0) n.paused = 1;
    }
    n.dma_end_pend = 0;
    if (r->dma_end_pend) { n.t0 = 0; n.paused = 0; memset(&n.dmai, 0, sizeof n.dmai); }
  }
  if (!r->ex && le_ecrit) { n.t0 = 0; n.paused = 0; memset(&n.dmai, 0, sizeof n.dmai); }
  if (dma_en) {
    n.tn0 = r->tn0 - 1;
    n.dma_req = n.tn0 != 0;
  }

  /* ports */
  n.prg_trans_we = 0;
  n.data_trans_we = 0;
  if (r->data_trans_we) n.data_trans_addr = r->data_trans_addr + 1;
  if (in->we) switch (in->a) {
    case 0:
      if (BIT(in->di, 25)) { if (!r->ep) n.ep = 1; }
      else if (BIT(in->di, 26)) { if (r->ep) n.ep = 0; }
      else {
        if (!r->ex && BIT(in->di, 16)) n.ex = 1;
        else if (r->ex && !BIT(in->di, 16)) n.ex = 0;
        if (!r->ex && BIT(in->di, 17)) n.es = 1;
      }
      if (BIT(in->di, 15)) n.le = 1;
      break;
    case 1: n.prg_trans_we = 1; break;
    case 2: n.data_trans_addr = (uint8_t)in->di; break;
    default: n.data_trans_we = 1; break;
  }
  n.data_trans_re = 0;
  if (r->data_trans_re) n.data_trans_addr = r->data_trans_addr + 1;
  if (run && ce) {
    if (r->es) n.es = 0;
    if (d.ctl.end) { n.ex = 0; if (d.ctl.ei) n.e = 1; }
  }

  /* écritures en RAM de données et de programme, aux adresses d'avant le front */
  for (i = 0; i < 4; i++) {
    const int b = 1 << i;
    const int adr = (run || r->t0) ? r->ct[i] : (r->data_trans_addr & 63);
    if (r->t0 && (r->dmai.ramw & b)) { if (dma_en) m->md[i][adr] = in->dma_di; }
    else if (run) { if ((d.d1.ramw & b) && ce) m->md[i][adr] = d1bus; }
    else if (r->data_trans_we && (r->data_trans_addr >> 6) == i) m->md[i][adr] = di;
  }
  if (r->t0) { if (r->dmai.prgw && dma_en) m->prog[r->pc] = in->dma_di; }
  else if (!run && r->prg_trans_we) m->prog[r->pc] = di;

  m->r = n;
}

uint32_t dspref_f(DspRef *m, const DspIn *in) {
  const DspRegs *r = &m->r;
  DspRegs n = *r;
  Dec d;
  uint32_t lu = 0;
  decode(r->ic, condition(r->ic, r), &d);

  n.dma_end_old = in->dma_end;
  if (!in->dma_end && r->dma_end_old) n.dma_end_pend = 1;
  /* Le programme touche à la banque ou aux adresses d'un DMA en cours : il attend la fin. */
  {
    const int k = r->dmai.rams, b = 1 << k;
    if ((d.x.ramr && d.x.rams == k) || (d.y.ramr && d.y.rams == k) || (d.d1.ramr && d.d1.rams == k) ||
        (d.d1.ramw & b) || (d.d1.ctw & b) || (d.x.cti & b) || (d.y.cti & b) || (d.d1.cti & b) ||
        d.dma.st || d.d1.ra0w || d.d1.wa0w)
      n.paused = r->t0;
  }
  n.data_trans_re = 0;
  if (r->data_trans_re) n.data_trans_addr = r->data_trans_addr + 1;
  if (in->re) {
    if (in->ra == 0) {
      lu = (uint32_t)r->t0 << 23 | (uint32_t)r->s << 22 | (uint32_t)r->z << 21 | (uint32_t)r->c << 20 |
           (uint32_t)r->v << 19 | (uint32_t)r->e << 18 | (uint32_t)(r->ex && !r->ep) << 16 | r->pc;
      n.e = 0; n.v = 0;
    } else if (in->ra == 3) {
      lu = (!r->ex || r->ep) ? ramq(m, r->data_trans_addr >> 6) : 0xFFFFFFFFu;
      n.data_trans_re = 1;
    }
  }
  m->r = n;
  return lu;
}
