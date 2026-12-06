/* Exécute un essai sur le DSP de la SCU de Kronos.

   scu.c est compilé tel quel ; on fournit ici ce qu'il attend du reste de l'émulateur. Les
   accès du DMA du DSP sont journalisés. Le programme est lancé par les ports, comme le
   fait le SH-2, et avancé d'une instruction par appel de ScuExec(2) : le DSP exécute une
   instruction tous les deux cycles du SH-2. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sh2core.h"
#include "memory.h"
#include "scu.h"
#include "yabause.h"
#include "instr.h"

SH2_struct *MSH2 = NULL, *SSH2 = NULL;
yabsys_struct yabsys;
extern scudspregs_struct *ScuDsp;
#ifndef KRONOS_DSP_NOUVEAU
void step_dsp_dma(scudspregs_struct *sc);
#endif
static SH2_struct faux_sh2;
static Journal jr;
static int irq_dsp;

u32 FASTCALL DMAMappedMemoryReadLong(u32 addr) { return j_lit(&jr, addr, 4); }
u16 FASTCALL DMAMappedMemoryReadWord(u32 addr) { return (u16)j_lit(&jr, addr, 2); }
void FASTCALL DMAMappedMemoryWriteLong(u32 addr, u32 val) { j_ecrit(&jr, addr, 4, val); }
void FASTCALL DMAMappedMemoryWriteWord(u32 addr, u16 val) { j_ecrit(&jr, addr, 2, val); }
void FASTCALL DMAMappedMemoryWriteByte(u32 addr, u8 val) { j_ecrit(&jr, addr, 1, val); }
void SH2IntcSetIrl(SH2_struct *sh, u8 irl, u8 vec) { (void)sh; (void)irl; if (vec == 0x45) irq_dsp = 1; }
void SH2WriteNotify(SH2_struct *sh, u32 a, u32 n) { (void)sh; (void)a; (void)n; }
void SH2SetCPUConcurrency(SH2_struct *sh, u8 m) { (void)sh; (void)m; }
u8 g_exact_mode = 0, g_exact_break = 0, g_bus_arb = 0;   // mode exact (sh2core.c) : jamais dans le banc
void SH2ExactBreak(void) { g_exact_break = 1; }
void SH2BusSetASR0(u32 asr0) { (void)asr0; }
void (*SH2CacheStateHook)(SH2_struct *) = NULL;
void SH2ClearCPUConcurrency(SH2_struct *sh, u8 m) { (void)sh; (void)m; }
void Vdp1SetDMAConcurrency(void) { }
void Vdp1ClearDMAConcurrency(void) { }
void MemStateWrite(void *p, size_t s, size_t n, void **st) { (void)p; (void)s; (void)n; (void)st; }
void MemStateRead(void *p, size_t s, size_t n, const void *st) { (void)p; (void)s; (void)n; (void)st; }
int MemStateWriteHeader(void **st, const char *nom, int v) { (void)st; (void)nom; (void)v; return 0; }
int MemStateFinishHeader(void **st, int o) { (void)st; (void)o; return 0; }

static s64 ext48(uint64_t v) { return (s64)(v << 16) >> 16; }

static void port(const EvPort *ev, ResI *r) {
  switch (ev->type) {
    case 0: r->statut_milieu = ScuReadLong(&faux_sh2, NULL, 0x80); break;
    case 1: ScuWriteLong(&faux_sh2, NULL, 0x80, 0); break;
    case 2: ScuWriteLong(&faux_sh2, NULL, 0x80, 0x2000000u); break;
    default: ScuWriteLong(&faux_sh2, NULL, 0x80, 0x4000000u); break;
  }
}

void kronos_executer(const Essai *e, ResI *r) {
  static int pret;
  const int max_instr = e->maxc * 4;   /* large : le DMA de Kronos n'a pas la durée de celui du banc */
  int n = 0, i, nev, suiv = 0;
  EvPort ev[4];
  if (!pret) { ScuInit(); MSH2 = SSH2 = &faux_sh2; pret = 1; }
  ScuReset(1);
  memset(r, 0, sizeof *r);
  memset(&jr, 0, sizeof jr); jr.e = e; jr.r = r;
  irq_dsp = 0;
  memcpy(ScuDsp->ProgramRam, e->depart.prog, sizeof ScuDsp->ProgramRam);
  memcpy(ScuDsp->MD, e->depart.md, sizeof ScuDsp->MD);
#ifdef KRONOS_DSP_NOUVEAU
  ScuDsp->AC.all = (s64)e->depart.r.ac; ScuDsp->P.all = (s64)e->depart.r.p;
  ScuDsp->fS = e->depart.r.s; ScuDsp->fZ = e->depart.r.z; ScuDsp->fC = e->depart.r.c; ScuDsp->fV = e->depart.r.v;
  ScuDsp->RA0B = (e->ra0 << 2) & 0x07FFFFFF; ScuDsp->WA0B = (e->wa0 << 2) & 0x07FFFFFF;
  ScuDspDecodeAll();
#else
  ScuDsp->AC.all = ext48(e->depart.r.ac); ScuDsp->P.all = ext48(e->depart.r.p);
#endif
  ScuDsp->RX = (s32)e->depart.r.rx; ScuDsp->RY = (s32)e->depart.r.ry;
  memcpy(ScuDsp->CT, e->depart.r.ct, 4);
  ScuDsp->TOP = e->depart.r.top; ScuDsp->LOP = e->depart.r.lop;
  ScuDsp->ProgControlPort.part.S = e->depart.r.s; ScuDsp->ProgControlPort.part.Z = e->depart.r.z;
  ScuDsp->ProgControlPort.part.C = e->depart.r.c; ScuDsp->ProgControlPort.part.V = e->depart.r.v;
  ScuDsp->RA0 = e->ra0; ScuDsp->WA0 = e->wa0;
  ScuWriteLong(&faux_sh2, NULL, 0x80, 0x8000u | e->depart.r.pc);
  ScuWriteLong(&faux_sh2, NULL, 0x80, e->pas_a_pas ? 0x20000u : 0x10000u);
  r->instr = -1;
  nev = evenements_port(e, ev);
  for (;;) {
#ifdef KRONOS_DSP_NOUVEAU
    /* Le premier cycle lit la première instruction (comme le matériel) : il ne compte pas. */
    const int faites = n - 1;
#else
    const int faites = n;
#endif
    int en_marche;
    while (suiv < nev && faites >= instr_avant(ev[suiv].cycle)) port(&ev[suiv++], r);
#ifdef KRONOS_DSP_NOUVEAU
    en_marche = ScuDsp->fEX || ScuDsp->fES;
#else
    en_marche = ScuDsp->ProgControlPort.part.EX;
#endif
    if (!en_marche) { if (r->instr < 0) r->instr = faites; if (suiv >= nev) break; }
    if (n >= max_instr) break;
    ScuExec(2);
    n++;
  }
  /* Le temps passe : un DMA encore en attente se termine. */
#ifdef KRONOS_DSP_NOUVEAU
  for (i = 0; i < 4096 && ScuDsp->fT0; i++) ScuExec(2);
  ScuDspSyncPublic();
  ScuDsp->PC--;      /* adresse de reprise : une instruction avant le pointeur de lecture */
#else
  for (i = 0; i < 8 && ScuDsp->ProgControlPort.part.T0; i++) step_dsp_dma(ScuDsp);
#endif
  r->ac = (uint64_t)ScuDsp->AC.all & 0xFFFFFFFFFFFFull; r->p = (uint64_t)ScuDsp->P.all & 0xFFFFFFFFFFFFull;
  r->rx = (u32)ScuDsp->RX; r->ry = (u32)ScuDsp->RY;
  for (i = 0; i < 4; i++) r->ct[i] = ScuDsp->CT[i] & 0x3F;
  r->pc = ScuDsp->PC; r->top = ScuDsp->TOP; r->lop = ScuDsp->LOP;
  r->s = ScuDsp->ProgControlPort.part.S; r->z = ScuDsp->ProgControlPort.part.Z;
  r->c = ScuDsp->ProgControlPort.part.C; r->v = ScuDsp->ProgControlPort.part.V;
  r->e = ScuDsp->ProgControlPort.part.E; r->ex = ScuDsp->ProgControlPort.part.EX;
  r->ra0 = ScuDsp->RA0; r->wa0 = ScuDsp->WA0;
  memcpy(r->md, ScuDsp->MD, sizeof r->md);
  memcpy(r->prog, ScuDsp->ProgramRam, sizeof r->prog);
#ifdef KRONOS_DSP_NOUVEAU
  ScuDsp->PC++;
  r->statut = ScuReadLong(&faux_sh2, NULL, 0x80);
  r->statut = (r->statut & ~0xFFu) | ((r->statut - 1) & 0xFF);
  if (r->statut_milieu) r->statut_milieu = (r->statut_milieu & ~0xFFu) | ((r->statut_milieu - 1) & 0xFF);
#else
  r->statut = ScuReadLong(&faux_sh2, NULL, 0x80);
#endif
}

/* Mesure de vitesse : une boucle de calcul typique (lecture de deux banques, multiplication,
   accumulation sur 48 bits, écriture en RAM, BTM), exécutée par tranches comme dans
   l'émulateur. Rend le nombre d'instructions demandées. */
long kronos_vitesse(long instructions) {
  static const u32 prog[] = {
    0x00000000u, 0xA80000FFu, 0x00001B03u, 0x1B4D4000u, 0x10003209u, 0xE0000000u, 0x28040000u, 0xD0000001u, 0x00000000u };
  static int pret;
  long faites = 0;
  unsigned i;
  if (!pret) { ScuInit(); MSH2 = SSH2 = &faux_sh2; pret = 1; }
  ScuReset(1);
  for (i = 0; i < 4 * 64; i++) ScuDsp->MD[i >> 6][i & 63] = 0x9E3779B9u * (i + 1);
  ScuWriteLong(&faux_sh2, NULL, 0x80, 0x8000u);
  for (i = 0; i < sizeof prog / sizeof prog[0]; i++) {
    u32 mot = prog[i];
    if (getenv("BANC_NOP") && i != 7) mot = 0;      /* boucle de NOP : coût fixe par instruction */
    ScuWriteLong(&faux_sh2, NULL, 0x84, mot);
  }
  ScuWriteLong(&faux_sh2, NULL, 0x80, 0x8000u);
  ScuWriteLong(&faux_sh2, NULL, 0x80, 0x10000u);
  { const char *t = getenv("BANC_TRANCHE"); const int tranche = t ? atoi(t) : 32;   /* 32 cycles SH-2 : la tranche de l'émulateur */
    while (faites < instructions) { ScuExec((u32)tranche); faites += tranche / 2; } }
  return faites;
}

unsigned long long kronos_vitesse_empreinte(void) {
  unsigned long long h = (unsigned long long)ScuDsp->AC.all * 31 + (unsigned long long)ScuDsp->P.all;
  int i;
  for (i = 0; i < 64; i++) h = h * 1099511628211ull + ScuDsp->MD[2][i];
  return h & 0xFFFFFFFFFFFFull;
}
