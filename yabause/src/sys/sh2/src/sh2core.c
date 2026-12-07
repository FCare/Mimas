/*  Copyright 2003-2005 Guillaume Duhamel
    Copyright 2004-2005, 2013 Theo Berkau

    This file is part of Yabause.

    Yabause is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    Yabause is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with Yabause; if not, write to the Free Software
    Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301  USA
*/

/*! \file sh2core.c
    \brief SH2 shared emulation functions.
*/

#include <stdlib.h>
#include "savestate.h"
#include "sh2core.h"
#include "debug.h"
#include "memory.h"
#include "yabause.h"
#include <scu.h>
#include <error.h>

SH2_struct *SSH2=NULL;
SH2_struct *MSH2=NULL;
SH2Interface_struct *SH2Core=NULL;
extern SH2Interface_struct *SH2CoreList[];

void OnchipReset(SH2_struct *context);
static void FRTExec(SH2_struct *context);
static void WDTExec(SH2_struct *context);
u8 SCIReceiveByte(void);
void SCITransmitByte(u8);


void enableCache(SH2_struct *ctx);
void disableCache(SH2_struct *ctx);
void InvalidateCache(SH2_struct *ctx);

static void (*SH2BlockableExec)(SH2_struct *context, u32 cycles);
static void (*SH2StandardExec)(SH2_struct *context, u32 cycles);

#define CACHE_LOG

void DMATransferCycles(SH2_struct *context, Dmac * dmac, int cycles);
int DMAProc(SH2_struct *context, int cycles );

//////////////////////////////////////////////////////////////////////////////

SH2_struct *g_ahead_cpu = NULL;
u8 g_ahead_stop = 0;
u32 g_ahead_chain = 0;
int (*SH2AheadHook)(SH2_struct *target, int what, u32 lim, u8 irl, u8 vec) = NULL;
void (*SH2AheadExecHook)(SH2_struct *sh, u32 cycles) = NULL;
void SH2IntcSetIrlNow(SH2_struct *sh, u8 irl, u8 d)
{
  if (sh->intc.irl != irl) {
    sh->intc.d = d;
    sh->intc.irl = irl;
    SH2EvaluateInterrupt(sh);
  }
}
void SH2IntcSetIrl(SH2_struct *sh, u8 irl, u8 d)
{
  /* avance privée : niveau rendu visible à partir du pas de la SCU suivant (ScuNow() + 1) */
  if (sh->intc.irl != irl && SH2AheadHook && SH2AheadHook(sh, 1, ScuNow() + 1, irl, d)) return;
  if (sh->intc.irl != irl) {
    sh->intc.d = d;
    sh->intc.irl = irl;
    SH2EvaluateInterrupt(sh);
  }
}
void SH2IntcSetNmi(SH2_struct *sh)
{
  sh->intc.nmi = 0x1;
  SH2EvaluateInterrupt(sh);
}

static void SH2RtcSync(SH2_struct *context);
void SH2EvaluateInterrupt(SH2_struct *sh) {
  if (sh->intPriority != 0) return;
  sh->intVector = 0xFF;

  if (sh->intc.nmi != 0) {
    sh->intVector = 0xB;
    sh->intPriority = 0xF;
    sh->intc.nmi = 0;
  }
  else if ((sh->intc.irl != 0)&&(sh->intc.irl > sh->regs.SR.part.I)) //Test IRL
  {
    //interrupt on IRL, determine the priority
    sh->intPriority = sh->intc.irl;
    if (sh->onchip.ICR & 0x1) {
      sh->intVector = sh->intc.d;
      ScuAcceptInterrupt(sh);
    }
    else {
      sh->intVector = 0x40+(sh->intc.irl>>1);
    }
    sh->intc.irl = 0;
  }
  else if (((sh->onchip.DVCR & 0x3)==0x3) && (((sh->onchip.IPRA >> 12) & 0xF) > sh->regs.SR.part.I)) //DIVU
  {
    sh->intVector = sh->onchip.VCRDIV & 0x7F;
    sh->intPriority = ((sh->onchip.IPRA >> 12) & 0xF);
  }
  else if (((sh->onchip.CHCR0 & 0x6)==0x6) && (((sh->onchip.IPRA & 0xF00) >> 8) > sh->regs.SR.part.I)) //DMAC0
  {
      sh->intVector = sh->onchip.VCRDMA0;
      sh->intPriority = ((sh->onchip.IPRA & 0xF00) >> 8);
  }
  else if (((sh->onchip.CHCR1 & 0x6)==0x6) && (((sh->onchip.IPRA & 0xF00) >> 8) > sh->regs.SR.part.I)) //DMAC1
  {
      sh->intVector = sh->onchip.VCRDMA1;
      sh->intPriority = ((sh->onchip.IPRA & 0xF00) >> 8);
  }
  else if ((sh->wdt.isinterval != 0) && ((sh->onchip.WTCSR & 0x80) != 0) && (((sh->onchip.IPRA >> 4) & 0xF) > sh->regs.SR.part.I)) //WDT
  {
    sh->intVector = (sh->onchip.VCRWDT >> 8) & 0x7F;
    sh->intPriority = ((sh->onchip.IPRA >> 4) & 0xF);
  }
  // BSC : comparaison du compteur de rafraîchissement (CMF et CMIE de RTCSR), vecteur BCMV de VCRWDT,
  // niveau du WDT, après lui (manuel SH7604, table 5.3)
  else if (((sh->onchip.RTCSR & 0xC0) == 0xC0) && (((sh->onchip.IPRA >> 4) & 0xF) > sh->regs.SR.part.I))
  {
    sh->intVector = sh->onchip.VCRWDT & 0x7F;
    sh->intPriority = ((sh->onchip.IPRA >> 4) & 0xF);
  }
  //SCI not implemented
  else if (((sh->onchip.TIER & 0x80)!=0) && ((sh->onchip.FTCSR & 0x80)!=0) && (((sh->onchip.IPRB >> 8) & 0xF) > sh->regs.SR.part.I)) //FRT ICI
  {
    sh->intVector = (sh->onchip.VCRC >> 8) & 0x7F;
    sh->intPriority = ((sh->onchip.IPRB >> 8) & 0xF);
  }
  else if (((sh->onchip.TIER & 0x8)!=0) && ((sh->onchip.FTCSR & 0x8)!=0) && (((sh->onchip.IPRB >> 8) & 0xF) > sh->regs.SR.part.I)) //FRT OCIA
  {
     sh->intVector = sh->onchip.VCRC & 0x7F;
     sh->intPriority = ((sh->onchip.IPRB >> 8) & 0xF);
  }
  else if (((sh->onchip.TIER & 0x2)!=0) && ((sh->onchip.FTCSR & 0x2)!=0) && (((sh->onchip.IPRB >> 8) & 0xF) > sh->regs.SR.part.I)) //FRT OVI
  {
     sh->intVector = (sh->onchip.VCRD >> 8) & 0x7F;
     sh->intPriority = ((sh->onchip.IPRB >> 8) & 0xF);
  }
  if (sh->intPriority != 0x0) {
    // force the next PC to be decodeWithInterrupt so that interrupt is evaluated asap
    if (SH2Core->notifyInterrupt != NULL) SH2Core->notifyInterrupt(sh);
    if (g_exact_mode) SH2ExactBreak();   // mode exact : la fenêtre en cours s'arrête (yabause.c)
  }
}

/* Mode exact de l'ordonnanceur (KRONOS_SCHED=exact, yabause.c) : un SH-2 exécute une fenêtre de
   plusieurs instructions d'un coup tant que rien de ce qu'il voit ne change ; g_exact_break
   arrête la fenêtre après l'instruction en cours (interruption devenue présente, registre de la
   SCU écrit qui fera réévaluer ses interruptions, minuterie du SH-2 reprogrammée). */
u8 g_exact_mode = 0;
u8 g_exact_break = 0;
extern void (*SH2CacheStateHook)(SH2_struct *context);   // sh2int.c
void SH2ExactBreak(void) {
  g_exact_break = 1;
  // recompilateur : le code natif sort après l'instruction en cours (même crochet qu'un changement du cache)
  if (SH2CacheStateHook) { SH2CacheStateHook(MSH2); SH2CacheStateHook(SSH2); }
}


static void SH2StandardExecFast(SH2_struct *context, u32 cycles) {
  SH2Core->Exec(context, cycles);
}

static void SH2StandardExecDebug(SH2_struct *context, u32 cycles) {
  int oldbp = context->bp.inbreakpoint;
  SH2Core->Exec(context, cycles);
  if (context->bp.inbreakpoint && !oldbp) {
    context->bp.BreakpointCallBack(context, 0, &context->bp.BreakpointUserData);
    context->bp.inbreakpoint = 0;
  }
}

static sh2regs_struct oldRegs;
static void SH2BlockableExecDebug(SH2_struct *context, u32 cycles) {
  if (context->isBlocked == 0) {
    int oldbp = context->bp.inbreakpoint;
    SH2Core->ExecSave(context, cycles, &oldRegs);
    if (context->bp.inbreakpoint && !oldbp) {
      context->bp.BreakpointCallBack(context, 0, &context->bp.BreakpointUserData);
      context->bp.inbreakpoint = 0;
    }
  } else {
    context->cycles += cycles;
  }
}
static void SH2BlockableExecFast(SH2_struct *context, u32 cycles) {
  if (context->isBlocked == 0) {
    SH2Core->ExecSave(context, cycles, &oldRegs);
  } else {
    context->cycles += cycles;
  }
}

void SH2SetExecSet(int debug) {
  if (debug == 0) {
    SH2BlockableExec = SH2BlockableExecFast;
    SH2StandardExec = SH2StandardExecFast;
  } else {
    SH2BlockableExec = SH2BlockableExecDebug;
    SH2StandardExec = SH2StandardExecDebug;
  }
}

void SH2UpdateABusAccess(SH2_struct *context, int on) {
  if (context->isAccessingCPUBUS != on) {
    context->isAccessingCPUBUS = on;
    SH2UpdateBlockedState(context);
  }
}

void SH2SetVRamAccess(SH2_struct *context, int mask) {
  if (!(context->isAccessingVram & mask)) {
    context->isAccessingVram |= mask;
    SH2UpdateBlockedState(context);
  }
}
void SH2ClearVRamAccess(SH2_struct *context, int mask) {
  if (context->isAccessingVram & mask) {
    context->isAccessingVram &= ~mask;
    SH2UpdateBlockedState(context);
  }
}

static int isDMABlocked(SH2_struct *context) {
  return (context->isAccessingCPUBUS != 0)&&((context->blockingMask & A_BUS_ACCESS)!=0);
}

/* isBlocked : l'instruction en cours doit être rejouée. Deux causes : un créneau de VRAM du VDP2
   refusé (isAccessingVram) ou l'attente de la fin d'un DMA du SCU (dmaStall, SH2DmaStall). Avant
   le 6 décembre 2026, un DMA du SCU sur le bus du processeur bloquait le SH-2 tranche par tranche
   (A_BUS_ACCESS) ; A_BUS_ACCESS ne sert plus qu'à faire exécuter le SH-2 par ExecSave tant qu'un
   DMA est en cours. */
void SH2UpdateBlockedState(SH2_struct *context){
  context->isBlocked = ((context->isAccessingVram & context->blockingMask & ~A_BUS_ACCESS)!=0) || context->dmaStall
                       || (g_ahead_stop && context == g_ahead_cpu);   // avance privée arrêtée : l'instruction reste à rejouer
}

/* Un accès de genre kind (sh2MemKind) sort du processeur pendant un DMA du SCU. Mesuré sur le
   SH7604 et la SCU du cœur MiSTer simulés (outils/temps-sh7604/scu, prog_dma.S, essais 30 à 44) :
   - le SH-2 continue tant qu'il trouve tout dans son cache (2000 tours d'une boucle en cache :
     même durée avec ou sans DMA) ;
   - un accès qui sort attend la fin du DMA en cours quand celui-ci tient le bus C (la SCU l'a
     demandé au SH-2 maître, BREQ/BACK, DCC.sv) : lecture de la RAM haute ou d'un registre du
     VDP2 pendant un DMA bus B -> RAM haute ;
   - pendant un DMA entre bus A et bus B, seuls les accès aux bus A et B attendent (lecture d'un
     registre du VDP2 : fin du DMA) ; les registres de la SCU répondent (REG_RD, SCU.sv) et la
     mémoire du processeur reste à lui.
   Mednafen arrête au contraire les deux SH-2 pendant tout DMA qui touche le bus C (SetExtHalt,
   scu.inc, RecalcDMAHalt). Le manuel de la SCU (ST-097-R5, 1.x) est clair pour le DMA entre bus A et
   bus B : « the CPU can access the work area while executing the DMA of the A-Bus and B-Bus », comme
   MiSTer ; il ne dit rien du DMA qui prend le bus C : MiSTer. */
void SH2DmaStall(SH2_struct *sh, int kind) {
  const u32 t = sh->cycles + (u32)sh->frameOff;
  const u32 w = ScuDmaBusWait(t, kind);
  if (w == t) return;
  if (sh->inReplayable) {
    // rejouée à l'instant w : l'accès y retombe, une fois refait ce qui le précède dans l'instruction
    sh->dmaStallTo = sh->instrStart + (w - t);
    sh->dmaStall = 1;
    sh->isBlocked = 1;
  } else {
    sh->cycles += w - t;
    ScuDmaBusWait(w, kind);
  }
}

void SH2SetCPUConcurrency(SH2_struct *context, u8 mask) {
  if ((context->SH2InterruptibleExec != SH2BlockableExec) || !(context->blockingMask & mask)) {
    context->blockingMask |= mask;
    if (context->blockingMask != 0) context->SH2InterruptibleExec = SH2BlockableExec;
    if (mask == A_BUS_ACCESS) SH2UpdateABusAccess(context, 0);
    else SH2ClearVRamAccess(context, mask);
  }
}

void SH2ClearCPUConcurrency(SH2_struct *context, u8 mask) {
  if ((context->SH2InterruptibleExec != SH2StandardExec) && (context->blockingMask & mask)) {
    context->blockingMask &= ~mask;
    if (context->blockingMask == 0) context->SH2InterruptibleExec = SH2StandardExec;
    if (mask == A_BUS_ACCESS) SH2UpdateABusAccess(context, 0);
    else SH2ClearVRamAccess(context, mask);
  }
}

int SH2Init(int coreid)
{
   int i;
   // MSH2
   if ((MSH2 = (SH2_struct *)calloc(1, sizeof(SH2_struct))) == NULL)
      return -1;
  MSH2->SH2InterruptibleExec = SH2StandardExec;

   if (SH2TrackInfLoopInit(MSH2) != 0)
      return -1;

   MSH2->onchip.BCR1 = 0x0000;
   MSH2->isslave = 0;
   MSH2->isAccessingCPUBUS = 0;
   MSH2->interruptReturnAddress = 0;
   MSH2->isAccessingVram = 0;
   MSH2->isBlocked = 0;

    MSH2->dma_ch0.CHCR = &MSH2->onchip.CHCR0;
    MSH2->dma_ch0.CHCRM = &MSH2->onchip.CHCR0M;
    MSH2->dma_ch0.SAR = &MSH2->onchip.SAR0;
    MSH2->dma_ch0.DAR = &MSH2->onchip.DAR0;
    MSH2->dma_ch0.TCR = &MSH2->onchip.TCR0;
    MSH2->dma_ch0.VCRDMA = &MSH2->onchip.VCRDMA0;
    MSH2->dma_ch1.CHCR = &MSH2->onchip.CHCR1;
    MSH2->dma_ch1.CHCRM = &MSH2->onchip.CHCR1M;
    MSH2->dma_ch1.SAR = &MSH2->onchip.SAR1;
    MSH2->dma_ch1.DAR = &MSH2->onchip.DAR1;
    MSH2->dma_ch1.TCR = &MSH2->onchip.TCR1;
    MSH2->dma_ch1.VCRDMA = &MSH2->onchip.VCRDMA1;

   // SSH2
   if ((SSH2 = (SH2_struct *)calloc(1, sizeof(SH2_struct))) == NULL)
      return -1;

  SSH2->SH2InterruptibleExec = SH2StandardExec;

   if (SH2TrackInfLoopInit(SSH2) != 0)
      return -1;

    SSH2->interruptReturnAddress = 0;
    SSH2->onchip.BCR1 = 0x8000;
    SSH2->isslave = 1;
    SSH2->isAccessingCPUBUS = 0;
    SSH2->isAccessingVram = 0;
    SSH2->isBlocked = 0;

    SSH2->dma_ch0.CHCR = &SSH2->onchip.CHCR0;
    SSH2->dma_ch0.CHCRM = &SSH2->onchip.CHCR0M;
    SSH2->dma_ch0.SAR = &SSH2->onchip.SAR0;
    SSH2->dma_ch0.DAR = &SSH2->onchip.DAR0;
    SSH2->dma_ch0.TCR = &SSH2->onchip.TCR0;
    SSH2->dma_ch0.VCRDMA = &SSH2->onchip.VCRDMA0;
    SSH2->dma_ch1.CHCR = &SSH2->onchip.CHCR1;
    SSH2->dma_ch1.CHCRM = &SSH2->onchip.CHCR1M;
    SSH2->dma_ch1.SAR = &SSH2->onchip.SAR1;
    SSH2->dma_ch1.DAR = &SSH2->onchip.DAR1;
    SSH2->dma_ch1.TCR = &SSH2->onchip.TCR1;
    SSH2->dma_ch1.VCRDMA = &SSH2->onchip.VCRDMA1;

   MSH2->cacheOn = 0;
   SSH2->cacheOn = 0;
   MSH2->cacheCE = 0;
   SSH2->cacheCE = 0;

   InvalidateCache(MSH2);
   InvalidateCache(SSH2);
   // So which core do we want?
   if (coreid == SH2CORE_DEFAULT)
      coreid = 0; // Assume we want the first one

   // Go through core list and find the id
   for (i = 0; SH2CoreList[i] != NULL; i++)
   {
      if (SH2CoreList[i]->id == coreid)
      {
         // Set to current core
         SH2Core = SH2CoreList[i];
         break;
      }
   }

   if ((SH2Core == NULL) || (SH2Core->Init() != 0)) {
      free(MSH2);
      free(SSH2);
      MSH2 = SSH2 = NULL;
      return -1;
   }

   SH2Reset(MSH2);
   SH2Reset(SSH2);

   return 0;
}

//////////////////////////////////////////////////////////////////////////////

void SH2DeInit()
{
   if (SH2Core)
      SH2Core->DeInit();
   SH2Core = NULL;

   if (MSH2)
   {
      SH2TrackInfLoopDeInit(MSH2);
      free(MSH2);
   }
   MSH2 = NULL;

   if (SSH2)
   {
      SH2TrackInfLoopDeInit(SSH2);
      free(SSH2);
   }
   SSH2 = NULL;
}

//////////////////////////////////////////////////////////////////////////////

void SH2Reset(SH2_struct *context)
{
   int i;
CACHE_LOG("%s reset\n", (context==SSH2)?"SSH2":"MSH2" );
   context->SH2InterruptibleExec = SH2StandardExec;
   SH2Core->Reset(context);

   // Reset general registers
   for (i = 0; i < 15; i++)
      SH2Core->SetGPR(context, i, 0x00000000);

   SH2Core->SetSR(context, 0x000000F0);
   SH2Core->SetGBR(context, 0x00000000);
   SH2Core->SetVBR(context, 0x00000000);
   SH2Core->SetMACH(context, 0x00000000);
   SH2Core->SetMACL(context, 0x00000000);
   SH2Core->SetPR(context, 0x00000000);

   // Internal variables
   context->target_cycles = 0x00000000;
   context->cycles = 0;
   context->divcycles = 0;
   context->frtcycles = 0;
   context->wdtcycles = 0;
   context->timersEnd = 0;
   context->frtWake = 0;
   context->wdtStale = 0;

   context->frc.leftover = 0;
   context->frc.shift = 3;

   context->wdt.isenable = 0;
   context->wdt.isinterval = 1;
   context->wdt.shift = 1;
   context->wdt.leftover = 0;

   context->cycleFrac = 0;
   context->aeVec = 0;

   // Reset Onchip modules
   OnchipReset(context);
   InvalidateCache(context);

   // Reset backtrace
   context->bt.numbacktrace = 0;

   SH2EvaluateInterrupt(context);

#ifdef DMPHISTORY
   memset(context->pchistory, 0, sizeof(context->pchistory));
   context->pchistory_index = 0;
#endif
}

//////////////////////////////////////////////////////////////////////////////

void SH2PowerOn(SH2_struct *context) {
   u32 VBR = SH2Core->GetVBR(context);
   SH2Core->SetPC(context, SH2MappedMemoryReadLong(context,VBR));
   SH2Core->SetGPR(context, 15, SH2MappedMemoryReadLong(context,VBR+4));
   CACHE_LOG("%s start\n", (context==SSH2)?"SSH2":"MSH2" );
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL SH2TestExec(SH2_struct *context, u32 cycles)
{
   SH2Core->TestExec(context, cycles);
}

/* Fin de tranche : le FRT, le WDT et le DMA ne sont appelés que s'ils ont quelque chose à
   faire. Le résultat est le même qu'en les appelant à chaque tranche :
   - FRTExec est additif tant qu'aucun événement (comparaison A ou B, débordement) n'a
     lieu ; frtWake donne le nombre de cycles avant le prochain, calculé par FRTExec ;
   - WDTExec à l'arrêt ne fait que recopier les cycles dans wdtcycles : on le note
     (wdtStale) et SH2TimersCatchUp le refait au besoin ;
   - DMAProc ne fait rien sans canal actif.
   Tout accès aux registres internes commence par SH2TimersCatchUp, qui ramène les deux
   compteurs à l'état qu'ils auraient eu à la fin de la dernière tranche. */
static INLINE int WDTIsStopped(SH2_struct *context) {
   return (!context->wdt.isenable) || (context->onchip.WTCSR & 0x80) || (context->onchip.RSTCSR & 0x80);
}

void SH2TimersCatchUp(SH2_struct *context)
{
   /* Les minuteries sont amenées à l'instant de l'accès (tous modes, comme le mode exact qui est la
      référence ; avant, à la fin de la dernière tranche). Le mode exact peut alors exécuter une fenêtre par le recompilateur, qui ne
      tient pas timersEnd instruction par instruction, et donner les mêmes lectures que la référence. */
   const u32 upto = context->cycles;
   if ((s32)(upto - context->frtcycles) > 0) {
      // FRTExec tel qu'il aurait tourné à la fin de la dernière tranche
      const u32 now = context->cycles;
      context->cycles = upto;
      FRTExec(context);
      context->cycles = now;
   }
   if (context->wdtStale) {
      context->wdtcycles = upto;
      context->wdtStale = 0;
   }
}

/* Avant la remise à zéro des cycles en début d'image (yabause.c) : les compteurs
   rattrapent la dernière tranche de l'image. */
void SH2TimersFrameEnd(SH2_struct *context)
{
   SH2TimersCatchUp(context);
   context->timersEnd = 0;
   /* le WDT compte depuis wdtcycles : il repart lui aussi de zéro. Sans cela, en marche, la
      différence cycles - wdtcycles de la première tranche de l'image était négative (énorme en
      non signé) et WTCNT débordait à chaque début d'image (banc matériel, WDT OVF CKS 5 à 7). */
   context->wdtcycles -= context->cycles;
   context->rtccycles -= context->cycles;
   // le compteur de cycles repart de zéro : l'occupation du bus aussi
   context->busUntil = ((s32)(context->busUntil - context->cycles) > 0) ? context->busUntil - context->cycles : 0;
   context->scuUntil = ((s32)(context->scuUntil - context->cycles) > 0) ? context->scuUntil - context->cycles : 0;
}

//////////////////////////////////////////////////////////////////////////////
// Temps d'accès au bus (docs/modernisation/CACHE_SH2.md), mesurés en simulant le SH7604 du
// cœur MiSTer avec les registres de bus que pose le BIOS et l'attente que DCC.sv impose aux
// accès en zone CS0 (BIOS et RAM basse : 6 et 5 fronts) (outils/temps-sh7604).
// PROVISOIRE : les cas « cache éteint » sont mesurés avec le code en RAM haute ; les défauts
// en BIOS, les écritures en BIOS et quelques cas de mot sont déduits par proportion.
//                                          autre  BIOS  RAM basse  RAM haute
static const u8 busReadOnL[4]  =          {   0,   69,     60,       29 };   // cache allumé, lecture hors cache, mot long
static const u8 busReadOnW[4]  =          {   0,   36,     32,       29 };   // id., mot et octet
static const u8 busReadOffL[4] =          {   0,   68,     62,       24 };   // cache éteint, mot long
static const u8 busReadOffW[4] =          {   0,   36,     33,       24 };   // id., mot et octet
static const u8 busWriteOffL[4] =         {   0,   66,     58,       14 };   // cache éteint, écriture
static const u8 busWriteOffW[4] =         {   0,   33,     29,       14 };
static const u8 busWriteOccL[4] =         {   0,   16,     14,        4 };   // cache allumé : occupation du bus en cycles
static const u8 busWriteOccW[4] =         {   0,    8,      7,        4 };
static u16 busMiss[SH2_MEMKINDS] =  {   0,  263,    229,       29,      // défaut de cache (quatre mots longs)
                                            120,  268,    452,      824,  300,  316,  448,  824 };

// Zones derrière le SCU (genres 4 et plus, sh2core.h), mesurées en simulant le SH7604 et le
// SCU de MiSTer (outils/temps-sh7604/scu), code en cache, registres d'attente du bus A posés
// comme par le BIOS. Lecture : le processeur attend la fin de l'accès sur le bus A ou B. Écriture :
// le SCU la prend dans un tampon et le processeur continue ; l'accès suivant à une zone du SCU
// attend que le tampon se vide (occupation, en cycles, mesurée sur des écritures enchaînées).
// Cibles du bus B : ces valeurs les supposent prêtes tout de suite. Avec le bus partagé (g_bus_arb,
// mode exact) s'ajoutent les créneaux de la VRAM du VDP2 (SH2VramWaitHook, mesurés sur le VDP2 de
// MiSTer) et ceux de la mémoire du SCSP (scspSlotWait, d'après SCSP.sv). VDP1 : le processeur passe
// avant le tracé (VDP1.sv, VS_IDLE sert CPU_VRAM_RPEND/WPEND d'abord ; Mednafen, vdp1.cpp
// Read/Write_CheckDrawSlowdown : c'est le tracé qui ralentit) : pas d'attente ajoutée ; la latence
// de la SDRAM qui tient la VRAM du VDP1 dans MiSTer n'est pas celle de la console et n'est pas reprise.
// Bloc CD : attente de YGR019.sv avec la FIFO prête. Mêmes valeurs cache allumé ou éteint.
// À FAIRE : un seul tampon d'écriture par processeur (celui de la SCU est partagé).
// Bus A, CS0 (genre 7) et CS1 avec la zone vide (genre 11) : valeurs du tableau pour les attentes
// du BIOS (ASR0 = 1FF01FF0H), recalculées à chaque écriture de ASR0 (SH2BusSetASR0).
//                                         SCU   CD    CD port  CS0   VDP1  VDP2  SCSP  CS1
static u8 scuReadL[SH2_MEMKINDS - 4] = {     30,   67,   113,    206,   75,   79,   112,  206 };  // quarts de cycle
static u8 scuReadW[SH2_MEMKINDS - 4] = {     30,   67,   113,    206,   76,   80,   112,  206 };
static u8 scuWriteL[SH2_MEMKINDS - 4] = {     3,   36,    36,     41,    7,    5,    12,   41 };  // cycles
static u8 scuWriteW[SH2_MEMKINDS - 4] = {     3,   18,    18,     22,    4,    4,    10,   22 };

/* Attentes du bus A en CS0 et CS1 selon ASR0 (registre de la SCU : moitié haute CS0, basse CS1 ;
   bits 4-7 nombre d'attentes, 13 et 14 attente de plus en lecture et en écriture, 2-3 rafale).
   Par mot de 16 bits, d'après Mednafen (scu.inc, ABusRW_DB) : lecture 5 + attentes + bit 13 ;
   écriture : 4 + attentes + bit 14, valeur du SCU de MiSTer (DMA RAM haute -> cartouche : 19
   cycles par mot avec les réglages du BIOS, Mednafen 20) ; seconde moitié d'une lecture longue en
   rafale : 2 + bits 8-11. Une lecture sort toujours deux mots (Mednafen ; MiSTer : 51,6 cycles en
   lecture de mot comme de mot long), plus 11,5 cycles de traversée du SCU (MiSTer : 51,6 - 2 x 20).
   Écriture : tampon de la SCU occupé 3 cycles de plus que le ou les mots (MiSTer : 21,9 pour un mot).
   PROVISOIRE : la zone vide (05000000H-057FFFFFH) prend les attentes de CS1. */
static void abusCosts(u32 cfg, int kind) {
  const u32 nw = (cfg >> 4) & 0xF, burst = (cfg >> 2) & 3;
  const u32 r1 = 5 + nw + ((cfg >> 13) & 1), r2 = burst ? 2 + ((cfg >> 8) & 0xF) : r1;
  const u32 w = 4 + nw + ((cfg >> 14) & 1);
  const u32 rq = 46 + 4 * (r1 + r2);
  scuReadL[kind - 4] = scuReadW[kind - 4] = (u8)(rq > 255 ? 255 : rq);
  scuWriteW[kind - 4] = (u8)(3 + w);
  scuWriteL[kind - 4] = (u8)(3 + 2 * w);
  busMiss[kind] = (u16)(4 * rq);
}
void SH2BusSetASR0(u32 asr0) {
  abusCosts(asr0 >> 16, 7);
  abusCosts(asr0 & 0xFFFF, 11);
}
#define BUS_HIT 2                                                            // succès : conflit lecture d'instruction / accès

/* Bus partagé entre le maître, l'esclave et la SCU. Manuel SH7604 (7.10, modes maître et esclave) :
   l'esclave demande le bus (BREQ), le maître le rend à la fin de son cycle de bus ; pas de durée
   exploitable ; Mednafen ne le modélise pas : durées de MiSTer (arbitrage de DCC.sv du cœur MiSTer : le maître
   tient le bus, l'esclave le demande par BREQ et l'obtient à la fin du cycle de bus en cours, la
   SCU passe après l'esclave). Mesuré sur banc_2sh (outils/temps-sh7604/scu, prog_2sh.S : deux
   SH7604 et la SCU de MiSTer simulés), code en cache, données en RAM haute sans cache, 256 accès :
     maître seul        lectures 9,12 cycles par accès, écritures 4,20
     esclave seul       lectures 10,73,               écritures 5,88
     les deux, lectures séparées d'au moins une instruction : 17,9 à 18,8 chacun (alternance) ;
     les deux, écritures : 9,8 et 9,2 (alternance).
   Modèle : un accès de l'esclave coûte 1,6 cycle de plus (lecture : 6 quarts ; écriture, durée
   d'occupation : 7 quarts ; passage par le port externe du maître et poignée de main BREQ/BACK) ;
   le bus est servi dans l'ordre des demandes, sans coût de passage d'un processeur à l'autre
   (l'alternance mesurée vaut la somme des deux accès, à 0,5 cycle près).
   Les durées (esclave +1,6 cycle, créneaux du VDP2 et du SCSP) valent dans tous les modes ; le
   partage du bus (SH2BusClaim, dmacReserve) seulement quand g_bus_arb (mode exact, référence à un
   cycle) : le mode par défaut (quantum) n'exécute pas les accès des deux processeurs dans l'ordre du
   temps. Décision de Francois (6 décembre, soir) : le mode exact est la référence de comportement.
   Écart connu (À FAIRE) : quand l'esclave enchaîne des accès sans instruction entre eux, MiSTer lui
   laisse le bus (le maître attend : 21,3 cycles par lecture contre 13,1 pour l'esclave, essais 3, 7,
   14) ; ici ils alternent. Le reproduire demande de savoir, au moment où le maître demande le bus,
   si l'instruction suivante de l'esclave y accède aussitôt. */
#define SLAVE_READ_Q  6
#define SLAVE_WRITE_Q 7
u8 g_bus_arb = 0;
u32 g_bus_free_q = 0;
unsigned long long g_bus_claims[2];   // statistiques (KRONOS_SCHED_STATS, yabause.c)
/* KRONOS_BTRACE=<fichier> KRONOS_ITRACE_FRAME=<image> : chaque prise du bus partagé (processeur,
   instant de la demande et du début en quarts de cycle, durée), pour l'étude des divergences. */
static FILE *btraceFile; static int btraceOn = -1; static u32 btraceFrame;
void SH2BusClaim(SH2_struct *sh, u32 occQ) {
  g_bus_claims[sh->isslave]++;
  if (btraceOn) {
    if (btraceOn < 0) { const char *f = getenv("KRONOS_BTRACE"); btraceOn = f && (btraceFile = fopen(f, "w")); btraceFrame = getenv("KRONOS_ITRACE_FRAME") ? (u32)atoi(getenv("KRONOS_ITRACE_FRAME")) : 0; }
    if (btraceOn && yabsys.frame_count == btraceFrame) {
      const u32 nq = ((sh->cycles + (u32)sh->frameOff) << 2) + sh->busQ;
      fprintf(btraceFile, "C %d %u %u %u pc %08x stall %d repl %d\n", sh->isslave, nq, ((s32)(g_bus_free_q - nq) > 0) ? g_bus_free_q : nq, occQ, sh->regs.PC, sh->dmaStall, sh->inReplayable);
    }
  }
  const u32 now = ((sh->cycles + (u32)sh->frameOff) << 2) + sh->busQ;
  u32 start = now;
  if ((s32)(g_bus_free_q - now) > 0) { start = g_bus_free_q; SH2BusQuarters(sh, start - now); }
  g_bus_free_q = start + occQ;
}
/* SCSP vu du bus B, d'après SCSP.sv du cœur MiSTer (lu, pas simulé : À FAIRE, le module a neuf
   mémoires d'Altera à remplacer). La mémoire du SCSP sert un accès par créneau de quatre fronts de
   son horloge (22,5792 MHz ; CYCLE1_CE) ; une lecture de la SCU (SCU_RPEND) prend le premier créneau
   que ni la voix (WD_READ) ni le DSP ne prend et RDY revient six fronts après le début du créneau
   (MEM_DEV_LATCH = 4 au CYCLE0_CE suivant, puis SCU_RRDY au CYCLE0_CE d'après). Une écriture est
   faite au créneau suivant (MS_SCU_WAIT jusqu'au CYCLE1_CE) ; la seconde moitié d'une écriture longue
   attend la première (BBUS_WRITE8_LH attend BRDYS). Mednafen (scu.inc, BBusRW_DB) compte une durée
   fixe (lecture 24 cycles, écriture 13 à 17). Le manuel du SCSP (ST-077-R2, figure 3.2 et suivantes)
   décrit les mêmes créneaux que MiSTer : 128 par échantillon, priorité son et DSP, puis
   rafraîchissement (deux par échantillon), DMA, SCU, 68000 : manuel et MiSTer retenus.
   À FAIRE : voix et DSP qui prennent des créneaux (état du fil son, non lu ici) ; phase de l'horloge
   du SCSP prise nulle au début de l'émulation. */
static u64 busFrameBase;   // début de l'image, en cycles depuis le début de l'émulation (section SYS)
static u32 scspFreq(void) {
  return (yabsys.CurSH2FreqType == CLKTYPE_28MHZ) ? (yabsys.IsPal ? 28437500u : 28636360u) : (yabsys.IsPal ? 26687500u : 26846587u);
}
// Nombre de cycles du SH-2, depuis t (cycles de l'image), jusqu'au début du prochain créneau du SCSP
// plus extra fronts de son horloge.
static u32 scspSlotWait(u32 t, u32 extra_ce) {
  const u64 f = scspFreq(), abs_t = busFrameBase + t;
  const u64 ce = (abs_t * 22579200u + f - 1) / f;            // premier front à partir de t
  const u64 slot = (ce + 3) & ~(u64)3;                        // début du créneau suivant
  const u64 when = ((slot + extra_ce) * f + 22579199u) / 22579200u;
  return (u32)(when - abs_t);
}
u64 *SH2BusFrameBase(void) { return &busFrameBase; }
void SH2BusFrameStart(u32 frame_cycles) {
  busFrameBase += frame_cycles;
  g_bus_free_q = ((s32)(g_bus_free_q - (frame_cycles << 2)) > 0) ? g_bus_free_q - (frame_cycles << 2) : 0;
}

u32 (*SH2VramWaitHook)(u32 t, u32 addr) = NULL;
void SH2BusRead(SH2_struct *sh, int kind, int size) { SH2BusReadA(sh, kind, size, 0); }
void SH2BusReadA(SH2_struct *sh, int kind, int size, u32 addr) {
  u32 q;
  if (kind >= 4) {   // derrière le SCU : attend que ses écritures en tampon soient faites
    if ((s32)(sh->scuUntil - sh->cycles) > 0) sh->cycles = sh->scuUntil;
    q = size == 4 ? scuReadL[kind - 4] : scuReadW[kind - 4];
  } else {
    SH2BusWait(sh);
    if (sh->cacheCE) q = size == 4 ? busReadOnL[kind] : busReadOnW[kind];
    else q = size == 4 ? busReadOffL[kind] : busReadOffW[kind];
  }
  {
    if (sh->isslave) q += SLAVE_READ_Q;
    /* VRAM du VDP2 : le bus B attend un créneau libre (vdp2.c, Vdp2VramReadWait) ; scuReadL a été
       mesuré avec une cible prête tout de suite. La demande part sur le bus B environ deux cycles
       après le début de l'accès (BBUS_ADDR16_H puis L, SCU.sv) : instant compté ici. Une lecture
       longue fait deux demandes de 16 bits, la seconde aussitôt après la première. */
    if (kind == 9 && SH2VramWaitHook && (addr & 0x07F80000) == 0x05E00000) {
      const u32 t = sh->cycles + (u32)sh->frameOff + ((sh->busQ + 3) >> 2) + 2;
      u32 w = SH2VramWaitHook(t, addr & 0x7FFFF);
      if (size == 4) w += SH2VramWaitHook(t + w + 2, (addr & 0x7FFFF) | 2);
      q += 4 * w;
    }
    if (kind == 10) {   // SCSP : créneau de sa mémoire (scspSlotWait)
      const u32 t = sh->cycles + (u32)sh->frameOff + ((sh->busQ + 3) >> 2) + 4;   // quatre mots d'adresse de 8 bits (BBUS_ADDR8_*)
      u32 w = scspSlotWait(t, 6);
      if (size == 4) w += scspSlotWait(t + w + 4, 6);
      q += 4 * w;
    }
    if (g_bus_arb) SH2BusClaim(sh, q);   // le bus est tenu pendant toute la lecture
  }
  SH2BusQuarters(sh, q);
}

void SH2BusHit(SH2_struct *sh) { SH2BusQuarters(sh, BUS_HIT); }

// Cache allumé, l'écriture occupe le bus quelques cycles pendant que le processeur continue ;
// l'accès au bus suivant l'attend. Cache éteint, coût direct.
void SH2BusWrite(SH2_struct *sh, int kind, int size) {
  const u32 sq = sh->isslave ? SLAVE_WRITE_Q : 0;
  if (kind >= 4) {   // tampon d'écriture du SCU
    /* mode exact : une écriture derrière le SCU peut lancer un DMA, changer une interruption ou
       l'état d'un périphérique que ScuNextEvent n'a pas vu : la fenêtre finit avec l'instruction */
    if (g_exact_mode) SH2ExactBreak();
    if ((s32)(sh->scuUntil - sh->cycles) > 0) sh->cycles = sh->scuUntil;
    {
      // le cycle de bus vers la SCU dure jusqu'à la prise de l'écriture dans son tampon (3 cycles, MiSTer)
      u32 extra = 0;
      {
        if (g_bus_arb) SH2BusClaim(sh, 12 + sq);
        if (kind == 10) {   // SCSP : écriture faite au créneau suivant (scspSlotWait) ; mot long : deux
          const u32 t = sh->cycles + (u32)sh->frameOff + 6;
          extra = scspSlotWait(t, 4);
          if (size == 4) extra += scspSlotWait(t + extra + 2, 4);
        }
      }
      sh->scuUntil = sh->cycles + (size == 4 ? scuWriteL[kind - 4] : scuWriteW[kind - 4]) + ((sq + 3) >> 2) + extra;
    }
    return;
  }
  SH2BusWait(sh);
  if (sh->cacheCE) {
    const u32 occ = 4 * (u32)(size == 4 ? busWriteOccL[kind] : busWriteOccW[kind]) + sq;
    if (g_bus_arb) SH2BusClaim(sh, occ);
    sh->busUntil = sh->cycles + ((occ + 3) >> 2);
  } else {
    const u32 q = (size == 4 ? busWriteOffL[kind] : busWriteOffW[kind]) + sq;
    if (g_bus_arb) SH2BusClaim(sh, q);
    SH2BusQuarters(sh, q);
  }
}

#define DMAC_ACTIVE(c) ((((c)->onchip.DMAOR & 0x7) == 0x1) && ((((c)->onchip.CHCR0 & 0x3) == 0x01) || (((c)->onchip.CHCR1 & 0x3) == 0x01)))
void FASTCALL SH2Exec(SH2_struct *context, u32 cycles)
{
   int sh2start = context->cycles;
   const int dmacWas = DMAC_ACTIVE(context);
   context->SH2InterruptibleExec(context, cycles);
   if ((context->cycles - context->frtcycles) >= context->frtWake) FRTExec(context);
   if ((context->onchip.RTCSR & 0xC0) == 0x40) {   // CMIE sans CMF : le compteur de rafraîchissement suit
      SH2RtcSync(context);
      if (context->onchip.RTCSR & 0x80) SH2EvaluateInterrupt(context);
   }
   if (WDTIsStopped(context)) {
      context->wdtStale = 1;
   } else {
      if (context->wdtStale) {
         context->wdtcycles = context->timersEnd;
         context->wdtStale = 0;
      }
      WDTExec(context);
   }
   context->timersEnd = context->cycles;
   if (DMAC_ACTIVE(context)) {
      /* DMAC mis en marche pendant la tranche : seuls comptent les cycles depuis l'écriture qui l'a
         mis en marche (la référence à un cycle appelle SH2Exec instruction par instruction ; le mode
         exact, par fenêtres : Sega Rally, image 882, avec l'avance de l'esclave) */
      if (!dmacWas && (s32)(context->dmacArm - (u32)sh2start) > 0 && (s32)(context->cycles - context->dmacArm) >= 0) sh2start = (int)context->dmacArm;
      DMAProc(context, context->cycles-sh2start);
   }
}

/* SH2Exec pour l'avance privée : même travail, l'instruction passe par l'interpréteur rejouable. */
void SH2ExecAhead(SH2_struct *context, u32 cycles)
{
   int sh2start = context->cycles;
   SH2AheadExecHook(context, cycles);
   if ((context->cycles - context->frtcycles) >= context->frtWake) FRTExec(context);
   if (WDTIsStopped(context)) {
      context->wdtStale = 1;
   } else {
      if (context->wdtStale) {
         context->wdtcycles = context->timersEnd;
         context->wdtStale = 0;
      }
      WDTExec(context);
   }
   context->timersEnd = context->cycles;
   (void)sh2start;
}

void FASTCALL SH2OnFrame(SH2_struct *context) {
  SH2Core->OnFrame(context);
}
//////////////////////////////////////////////////////////////////////////////


void SH2Step(SH2_struct *context)
{
   if (SH2Core)
   {
      u32 tmp = SH2Core->GetPC(context);

      // Execute 1 instruction
      SH2Exec(context, 1);

      // Sometimes it doesn't always execute one instruction,
      // let's make sure it did
      if (tmp == SH2Core->GetPC(context))
         SH2Exec(context, 1);
   }
}

//////////////////////////////////////////////////////////////////////////////

int SH2StepOver(SH2_struct *context, void (*func)(void *, u32, void *))
{
   if (SH2Core)
   {
      u32 tmp = SH2Core->GetPC(context);
      u16 inst= SH2MappedMemoryReadWord(context, context->regs.PC);

      // If instruction is jsr, bsr, or bsrf, step over it
      if ((inst & 0xF000) == 0xB000 || // BSR
         (inst & 0xF0FF) == 0x0003 || // BSRF
         (inst & 0xF0FF) == 0x400B)   // JSR
      {
         // Set breakpoint after at PC + 4
         context->stepOverOut.callBack = func;
         context->stepOverOut.type = SH2ST_STEPOVER;
         context->stepOverOut.enabled = 1;
         context->stepOverOut.address = context->regs.PC+4;
         return 1;
      }
      else
      {
         // Execute 1 instruction instead
         SH2Exec(context, 1);

         // Sometimes it doesn't always execute one instruction,
         // let's make sure it did
         if (tmp == SH2Core->GetPC(context))
            SH2Exec(context, 1);
      }
   }
   return 0;
}

//////////////////////////////////////////////////////////////////////////////

void SH2StepOut(SH2_struct *context, void (*func)(void *, u32, void *))
{
   if (SH2Core)
   {
      context->stepOverOut.callBack = func;
      context->stepOverOut.type = SH2ST_STEPOUT;
      context->stepOverOut.enabled = 1;
      context->stepOverOut.address = 0;
   }
}

//////////////////////////////////////////////////////////////////////////////

int SH2TrackInfLoopInit(SH2_struct *context)
{
   context->trackInfLoop.maxNum = 100;
   if ((context->trackInfLoop.match = calloc(context->trackInfLoop.maxNum, sizeof(tilInfo_struct))) == NULL)
      return -1;

   return 0;
}

//////////////////////////////////////////////////////////////////////////////

void SH2TrackInfLoopDeInit(SH2_struct *context)
{
   if (context->trackInfLoop.match)
      free(context->trackInfLoop.match);
}

//////////////////////////////////////////////////////////////////////////////

void SH2TrackInfLoopStart(SH2_struct *context)
{
   context->trackInfLoop.enabled = 1;
}

//////////////////////////////////////////////////////////////////////////////

void SH2TrackInfLoopStop(SH2_struct *context)
{
   context->trackInfLoop.enabled = 0;
}

//////////////////////////////////////////////////////////////////////////////

void SH2TrackInfLoopClear(SH2_struct *context)
{
   memset(context->trackInfLoop.match, 0, sizeof(tilInfo_struct) * context->trackInfLoop.maxNum);
   context->trackInfLoop.num = 0;
}

//////////////////////////////////////////////////////////////////////////////

void SH2HandleStepOverOut(SH2_struct *context)
{
   if (context->stepOverOut.enabled)
   {
      switch ((int)context->stepOverOut.type)
      {
      case SH2ST_STEPOVER: // Step Over
         if (context->regs.PC == context->stepOverOut.address)
         {
            context->stepOverOut.enabled = 0;
            context->stepOverOut.callBack(context, context->regs.PC, (void *)context->stepOverOut.type);
         }
         break;
      case SH2ST_STEPOUT: // Step Out
         {
            u16 inst;
            if ((context->stepOverOut.levels < 0) && (context->regs.PC == context->regs.PR))
            {
               context->stepOverOut.enabled = 0;
               context->stepOverOut.callBack(context, context->regs.PC, (void *)context->stepOverOut.type);
               return;
            }

            inst = context->instruction;;

            if ((inst & 0xF000) == 0xB000 || // BSR
               (inst & 0xF0FF) == 0x0003 || // BSRF
               (inst & 0xF0FF) == 0x400B)   // JSR
               context->stepOverOut.levels++;
            else if (inst == 0x000B || // RTS
                     inst == 0x002B)   // RTE
               context->stepOverOut.levels--;

            break;
         }
      default: break;
      }
   }
}

//////////////////////////////////////////////////////////////////////////////

void SH2HandleTrackInfLoop(SH2_struct *context)
{
   if (context->trackInfLoop.enabled)
   {
      // Look for specific bf/bt/bra instructions that branch to address < PC
      if ((context->instruction & 0x8B80) == 0x8B80 || // bf
          (context->instruction & 0x8F80) == 0x8F80 || // bf/s
          (context->instruction & 0x8980) == 0x8980 || // bt
          (context->instruction & 0x8D80) == 0x8D80 || // bt/s
          (context->instruction & 0xA800) == 0xA800)   // bra
      {
         int i;

         // See if it's already on match list
         for (i = 0; i < context->trackInfLoop.num; i++)
         {
            if (context->regs.PC == context->trackInfLoop.match[i].addr)
            {
               context->trackInfLoop.match[i].count++;
               return;
            }
         }

         if (context->trackInfLoop.num >= context->trackInfLoop.maxNum)
         {
            context->trackInfLoop.match = realloc(context->trackInfLoop.match, sizeof(tilInfo_struct) * (context->trackInfLoop.maxNum * 2));
            context->trackInfLoop.maxNum *= 2;
         }

         // Add new
         i=context->trackInfLoop.num;
         context->trackInfLoop.match[i].addr = context->regs.PC;
         context->trackInfLoop.match[i].count = 1;
         context->trackInfLoop.num++;
      }
   }
}

//////////////////////////////////////////////////////////////////////////////

void SH2NMI(SH2_struct *context)
{
   context->onchip.ICR |= 0x8000;
   SH2IntcSetNmi(context);
   SH2EvaluateInterrupt(context);
}

//////////////////////////////////////////////////////////////////////////////

void SH2GetRegisters(SH2_struct *context, sh2regs_struct * r)
{
   if (r != NULL) {
      SH2Core->GetRegisters(context, r);
   }
}

//////////////////////////////////////////////////////////////////////////////

void SH2SetRegisters(SH2_struct *context, sh2regs_struct * r)
{
   if (r != NULL) {
      SH2Core->SetRegisters(context, r);
   }
}

//////////////////////////////////////////////////////////////////////////////

void SH2WriteNotify(SH2_struct *context, u32 start, u32 length) {
   if (SH2Core->WriteNotify) {
     // un seul appel : le cœur invalide le code décodé des deux processeurs
     SH2Core->WriteNotify(context, start, length);
   }
}

//////////////////////////////////////////////////////////////////////////////
// Onchip specific
//////////////////////////////////////////////////////////////////////////////

void OnchipReset(SH2_struct *context) {
   context->onchip.SMR = 0x00;
   context->onchip.BRR = 0xFF;
   context->onchip.SCR = 0x00;
   context->onchip.TDR = 0xFF;
   context->onchip.SSR = 0x84;
   context->onchip.RDR = 0x00;
   context->onchip.TIER = 0x01;
   context->onchip.FTCSR = 0x00;
   context->onchip.FTCSRM = 0x00;
   context->onchip.FRC.all = 0x0000;
   context->onchip.OCRA = 0xFFFF;
   context->onchip.OCRB = 0xFFFF;
   context->onchip.TCR = 0x00;
   context->onchip.TOCR = 0xE0;
   context->onchip.FICR = 0x0000;
   context->onchip.IPRB = 0x0000;
   context->onchip.VCRA = 0x0000;
   context->onchip.VCRB = 0x0000;
   context->onchip.VCRC = 0x0000;
   context->onchip.VCRD = 0x0000;
   context->onchip.DRCR0 = 0x00;
   context->onchip.DRCR1 = 0x00;
   context->onchip.WTCSR = 0x18;
   context->onchip.WTCSRM = 0x0;
   context->onchip.WTCNT = 0x00;
   context->onchip.RSTCSR = 0x1F;
   context->onchip.SBYCR = 0x60;
   context->onchip.CCR = 0x00;
   context->onchip.ICR = 0x0000;
   context->onchip.IPRA = 0x0000;
   context->onchip.VCRWDT = 0x0000;
   context->onchip.DVCR = 0x00000000;
   context->onchip.VCRDIV = 0x00000000;
   context->onchip.BARA.all = 0x00000000;
   context->onchip.BAMRA.all = 0x00000000;
   context->onchip.BBRA = 0x0000;
   context->onchip.BARB.all = 0x00000000;
   context->onchip.BAMRB.all = 0x00000000;
   context->onchip.BDRB.all = 0x00000000;
   context->onchip.BDMRB.all = 0x00000000;
   context->onchip.BBRB = 0x0000;
   context->onchip.BRCR = 0x0000;
   context->onchip.CHCR0 = 0x00000000;
   context->onchip.CHCR1 = 0x00000000;
   context->onchip.DMAOR = 0x00000000;
   context->onchip.BCR1 &= 0x8000; // preserve MASTER bit
   context->onchip.BCR1 |= 0x03F0;
   context->onchip.BCR2 = 0x00FC;
   context->onchip.WCR = 0xAAFF;
   context->onchip.MCR = 0x0000;
   context->onchip.RTCSR = 0x0000;
   context->onchip.RTCNT = 0x0000;
   context->onchip.RTCOR = 0x0000;
}

//////////////////////////////////////////////////////////////////////////////

u8 FASTCALL OnchipReadByte(SH2_struct *context, u32 addr) {
  SH2TimersCatchUp(context);
  switch(addr) {
    case 0x091:
      return context->onchip.SBYCR;
    case 0x10:
    case 0x11:
    case 0x12:
    case 0x13:
    case 0x14:
    case 0x15:
    case 0x16:
    case 0x17:
    case 0x18:
    case 0x19:
      FRTExec(context);
      break;
    default:
      break;
  }
   switch(addr)
   {
      case 0x000:
         return context->onchip.SMR;
      case 0x001:
//         LOG("Bit Rate Register read: %02X\n", context->onchip.BRR);
         return context->onchip.BRR;
      case 0x002:
//         LOG("Serial Control Register read: %02X\n", context->onchip.SCR);
         return context->onchip.SCR;
      case 0x003:
//         LOG("Transmit Data Register read: %02X\n", context->onchip.TDR);
         return context->onchip.TDR;
      case 0x004:
//         LOG("Serial Status Register read: %02X\n", context->onchip.SSR);

/*
         // if Receiver is enabled, clear SSR's TDRE bit, set SSR's RDRF and update RDR.

         if (context->onchip.SCR & 0x10)
         {
            context->onchip.RDR = SCIReceiveByte();
            context->onchip.SSR = (context->onchip.SSR & 0x7F) | 0x40;
         }
         // if Transmitter is enabled, clear SSR's RDRF bit, and set SSR's TDRE bit.
         else if (context->onchip.SCR & 0x20)
         {
            context->onchip.SSR = (context->onchip.SSR & 0xBF) | 0x80;
         }
*/
         return context->onchip.SSR;
      case 0x005:
//         LOG("Receive Data Register read: %02X PC = %08X\n", context->onchip.RDR, SH2Core->GetPC(context));
         return context->onchip.RDR;
      case 0x010:
         return context->onchip.TIER;
      case 0x011:{
        context->onchip.FTCSRM = 0x00;
        return context->onchip.FTCSR;
      }
      /* FRC et FICR passent par le registre TEMP du FRT (bus de 8 bits) : lire l'octet haut
         range l'octet bas dans TEMP, que la lecture de l'octet bas rend ; la valeur lue est donc
         celle d'un même instant (manuel SH7604, FRT ; MiSTer, FRT.sv ; Mednafen, sh7095.inc,
         RW_Temp). Sans TEMP, une retenue entre les deux lectures faussait la valeur de 256. */
      case 0x012:
         context->frtTemp = context->onchip.FRC.part.L;
         return context->onchip.FRC.part.H;
      case 0x013:
         return context->frtTemp;
      case 0x014:
         if (!(context->onchip.TOCR & 0x10))
            return context->onchip.OCRA >> 8;
         else
            return context->onchip.OCRB >> 8;
      case 0x015:
         if (!(context->onchip.TOCR & 0x10))
            return context->onchip.OCRA & 0xFF;
         else
            return context->onchip.OCRB & 0xFF;
      case 0x016:
         return context->onchip.TCR;
      case 0x017:
         return context->onchip.TOCR;
      case 0x018:
         context->frtTemp = context->onchip.FICR & 0xFF;
         return context->onchip.FICR >> 8;
      case 0x019:
         return context->frtTemp;
      case 0x060:
         return context->onchip.IPRB >> 8;
      case 0x062:
         return context->onchip.VCRA >> 8;
      case 0x063:
         return context->onchip.VCRA & 0xFF;
      case 0x064:
         return context->onchip.VCRB >> 8;
      case 0x065:
         return context->onchip.VCRB & 0xFF;
      case 0x066:
         return context->onchip.VCRC >> 8;
      case 0x067:
         return context->onchip.VCRC & 0xFF;
      case 0x068:
         return context->onchip.VCRD >> 8;
      case 0x080:
         return context->onchip.WTCSR; // & 0x18;
      case 0x081:
         return context->onchip.WTCNT;
      case 0x083:
         return context->onchip.RSTCSR;   // RSTCSR se lit en FFFFFE83H (manuel du SH7604, 12.2.3)
      case 0x092:
         return context->onchip.CCR;
      case 0x0E0:
         return context->onchip.ICR >> 8;
      case 0x0E1:
         return context->onchip.ICR & 0xFF;
      case 0x0E2:
         return context->onchip.IPRA >> 8;
      case 0x0E3:
         return context->onchip.IPRA & 0xFF;
      case 0x0E4:
         return context->onchip.VCRWDT >> 8;
      case 0x0E5:
         return context->onchip.VCRWDT & 0xFF;
      default:
         LOG("Unhandled Onchip byte read %08X\n", (int)addr);
         break;
   }

   return 0;
}

//////////////////////////////////////////////////////////////////////////////

u16 FASTCALL OnchipReadWord(SH2_struct *context, u32 addr) {
  SH2TimersCatchUp(context);
  switch(addr) {
    case 0x10:
    case 0x11:
    case 0x12:
    case 0x13:
    case 0x14:
    case 0x15:
    case 0x16:
    case 0x17:
    case 0x18:
    case 0x19:
      FRTExec(context);
      break;
    default:
      break;
  }
   switch(addr)
   {
      case 0x012:
         return context->onchip.FRC.all;
      case 0x014:
         if (!(context->onchip.TOCR & 0x10))
            return context->onchip.OCRA;
         else
            return context->onchip.OCRB;
      case 0x060:
         return context->onchip.IPRB;
      case 0x062:
         return context->onchip.VCRA;
      case 0x064:
         return context->onchip.VCRB;
      case 0x066:
         return context->onchip.VCRC;
      case 0x068:
         return context->onchip.VCRD;
      case 0x0E0:
         return context->onchip.ICR;
      case 0x0E2:
         return context->onchip.IPRA;
      case 0x0E4:
         return context->onchip.VCRWDT;
      case 0x1E2: // real BCR1 register is located at 0x1E2-0x1E3; Sega Rally OK
         return context->onchip.BCR1;
      case 0x1E6:
         return context->onchip.BCR2;
      case 0x1EA:
         return context->onchip.WCR;
      case 0x1EE:
         return context->onchip.MCR;
      case 0x1F2:
         SH2RtcSync(context);
         return context->onchip.RTCSR;
      case 0x1F6:
         SH2RtcSync(context);
         return context->onchip.RTCNT;
      case 0x1FA:
         return context->onchip.RTCOR;
      default:
         LOG("Unhandled Onchip word read %08X\n", (int)addr);
         return 0;
   }

   return 0;
}

//////////////////////////////////////////////////////////////////////////////

u32 FASTCALL OnchipReadLong(SH2_struct *context, u32 addr) {
  SH2TimersCatchUp(context);
  switch(addr) {
    case 0x10:
    case 0x11:
    case 0x12:
    case 0x13:
    case 0x14:
    case 0x15:
    case 0x16:
    case 0x17:
    case 0x18:
    case 0x19:
      FRTExec(context);
      break;
    default:
      break;
  }
   switch(addr)
   {
      case 0x100:
      case 0x120:
         context->cycles += MAX((int)context->divcycles - (int)context->cycles,0);
         return context->onchip.DVSR;
      case 0x104: // DVDNT
      case 0x124:
         context->cycles += MAX((int)context->divcycles - (int)context->cycles,0);
         return context->onchip.DVDNTL;
      case 0x108:
      case 0x128:
         context->cycles += MAX((int)context->divcycles - (int)context->cycles,0);
         return context->onchip.DVCR;
      case 0x10C:
      case 0x12C:
         return context->onchip.VCRDIV;
      case 0x110:
      case 0x130:
         context->cycles += MAX((int)context->divcycles - (int)context->cycles,0);
         return context->onchip.DVDNTH;
      case 0x114:
      case 0x134:
         context->cycles += MAX((int)context->divcycles - (int)context->cycles,0);
         return context->onchip.DVDNTL;
      case 0x118: // Acts as a separate register, but is set to the same value
      case 0x138: // as DVDNTH after division
         context->cycles += MAX((int)context->divcycles - (int)context->cycles,0);
         return context->onchip.DVDNTUH;
      case 0x11C: // Acts as a separate register, but is set to the same value
      case 0x13C: // as DVDNTL after division
         context->cycles += MAX((int)context->divcycles - (int)context->cycles,0);
         return context->onchip.DVDNTUL;
      case 0x180:
         return context->onchip.SAR0;
      case 0x184:
         return context->onchip.DAR0;
      case 0x188:
         return context->onchip.TCR0;
      case 0x18C:
         context->onchip.CHCR0M = 0;
         return context->onchip.CHCR0;
      case 0x190:
         return context->onchip.SAR1;
      case 0x194:
         return context->onchip.DAR1;
      case 0x198:
         return context->onchip.TCR1;
      case 0x19C:
          context->onchip.CHCR1M = 0;
         return context->onchip.CHCR1;
      case 0x1A0:
         return context->onchip.VCRDMA0;
      case 0x1A8:
         return context->onchip.VCRDMA1;
      case 0x1B0:
         return context->onchip.DMAOR;
      case 0x1E0:
         return context->onchip.BCR1;
      case 0x1E4:
         return context->onchip.BCR2;
      case 0x1E8:
         return context->onchip.WCR;
      case 0x1EC:
         return context->onchip.MCR;
      case 0x1F0:
         SH2RtcSync(context);
         return context->onchip.RTCSR;
      case 0x1F4:
         SH2RtcSync(context);
         return context->onchip.RTCNT;
      case 0x1F8:
         return context->onchip.RTCOR;
      default:
         LOG("Unhandled Onchip long read %08X\n", (int)addr);
         return 0;
   }

   return 0;
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL OnchipWriteByte(SH2_struct *context, u32 addr, u8 val) {
  if (SH2AheadBlock(context)) return;   // avance privée : écriture rejouée plus tard
  context->dmacArm = context->cycles;
  SH2TimersCatchUp(context);
  context->frtWake = 0;  // registres modifiés : FRTExec tourne à la prochaine fin de tranche
  if (g_exact_mode) SH2ExactBreak();   // mode exact : la fin de tranche est celle de cette instruction
  switch(addr) {
    case 0x10:
    case 0x11:
    case 0x12:
    case 0x13:
    case 0x14:
    case 0x15:
    case 0x16:
    case 0x17:
    case 0x18:
    case 0x19:
      FRTExec(context);
      break;
    default:
      break;
  }
   switch(addr) {
      case 0x000:
//         LOG("Serial Mode Register write: %02X\n", val);
         context->onchip.SMR = val;
         return;
      case 0x001:
//         LOG("Bit Rate Register write: %02X\n", val);
         context->onchip.BRR = val;
         return;
      case 0x002:
//         LOG("Serial Control Register write: %02X\n", val);

         // If Transmitter is getting disabled, set TDRE
         if (!(val & 0x20))
            context->onchip.SSR |= 0x80;

         context->onchip.SCR = val;
         return;
      case 0x003:
//         LOG("Transmit Data Register write: %02X. PC = %08X\n", val, SH2Core->GetPC(context));
         context->onchip.TDR = val;
         return;
      case 0x004:
//         LOG("Serial Status Register write: %02X\n", val);

         if (context->onchip.SCR & 0x20)
         {
            // Transmitter Mode

            // If the TDRE bit cleared, let's do a transfer
            if (!(val & 0x80))
               SCITransmitByte(context->onchip.TDR);

            // Generate an interrupt if need be here
         }
         return;
      case 0x010:

         context->onchip.TIER = (val & 0x8E) | 0x1;
         SH2EvaluateInterrupt(context);
         return;
      case 0x011:
         context->onchip.FTCSR = (context->onchip.FTCSR & ((val|context->onchip.FTCSRM) & 0x8E)) | (val & 0x1);
         SH2EvaluateInterrupt(context);
         return;
      /* écriture par TEMP : l'octet haut attend dans TEMP, l'écriture de l'octet bas range les
         seize bits d'un coup (manuel SH7604, FRT ; MiSTer, FRT.sv ; Mednafen, sh7095.inc) */
      case 0x012:
      case 0x014:
         context->frtTemp = val;
         return;
      case 0x013:
         context->onchip.FRC.all = (u16)((context->frtTemp << 8) | val);
         context->frtcycles = context->cycles;
         return;
      case 0x015:
         if (!(context->onchip.TOCR & 0x10))
            context->onchip.OCRA = (u16)((context->frtTemp << 8) | val);
         else
            context->onchip.OCRB = (u16)((context->frtTemp << 8) | val);
         return;
      case 0x016:
         context->onchip.TCR = val & 0x83;
         switch (val & 3)
         {
            case 0:
               context->frc.shift = 3;
               break;
            case 1:
               context->frc.shift = 5;
               break;
            case 2:
               context->frc.shift = 7;
               break;
            case 3:
               LOG("FRT external input clock not implemented.\n");
               break;
         }
         return;
      case 0x017:
         context->onchip.TOCR = 0xE0 | (val & 0x13);
         return;
      case 0x060:
         context->onchip.IPRB = (val << 8);
         SH2EvaluateInterrupt(context);
         return;
      case 0x061:
         return;
      case 0x062:
         context->onchip.VCRA = ((val & 0x7F) << 8) | (context->onchip.VCRA & 0x00FF);
         return;
      case 0x063:
         context->onchip.VCRA = (context->onchip.VCRA & 0xFF00) | (val & 0x7F);
         return;
      case 0x064:
         context->onchip.VCRB = ((val & 0x7F) << 8) | (context->onchip.VCRB & 0x00FF);
         return;
      case 0x065:
         context->onchip.VCRB = (context->onchip.VCRB & 0xFF00) | (val & 0x7F);
         return;
      case 0x066:
         context->onchip.VCRC = ((val & 0x7F) << 8) | (context->onchip.VCRC & 0x00FF);
         SH2EvaluateInterrupt(context);
         return;
      case 0x067:
         context->onchip.VCRC = (context->onchip.VCRC & 0xFF00) | (val & 0x7F);
         SH2EvaluateInterrupt(context);
         return;
      case 0x068:
         context->onchip.VCRD = (val & 0x7F) << 8;
         SH2EvaluateInterrupt(context);
         return;
      case 0x069:
         return;
      case 0x071:
         context->onchip.DRCR0 = val & 0x3;
         return;
      case 0x072:
         context->onchip.DRCR1 = val & 0x3;
         return;
      case 0x091:
         // MSTP1 (bit 1) : FRT remis à zéro et arrêté tant que le bit reste à 1 (manuel 14.2.1)
         if ((val & 0x02) && !(context->onchip.SBYCR & 0x02)) SH2FrtReset(context);
         context->onchip.SBYCR = val & 0xDF;
         if (!(val & 0x02)) context->frtcycles = context->cycles;
         return;
      case 0x092:
         context->onchip.CCR = val & 0xCF;
		 if (val & 0x10){
			 InvalidateCache(context);
		 }
		 if ( (context->onchip.CCR & 0x01)  ){
                         enableCache(context);
		 }
		 else{
                         disableCache(context);
		 }
         return;
      case 0x0E0:
         context->onchip.ICR = ((val & 0x1) << 8) | (context->onchip.ICR & 0xFEFF);
         SH2EvaluateInterrupt(context);
         return;
      case 0x0E1:
         context->onchip.ICR = (context->onchip.ICR & 0xFFFE) | (val & 0x1);
         SH2EvaluateInterrupt(context);
         return;
      case 0x0E2:
         context->onchip.IPRA = (val << 8) | (context->onchip.IPRA & 0x00FF);
         SH2EvaluateInterrupt(context);
         return;
      case 0x0E3:
         context->onchip.IPRA = (context->onchip.IPRA & 0xFF00) | (val & 0xF0);
         SH2EvaluateInterrupt(context);
         return;
      case 0x0E4:
         context->onchip.VCRWDT = ((val & 0x7F) << 8) | (context->onchip.VCRWDT & 0x00FF);
         SH2EvaluateInterrupt(context);
         return;
      case 0x0E5:
         context->onchip.VCRWDT = (context->onchip.VCRWDT & 0xFF00) | (val & 0x7F);
         SH2EvaluateInterrupt(context);
         return;
      default:
         LOG("Unhandled Onchip byte write %08X\n", (int)addr);
   }
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL OnchipWriteWord(SH2_struct *context, u32 addr, u16 val) {
  if (SH2AheadBlock(context)) return;   // avance privée : écriture rejouée plus tard
  context->dmacArm = context->cycles;
  SH2TimersCatchUp(context);
  context->frtWake = 0;  // registres modifiés : FRTExec tourne à la prochaine fin de tranche
  if (g_exact_mode) SH2ExactBreak();   // mode exact : la fin de tranche est celle de cette instruction
  switch(addr) {
    case 0x10:
    case 0x11:
    case 0x12:
    case 0x13:
    case 0x14:
    case 0x15:
    case 0x16:
    case 0x17:
    case 0x18:
    case 0x19:
      FRTExec(context);
      break;
    default:
      break;
  }
   switch(addr)
   {
      case 0x060:
         context->onchip.IPRB = val & 0xFF00;
         SH2EvaluateInterrupt(context);
         return;
      case 0x062:
         context->onchip.VCRA = val & 0x7F7F;
         return;
      case 0x064:
         context->onchip.VCRB = val & 0x7F7F;
         return;
      case 0x066:
         context->onchip.VCRC = val & 0x7F7F;
         SH2EvaluateInterrupt(context);
         return;
      case 0x068:
         context->onchip.VCRD = val & 0x7F7F;
         SH2EvaluateInterrupt(context);
         return;
      case 0x080:
         // This and RSTCSR have got to be the most wackiest register
         // mappings I've ever seen

         if (val >> 8 == 0xA5)
         {
            // WTCSR
            switch (val & 7)
            {
               case 0:
                  context->wdt.shift = 1;
                  break;
               case 1:
                  context->wdt.shift = 6;
                  break;
               case 2:
                  context->wdt.shift = 7;
                  break;
               case 3:
                  context->wdt.shift = 8;
                  break;
               case 4:
                  context->wdt.shift = 9;
                  break;
               case 5:
                  context->wdt.shift = 10;
                  break;
               case 6:
                  context->wdt.shift = 12;
                  break;
               case 7:
                  context->wdt.shift = 13;
                  break;
            }

            context->wdt.isenable = (val & 0x20);
            context->wdt.isinterval = (~val & 0x40);

            context->onchip.WTCSR = (context->onchip.WTCSR & (context->onchip.WTCSRM | val) & 0x80) | (val & 0x67);
            context->onchip.WTCSR &= ~0x80;
            if(context->onchip.WTCSR & 0x20){
               context->onchip.SBYCR &= 0x7F;
            }else {
               context->onchip.WTCSR &= ~0x80;
               context->onchip.WTCNT = 0;
            }
            SH2EvaluateInterrupt(context);
         }
         else if (val >> 8 == 0x5A)
         {
            // WTCNT
            if(context->onchip.WTCSR & 0x20)
               context->onchip.WTCNT = (u8)val;
         }
         return;
      case 0x082:
         if (val == 0xA500)
            // clear WOVF bit
            context->onchip.RSTCSR &= 0x7F;
         else if (val >> 8 == 0x5A)
            // RSTE and RSTS bits
            context->onchip.RSTCSR = (context->onchip.RSTCSR & 0x80) | (val & 0x60) | 0x1F;
         return;
      case 0x092:
         context->onchip.CCR = val & 0xCF;
		 if (val & 0x10){
			 InvalidateCache(context);
		 }
		 if ( (context->onchip.CCR & 0x01)  ){
                         enableCache(context);
		 }
		 else{
                         disableCache(context);
		 }
         return;
      case 0x0E0:
         context->onchip.ICR = val & 0x0101;
         SH2EvaluateInterrupt(context);
         return;
      case 0x0E2:
         context->onchip.IPRA = val & 0xFFF0;
         SH2EvaluateInterrupt(context);
         return;
      case 0x0E4:
      case 0x0E5:
         context->onchip.VCRWDT = val & 0x7F7F;
         SH2EvaluateInterrupt(context);
         return;
      case 0x108:
      case 0x128:
         context->onchip.DVCR = val & 0x3;
         SH2EvaluateInterrupt(context);
         return;
      case 0x148:
         context->onchip.BBRA = val & 0xFF;
         return;
      case 0x178:
         context->onchip.BRCR = val & 0xF4DC;
         return;
      default:
         LOG("Unhandled Onchip word write %08X(%04X)\n", (int)addr, val);
         return;
   }
}

//////////////////////////////////////////////////////////////////////////////

/* Diviseur (DIVU) : division signée 32 / 32 (écriture de DVDNT) ou 64 / 32 (écriture de DVDNTL).
   Comportement du cœur MiSTer (DIVU.sv), qui fait la division sans restauration du matériel :
   - le dépassement se décide sur les trois premiers pas (étapes 3 à 5) : diviseur nul, ou, en
     64 bits, les bits de quotient de ces pas qui ne tiennent pas sur 32 bits signés ;
   - en dépassement, DVDNTH reçoit le reste partiel de ces trois pas ; DVDNTL reçoit 7FFFFFFFH ou
     80000000H (signe du quotient) sans OVFIE, le quotient partiel avec OVFIE en 64 bits ; en 32 bits
     avec OVFIE, DVDNTL est le dividende décalé de trois bits ;
   - sinon quotient et reste tronqués vers zéro ; 80000000H / FFFFFFFFH (et 2^31 / -1 en 64 bits
     quand le reste est nul) rend 80000000H sans dépassement.
   Mednafen (sh7095.inc, DIVU_S32_S32, DIVU_S64_S32) donne les mêmes résultats, sauf un quotient de
   -2^31 exact en 64 bits, qu'il compte en dépassement : MiSTer l'emporte (ÉCART À MEDNAFEN). Aucune
   division de l'hôte ne peut déborder ici (INT_MIN / -1 est un dépassement ou un cas à part) :
   Kronos s'arrêtait en SIGFPE sur 80000000H / FFFFFFFFH, en 32 comme en 64 bits (banc matériel).
   Durée : 39 cycles, 7 en dépassement (étapes du cœur MiSTer). */
static void SH2Divide(SH2_struct *context, int div64, u32 val)
{
   const u32 dvsr = context->onchip.DVSR;
   const u32 h = div64 ? context->onchip.DVDNTH : (u32)((s32)val >> 31);
   const u64 dividend = ((u64)h << 32) | val;
   const int dsign = dvsr >> 31, qsign = (int)(h >> 31) ^ dsign;
   u64 t = dividend;
   int sub = !qsign, t1 = 0, t2 = 0, x, ovf;
   for (x = 0; x < 3; x++) {
      t = sub ? t - ((u64)dvsr << 32) : t + ((u64)dvsr << 32);
      sub = !((int)(t >> 63) ^ dsign);
      t = (t << 1) | (u64)sub;
      if (x == 0) t1 = sub;
      if (x == 1) t2 = sub;
   }
   ovf = (dvsr == 0) || (div64 && ((t1 != t2) || ((t1 != qsign) && (t2 != qsign))));
   if (ovf) {
      context->divcycles = context->cycles + 7;
      context->onchip.DVDNTH = (u32)(t >> 32);
      if (!(context->onchip.DVCR & 2))
         context->onchip.DVDNTL = 0x7FFFFFFFu + (u32)qsign;
      else
         context->onchip.DVDNTL = (u32)t;
      context->onchip.DVCR |= 1;
      SH2EvaluateInterrupt(context);
   } else {
      context->divcycles = context->cycles + 39;
      if (!div64) {
         if (dvsr == 0xFFFFFFFF && val == 0x80000000) {
            context->onchip.DVDNTL = 0x80000000;
            context->onchip.DVDNTH = 0;
         } else {
            context->onchip.DVDNTL = (u32)((s32)val / (s32)dvsr);
            context->onchip.DVDNTH = (u32)((s32)val % (s32)dvsr);
         }
      } else {
         /* le dépassement écarte 8000000000000000H / FFFFFFFFH */
         context->onchip.DVDNTL = (u32)((s64)dividend / (s32)dvsr);
         context->onchip.DVDNTH = (u32)((s64)dividend % (s32)dvsr);
      }
   }
   context->onchip.DVDNT = context->onchip.DVDNTL;
   context->onchip.DVDNTUL = context->onchip.DVDNTL;
   context->onchip.DVDNTUH = context->onchip.DVDNTH;
}

void FASTCALL OnchipWriteLong(SH2_struct *context, u32 addr, u32 val)  {
  if (SH2AheadBlock(context)) return;   // avance privée : écriture rejouée plus tard
  context->dmacArm = context->cycles;
  SH2TimersCatchUp(context);
  context->frtWake = 0;  // registres modifiés : FRTExec tourne à la prochaine fin de tranche
  if (g_exact_mode) SH2ExactBreak();   // mode exact : la fin de tranche est celle de cette instruction
  switch(addr) {
    case 0x10:
    case 0x11:
    case 0x12:
    case 0x13:
    case 0x14:
    case 0x15:
    case 0x16:
    case 0x17:
    case 0x18:
    case 0x19:
      FRTExec(context);
      break;
    default:
      break;
  }
   switch (addr)
   {
   case 0x010:
     context->onchip.TIER = (val & 0x8E) | 0x1;
     SH2EvaluateInterrupt(context);
     break;
   case 0x060:
     context->onchip.IPRB = val & 0xFF00;
     SH2EvaluateInterrupt(context);
     break;
      case 0x100:
      case 0x120:
        context->cycles += MAX((int)context->divcycles - (int)context->cycles,0);
         context->onchip.DVSR = val;
         return;
      case 0x104: // 32-bit / 32-bit divide operation
      case 0x124:
         SH2Divide(context, 0, val);
         return;
      case 0x108:
      case 0x128:
         context->onchip.DVCR = val & 0x3;
         SH2EvaluateInterrupt(context);
         return;
      case 0x10C:
      case 0x12C:
         context->onchip.VCRDIV = val & 0xFFFF;
         SH2EvaluateInterrupt(context);
         return;
      case 0x110:
      case 0x130:
         context->cycles += MAX((int)context->divcycles - (int)context->cycles,0);
         context->onchip.DVDNTH = val;
         return;
      case 0x114:
      case 0x134: // 64-bit / 32-bit divide operation
         SH2Divide(context, 1, val);
         return;
      case 0x118:
      case 0x138:
         context->cycles += MAX((int)context->divcycles - (int)context->cycles,0);
         context->onchip.DVDNTUH = val;
         return;
      case 0x11C:
      case 0x13C:
         context->cycles += MAX((int)context->divcycles - (int)context->cycles,0);
         context->onchip.DVDNTUL = val;
         return;
      case 0x140:
         context->onchip.BARA.all = val;
         return;
      case 0x144:
         context->onchip.BAMRA.all = val;
         return;
      case 0x180:
         context->onchip.SAR0 = val;
         return;
      case 0x184:
         context->onchip.DAR0 = val;
         return;
      case 0x188:
         context->onchip.TCR0 = val & 0xFFFFFF;
         return;
      case 0x18C:
        if (context->onchip.TCR0 != 0) {
          DMAProc(context, 0x7FFFFFFF);
        }
//         context->onchip.CHCR0 = val & 0xFFFF;

         context->onchip.CHCR0 = (val & ~2) | (context->onchip.CHCR0 & (val| context->onchip.CHCR0M) & 2);
         SH2EvaluateInterrupt(context);

         // If the DMAOR DME bit is set and AE and NMIF bits are cleared,
         // and CHCR's DE bit is set and TE bit is cleared,
         // do a dma transfer
         if ((context->onchip.DMAOR & 7) == 1 && (val & 0x3) == 1) {
            context->dma_ch0.copy_clock = 0;
            DMAExec(context);
         }
         return;
      case 0x190:
         context->onchip.SAR1 = val;
         return;
      case 0x194:
         context->onchip.DAR1 = val;
         return;
      case 0x198:
         context->onchip.TCR1 = val & 0xFFFFFF;
         return;
      case 0x19C:
        if (context->onchip.TCR1 != 0) {
          DMAProc(context, 0x7FFFFFFF);
        }
//         context->onchip.CHCR1 = val & 0xFFFF;

         context->onchip.CHCR1 = (val & ~2) | (context->onchip.CHCR1 & (val| context->onchip.CHCR1M) & 2);
         SH2EvaluateInterrupt(context);

         // If the DMAOR DME bit is set and AE and NMIF bits are cleared,
         // and CHCR's DE bit is set and TE bit is cleared,
         // do a dma transfer
         if ((context->onchip.DMAOR & 7) == 1 && (context->onchip.CHCR1 & 0x3) == 1) {
            context->dma_ch1.copy_clock = 0;
            DMAExec(context);
         }
         return;
      case 0x1A0:
         context->onchip.VCRDMA0 = val & 0xFFFF;
         SH2EvaluateInterrupt(context);
         return;
      case 0x1A8:
         context->onchip.VCRDMA1 = val & 0xFFFF;
         SH2EvaluateInterrupt(context);
         return;
      case 0x1B0:
         context->onchip.DMAOR = val & 0xF;

         // If the DMAOR DME bit is set and AE and NMIF bits are cleared,
         // and CHCR's DE bit is set and TE bit is cleared,
         // do a dma transfer
         if ((val & 7) == 1)
            DMAExec(context);
         return;
      case 0x1E0:
      case 0x1E4:
      case 0x1E8:
      case 0x1EC:
      case 0x1F0:
      case 0x1F4:
      case 0x1F8:
         // registres du BSC : écriture en mot long avec A55AH dans les 16 bits hauts, sinon sans effet
         // (manuel SH7604, 7.2)
         if ((val >> 16) != 0xA55A) return;
         SH2RtcSync(context);
         break;
   }
   switch (addr) {
      case 0x1E0:
         context->onchip.BCR1 &= 0x8000;
         context->onchip.BCR1 |= val & 0x1FF7;
         return;
      case 0x1E4:
         context->onchip.BCR2 = val & 0xFC;
         return;
      case 0x1E8:
         context->onchip.WCR = val;
         return;
      case 0x1EC:
         context->onchip.MCR = val & 0xFEFC;
         return;
      case 0x1F0:
         // CMF s'efface en écrivant 0 (après l'avoir lu à 1) ; CMIE et CKS2-0 en lecture-écriture
         context->onchip.RTCSR = (context->onchip.RTCSR & val & 0x80) | (val & 0x78);
         return;
      case 0x1F4:
         context->onchip.RTCNT = val & 0xFF;
         return;
      case 0x1F8:
         context->onchip.RTCOR = val & 0xFF;
         return;
      default:
         LOG("Unhandled Onchip long write %08X,%08X\n", (int)addr, val);
         break;
   }
}

//////////////////////////////////////////////////////////////////////////////
// Cache (SH7604 Hardware Manual, section 8 ; écarts restants dans
// docs/modernisation/CACHE_SH2.md). Par processeur : 64 entrées de 4 voies de 16 octets,
// un bit de validité par voie, 6 bits de LRU par entrée. cacheData est à la fois le contenu
// des voies et le tableau de données de la zone 0xC0000000.

#define CACHE_LINE(addr) (((addr) >> 4) & 0x3F)
#define CACHE_TAG(addr) (((addr) >> 10) & 0x7FFFF)

// Table 8.3 : LRU après un accès à la voie.
static INLINE void UpdateLRU(SH2_struct *context, u32 line, int way) {
  switch (way) {
    case 0: context->cacheLRU[line] &= 0x07; break;
    case 1: context->cacheLRU[line] = (context->cacheLRU[line] & 0x19) | 0x20; break;
    case 2: context->cacheLRU[line] = (context->cacheLRU[line] & 0x2A) | 0x14; break;
    default: context->cacheLRU[line] |= 0x0B; break;
  }
}

// Table 8.4 : voie à remplacer. En mode deux voies (bit TW), seules les voies 3 et 2.
static INLINE int getLRU(SH2_struct *context, u32 line) {
  const u8 lru = context->cacheLRU[line];
  if (context->onchip.CCR & 0x08) return (lru & 1) ? 2 : 3;
  if ((lru & 0x38) == 0x38) return 0;
  if ((lru & 0x26) == 0x06) return 1;
  if ((lru & 0x15) == 0x01) return 2;
  if ((lru & 0x0B) == 0x00) return 3;
  // valeur de LRU qu'aucune suite d'accès ne produit (écrite par le tableau d'adresses) :
  // le manuel ne dit pas quelle voie est prise. PROVISOIRE : la voie 3.
  return 3;
}

// Voie de l'entrée qui contient l'étiquette, -1 si aucune. Les quatre voies sont comparées,
// même en mode deux voies (8.4.5).
static INLINE int cacheFind(SH2_struct *context, u32 line, u32 tag) {
  const u8 valid = context->cacheValid[line];
  int way;
  for (way = 0; way < 4; way++)
    if (((valid >> way) & 1) && (context->cacheTagArray[line][way] == tag)) return way;
  return -1;
}

static INLINE u32 cacheLineRead(const u8 *l, u32 byte, int size) {
  if (size == 1) return T2ReadByte((u8 *)l, byte);
  if (size == 2) return T2ReadWord((u8 *)l, byte);
  return T2ReadLong((u8 *)l, byte);
}
static INLINE void cacheLineWrite(u8 *l, u32 byte, u32 val, int size) {
  if (size == 1) T2WriteByte(l, byte, val);
  else if (size == 2) T2WriteWord(l, byte & ~1u, val);
  else T2WriteLong(l, byte & ~3u, val);
}

// Le cache contient aussi des instructions (8.1) : le code décodé par l'interpréteur pour une
// ligne en cache reflète le contenu de la ligne, pour une ligne absente celui de la mémoire.
// Quand une ligne entre ou sort du cache, ce qui est décodé pour elle est oublié pour ce
// processeur (sh2int.c).
extern void SH2KronosCodeLineChanged(SH2_struct *context, u32 addr);
static INLINE u32 cacheLineAddr(SH2_struct *context, u32 line, int way) {
  return (context->cacheTagArray[line][way] << 10) | (line << 4);
}

// Une voie valide quitte le cache (remplacement, purge) : le code décodé pour ses adresses a
// été lu dans la ligne, qui valait la mémoire sauf si une écriture a été gardée hors du cache
// (cacheKept). Seulement dans ce cas il est oublié : la mémoire, que le processeur lira
// désormais, n'est plus ce qui a été décodé.
static INLINE void cacheWayLeaves(SH2_struct *context, u32 line, int way) {
  if (((context->cacheValid[line] & context->cacheKept[line]) >> way) & 1)
    SH2KronosCodeLineChanged(context, cacheLineAddr(context, line, way));
  context->cacheKept[line] &= (u8)~(1 << way);
}

// Défaut de cache : choisit la voie (8.4.5), la remplit par quatre lectures de mots longs,
// celui qui contient l'adresse demandée en dernier (8.4.1). Rend la voie.
static int cacheFill(SH2_struct *context, u8 *memory, u32 addr) {
  const u32 line = CACHE_LINE(addr);
  int way, i;
  SH2BusWait(context);
  {
    const u32 q = busMiss[sh2MemKind[(addr >> 16) & 0xFFF]] + (context->isslave ? 4 * SLAVE_READ_Q : 0);   // quatre lectures
    if (g_bus_arb) SH2BusClaim(context, q);
    SH2BusQuarters(context, q);
  }
  context->cacheMisses++;
  way = getLRU(context, line);
  { static int ct = -1; static u32 cf;   // KRONOS_CTRACE=image : remplissages du cache (étude)
    if (ct < 0) { const char *e = getenv("KRONOS_CTRACE"); ct = e != NULL; cf = e ? (u32)atoi(e) : 0; }
    if (ct && yabsys.frame_count == cf)
      fprintf(stderr, "[cache] %d %u remplit %08x ligne %u voie %d (avant %05x) lru %02x\n", context->isslave, context->cycles + (u32)context->frameOff, addr, line, way,
              (unsigned)context->cacheTagArray[line][way], context->cacheLRU[line]); }
  cacheWayLeaves(context, line, way);
  context->cacheTagArray[line][way] = CACHE_TAG(addr);
  context->cacheValid[line] |= (u8)(1 << way);
  UpdateLRU(context, line, way);
  for (i = 1; i <= 4; i++) {
    const u32 a = (addr & ~0xFu) | (((addr & 0xC) + 4 * (u32)i) & 0xC);
    T2WriteLong(context->cacheData[line][way], a & 0xC, ReadLongList[(a >> 16) & 0xFFF](context, memory, a));
  }
  return way;
}

// La ligne qui contient l'adresse est-elle dans le cache de ce processeur ?
int SH2CacheHasLine(SH2_struct *context, u32 addr) {
  return cacheFind(context, CACHE_LINE(addr), CACHE_TAG(addr)) >= 0;
}

// Une écriture en mémoire est gardée hors de ce cache (sh2int.c, keepLine) : la ligne, si elle
// est là, peut maintenant différer de la mémoire. Rend 1 si la ligne est en cache.
int SH2CacheKeepLine(SH2_struct *context, u32 addr) {
  const u32 line = CACHE_LINE(addr);
  const int way = cacheFind(context, line, CACHE_TAG(addr));
  if (way < 0) return 0;
  context->cacheKept[line] |= (u8)(1 << way);
  return 1;
}

// Mot d'instruction lu dans le cache, sans effet (le décodage relit ce que SH2CacheFetch vient
// d'amener) ; 0 si la ligne n'est pas là.
int SH2CacheLineWord(SH2_struct *context, u32 addr, u16 *op) {
  const int way = cacheFind(context, CACHE_LINE(addr), CACHE_TAG(addr));
  if (way < 0) return 0;
  *op = T2ReadWord(context->cacheData[CACHE_LINE(addr)][way], addr & 0xE);
  return 1;
}

// Lecture d'instruction en zone cachée, cache émulé et allumé : un accès par mot long lu
// (deux instructions) ou par cible de saut. Succès : LRU ; défaut : remplissage, sauf bit ID
// (8.2) où le mot est lu sur le bus sans remplacement.
void SH2CacheFetch(SH2_struct *context, u32 pc) {
  const u32 line = CACHE_LINE(pc);
  int way;
  if (((pc & 2) == 0) || (pc != context->fetchNext)) {
    way = cacheFind(context, line, CACHE_TAG(pc));
    if (way >= 0) {
      UpdateLRU(context, line, way);
      { /* KRONOS_CACHE_STALE=1 : instructions lues dans une voie qui ne suit plus la mémoire */
        static int dbg = -1; static int shown = 0;
        if (dbg < 0) dbg = getenv("KRONOS_CACHE_STALE") != NULL;
        if (dbg && shown < 40) {
          const u32 m = T2ReadLong(*(MemoryBuffer[(pc >> 16) & 0xFFF]), pc & 0xFFFFC), c = T2ReadLong(context->cacheData[line][way], pc & 0xC);
          if (m != c) { shown++; fprintf(stderr, "[cache] %s exécute %08x : voie %08x, mémoire %08x, image %u\n", context->isslave ? "esclave" : "maître", pc, c, m, yabsys.frame_count); }
        }
      }
    }
    else {
      if (SH2AheadBlock(context)) {   // avance privée : défaut, instruction rejouée plus tard
        static int ct = -1; static u32 cf;
        if (ct < 0) { const char *e = getenv("KRONOS_CTRACE"); ct = e != NULL; cf = e ? (u32)atoi(e) : 0; }
        if (ct && yabsys.frame_count == cf) fprintf(stderr, "[cache] %d %u avance arrêtée sur la lecture d'instruction %08x\n", context->isslave, context->cycles + (u32)context->frameOff, pc);
        return;
      }
      SH2_DMA_STALL(context, pc);   // défaut : la lecture sort sur le bus
      if (context->dmaStall) return;
      if (context->onchip.CCR & 0x02) SH2BusRead(context, sh2MemKind[(pc >> 16) & 0xFFF], 4);
      else cacheFill(context, *(MemoryBuffer[(pc >> 16) & 0xFFF]), pc);
    }
  }
  context->fetchNext = pc + 2;
}

// Toutes les lignes valides changent de rôle (purge, cache allumé ou éteint) : le code décodé
// qui leur correspond est oublié.
static void cacheAllLinesChanged(SH2_struct *ctx) {
  u32 line;
  int way;
  for (line = 0; line < 64; line++)
    for (way = 0; way < 4; way++)
      if ((ctx->cacheValid[line] >> way) & 1) SH2KronosCodeLineChanged(ctx, cacheLineAddr(ctx, line, way));
}

/* Recompilateur (sh2dyn.c) : lecture de donnée en zone cachée servie par le cache, sans le détour
   par SH2MappedMemoryRead* (aiguillage, attente de DMA, pointeurs de fonction). Rend 0, sans aucun
   effet, si la ligne n'est pas là : l'appelant prend alors le chemin ordinaire. Mêmes effets que
   ce chemin sur un succès : fin d'accès au bus du processeur (ABUS_ACCESS), LRU, coût d'un succès.
   À appeler seulement cache émulé allumé et adresse dans la partition 000 (toute cachée, 8.3). */
int SH2CacheReadFast(SH2_struct *context, u32 addr, int size, u32 *val) {
  const u32 line = CACHE_LINE(addr);
  const int way = cacheFind(context, line, CACHE_TAG(addr));
  if (way < 0) return 0;
  if (context->isAccessingCPUBUS != 0) SH2UpdateABusAccess(context, 0);
  UpdateLRU(context, line, way);
  SH2BusQuarters(context, BUS_HIT);
  *val = cacheLineRead(context->cacheData[line][way], addr & 0xF, size);
  return 1;
}

// Lecture en zone cachée, cache allumé (8.4.1).
static u32 CacheRead(SH2_struct *context, u8 *memory, u32 addr, int size) {
  const u32 line = CACHE_LINE(addr), tag = CACHE_TAG(addr), byte = addr & 0xF;
  int way = cacheFind(context, line, tag);
  int i;
  if (way >= 0) {
    UpdateLRU(context, line, way);
    SH2BusQuarters(context, BUS_HIT);
    { /* KRONOS_CACHE_STALE=1 : signale les lectures où la voie ne contient plus ce qu'il y a en
         mémoire (attendu sur le matériel aussi ; outil pour comprendre un jeu) */
      static int dbg = -1; static int shown = 0;
      if (dbg < 0) dbg = getenv("KRONOS_CACHE_STALE") != NULL;
      if (dbg && shown < 40) {
        const u32 m = T2ReadLong(memory, addr & 0xFFFFC), c = T2ReadLong(context->cacheData[line][way], byte & 0xC);
        if (m != c) { shown++; fprintf(stderr, "[cache] %s lit %08x : voie %08x, mémoire %08x, PC %08x, image %u\n", context->isslave ? "esclave" : "maître", addr, c, m, context->regs.PC, yabsys.frame_count); }
      }
    }
    return cacheLineRead(context->cacheData[line][way], byte, size);
  }
  SH2UpdateABusAccess(context, 1);   // l'accès sort sur le bus
  SH2_DMA_STALL(context, addr);
  if (SH2_BUS_STALLED(context)) return 0;   // instruction rejouée (SH2_BUS_STALLED)
  if (context->onchip.CCR & 0x04) {
    SH2BusRead(context, sh2MemKind[(addr >> 16) & 0xFFF], size);
    // bit OD : pas de remplacement sur un défaut en lecture de donnée ; la donnée est lue
    // en mémoire et rendue directement (8.4.5)
    if (size == 1) return ReadByteList[(addr >> 16) & 0xFFF](context, memory, addr);
    if (size == 2) return ReadWordList[(addr >> 16) & 0xFFF](context, memory, addr);
    return ReadLongList[(addr >> 16) & 0xFFF](context, memory, addr);
  }
  way = cacheFill(context, memory, addr);
  (void)i; (void)tag;
  return cacheLineRead(context->cacheData[line][way], byte, size);
}
u8 CacheReadByte(SH2_struct *context, u8 *memory, u32 addr) { return (u8)CacheRead(context, memory, addr, 1); }
u16 CacheReadWord(SH2_struct *context, u8 *memory, u32 addr) { return (u16)CacheRead(context, memory, addr, 2); }
u32 CacheReadLong(SH2_struct *context, u8 *memory, u32 addr) { return CacheRead(context, memory, addr, 4); }

// Écriture en zone cachée, cache allumé (8.4.2) : toujours en mémoire, et dans la voie si
// l'étiquette y est.
static void CacheWrite(SH2_struct *context, u8 *mem, u32 addr, u32 val, int size) {
  const u32 line = CACHE_LINE(addr);
  const int way = cacheFind(context, line, CACHE_TAG(addr));
  if (way >= 0) {
    UpdateLRU(context, line, way);
    cacheLineWrite(context->cacheData[line][way], addr & 0xF, val, size);
  }
  SH2UpdateABusAccess(context, 1);
  SH2_DMA_STALL(context, addr);
  if (SH2_BUS_STALLED(context)) return;   // instruction rejouée (SH2_BUS_STALLED)
  if (size == 1) WriteByteList[(addr >> 16) & 0xFFF](context, mem, addr, val);
  else if (size == 2) WriteWordList[(addr >> 16) & 0xFFF](context, mem, addr, val);
  else WriteLongList[(addr >> 16) & 0xFFF](context, mem, addr, val);
}
void CacheWriteByte(SH2_struct *context, u8 *mem, u32 addr, u8 val) { CacheWrite(context, mem, addr, val, 1); }
void CacheWriteWord(SH2_struct *context, u8 *mem, u32 addr, u16 val) { CacheWrite(context, mem, addr, val, 2); }
void CacheWriteLong(SH2_struct *context, u8 *mem, u32 addr, u32 val) { CacheWrite(context, mem, addr, val, 4); }

// Purge totale (bit CP de CCR, 8.4.6) : bits de validité et LRU à zéro.
void InvalidateCache(SH2_struct *ctx) {
  u32 line;
  int way;
  for (line = 0; line < 64; line++)
    for (way = 0; way < 4; way++) cacheWayLeaves(ctx, line, way);
  memset(ctx->cacheLRU, 0, sizeof(ctx->cacheLRU));
  memset(ctx->cacheValid, 0, sizeof(ctx->cacheValid));
}

// Bit CE de CCR. Chaque processeur a son cache ; l'éteindre ne le vide pas (8.2).
extern void (*SH2CacheStateHook)(SH2_struct *context);   // le dynarec suit l'état du cache (sh2int.c)
// Le cache est toujours émulé (demande de Francois, 5 décembre 2026) : l'option libretro
// « kronos_usecache » n'a plus d'effet.
void enableCache(SH2_struct *context) {
  if (!context->cacheCE && SH2CacheStateHook) SH2CacheStateHook(context);
  context->cacheCE = 1;
  if (!context->cacheOn) {
    // cache éteint, les écritures ne mettaient pas les lignes à jour : toutes peuvent différer
    // de la mémoire
    cacheAllLinesChanged(context);
    memcpy(context->cacheKept, context->cacheValid, sizeof(context->cacheKept));
  }
  context->cacheOn = 1;
}
void disableCache(SH2_struct *context) {
  if (context->cacheCE && SH2CacheStateHook) SH2CacheStateHook(context);
  context->cacheCE = 0;
  if (context->cacheOn) cacheAllLinesChanged(context);
  context->cacheOn = 0;
}

// Purge associative (zone 0x4..., 8.4.7) : la ligne qui contient l'adresse, si elle est en
// cache, devient invalide. Deux cycles.
void CacheInvalidate(SH2_struct *context, u32 addr) {
  const u32 line = CACHE_LINE(addr);
  const int way = cacheFind(context, line, CACHE_TAG(addr));
  if (way >= 0) { cacheWayLeaves(context, line, way); context->cacheValid[line] &= (u8)~(1 << way); }
  context->cycles += 2;
}

//////////////////////////////////////////////////////////////////////////////
// Tableau d'adresses (zone 0x6..., 8.4.9), voie choisie par les bits W1-W0 de CCR.
// Lecture : étiquette en 28-10, LRU en 9-4, V en 2.

u32 FASTCALL AddressArrayReadLong(SH2_struct *context, u32 addr) {
  const u32 line = CACHE_LINE(addr);
  const int way = (context->onchip.CCR >> 6) & 0x3;
  return ((context->cacheTagArray[line][way] & 0x7FFFF) << 10) | ((u32)(context->cacheLRU[line] & 0x3F) << 4)
       | ((u32)((context->cacheValid[line] >> way) & 1) << 2);
}

// Écriture : étiquette et V pris dans l'adresse, LRU dans la donnée.
void FASTCALL AddressArrayWriteLong(SH2_struct *context, u32 addr, u32 val) {
  const u32 line = CACHE_LINE(addr);
  const int way = (context->onchip.CCR >> 6) & 0x3;
  context->cacheLRU[line] = (val >> 4) & 0x3F;
  if ((context->cacheValid[line] >> way) & 1) SH2KronosCodeLineChanged(context, cacheLineAddr(context, line, way));
  if (addr & 0x4) SH2KronosCodeLineChanged(context, (CACHE_TAG(addr) << 10) | (line << 4));
  context->cacheTagArray[line][way] = CACHE_TAG(addr);
  if (addr & 0x4) context->cacheValid[line] |= (u8)(1 << way);
  else context->cacheValid[line] &= (u8)~(1 << way);
}

//////////////////////////////////////////////////////////////////////////////
// Tableau de données (zone 0xC..., 8.4.8) : la mémoire même des voies, voie v en v * 0x400.

#define DATA_ARRAY_LINE(context, addr) ((context)->cacheData[CACHE_LINE(addr)][((addr) >> 10) & 0x3])

u8 FASTCALL DataArrayReadByte(SH2_struct *context, u32 addr) { return (u8)cacheLineRead(DATA_ARRAY_LINE(context, addr), addr & 0xF, 1); }
u16 FASTCALL DataArrayReadWord(SH2_struct *context, u32 addr) { return (u16)cacheLineRead(DATA_ARRAY_LINE(context, addr), addr & 0xF, 2); }
u32 FASTCALL DataArrayReadLong(SH2_struct *context, u32 addr) { return cacheLineRead(DATA_ARRAY_LINE(context, addr), addr & 0xF, 4); }
// Écrire le tableau de données change le contenu d'une voie : si elle est valide, le code
// décodé pour ses adresses est oublié et la voie ne suit plus la mémoire.
static void dataArrayWayChanged(SH2_struct *context, u32 addr) {
  const u32 line = CACHE_LINE(addr);
  const int way = (addr >> 10) & 0x3;
  if ((context->cacheValid[line] >> way) & 1) {
    SH2KronosCodeLineChanged(context, cacheLineAddr(context, line, way));
    context->cacheKept[line] |= (u8)(1 << way);
  }
}
void FASTCALL DataArrayWriteByte(SH2_struct *context, u32 addr, u8 val) { dataArrayWayChanged(context, addr); cacheLineWrite(DATA_ARRAY_LINE(context, addr), addr & 0xF, val, 1); }
void FASTCALL DataArrayWriteWord(SH2_struct *context, u32 addr, u16 val) { dataArrayWayChanged(context, addr); cacheLineWrite(DATA_ARRAY_LINE(context, addr), addr & 0xF, val, 2); }
void FASTCALL DataArrayWriteLong(SH2_struct *context, u32 addr, u32 val) { dataArrayWayChanged(context, addr); cacheLineWrite(DATA_ARRAY_LINE(context, addr), addr & 0xF, val, 4); }

//////////////////////////////////////////////////////////////////////////////

/* FRT remis à son état de départ : arrêt de module (SBYCR MSTP1) et sortie de la veille profonde
   (manuel SH7604, 14.2.1 et table 14.3 ; le vecteur dans l'INTC est gardé) */
void SH2FrtReset(SH2_struct *context)
{
   context->onchip.TIER = 0x01;
   context->onchip.FTCSR = 0x00;
   context->onchip.FTCSRM = 0x00;
   context->onchip.FRC.all = 0x0000;
   context->onchip.OCRA = 0xFFFF;
   context->onchip.OCRB = 0xFFFF;
   context->onchip.TCR = 0x00;
   context->onchip.TOCR = 0xE0;
   context->onchip.FICR = 0x0000;
   context->frc.shift = 3;
   context->frc.leftover = 0;
   context->frtcycles = context->cycles;
   context->frtWake = 0;
}

/* Compteur de rafraîchissement du BSC (manuel SH7604, 7.2.6 à 7.2.8) : RTCNT compte à l'horloge choisie
   par CKS2-0 de RTCSR (arrêt, φ/4, 16, 64, 256, 1024, 2048, 4096) ; quand il atteint RTCOR, CMF (bit 7 de
   RTCSR) monte et RTCNT repart de 0. Tenu à jour à chaque accès, et à chaque fin de tranche quand CMIE est posé (interruption par le
   vecteur BCMV de VCRWDT). */
static void SH2RtcSync(SH2_struct *context)
{
   static const u8 decal[8] = {0, 2, 4, 6, 8, 10, 11, 12};
   const u32 cks = (context->onchip.RTCSR >> 3) & 7;
   u32 n, el;
   if (cks == 0) { context->rtccycles = context->cycles; return; }
   el = (context->cycles - context->rtccycles) + context->rtcleft;
   n = el >> decal[cks];
   context->rtcleft = el & ((1u << decal[cks]) - 1);
   context->rtccycles = context->cycles;
   if (n == 0) return;
   {
      u32 cnt = context->onchip.RTCNT & 0xFF, cor = context->onchip.RTCOR & 0xFF;
      if (cnt <= cor && cnt + n >= cor) {
         context->onchip.RTCSR |= 0x80;
         n -= cor - cnt;
         cnt = cor ? n % cor : 0;
      } else cnt = (cnt + n) & 0xFF;
      context->onchip.RTCNT = (u16)cnt;
   }
}

void FRTExec(SH2_struct *context)
{
   u32 frcold;
   u32 frctemp;
   u32 mask;

   u32 cycles = context->cycles - context->frtcycles;

   context->frtcycles = context->cycles;
   if (context->onchip.SBYCR & 0x02) { context->frc.leftover = 0; return; }   // MSTP1 : horloge coupée

   frcold = frctemp = (u32)context->onchip.FRC.all;
   mask = (1 << context->frc.shift) - 1;

   // Increment FRC
   frctemp += ((cycles + context->frc.leftover) >> context->frc.shift);
   context->frc.leftover = (cycles + context->frc.leftover) & mask;

   // Check to see if there is or was a Output Compare A match
   if ((frctemp >= context->onchip.OCRA) && (frcold < context->onchip.OCRA) && ((context->onchip.FTCSR & 0x8)==0))
   {
      // Do we need to clear the FRC?
      if (context->onchip.FTCSR & 0x1)
      {
         frctemp = 0;
         context->frc.leftover = (context->frc.leftover+((frctemp-context->onchip.OCRA) << context->frc.shift));
      }

      // Set OCFA flag
      context->onchip.FTCSR |= 0x8;
      context->onchip.FTCSRM |= 0x8;
      SH2EvaluateInterrupt(context);
   }

   // Check to see if there is or was a Output Compare B match
   if ((frctemp >= context->onchip.OCRB) && (frcold < context->onchip.OCRB) && ((context->onchip.FTCSR & 0x4)==0))
   {
      // Set OCFB flag
      context->onchip.FTCSR |= 0x4;
      context->onchip.FTCSRM |= 0x4;
      SH2EvaluateInterrupt(context);
   }

   // If FRC overflows, set overflow flag
   if (frctemp > 0xFFFF) {
     if ((context->onchip.FTCSR & 0x2)== 0x0)
     {
       context->onchip.FTCSR |= 0x2;
       context->onchip.FTCSRM |= 0x2;
       SH2EvaluateInterrupt(context);
     }
     frctemp = 0;
     context->frc.leftover = (context->frc.leftover+((frctemp>>16) << context->frc.shift));
   }

   // Write new FRC value
   context->onchip.FRC.all = frctemp;

   // Prochain événement possible : comparaison A ou B (si le drapeau est encore à zéro et
   // que le compteur est en dessous), sinon débordement. D'ici là, FRTExec est additif et
   // SH2Exec peut le sauter.
   if (context->frc.leftover > mask) {
      context->frtWake = 0;  // reste hors norme (remise à zéro sur comparaison A) : pas de saut
   } else {
      u32 target = 0x10000;
      if (((context->onchip.FTCSR & 0x8)==0) && (frctemp < context->onchip.OCRA) && (context->onchip.OCRA < target)) target = context->onchip.OCRA;
      if (((context->onchip.FTCSR & 0x4)==0) && (frctemp < context->onchip.OCRB) && (context->onchip.OCRB < target)) target = context->onchip.OCRB;
      context->frtWake = ((target - frctemp) << context->frc.shift) - context->frc.leftover;
   }
}

//////////////////////////////////////////////////////////////////////////////

void WDTExec(SH2_struct *context) {
   u32 wdttemp;
   u32 mask;

   u32 cycles = context->cycles - context->wdtcycles;

   context->wdtcycles = context->cycles;

   if ((!context->wdt.isenable) || (context->onchip.WTCSR & 0x80) || (context->onchip.RSTCSR & 0x80))
      return;

   wdttemp = (u32)context->onchip.WTCNT;
   mask = (1 << context->wdt.shift) - 1;
   wdttemp += ((cycles + context->wdt.leftover) >> context->wdt.shift);
   context->wdt.leftover = (cycles + context->wdt.leftover) & mask;

   // Are we overflowing?
   if (wdttemp > 0xFF)
   {
      // Obviously depending on whether or not we're in Watchdog or Interval
      // Modes, they'll handle an overflow differently.
      if ((context->onchip.WTCSR & 0x80)==0) {
        if (context->wdt.isinterval)
        {
          // Interval Timer Mode

          // Set OVF flag
          context->onchip.WTCSR |= 0x80;
          SH2EvaluateInterrupt(context);
        }
        else
        {
          // Mode chien de garde : WOVF (RSTCSR bit 7) monte (manuel du SH7604, 12.3.1 ; banc matériel,
          // rom/sh2_suite.c). À FAIRE : la remise à zéro du processeur quand RSTE vaut 1.
          context->onchip.RSTCSR |= 0x80;
        }
      }
   }

   // Write new WTCNT value
   context->onchip.WTCNT = (u8)wdttemp;
}

//////////////////////////////////////////////////////////////////////////////

void DMAExec(SH2_struct *context) {
  DMAProc(context, 200);
}

int DMAProc(SH2_struct *context, int cycles ){

   // DME (bit 0 de DMAOR) à 0, ou AE / NMIF : aucune voie ne transfère (manuel SH7604, 9.2.5)
   if ((context->onchip.DMAOR & 0x7) != 0x1)
      return 0;
   if (context->onchip.SBYCR & 0x10)   // MSTP4 : horloge du DMAC coupée, état gardé (manuel 14.2.1)
      return 0;


   if ( ((context->onchip.CHCR0 & 0x3)==0x01)  && ((context->onchip.CHCR1 & 0x3)==0x01) ) { // both channel wants DMA
      if (context->onchip.DMAOR & 0x8) { // round robin priority

        if ((context->onchip.CHCR0 & 0x08) == 0) { cycles <<= 1; } //Dual Chanel

        /* les voies passent tour à tour, unité par unité (manuel 9.3.4) : la tranche est donnée par petits
           pas de 8 cycles à l'une puis à l'autre */
        {
          int reste;
          for (reste = cycles; reste > 0; reste -= 8) {
            const int pas = reste < 8 ? reste : 8;
            DMATransferCycles(context, &context->dma_ch0, pas);
            DMATransferCycles(context, &context->dma_ch1, pas);
          }
        }

       }
      else { // channel 0 > channel 1 priority

         if( (context->onchip.CHCR0 & 0x03) == 0x01 ){
           if ((context->onchip.CHCR0 & 0x08) == 0) { cycles <<= 1; } //Dual Chanel
           DMATransferCycles(context, &context->dma_ch0, cycles);
         }else if( (context->onchip.CHCR1 &0x03) == 0x01 ) {
           if ((context->onchip.CHCR1 & 0x08) == 0) { cycles <<= 1; } //Dual Chanel
           DMATransferCycles(context, &context->dma_ch1, cycles);
         }
      }
   }
   else { // only one channel wants DMA
	   if (((context->onchip.CHCR0 & 0x3) == 0x01)) { // DMA for channel 0

       if ((context->onchip.CHCR0 & 0x08) == 0) { cycles <<= 1;  } //Dual Chanel
       DMATransferCycles(context, &context->dma_ch0, cycles);
       return 0;
      }else if (((context->onchip.CHCR1 & 0x3) == 0x01)) { // DMA for channel 1
        if ((context->onchip.CHCR1 & 0x08) == 0) { cycles <<= 1; } //Dual Chanel
         DMATransferCycles(context, &context->dma_ch1, cycles);
         return 0;
      }
   }
   return 0;
}

/* Durée d'une unité du DMAC du SH-2 (adressage double : une lecture puis une écriture sur le bus
   du processeur, manuel SH7604 section 9 ; Mednafen : BSC_BusRead puis BSC_BusWrite, sh7095.inc),
   en quarts de cycle, avec les temps d'accès du bus mesurés sur MiSTer (tables ci-dessus,
   lecture hors cache et occupation par l'écriture). Contrôle sur le DMAC du SH7604 de MiSTer
   simulé (prog_dma.S, essais 50 à 57), par unité : RAM haute -> RAM haute 11,3 cycles (modèle
   11,25), RAM basse -> RAM haute 18,6 (19), VDP2 -> RAM haute 23,6 (23,8), RAM haute -> VDP2
   12,2 (11,75), mot comme mot long ; unité de 16 octets : 6 cycles par mot long (rafale de la
   SDRAM, comptée comme un défaut de cache plus quatre écritures).
   PROVISOIRE : vol de cycle et rafale comptés pareil (rafale 5 % plus rapide sur MiSTer). Le
   processeur attend le DMAC sur ses accès au bus seulement avec le bus partagé (g_bus_arb,
   dmacReserve) ; ailleurs il ne l'attend pas. */
static u32 dmacReadQ(u32 a, int size) {
  const int k = sh2MemKind[(a >> 16) & 0xFFF];
  if (k >= 4) return size == 4 ? scuReadL[k - 4] : scuReadW[k - 4];
  return size == 4 ? busReadOnL[k] : busReadOnW[k];
}
static u32 dmacWriteQ(u32 a, int size) {
  const int k = sh2MemKind[(a >> 16) & 0xFFF];
  if (k >= 4) return 4u * (size == 4 ? scuWriteL[k - 4] : scuWriteW[k - 4]);
  return 4u * (size == 4 ? busWriteOccL[k] : busWriteOccW[k]);
}
/* Bus partagé (g_bus_arb, SH2BusClaim) : une unité du DMAC tient le bus du processeur ; ses accès
   suivants l'attendent (manuel SH7604, 9.3.5 : le DMAC et le processeur se partagent le bus, en vol
   de cycle le bus revient au processeur entre deux unités). Le DMAC tourne à la fin de la tranche
   (SH2Exec), une unité par instruction en mode exact : l'unité prend le bus à cet instant. */
static void dmacReserve(SH2_struct *sh, u32 q) {
  const u32 now = ((sh->cycles + (u32)sh->frameOff) << 2) + sh->busQ;
  g_bus_free_q = (((s32)(g_bus_free_q - now) > 0) ? g_bus_free_q : now) + q;
}
static u32 dmacUnitQ(u32 src, u32 dst, int type) {
  u32 q;
  if (type == 3) q = busMiss[sh2MemKind[(src >> 16) & 0xFFF]] + 4 * dmacWriteQ(dst, 4);
  else q = dmacReadQ(src, type == 2 ? 4 : 2) + dmacWriteQ(dst, type == 2 ? 4 : 2);
  return q ? q : 4;
}

void DMATransferCycles(SH2_struct *context, Dmac * dmac, int cycles ){
   int size;
   u32 i = 0;
   int count;

   //LOG("sh2 dma src=%08X,dst=%08X,%d type:%d cycle:%d\n", *dmac->SAR, *dmac->DAR, *dmac->TCR, ((*dmac->CHCR & 0x0C00) >> 10), cycles);
   if (isDMABlocked(context)) {
     return;
   }

   if (!(*dmac->CHCR & 0x2)) { // TE is not set
      int srcInc;
      int destInc;

      int type = ((*dmac->CHCR & 0x0C00) >> 10);
      const int eat = (int)dmacUnitQ(*dmac->SAR, *dmac->DAR, type);   // quarts de cycle
      /* adresse non alignée sur la taille (mots longs pour 16 octets) : erreur d'adresse du DMAC, AE (bit 2
         de DMAOR) à 1 et toutes les voies arrêtées (manuel SH7604, 9.3.7) ; exception d'erreur d'adresse
         du DMAC (vecteur 10, 4.1.3 et 4.3), prise par le processeur à la fin de son instruction en cours
         (SH2AddressErrorTake ; le recompilateur rend la main par SH2CacheStateHook). */
      {
         const u32 al = type == 0 ? 0 : type == 1 ? 1 : 3;
         if ((*dmac->SAR | *dmac->DAR) & al) {
            if (!(context->onchip.DMAOR & 0x4)) {
               context->aeVec = 10;
               if (SH2CacheStateHook) SH2CacheStateHook(context);
            }
            context->onchip.DMAOR |= 0x4;
            return;
         }
      }

      dmac->copy_clock += cycles * 4;
      if (dmac->copy_clock < (type == 3 ? (eat >> 2) : eat)) return;

      switch(*dmac->CHCR & 0x3000) {
         case 0x0000: srcInc = 0; break;
         case 0x1000: srcInc = 1; break;
         case 0x2000: srcInc = -1; break;
         default: srcInc = 0; break;
      }

      switch(*dmac->CHCR & 0xC000) {
         case 0x0000: destInc = 0; break;
         case 0x4000: destInc = 1; break;
         case 0x8000: destInc = -1; break;
         default: destInc = 0; break;
      }

      switch (type) {
         case 0:
            while (dmac->copy_clock >= eat) {
               dmac->copy_clock -= eat;
               if (g_bus_arb) dmacReserve(context, (u32)(eat));
				       DMAMappedMemoryWriteByte(*dmac->DAR, DMAMappedMemoryReadByte(*dmac->SAR));
               *dmac->SAR += srcInc;
               *dmac->DAR += destInc;
               *dmac->TCR -= 1;
               i++;
               if( *dmac->TCR <= 0 ){
                 LOG("DMA finished");
                  // Set Transfer End bit
                  *dmac->CHCR |= 0x2;
                  dmac->copy_clock = 0;   // fin : pas de reste pour le transfert suivant
                  *dmac->CHCRM |= 0x2;
                  SH2EvaluateInterrupt(context);
                  SH2WriteNotify(NULL, destInc<0 ? *dmac->DAR : *dmac->DAR - i*destInc, i*abs(destInc));
                  return;
               }
            }
            break;
         case 1:
            destInc *= 2;
            srcInc *= 2;
            while (dmac->copy_clock >= eat) {
              dmac->copy_clock -= eat;
              if (g_bus_arb) dmacReserve(context, (u32)(eat));
				      DMAMappedMemoryWriteWord(*dmac->DAR, DMAMappedMemoryReadWord(*dmac->SAR));
               *dmac->SAR += srcInc;
               *dmac->DAR += destInc;
               *dmac->TCR -= 1;
               i++;
               if( *dmac->TCR <= 0 ){
                  LOG("DMA finished");
                  // Set Transfer End bit
                  *dmac->CHCR |= 0x2;
                  dmac->copy_clock = 0;   // fin : pas de reste pour le transfert suivant
                  *dmac->CHCRM |= 0x2;
                  SH2EvaluateInterrupt(context);
                  SH2WriteNotify(NULL, destInc<0 ? *dmac->DAR : *dmac->DAR - i*destInc, i*abs(destInc));
                  return;
               }
            }
            break;
         case 2:
            destInc *= 4;
            srcInc *= 4;
            while (dmac->copy_clock >= eat) {
              dmac->copy_clock -= eat;
              if (g_bus_arb) dmacReserve(context, (u32)(eat));
               u32 val = DMAMappedMemoryReadLong(*dmac->SAR);
               //printf("CPU DMA src:%08X dst:%08X val:%08X\n", *SAR, *DAR, val);
				       DMAMappedMemoryWriteLong(*dmac->DAR,val);
               *dmac->DAR += destInc;
               *dmac->SAR += srcInc;
               *dmac->TCR -= 1;
               i++;
               if( *dmac->TCR <= 0 ){
                 LOG("DMA finished");
                  *dmac->CHCR |= 0x2;
                  dmac->copy_clock = 0;   // fin : pas de reste pour le transfert suivant
                  *dmac->CHCRM |= 0x2;
                  SH2EvaluateInterrupt(context);
                  SH2WriteNotify(NULL, destInc<0 ? *dmac->DAR : *dmac->DAR - i*destInc, i*abs(destInc));
                  return;
               }
            }
            break;
         case 3:
           destInc *= 4;
           srcInc *= 4;
           while (dmac->copy_clock >= (eat>>2)) {   // un mot long à la fois : le quart de l'unité de 16 octets
             dmac->copy_clock -= (eat>>2);
             if (g_bus_arb) dmacReserve(context, (u32)((eat>>2)));
             u32 val = DMAMappedMemoryReadLong(*dmac->SAR);
             //printf("CPU DMA src:%08X dst:%08X val:%08X\n", *SAR, *DAR, val);
             DMAMappedMemoryWriteLong(*dmac->DAR, val);
             *dmac->DAR += destInc;
             *dmac->SAR += srcInc;
             *dmac->TCR -= 1;
             i++;
             if (*dmac->TCR <= 0) {
               LOG("DMA finished");
               *dmac->CHCR |= 0x2;
               dmac->copy_clock = 0;   // fin : pas de reste pour le transfert suivant
               *dmac->CHCRM |= 0x2;
               SH2EvaluateInterrupt(context);
               SH2WriteNotify(NULL, destInc<0 ? *dmac->DAR : *dmac->DAR - i*destInc, i*abs(destInc));
               return;
             }
           }
           break;
      }
      SH2WriteNotify(NULL, destInc<0?*dmac->DAR:*dmac->DAR-i*destInc,i*abs(destInc));
   }

}

//////////////////////////////////////////////////////////////////////////////
// Input Capture Specific
//////////////////////////////////////////////////////////////////////////////

/* Effet d'une écriture vers la capture d'entrée du FRT d'un SH-2 (FTCSR.ICF, FICR = FRC). */
void SH2InputCapture(SH2_struct *t)
{
   FRTExec(t);
   // Set Input Capture Flag
   t->onchip.FTCSR |= 0x80;
   t->onchip.FTCSRM |= 0x80;
   // Copy FRC register to FICR
   t->onchip.FICR = t->onchip.FRC.all;
   SH2EvaluateInterrupt(t);
}

static void InputCaptureWrite(SH2_struct *context, SH2_struct *t)
{
   /* Avance privée de t (mode exact) : retour en arrière, capture différée jusqu'à ce que t arrive à
      l'instant de l'écriture ; la fenêtre de celui qui écrit s'arrête après cette instruction. */
   if (SH2AheadHook && context && SH2AheadHook(t, 0, context->unitStart + (u32)context->frameOff, 0, 0)) { SH2ExactBreak(); return; }   // instant : début de l'instruction qui écrit (case de retard comprise)
   SH2InputCapture(t);
   //Ensure there is some delay between input capture flag and effective interrupt handling
   //Docs says it takes around 4 instructions to accept an interrupt
   //And some games like Scorcher are using this delay to write some usefull values for the slave
   /* Bus partagé (référence à un cycle, mode exact) : pas d'allongement de la tranche de celui qui
      écrit ; l'ordre des instructions des deux SH-2 reste celui de leurs instants de départ (sinon le
      mode exact, dont la tranche est plus longue que celle de la référence, divergeait : Sega Rally,
      image 1177, où le maître écrit en 0x21000000 juste avant un défaut de cache). */
}

void FASTCALL MSH2InputCaptureWriteWord(SH2_struct *context, UNUSED u8* memory, UNUSED u32 addr, UNUSED u16 data)
{
   { extern unsigned long long g_sched_ici[2]; g_sched_ici[0]++; }
   InputCaptureWrite(context, MSH2);
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL SSH2InputCaptureWriteWord(SH2_struct *context, UNUSED u8* memory, UNUSED u32 addr, UNUSED u16 data)
{
   { extern unsigned long long g_sched_ici[2]; g_sched_ici[1]++; }
   InputCaptureWrite(context, SSH2);
}

//////////////////////////////////////////////////////////////////////////////
// SCI Specific
//////////////////////////////////////////////////////////////////////////////

u8 SCIReceiveByte(void) {
   return 0;
}

//////////////////////////////////////////////////////////////////////////////

void SCITransmitByte(UNUSED u8 val) {
}

//////////////////////////////////////////////////////////////////////////////

/* Sauvegarde d'état, sections « MSH2 » et « SSH2 » (docs/SAVESTATE.md). Tout l'état du
   processeur : registres, modules internes, cache du SH7604 (étiquettes, validité, LRU,
   lignes gardées, données), compteurs de cycles et temps d'accès au bus, interruption en
   attente, crochets posés dans la table de code décodé. Le code décodé lui-même et les blocs
   du recompilateur sont oubliés au chargement et se reconstruisent. */
extern void SH2KronosStateHooks(SH2_struct *context, StateIO *io);   /* sh2int.c */

static void SH2OnchipStateSync(Onchip_struct *o, StateIO *io)
{
   ST8(io, o->SMR); ST8(io, o->BRR); ST8(io, o->SCR); ST8(io, o->TDR); ST8(io, o->SSR); ST8(io, o->RDR);
   ST8(io, o->TIER); ST8(io, o->FTCSR); ST8(io, o->FTCSRM);
   ST16(io, o->FRC.all); ST16(io, o->OCRA); ST16(io, o->OCRB);
   ST8(io, o->TCR); ST8(io, o->TOCR);
   ST16(io, o->FICR); ST16(io, o->IPRB); ST16(io, o->VCRA); ST16(io, o->VCRB); ST16(io, o->VCRC); ST16(io, o->VCRD);
   ST8(io, o->DRCR0); ST8(io, o->DRCR1); ST8(io, o->WTCSR);
   ST32(io, o->WTCSRM);
   ST8(io, o->WTCNT); ST8(io, o->RSTCSR); ST8(io, o->SBYCR); ST8(io, o->CCR);
   ST16(io, o->ICR); ST16(io, o->IPRA); ST16(io, o->VCRWDT);
   ST32(io, o->DVSR); ST32(io, o->DVDNT); ST32(io, o->DVCR); ST32(io, o->VCRDIV);
   ST32(io, o->DVDNTH); ST32(io, o->DVDNTL); ST32(io, o->DVDNTUH); ST32(io, o->DVDNTUL);
   ST16(io, o->BARA.part.H); ST16(io, o->BARA.part.L); ST16(io, o->BAMRA.part.H); ST16(io, o->BAMRA.part.L);
   ST32(io, o->BBRA);
   ST16(io, o->BARB.part.H); ST16(io, o->BARB.part.L); ST16(io, o->BAMRB.part.H); ST16(io, o->BAMRB.part.L);
   ST32(io, o->BBRB);
   ST16(io, o->BDRB.part.H); ST16(io, o->BDRB.part.L); ST16(io, o->BDMRB.part.H); ST16(io, o->BDMRB.part.L);
   ST32(io, o->BRCR);
   ST32(io, o->SAR0); ST32(io, o->DAR0); ST32(io, o->TCR0); ST32(io, o->CHCR0);
   ST32(io, o->SAR1); ST32(io, o->DAR1); ST32(io, o->TCR1); ST32(io, o->CHCR1);
   ST32(io, o->CHCR1M); ST32(io, o->VCRDMA0); ST32(io, o->VCRDMA1); ST32(io, o->DMAOR);
   ST16(io, o->BCR1); ST16(io, o->BCR2); ST16(io, o->WCR); ST16(io, o->MCR);
   ST16(io, o->RTCSR); ST16(io, o->RTCNT); ST16(io, o->RTCOR);
   ST32(io, o->CHCR0M);
}

void SH2StateSync(SH2_struct *context, StateIO *io)
{
   int i;
   const u8 oldCE = context->cacheCE;

   // Les compteurs paresseux (FRT, WDT) sont ramenés à la fin de la dernière tranche :
   // sans effet sur la suite (voir SH2TimersCatchUp).
   SH2TimersCatchUp(context);

   STA32(io, context->regs.R, 16);
   ST32(io, context->regs.SR.all);
   ST32(io, context->regs.GBR); ST32(io, context->regs.VBR);
   ST32(io, context->regs.MACH); ST32(io, context->regs.MACL);
   ST32(io, context->regs.PR); ST32(io, context->regs.PC);

   SH2OnchipStateSync(&context->onchip, io);

   ST8(io, context->isAccessingCPUBUS); ST8(io, context->isAccessingVram);
   ST8(io, context->isBlocked); ST8(io, context->inReplayable);
   ST32(io, context->frc.leftover); ST32(io, context->frc.shift);
   STS32(io, context->wdt.isenable); STS32(io, context->wdt.isinterval);
   ST32(io, context->wdt.leftover); ST32(io, context->wdt.shift);
   ST8(io, context->intc.nmi); ST8(io, context->intc.d); ST8(io, context->intc.irl);
   ST8(io, context->intVector); ST8(io, context->intPriority);
   STA32(io, context->AddressArray, 0x100);
   ST32(io, context->target_cycles); ST32(io, context->cycles);
   ST8(io, context->isSleeping);
   // context->instruction n'est pas écrit : il garde le dernier code DÉCODÉ (pas exécuté),
   // il dépend donc de ce que la table de code décodé contenait déjà.
   STS16(io, context->branchDepth);
   ST8(io, context->doNotInterrupt);

   // Cache du SH7604
   ST8(io, context->cacheOn); ST8(io, context->cacheCE); ST8(io, context->nbCacheWay);
   STBYTES(io, context->cacheLRU, 64);
   STBYTES(io, context->cacheValid, 64);
   STBYTES(io, context->cacheKept, 64);
   STBYTES(io, context->cacheData, sizeof(context->cacheData));   // disposition mémoire de Kronos (comme les RAM)
   for (i = 0; i < 64; i++) STA32(io, context->cacheTagArray[i], 4);

   ST32(io, context->cycleFrac); ST32(io, context->cycleLost);
   STS32(io, context->cdiff);
   ST32(io, context->interruptReturnAddress); ST32(io, context->itTriggerCycles);
   ST32(io, context->frtcycles); ST32(io, context->wdtcycles);
   ST32(io, context->timersEnd); ST32(io, context->frtWake);
   ST8(io, context->wdtStale);
   STS32(io, context->dma_ch0.copy_clock); STS32(io, context->dma_ch1.copy_clock);
   ST32(io, context->BUPTableAddr);
   ST32(io, context->blockingMask);
   ST32(io, context->isDelayed);
   ST32(io, context->divcycles);
   ST8(io, context->busQ);
   ST32(io, context->busUntil); ST32(io, context->scuUntil);
   ST32(io, context->cacheMisses);
   ST32(io, context->fetchNext);
   // Version 2 : registre TEMP du FRT (accès octet à FRC, OCRA/B, FICR)
   if (io->version >= 2) ST8(io, context->frtTemp);
   else if (io->loading) context->frtTemp = 0;
   // Version 3 : erreur d'adresse en attente (processeur ou DMAC, SH2AddressErrorTake)
   if (io->version >= 3) ST8(io, context->aeVec);
   else if (io->loading) context->aeVec = 0;

   if (io->loading) {
      // État déduit : boucle d'exécution selon les blocages, recompilateur prévenu d'un
      // changement d'état du cache.
      context->SH2InterruptibleExec = (context->blockingMask != 0) ? SH2BlockableExec : SH2StandardExec;
      if ((oldCE != context->cacheCE) && SH2CacheStateHook) SH2CacheStateHook(context);
   }
   // Crochets de la table de code décodé (retour d'interruption, interruption notifiée,
   // fonctions de sauvegarde du BIOS) ; au chargement, la table est d'abord vidée.
   SH2KronosStateHooks(context, io);
}

void SH2DumpHistory(SH2_struct *context){

#ifdef DMPHISTORY
	FILE * history = NULL;
	history = fopen("history.txt", "w");
	if (history){
		int i;
		int index = context->pchistory_index;
		for (i = 0; i < (MAX_DMPHISTORY - 1); i++){
		  char lineBuf[128];
		  SH2Disasm(context->pchistory[(index & (MAX_DMPHISTORY - 1))], SH2MappedMemoryReadWord(context->pchistory[(index & (MAX_DMPHISTORY - 1))]), 0, NULL /*&context->regshistory[index & 0xFF]*/, lineBuf);
		  fprintf(history,lineBuf);
		  fprintf(history, "\n");
		  index--;
	    }
		fclose(history);
	}
#endif
}

//////////////////////////////////////////////////////////////////////////////

// DEBUG stuff

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

void SH2SetBreakpointCallBack(SH2_struct *context, void (*func)(void *, u32, void *), void *userdata) {
   context->bp.BreakpointCallBack = func;
}

//////////////////////////////////////////////////////////////////////////////

int SH2AddCodeBreakpoint(SH2_struct *context, u32 addr) {
   int i;

   if (context->bp.numcodebreakpoints < MAX_BREAKPOINTS) {
      // Make sure it isn't already on the list
      for (i = 0; i < context->bp.numcodebreakpoints; i++)
      {
         if (addr == context->bp.codebreakpoint[i].addr)
            return -1;
      }

      context->bp.codebreakpoint[context->bp.numcodebreakpoints].addr = addr;
      context->bp.numcodebreakpoints++;

      return 0;
   }

   return -1;
}

//////////////////////////////////////////////////////////////////////////////

static void SH2SortCodeBreakpoints(SH2_struct *context) {
   int i, i2;
   u32 tmp;

   for (i = 0; i < (MAX_BREAKPOINTS-1); i++)
   {
      for (i2 = i+1; i2 < MAX_BREAKPOINTS; i2++)
      {
         if (context->bp.codebreakpoint[i].addr == 0xFFFFFFFF &&
             context->bp.codebreakpoint[i2].addr != 0xFFFFFFFF)
         {
            tmp = context->bp.codebreakpoint[i].addr;
            context->bp.codebreakpoint[i].addr = context->bp.codebreakpoint[i2].addr;
            context->bp.codebreakpoint[i2].addr = tmp;
         }
      }
   }
}

//////////////////////////////////////////////////////////////////////////////

int SH2DelCodeBreakpoint(SH2_struct *context, u32 addr) {
   int i, i2;

   LOG("Deleting breakpoint %08X...\n", addr);

   if (context->bp.numcodebreakpoints > 0) {
      for (i = 0; i < context->bp.numcodebreakpoints; i++) {
         if (context->bp.codebreakpoint[i].addr == addr)
         {
            context->bp.codebreakpoint[i].addr = 0xFFFFFFFF;
            SH2SortCodeBreakpoints(context);
            context->bp.numcodebreakpoints--;

            LOG("Remaining breakpoints: \n");

            for (i2 = 0; i2 < context->bp.numcodebreakpoints; i2++)
            {
               LOG("%08X", context->bp.codebreakpoint[i2].addr);
            }

            return 0;
         }
      }
   }

   LOG("Failed deleting breakpoint\n");

   return -1;
}

//////////////////////////////////////////////////////////////////////////////

codebreakpoint_struct *SH2GetBreakpointList(SH2_struct *context) {
   return context->bp.codebreakpoint;
}

//////////////////////////////////////////////////////////////////////////////

void SH2ClearCodeBreakpoints(SH2_struct *context) {
   int i;
   for (i = 0; i < MAX_BREAKPOINTS; i++) {
      context->bp.codebreakpoint[i].addr = 0xFFFFFFFF;
   }

   context->bp.numcodebreakpoints = 0;
}

//////////////////////////////////////////////////////////////////////////////

static u8 FASTCALL SH2MemoryBreakpointReadByte(SH2_struct *sh, u8* mem, u32 addr) {
   int i;
   for (i = 0; i < sh->bp.nummemorybreakpoints; i++)
   {
      if (sh->bp.memorybreakpoint[i].addr == (addr & 0x0FFFFFFF))
      {
         if (sh->bp.BreakpointCallBack && sh->bp.inbreakpoint == 0)
         {
            sh->bp.inbreakpoint = 1;
            sh->bp.BreakpointUserData.PCAddress = (sh->isDelayed != 0)?sh->isDelayed:sh->regs.PC;
            sh->bp.BreakpointUserData.BPAddress = addr;
         }

         return sh->bp.memorybreakpoint[i].oldreadbyte(sh, mem, addr);
      }
   }

   // Use the closest match if address doesn't match
   for (i = 0; i < sh->bp.nummemorybreakpoints; i++)
   {
      if (((sh->bp.memorybreakpoint[i].addr >> 16) & 0xFFF) == ((addr >> 16) & 0xFFF))
         return sh->bp.memorybreakpoint[i].oldreadbyte(sh, mem, addr);
   }
   SH2_struct *otherSH = (sh == MSH2)?SSH2:MSH2;
   // the breakpoint might have been set for the other core.
   for (i = 0; i < otherSH->bp.nummemorybreakpoints; i++)
   {
      if (((otherSH->bp.memorybreakpoint[i].addr >> 16) & 0xFFF) == ((addr >> 16) & 0xFFF))
         return otherSH->bp.memorybreakpoint[i].oldreadbyte(sh, mem, addr);
   }
   return 0;
}

//////////////////////////////////////////////////////////////////////////////

static u16 FASTCALL SH2MemoryBreakpointReadWord(SH2_struct *sh, u8* mem, u32 addr) {
   int i;
   for (i = 0; i < sh->bp.nummemorybreakpoints; i++)
   {
      if (sh->bp.memorybreakpoint[i].addr == (addr & 0x0FFFFFFF))
      {
         if (sh->bp.BreakpointCallBack && sh->bp.inbreakpoint == 0)
         {
            sh->bp.inbreakpoint = 1;
            sh->bp.BreakpointUserData.PCAddress = (sh->isDelayed != 0)?sh->isDelayed:0Xcafedead;
            sh->bp.BreakpointUserData.BPAddress = addr;
         }
         return sh->bp.memorybreakpoint[i].oldreadword(sh, mem, addr);
      }
   }

   // Use the closest match if address doesn't match
   for (i = 0; i < sh->bp.nummemorybreakpoints; i++)
   {
      if (((sh->bp.memorybreakpoint[i].addr >> 16) & 0xFFF) == ((addr >> 16) & 0xFFF))
         return sh->bp.memorybreakpoint[i].oldreadword(sh, mem, addr);
   }
   SH2_struct *otherSH = (sh == MSH2)?SSH2:MSH2;
   // the breakpoint might have been set for the other core.
   for (i = 0; i < otherSH->bp.nummemorybreakpoints; i++)
   {
      if (((otherSH->bp.memorybreakpoint[i].addr >> 16) & 0xFFF) == ((addr >> 16) & 0xFFF))
         return otherSH->bp.memorybreakpoint[i].oldreadword(sh, mem, addr);
   }
   return 0;
}

//////////////////////////////////////////////////////////////////////////////

static u32 FASTCALL SH2MemoryBreakpointReadLong(SH2_struct *sh, u8* mem, u32 addr) {
   int i;
   for (i = 0; i < sh->bp.nummemorybreakpoints; i++)
   {
      if (sh->bp.memorybreakpoint[i].addr == (addr & 0x0FFFFFFF))
      {
         if (sh->bp.BreakpointCallBack && sh->bp.inbreakpoint == 0)
         {
            sh->bp.inbreakpoint = 1;
            sh->bp.BreakpointUserData.PCAddress = (sh->isDelayed != 0)?sh->isDelayed:sh->regs.PC;
            sh->bp.BreakpointUserData.BPAddress = addr;
         }
         return sh->bp.memorybreakpoint[i].oldreadlong(sh, mem, addr);
      }
   }

   // Use the closest match if address doesn't match
   for (i = 0; i < sh->bp.nummemorybreakpoints; i++)
   {
      if (((sh->bp.memorybreakpoint[i].addr >> 16) & 0xFFF) == ((addr >> 16) & 0xFFF))
         return sh->bp.memorybreakpoint[i].oldreadlong(sh, mem, addr);
   }
   SH2_struct *otherSH = (sh == MSH2)?SSH2:MSH2;
   // the breakpoint might have been set for the other core.
   for (i = 0; i < otherSH->bp.nummemorybreakpoints; i++)
   {
      if (((otherSH->bp.memorybreakpoint[i].addr >> 16) & 0xFFF) == ((addr >> 16) & 0xFFF))
         return otherSH->bp.memorybreakpoint[i].oldreadlong(sh, mem, addr);
   }
   return 0;
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL SH2MemoryBreakpointWriteByte(SH2_struct *sh, u8* mem, u32 addr, u8 val) {
   int i;
   SH2WriteNotify(NULL, addr, 1);
   for (i = 0; i < sh->bp.nummemorybreakpoints; i++)
   {
      if (sh->bp.memorybreakpoint[i].addr == (addr & 0x0FFFFFFF))
      {
         if (sh->bp.BreakpointCallBack && sh->bp.inbreakpoint == 0)
         {
            sh->bp.inbreakpoint = 1;
            sh->bp.BreakpointUserData.PCAddress = (sh->isDelayed != 0)?sh->isDelayed:sh->regs.PC;
            sh->bp.BreakpointUserData.BPAddress = addr;
         }

         sh->bp.memorybreakpoint[i].oldwritebyte(sh, mem, addr, val);
         return;
      }
   }

   // Use the closest match if address doesn't match
   for (i = 0; i < sh->bp.nummemorybreakpoints; i++)
   {
      if (((sh->bp.memorybreakpoint[i].addr >> 16) & 0xFFF) == ((addr >> 16) & 0xFFF))
      {
         sh->bp.memorybreakpoint[i].oldwritebyte(sh, mem, addr, val);
         return;
      }
   }
   SH2_struct *otherSH = (sh == MSH2)?SSH2:MSH2;
   // the breakpoint might have been set for the other core.
   for (i = 0; i < otherSH->bp.nummemorybreakpoints; i++)
   {
     if (((otherSH->bp.memorybreakpoint[i].addr >> 16) & 0xFFF) == ((addr >> 16) & 0xFFF))
     {
        otherSH->bp.memorybreakpoint[i].oldwritebyte(sh, mem, addr, val);
        return;
     }
   }
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL SH2MemoryBreakpointWriteWord(SH2_struct *sh, u8* mem, u32 addr, u16 val) {
   int i;
    SH2WriteNotify(NULL, addr, 2);
   for (i = 0; i < sh->bp.nummemorybreakpoints; i++)
   {
      if (sh->bp.memorybreakpoint[i].addr == (addr & 0x0FFFFFFF))
      {
         if (sh->bp.BreakpointCallBack && sh->bp.inbreakpoint == 0)
         {
            sh->bp.inbreakpoint = 1;
            sh->bp.BreakpointUserData.PCAddress = (sh->isDelayed != 0)?sh->isDelayed:sh->regs.PC;
            sh->bp.BreakpointUserData.BPAddress = addr;
         }

         sh->bp.memorybreakpoint[i].oldwriteword(sh, mem, addr, val);
         return;
      }
   }

   // Use the closest match if address doesn't match
   for (i = 0; i < sh->bp.nummemorybreakpoints; i++)
   {
      if (((sh->bp.memorybreakpoint[i].addr >> 16) & 0xFFF) == ((addr >> 16) & 0xFFF))
      {
         sh->bp.memorybreakpoint[i].oldwriteword(sh, mem, addr, val);
         return;
      }
   }
   SH2_struct *otherSH = (sh == MSH2)?SSH2:MSH2;
   // the breakpoint might have been set for the other core.
   for (i = 0; i < otherSH->bp.nummemorybreakpoints; i++)
   {
     if (((otherSH->bp.memorybreakpoint[i].addr >> 16) & 0xFFF) == ((addr >> 16) & 0xFFF))
     {
        otherSH->bp.memorybreakpoint[i].oldwriteword(sh, mem, addr, val);
        return;
     }
   }
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL SH2MemoryBreakpointWriteLong(SH2_struct *sh, u8* mem, u32 addr, u32 val) {
   int i;
   SH2WriteNotify(NULL, addr, 4);
   for (i = 0; i < sh->bp.nummemorybreakpoints; i++)
   {
      if (sh->bp.memorybreakpoint[i].addr == (addr & 0x0FFFFFFF))
      {
         if (sh->bp.BreakpointCallBack && sh->bp.inbreakpoint == 0)
         {
            sh->bp.inbreakpoint = 1;
            sh->bp.BreakpointUserData.PCAddress = (sh->isDelayed != 0)?sh->isDelayed:sh->regs.PC;
            sh->bp.BreakpointUserData.BPAddress = addr;
         }

         sh->bp.memorybreakpoint[i].oldwritelong(sh, mem, addr, val);
         return;
      }
   }

   // Use the closest match if address doesn't match
   for (i = 0; i < sh->bp.nummemorybreakpoints; i++)
   {
      if (((sh->bp.memorybreakpoint[i].addr >> 16) & 0xFFF) == ((addr >> 16) & 0xFFF))
      {
         sh->bp.memorybreakpoint[i].oldwritelong(sh, mem, addr, val);
         return;
      }
   }
   SH2_struct *otherSH = (sh == MSH2)?SSH2:MSH2;
   // the breakpoint might have been set for the other core.
   for (i = 0; i < otherSH->bp.nummemorybreakpoints; i++)
   {
     if (((otherSH->bp.memorybreakpoint[i].addr >> 16) & 0xFFF) == ((addr >> 16) & 0xFFF))
     {
        otherSH->bp.memorybreakpoint[i].oldwritelong(sh, mem, addr, val);
        return;
     }
   }
}

//////////////////////////////////////////////////////////////////////////////

static int CheckForMemoryBreakpointDupes(SH2_struct *context, u32 addr, u32 flag, int *which)
{
   int i;

   for (i = 0; i < context->bp.nummemorybreakpoints; i++)
   {
      if (((context->bp.memorybreakpoint[i].addr >> 16) & 0xFFF) ==
          ((addr >> 16) & 0xFFF))
      {
         // See it actually was using the same operation flag
         if (context->bp.memorybreakpoint[i].flags & flag)
         {
            *which = i;
            return 1;
         }
      }
   }

   return 0;
}

//////////////////////////////////////////////////////////////////////////////

int SH2AddMemoryBreakpoint(SH2_struct *context, u32 addr, u32 flags) {
   int which;
   int i;

   if (flags == 0)
      return -1;

   if (context->bp.nummemorybreakpoints < MAX_BREAKPOINTS) {
      // Only regular addresses are supported at this point(Sorry, no onchip!)
      switch (addr >> 29) {
         case 0x0:
         case 0x1:
         case 0x5:
            break;
         default:
            return -1;
      }

      addr &= 0x0FFFFFFF;

      // Make sure it isn't already on the list
      for (i = 0; i < context->bp.nummemorybreakpoints; i++)
      {
         if (addr == context->bp.memorybreakpoint[i].addr)
            return -1;
      }

      context->bp.memorybreakpoint[context->bp.nummemorybreakpoints].addr = addr;
      context->bp.memorybreakpoint[context->bp.nummemorybreakpoints].flags = flags;

      context->bp.memorybreakpoint[context->bp.nummemorybreakpoints].oldreadbyte = ReadByteList[(addr >> 16) & 0xFFF];
      context->bp.memorybreakpoint[context->bp.nummemorybreakpoints].oldreadword = ReadWordList[(addr >> 16) & 0xFFF];
      context->bp.memorybreakpoint[context->bp.nummemorybreakpoints].oldreadlong = ReadLongList[(addr >> 16) & 0xFFF];
      context->bp.memorybreakpoint[context->bp.nummemorybreakpoints].oldwritebyte = WriteByteList[(addr >> 16) & 0xFFF];
      context->bp.memorybreakpoint[context->bp.nummemorybreakpoints].oldwriteword = WriteWordList[(addr >> 16) & 0xFFF];
      context->bp.memorybreakpoint[context->bp.nummemorybreakpoints].oldwritelong = WriteLongList[(addr >> 16) & 0xFFF];

      if (flags & BREAK_BYTEREAD)
      {
         // Make sure function isn't already being breakpointed by another breakpoint
         if (!CheckForMemoryBreakpointDupes(context, addr, BREAK_BYTEREAD, &which))
            ReadByteList[(addr >> 16) & 0xFFF] = CacheReadByteList[(addr >> 16) & 0xFFF] = &SH2MemoryBreakpointReadByte;
         else
            // fix old memory access function
            context->bp.memorybreakpoint[context->bp.nummemorybreakpoints].oldreadbyte = context->bp.memorybreakpoint[which].oldreadbyte;
      }

      if (flags & BREAK_WORDREAD)
      {
         // Make sure function isn't already being breakpointed by another breakpoint
         if (!CheckForMemoryBreakpointDupes(context, addr, BREAK_WORDREAD, &which))
            ReadWordList[(addr >> 16) & 0xFFF] = CacheReadWordList[(addr >> 16) & 0xFFF] = &SH2MemoryBreakpointReadWord;
         else
            // fix old memory access function
            context->bp.memorybreakpoint[context->bp.nummemorybreakpoints].oldreadword = context->bp.memorybreakpoint[which].oldreadword;
      }

      if (flags & BREAK_LONGREAD)
      {
         // Make sure function isn't already being breakpointed by another breakpoint
         if (!CheckForMemoryBreakpointDupes(context, addr, BREAK_LONGREAD, &which))
            ReadLongList[(addr >> 16) & 0xFFF] = CacheReadLongList[(addr >> 16) & 0xFFF] = &SH2MemoryBreakpointReadLong;
         else
            // fix old memory access function
            context->bp.memorybreakpoint[context->bp.nummemorybreakpoints].oldreadword = context->bp.memorybreakpoint[which].oldreadword;
      }

      if (flags & BREAK_BYTEWRITE)
      {
         // Make sure function isn't already being breakpointed by another breakpoint
         if (!CheckForMemoryBreakpointDupes(context, addr, BREAK_BYTEWRITE, &which))
            WriteByteList[(addr >> 16) & 0xFFF] = CacheWriteByteList[(addr >> 16) & 0xFFF] = &SH2MemoryBreakpointWriteByte;
         else
            // fix old memory access function
            context->bp.memorybreakpoint[context->bp.nummemorybreakpoints].oldwritebyte = context->bp.memorybreakpoint[which].oldwritebyte;
      }

      if (flags & BREAK_WORDWRITE)
      {
         // Make sure function isn't already being breakpointed by another breakpoint
         if (!CheckForMemoryBreakpointDupes(context, addr, BREAK_WORDWRITE, &which))
            WriteWordList[(addr >> 16) & 0xFFF] = CacheWriteWordList[(addr >> 16) & 0xFFF] = &SH2MemoryBreakpointWriteWord;
         else
            // fix old memory access function
            context->bp.memorybreakpoint[context->bp.nummemorybreakpoints].oldwriteword = context->bp.memorybreakpoint[which].oldwriteword;
      }

      if (flags & BREAK_LONGWRITE)
      {
         // Make sure function isn't already being breakpointed by another breakpoint
         if (!CheckForMemoryBreakpointDupes(context, addr, BREAK_LONGWRITE, &which))
           WriteLongList[(addr >> 16) & 0xFFF] = CacheWriteLongList[(addr >> 16) & 0xFFF] = &SH2MemoryBreakpointWriteLong;
         else
           // fix old memory access function
           context->bp.memorybreakpoint[context->bp.nummemorybreakpoints].oldwritelong = context->bp.memorybreakpoint[which].oldwritelong;
      }

      context->bp.nummemorybreakpoints++;

      { SH2DynMemRefresh(); return 0; }
   }

   return -1;
}

//////////////////////////////////////////////////////////////////////////////

static void SH2SortMemoryBreakpoints(SH2_struct *context) {
   int i, i2;
   memorybreakpoint_struct tmp;

   for (i = 0; i < (MAX_BREAKPOINTS-1); i++)
   {
      for (i2 = i+1; i2 < MAX_BREAKPOINTS; i2++)
      {
         if (context->bp.memorybreakpoint[i].addr == 0xFFFFFFFF &&
             context->bp.memorybreakpoint[i2].addr != 0xFFFFFFFF)
         {
            memcpy(&tmp, context->bp.memorybreakpoint+i, sizeof(memorybreakpoint_struct));
            memcpy(context->bp.memorybreakpoint+i, context->bp.memorybreakpoint+i2, sizeof(memorybreakpoint_struct));
            memcpy(context->bp.memorybreakpoint+i2, &tmp, sizeof(memorybreakpoint_struct));
         }
      }
   }
}

//////////////////////////////////////////////////////////////////////////////

int SH2DelMemoryBreakpoint(SH2_struct *context, u32 addr) {
   int i, i2;

   if (context->bp.nummemorybreakpoints > 0) {
      for (i = 0; i < context->bp.nummemorybreakpoints; i++) {
         if (context->bp.memorybreakpoint[i].addr == addr)
         {
            // Remove memory access piggyback function to memory access function table

            // Make sure no other breakpoints need the breakpoint functions first
            for (i2 = 0; i2 < context->bp.nummemorybreakpoints; i2++)
            {
               if (((context->bp.memorybreakpoint[i].addr >> 16) & 0xFFF) ==
                   ((context->bp.memorybreakpoint[i2].addr >> 16) & 0xFFF) &&
                   i != i2)
               {
                  // Clear the flags
                  context->bp.memorybreakpoint[i].flags &= ~context->bp.memorybreakpoint[i2].flags;
               }
            }

            if (context->bp.memorybreakpoint[i].flags & BREAK_BYTEREAD)
               ReadByteList[(addr >> 16) & 0xFFF] = CacheReadByteList[(addr >> 16) & 0xFFF] = context->bp.memorybreakpoint[i].oldreadbyte;

            if (context->bp.memorybreakpoint[i].flags & BREAK_WORDREAD)
               ReadWordList[(addr >> 16) & 0xFFF] = CacheReadWordList[(addr >> 16) & 0xFFF] = context->bp.memorybreakpoint[i].oldreadword;

            if (context->bp.memorybreakpoint[i].flags & BREAK_LONGREAD)
               ReadLongList[(addr >> 16) & 0xFFF] = CacheReadLongList[(addr >> 16) & 0xFFF] = context->bp.memorybreakpoint[i].oldreadlong;

            if (context->bp.memorybreakpoint[i].flags & BREAK_BYTEWRITE)
               WriteByteList[(addr >> 16) & 0xFFF] = CacheWriteByteList[(addr >> 16) & 0xFFF] = context->bp.memorybreakpoint[i].oldwritebyte;

            if (context->bp.memorybreakpoint[i].flags & BREAK_WORDWRITE)
               WriteWordList[(addr >> 16) & 0xFFF] = CacheWriteWordList[(addr >> 16) & 0xFFF] = context->bp.memorybreakpoint[i].oldwriteword;

            if (context->bp.memorybreakpoint[i].flags & BREAK_LONGWRITE) {
              WriteLongList[(addr >> 16) & 0xFFF] = CacheWriteLongList[(addr >> 16) & 0xFFF] = context->bp.memorybreakpoint[i].oldwritelong;

            }

            context->bp.memorybreakpoint[i].addr = 0xFFFFFFFF;
            SH2SortMemoryBreakpoints(context);
            context->bp.nummemorybreakpoints--;
            { SH2DynMemRefresh(); return 0; }
         }
      }
   }

   return -1;
}

//////////////////////////////////////////////////////////////////////////////

memorybreakpoint_struct *SH2GetMemoryBreakpointList(SH2_struct *context) {
   return context->bp.memorybreakpoint;
}

//////////////////////////////////////////////////////////////////////////////

void SH2ClearMemoryBreakpoints(SH2_struct *context) {
   int i;
   for (i = 0; i < MAX_BREAKPOINTS; i++)
   {
      context->bp.memorybreakpoint[i].addr = 0xFFFFFFFF;
      context->bp.memorybreakpoint[i].flags = 0;
      context->bp.memorybreakpoint[i].oldreadbyte = NULL;
      context->bp.memorybreakpoint[i].oldreadword = NULL;
      context->bp.memorybreakpoint[i].oldreadlong = NULL;
      context->bp.memorybreakpoint[i].oldwritebyte = NULL;
      context->bp.memorybreakpoint[i].oldwriteword = NULL;
      context->bp.memorybreakpoint[i].oldwritelong = NULL;
   }
   context->bp.nummemorybreakpoints = 0;
}

//////////////////////////////////////////////////////////////////////////////

void SH2HandleBackTrace(SH2_struct *context)
{
   u16 inst = context->instruction;
   if ((inst & 0xF000) == 0xB000 || // BSR
      (inst & 0xF0FF) == 0x0003 || // BSRF
      (inst & 0xF0FF) == 0x400B)   // JSR
   {
      if (context->bt.numbacktrace < sizeof(context->bt.addr)/sizeof(u32))
      {
         context->bt.addr[context->bt.numbacktrace] = context->regs.PC;
         context->bt.numbacktrace++;
      }
   }
   else if ((inst == 0x000B) || // RTS
            (inst == 0x002B)) //RTE
   {
      if (context->bt.numbacktrace > 0)
         context->bt.numbacktrace--;
   }
}

//////////////////////////////////////////////////////////////////////////////

u32 *SH2GetBacktraceList(SH2_struct *context, int *size)
{
   *size = context->bt.numbacktrace;
   return context->bt.addr;
}

