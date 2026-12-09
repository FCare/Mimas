/* Colle entre le banc de test et l'interpréteur SH-2 de Kronos.

   On compile les deux fichiers de l'interpréteur tels quels (sh2int.c et sh2_opcodes.c) et
   on fournit ici tout ce qu'ils attendent du reste de l'émulateur : les deux contextes,
   les accès mémoire (renvoyés vers la mémoire plate du banc), et des fonctions vides pour
   le BIOS émulé, la sauvegarde et le débogueur. Le cache, les périphériques internes et la
   carte mémoire de la Saturn ne sont donc pas dans le périmètre du banc.

   L'interpréteur est exercé par sa vraie boucle (SH2Core->Exec), table du code décodé
   comprise : c'est le chemin que prennent les jeux. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sh2core.h"
#include "memory.h"
#include "bios.h"
#include "yabause.h"
#include "error.h"
#include "yui.h"
#include "sh2int_kronos.h"
#ifdef KRONOS_HAS_DYNAREC
#include "sh2dyn.h"
#endif

#include "dut.h"

SH2_struct *MSH2 = NULL;
SH2_struct *SSH2 = NULL;
SH2Interface_struct *SH2Core = NULL;
yabsys_struct yabsys;
/* Lus par l'avance rapide des boucles de la branche sh2-vitesse ; sans effet ailleurs. */
u32 lastHWRamBankCol = 0, lastLWRamBankCol = 0;

#ifdef KRONOS_HAS_DYNAREC
/* Le dynarec lit le code des zones compilables directement en mémoire : ici, par le banc. */
u8 *HighWram = NULL, *LowWram = NULL, *BiosRom = NULL;
static int glue_peek(u32 addr, u16 *op) { *op = tm_fetch(addr); return 1; }
/* Pas de RAM de la Saturn ici : la lecture directe du code natif n'est jamais prise. */
void SH2DynMemRefresh(void) { }
#endif

static int fetch_probe; /* compte les lectures pendant le repérage des zones de code */

/* Zones où l'émulateur lit sans effet de bord : BIOS, RAM basse, RAM haute. */
static int plain_ram(u32 addr) {
  const u32 a = addr & 0xDFFFFFFF; /* la zone 0x2... double la zone 0x0... */
  return (a < 0x00100000) || (a >= 0x00200000 && a < 0x00300000) || (a >= 0x06000000 && a < 0x08000000);
}

#ifdef KRONOS_HAS_MEMEFFECTS
#define READ_EFFECT(ctx, addr) do { if (!plain_ram(addr)) (ctx)->memEffects++; } while (0)
#define WRITE_EFFECT(ctx) do { (ctx)->memEffects++; } while (0)
#else
#define READ_EFFECT(ctx, addr) do { (void)plain_ram(addr); } while (0)
#define WRITE_EFFECT(ctx) do { } while (0)
#endif

u8 FASTCALL SH2MappedMemoryReadByte(SH2_struct *context, u32 addr) { READ_EFFECT(context, addr); return (u8)tm_read(addr, 1); }
u16 FASTCALL SH2MappedMemoryReadWord(SH2_struct *context, u32 addr) { fetch_probe++; READ_EFFECT(context, addr); return (u16)tm_read(addr, 2); }
u16 FASTCALL SH2MappedMemoryFetchWord(SH2_struct *context, u32 addr) { return SH2MappedMemoryReadWord(context, addr); }
/* Pas de cache du SH-2 dans le banc (cacheOn reste à 0). */
int SH2CacheHasLine(SH2_struct *c, u32 a) { (void)c; (void)a; return 0; }
int SH2CacheKeepLine(SH2_struct *c, u32 a) { (void)c; (void)a; return 0; }
int SH2CacheReadFast(SH2_struct *c, u32 a, int s, u32 *v) { (void)c; (void)a; (void)s; (void)v; return 0; }
void SH2CacheFetch(SH2_struct *c, u32 pc) { (void)c; (void)pc; }
/* Pas de SCU dans le banc : jamais de DMA en cours (SH2_DMA_STALL). */
u8 g_scu_dma_busy = 0;
u8 sh2MemKind[0x1000];
void SH2DmaStall(SH2_struct *c, int k) { (void)c; (void)k; }
u8 g_exact_mode = 0, g_exact_break = 0;   // mode exact de l'ordonnanceur (sh2core.c) : jamais dans le banc
void SH2ExactBreak(void) { g_exact_break = 1; }
u8 g_bus_arb = 0;                          // bus partagé (sh2core.c) : jamais dans le banc
void SH2BusClaim(SH2_struct *sh, u32 q) { (void)sh; (void)q; }
SH2_struct *g_ahead_cpu = NULL; u8 g_ahead_stop = 0;   // avance privée (sh2core.c) : jamais dans le banc
u32 g_ahead_chain;
void (*SH2AheadExecHook)(SH2_struct *, u32) = NULL;
void SH2UpdateBlockedState(SH2_struct *c) { c->isBlocked = 0; }
u32 FASTCALL SH2MappedMemoryReadLong(SH2_struct *context, u32 addr) { READ_EFFECT(context, addr); return tm_read(addr, 4); }

/* Comme la vraie mémoire, une écriture prévient l'interpréteur que du code a pu changer. */
void FASTCALL SH2MappedMemoryWriteByte(SH2_struct *context, u32 addr, u8 val) { WRITE_EFFECT(context); tm_write(addr, 1, val); SH2Core->WriteNotify(context, addr, 1); }
void FASTCALL SH2MappedMemoryWriteWord(SH2_struct *context, u32 addr, u16 val) { WRITE_EFFECT(context); tm_write(addr, 2, val); SH2Core->WriteNotify(context, addr, 2); }
void FASTCALL SH2MappedMemoryWriteLong(SH2_struct *context, u32 addr, u32 val) { WRITE_EFFECT(context); tm_write(addr, 4, val); SH2Core->WriteNotify(context, addr, 4); }
u32 FASTCALL DMAMappedMemoryReadLong(u32 addr) { return tm_read(addr, 4); }

/* Lecture d'un code d'instruction : distincte des lectures de données dans le journal. */
static u16 FASTCALL glue_fetch(SH2_struct *context, u32 addr) { (void)context; return tm_fetch(addr); }

int BackupHandled(SH2_struct *sh, u32 addr) { (void)sh; (void)addr; return 0; }
int FASTCALL BiosHandleFunc(SH2_struct *sh) { (void)sh; return 0; }
void BiosBUPSelectPartition(SH2_struct *c) { (void)c; }
void BiosBUPFormat(SH2_struct *c) { (void)c; }
void BiosBUPStatus(SH2_struct *c) { (void)c; }
void BiosBUPWrite(SH2_struct *c) { (void)c; }
void BiosBUPRead(SH2_struct *c) { (void)c; }
void BiosBUPDelete(SH2_struct *c) { (void)c; }
void BiosBUPDirectory(SH2_struct *c) { (void)c; }
void BiosBUPVerify(SH2_struct *c) { (void)c; }
void BiosBUPGetDate(SH2_struct *c) { (void)c; }
void BiosBUPSetDate(SH2_struct *c) { (void)c; }
void SH2ClearCodeBreakpoints(SH2_struct *c) { (void)c; }
void SH2ClearMemoryBreakpoints(SH2_struct *c) { (void)c; }
void SH2EvaluateInterrupt(SH2_struct *c) { (void)c; }
void SH2FrtReset(SH2_struct *c) { (void)c; }   // sh2int.c : sortie de veille profonde (sh2core.c)
void SH2HandleBackTrace(SH2_struct *c) { (void)c; }
void SH2HandleStepOverOut(SH2_struct *c) { (void)c; }
void SH2HandleTrackInfLoop(SH2_struct *c) { (void)c; }
void SH2SetExecSet(int debug) { (void)debug; }
void YabSetError(int type, const void *extra) { (void)type; (void)extra; }
void YabErrorMsg(const char *format, ...) { (void)format; }
void YuiMsg(const char *format, ...) { (void)format; }

void dut_init(void) {
  int i;
  MSH2 = calloc(1, sizeof(SH2_struct));
  SSH2 = calloc(1, sizeof(SH2_struct));
  SSH2->isslave = 1;
  memset(&yabsys, 0, sizeof(yabsys));
  SH2Core = &SH2KronosInterpreter;
#ifdef KRONOS_HAS_DYNAREC
  /* BANC_SH2=dynarec : le recompilateur. BANC_DYN_SEUIL=n : compile un bloc à sa n-ième
     visite, une fois ses instructions décodées par l'interpréteur, comme dans l'émulateur ;
     sans cette variable, tout est compilé à la première visite (mode banc), pour que
     chaque test passe par le code natif. */
  if (getenv("BANC_SH2") && !strcmp(getenv("BANC_SH2"), "dynarec")) {
    SH2Core = &SH2KronosDynarec;
    SH2DynPeekHook = glue_peek;
    if (getenv("BANC_DYN_SEUIL")) SH2DynThreshold = atoi(getenv("BANC_DYN_SEUIL"));
    else SH2DynForce = 1;
  }
#endif
  SH2Core->Init();
  /* Les zones où l'interpréteur accepte du code lisent par SH2MappedMemoryReadWord ; les
     autres rendent 0xFFFF sans lire. On repère les premières en regardant si la lecture a
     lieu, puis on y branche la lecture d'instruction du banc. */
  for (i = 0; i < 0x1000; i++) {
    fetch_probe = 0;
    (void)krfetchlist[i](MSH2, (u32)i << 20);
    if (fetch_probe) krfetchlist[i] = glue_fetch;
  }
}

const char *dut_name(void) { return SH2Core->Name; }

void dut_set(const Sh2RefRegs *g) {
  SH2_struct *c = MSH2;
  int i;
  for (i = 0; i < 16; i++) c->regs.R[i] = g->r[i];
  c->regs.SR.all = g->sr;
  c->regs.GBR = g->gbr;
  c->regs.VBR = g->vbr;
  c->regs.MACH = g->mach;
  c->regs.MACL = g->macl;
  c->regs.PR = g->pr;
  c->regs.PC = g->pc;
  c->cycles = 0;
  c->target_cycles = 0;
  c->multUntil = 0;   /* multiplieur au repos (SH2MultUse) : chaque test part d'un processeur sans calcul en cours */
  c->divcycles = 0;
  c->isDelayed = 0;
  c->doNotInterrupt = 0;
  c->isSleeping = 0;
  c->isBlocked = 0;
  c->cacheCE = 1;   /* bit CE : pas de coût de lecture d’instruction (de toute façon nul ici) */
  c->intPriority = 0;
  c->intVector = 0;
  c->interruptReturnAddress = 0;
  c->itTriggerCycles = 0;
  c->branchDepth = 0;
}

void dut_get(Sh2RefRegs *g) {
  const SH2_struct *c = MSH2;
  int i;
  for (i = 0; i < 16; i++) g->r[i] = c->regs.R[i];
  g->sr = c->regs.SR.all;
  g->gbr = c->regs.GBR;
  g->vbr = c->regs.VBR;
  g->mach = c->regs.MACH;
  g->macl = c->regs.MACL;
  g->pr = c->regs.PR;
  g->pc = c->regs.PC;
}

uint32_t dut_run(uint32_t cycles) {
  const u32 before = MSH2->cycles;
  SH2Core->Exec(MSH2, cycles);
  return MSH2->cycles - before;
}

void dut_invalidate(uint32_t addr, uint32_t len) { SH2Core->WriteNotify(MSH2, addr, len); }

int dut_sleeping(void) { return MSH2->isSleeping != 0; }
