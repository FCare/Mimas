/*  Copyright 2003-2006 Guillaume Duhamel
    Copyright 2005-2006 Theo Berkau
    Copyright 2015 Shinya Miyamoto(devmiyax)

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

/*! \file scu.c
    \brief SCU emulation functions.
*/

#include <stdlib.h>
#include <stddef.h>
#include "savestate.h"
#include "scu.h"
#include "debug.h"
#include "memory.h"
#include "sh2core.h"
#include "vdp1.h"
#include "yabause.h"
#include <inttypes.h>

Scu * ScuRegs;
scudspregs_struct * ScuDsp;
scubp_struct * ScuBP;
static int incFlg[4] = { 0 }; // plus utilisé ; gardé pour le format des sauvegardes
static void ScuTestInterruptMask(u8 id);
static void ScuTestAllInterrupt();
static void ScuDmaResetState(void);

static u8 accessCPUBus;
static u8 accessVdp1Ram;

static u8 currentInterrupt = 0xFF;
static u8 needEvaluate = 0;


//#define DSPLOG

#ifdef DSPLOG
static FILE * slogp = NULL;
#endif

//////////////////////////////////////////////////////////////////////////////

int ScuInit(void) {

   if ((ScuRegs = (Scu *) calloc(1, sizeof(Scu))) == NULL)
      return -1;

   memset(&ScuRegs->dma0, 0, sizeof(ScuRegs->dma0));
   memset(&ScuRegs->dma1, 0, sizeof(ScuRegs->dma1));
   memset(&ScuRegs->dma2, 0, sizeof(ScuRegs->dma2));
   ScuRegs->dma0.id = 1;
   ScuRegs->dma1.id = 2;
   ScuRegs->dma2.id = 3;

   accessCPUBus = 0;
   accessVdp1Ram = 0;

   if ((ScuDsp = (scudspregs_struct *) calloc(1, sizeof(scudspregs_struct))) == NULL)
      return -1;

   if ((ScuBP = (scubp_struct *) calloc(1, sizeof(scubp_struct))) == NULL)
      return -1;

   ScuDsp->jmpaddr = 0xFFFFFFFF;
   ScuDspReset();

   for (int i = 0; i < MAX_BREAKPOINTS; i++)
      ScuBP->codebreakpoint[i].addr = 0xFFFFFFFF;
   ScuBP->numcodebreakpoints = 0;
   ScuBP->BreakpointCallBack=NULL;
   ScuBP->inbreakpoint=0;

   return 0;
}

//////////////////////////////////////////////////////////////////////////////

void ScuDeInit(void) {
   if (ScuRegs)
      free(ScuRegs);
   ScuRegs = NULL;

   if (ScuDsp)
      free(ScuDsp);
   ScuDsp = NULL;

   if (ScuBP)
      free(ScuBP);
   ScuBP = NULL;
}

//////////////////////////////////////////////////////////////////////////////

void ScuReset(u8 powering_up) {
   if (ScuRegs == NULL) return;

   ScuRegs->IMS = 0xBFFF;
   ScuRegs->IST = 0x0;
   ScuRegs->AIACK = 0x0;
   ScuRegs->ASR0 = ScuRegs->ASR1 = 0x0;
   ScuRegs->AREF = 0x0;
   ScuRegs->RSEL = 0x0;
   ScuRegs->VER = 0x04; // Looks like all consumer saturn's used at least version 4


   ScuRegs->D0AD = ScuRegs->D1AD = ScuRegs->D2AD = 0x101;
   ScuRegs->D0EN = ScuRegs->D1EN = ScuRegs->D2EN = 0x0;
   ScuRegs->D0MD = ScuRegs->D1MD = ScuRegs->D2MD = 0x7;
   ScuRegs->DSTP = 0x0;
   ScuRegs->DSTA = 0x0;
   // Les registres d'adresse et de compte des DMA, les minuteries et les interruptions en
   // attente repartent de zéro (cœur MiSTer).
   ScuRegs->D0R = ScuRegs->D1R = ScuRegs->D2R = 0;
   ScuRegs->D0W = ScuRegs->D1W = ScuRegs->D2W = 0;
   ScuRegs->D0C = ScuRegs->D1C = ScuRegs->D2C = 0;
   ScuRegs->T0C = ScuRegs->T1S = 0;
   ScuRegs->timer0 = 0; ScuRegs->timer1_counter = 0; ScuRegs->timer0_set = 0;
   ScuRegs->timer1_set = 3;
   ScuDmaResetState();
   currentInterrupt = 0xFF;
   ScuRegs->ITEdge = 0;
   needEvaluate = 0;

   ScuDspReset();
   ScuRegs->PDA = 0x0;

   if (powering_up != 0) {
     ScuRegs->T1MD = 0x0;
     ScuRegs->timer0 = 0;
     ScuRegs->timer1 = 0;
   }

   ScuRegs->dma0_time = 0;
   ScuRegs->dma1_time = 0;
   ScuRegs->dma2_time = 0;

   memset((void *)ScuRegs->interrupts, 0, sizeof(scuinterrupt_struct) * 30);
   ScuRegs->NumberOfInterrupts = 0;

   memset(&ScuRegs->dma0, 0, sizeof(ScuRegs->dma0));
   memset(&ScuRegs->dma1, 0, sizeof(ScuRegs->dma1));
   memset(&ScuRegs->dma2, 0, sizeof(ScuRegs->dma2));

   ScuRegs->dma0.id = 1;
   ScuRegs->dma1.id = 2;
   ScuRegs->dma2.id = 3;

   currentInterrupt = 0xFF;

   // ScuTestInterruptMask();

}

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

/* Minuteries, d'après le cœur MiSTer.

   Minuterie 0 : compteur de lignes sur 10 bits, remis à zéro à la sortie de la suppression
   verticale et quand la validation (T1MD bit 0) passe à 1 ; il n'avance que validé.
   L'interruption part quand le compteur devient égal à T0C (front), minuterie validée.
   Minuterie 1 : compteur chargé à T1S x 4 cycles (2048 si T1S = 0) à l'entrée en suppression
   horizontale s'il est à zéro et que la minuterie est validée ; il décompte à chaque cycle et
   l'interruption part quand il arrive à 2. En mode synchronisé (T1MD bit 8) elle ne part que
   sur une ligne où la minuterie 0 vient de correspondre.
   timer0_set : la minuterie 0 a correspondu sur cette ligne. timer1_set bit 0 : dernière
   égalité vue ; bit 1 : l'interruption de la minuterie 1 peut être présentée au SH-2. */
static void ScuTimer1Allow(void) {
  if ((ScuRegs->IMS & 0x8) || !(ScuRegs->T1MD & 0x100)) ScuRegs->timer1_set |= 2;
}

static void ScuTimer0Check(void) {
  const u32 match = ((ScuRegs->timer0 & 0x3FF) == ScuRegs->T0C);
  const u32 old = ScuRegs->timer1_set & 1;
  ScuRegs->timer1_set = (ScuRegs->timer1_set & ~1u) | match;
  if (match && !old && (ScuRegs->T1MD & 0x1)) {
    ScuRegs->timer0_set = 1;
    ScuSendTimer0();
  }
}

INLINE void ScuTimer1Exec( u32 timing ) {
  const s32 old = ScuRegs->timer1_counter;
  if (old <= 0) return;
  ScuRegs->timer1_counter = (old > (s32)timing) ? old - (s32)timing : 0;
  if (old > 2 && ScuRegs->timer1_counter <= 2) {
    if (((ScuRegs->T1MD & 0x100) == 0) || (ScuRegs->timer0_set == 1)) ScuSendTimer1();
  }
}

/* DMA de la SCU.

   Le déroulement d'un transfert (lecture par mots de 32 bits dans un tampon, écritures de 1, 2
   ou 4 octets selon l'alignement, le compte et le pas d'écriture) suit Mednafen et ses tables
   de pas d'écriture, dressées cas par cas (scu_dma_*.inc). Vérifié par tests/scu contre la SCU
   du cœur MiSTer simulée sur les cas courants, contre Mednafen sur tous.

   - Un DMA dont la source et la destination sont sur le même bus, ou hors des bus A, B et C,
     est refusé : interruption de DMA illégal, rien n'est transféré.
   - À la fin, le registre d'adresse de lecture est mis à jour si le bit RUP du mode est à 1,
     celui d'écriture si WUP est à 1 (en mode indirect : l'adresse de la table). */
typedef struct { s16 delta; u8 size; u8 compare; } scudmatab_struct;
static const struct {
  const scudmatab_struct acb[2/*bus*/][8/*pas*/][4/*alignement*/][12/*compte*/][5];
  const scudmatab_struct aciv1[4][24][8];
} dma_write_tab = {
  {
    {
#include "scu_dma_actab.inc"
    },
    {
#include "scu_dma_btab.inc"
    }
  },
  {
#include "scu_dma_aciv1tab.inc"
  }
};

typedef struct {
  int actif;            // transfert en cours
  int indirect, final;  // mode indirect ; dernier transfert de la table
  int read_add;         // l'adresse de lecture avance (de 4)
  int write_add;        // code du pas d'écriture (0 à 7)
  int read_bus, write_bus, table_bus;
  u32 read_base, read_sub;
  u32 write_addr, count;
  u32 table_addr;
  u64 buffer;
  u32 tab;              // indice de l'entrée courante dans dma_write_tab
} scudmastate_struct;
#define DMATAB(d) (((const scudmatab_struct *)&dma_write_tab) + (d)->tab)
static scudmastate_struct dmastate[3];
static void ScuDmaResetState(void) { memset(dmastate, 0, sizeof dmastate); }

// Bus d'une adresse : 0 = A, 1 = B, 2 = C (RAM haute), -1 = aucun.
static int ScuDmaBus(u32 a) {
  if (a >= 0x02000000 && a <= 0x058FFFFF) return 0;
  if (a >= 0x05A00000 && a <= 0x05FDFFFF) return 1;
  if ((a & 0x07000000) == 0x06000000) return 2;
  return -1;
}

static u32 ScuDmaRead32(int bus, u32 a) {
  if (bus == 1) return ((u32)DMAMappedMemoryReadWord(a) << 16) | DMAMappedMemoryReadWord(a | 2);
  return DMAMappedMemoryReadLong(a);
}

static int ScuDmaBegin(scudmastate_struct *d, u32 ra, u32 wa, u32 bc) {
  const int rb = ScuDmaBus(ra), wb = ScuDmaBus(wa);
  if (rb < 0 || wb < 0 || rb == wb) return 0;
  d->read_bus = rb; d->write_bus = wb;
  d->read_base = ra & ~3u; d->read_sub = ra & 3;
  d->write_addr = wa; d->count = bc;
  d->buffer = ScuDmaRead32(rb, d->read_base);
  if (wb != 1 && d->write_add == 1)
    d->tab = &dma_write_tab.aciv1[wa & 3][(bc < 16) ? bc : (16 | (bc & 7))][0] - (const scudmatab_struct *)&dma_write_tab;
  else
    d->tab = &dma_write_tab.acb[wb == 1][d->write_add][wa & 3][(bc < 12) ? bc : (8 | (bc & 3))][0] - (const scudmatab_struct *)&dma_write_tab;
  return 1;
}

// Entrée suivante de la table du mode indirect : compte, destination, source.
static int ScuDmaNextIndirect(scudmastate_struct *d) {
  u32 tmp[3]; int i;
  for (i = 0; i < 3; i++) {
    tmp[i] = ScuDmaRead32(d->table_bus, d->table_addr);
    d->table_addr += d->read_add ? 4 : 0;
  }
  d->final = (tmp[2] & 0x80000000) != 0;
  tmp[0] &= 0xFFFFF;
  if (!tmp[0]) tmp[0] = 0x100000;
  return ScuDmaBegin(d, tmp[2] & 0x07FFFFFF, tmp[1] & 0x07FFFFFF, tmp[0]);
}

static void ScuDmaSync(scudmainfo_struct *dma, const scudmastate_struct *d) {
  dma->ReadAddress = d->read_base + d->read_sub;
  dma->WriteAddress = d->write_addr;
  dma->TransferNumber = d->actif ? (s32)d->count : 0;
}

/* Lance le DMA décrit par dmainfo (registres recopiés par l'appelant). */
void ScuSetAddValue(scudmainfo_struct * dmainfo) {
  scudmastate_struct *d = &dmastate[dmainfo->mode];
  int ok;
  memset(d, 0, sizeof *d);
  d->read_add = (dmainfo->AddValue & 0x100) != 0;
  d->write_add = dmainfo->AddValue & 0x7;
  d->indirect = (dmainfo->ModeAddressUpdate & 0x1000000) != 0;
  d->final = 1;
  dmainfo->ReadAdd = d->read_add ? 4 : 0;
  dmainfo->WriteAdd = (1 << d->write_add) & ~1;
  if (d->indirect) {
    d->table_addr = dmainfo->WriteAddress & 0x07FFFFFC;
    d->table_bus = ScuDmaBus(d->table_addr);
    ok = (d->table_bus >= 0) && ScuDmaNextIndirect(d);
  } else {
    u32 bc = dmainfo->TransferNumber;
    if (!bc) bc = dmainfo->mode ? 0x1000 : 0x100000;
    ok = ScuDmaBegin(d, dmainfo->ReadAddress & 0x07FFFFFF, dmainfo->WriteAddress & 0x07FFFFFF, bc);
    if (!ok) ScuSendDMAIllegal();
  }
  d->actif = ok;
  ScuDmaSync(dmainfo, d);
  LOG("DoDMA src=%08X,dst=%08X,size=%d, ra:%d/wa:%d flame=%d:%d\n",
    dmainfo->ReadAddress, dmainfo->WriteAddress, dmainfo->TransferNumber,
    dmainfo->ReadAdd, dmainfo->WriteAdd, yabsys.frame_count, yabsys.LineCount);
}

static INLINE u32 ScuDmaTake(scudmastate_struct *d, const u32 n) {
  int shift = ((3 ^ (d->read_sub & 3)) - (3 ^ (d->write_addr & 3 & (4 - n)))) * 8;
  d->read_sub += n;
  if (d->read_sub > 4) {
    if ((d->read_sub - n) < 4) shift += 32;
    d->read_sub -= 4;
    d->read_base += d->read_add ? 4 : 0;
    d->buffer = (d->buffer << 32) | ScuDmaRead32(d->read_bus, d->read_base);
  }
  return (shift > 0) ? (u32)(d->buffer >> shift) : (u32)(d->buffer << -shift);
}

static INLINE void ScuDmaPut(scudmastate_struct *d, const u32 n, const u32 db) {
  const u32 a = d->write_addr & ~(n - 1);
  // La donnée est sur ses voies de bus : l'octet d'adresse a est en bits 31-24 pour a & 3 = 0.
  const u32 v = db >> (((a & 3) ^ (4 - n)) << 3);
  if (n == 4) {
    if (d->write_bus == 1) { DMAMappedMemoryWriteWord(a, (u16)(db >> 16)); DMAMappedMemoryWriteWord(a | 2, (u16)db); }
    else DMAMappedMemoryWriteLong(a, db);
  }
  else if (n == 2) DMAMappedMemoryWriteWord(a, (u16)v);
  else DMAMappedMemoryWriteByte(a, (u8)v);
  d->count -= n;
}

/* Avance le transfert de *time écritures au plus. */
void SucDmaExec(scudmainfo_struct * dma, int * time ) {
  scudmastate_struct *d = &dmastate[dma->mode];
  const u32 start = d->write_addr;
  while (d->actif && *time > 0) {
    const scudmatab_struct *e = DMATAB(d);
    const u32 n = e->size;
    *time -= 1;
    if (n) ScuDmaPut(d, n, ScuDmaTake(d, n));
    d->write_addr += e->delta;
    if (d->count <= (u32)(s8)e->compare) d->tab++;
    if (!d->count || !n) {
      if (d->indirect && !d->final) {
        if (!ScuDmaNextIndirect(d)) d->actif = 0;
      } else {
        d->actif = 0;
      }
    }
  }
  if (d->write_bus == 2 && d->write_addr != start) {
    // la dernière écriture peut couvrir 4 octets à partir de l'adresse alignée
    const u32 lo = ((start < d->write_addr) ? start : d->write_addr) & ~3u;
    const u32 hi = ((start < d->write_addr) ? d->write_addr : start) + 4;
    SH2WriteNotify(NULL, lo, hi - lo);
  }
  ScuDmaSync(dma, d);
}

void ScuDmaCheck(scudmainfo_struct * dma, int time) {
  scudmastate_struct *d = &dmastate[dma->mode];
  int atime = time;
  if (!d->actif) { dma->TransferNumber = 0; return; }
  SucDmaExec(dma, &atime);
  if (d->actif) return;
  // Fin : mise à jour des registres d'adresse, interruption de fin.
  {
    const u32 ra = (d->read_base + d->read_sub) & 0x07FFFFFF;
    const u32 wa = (d->indirect ? d->table_addr : d->write_addr) & 0x07FFFFFF;
    const int rup = (dma->ModeAddressUpdate & 0x10000) && !d->indirect;
    const int wup = (dma->ModeAddressUpdate & 0x100) != 0;
    switch (dma->mode) {
      case 0: if (rup) ScuRegs->D0R = ra; if (wup) ScuRegs->D0W = wa; ScuSendLevel0DMAEnd(); break;
      case 1: if (rup) ScuRegs->D1R = ra; if (wup) ScuRegs->D1W = wa; ScuSendLevel1DMAEnd(); break;
      default: if (rup) ScuRegs->D2R = ra; if (wup) ScuRegs->D2W = wa; ScuSendLevel2DMAEnd(); break;
    }
  }
}

static int isOnCPUBUS(u32 addr) {
  addr &= 0x1FFFFFFF;
  if ((addr >= 0x6000000) && (addr < 0x8000000)) return 1; //HWRAM
  if ((addr >= 0x0200000) && (addr < 0x0300000)) return 1; //LWRAM
  return 0;
}

static void setupBusConcurrency(scudmainfo_struct * dma) {
  u8 oldaccessCPUBus = accessCPUBus;
  accessCPUBus &= ~(1<<dma->id);
  if (dma->TransferNumber > 0) {
    if (isOnCPUBUS(dma->WriteAddress) || isOnCPUBUS(dma->ReadAddress)) {
       accessCPUBus |= (1<<dma->id);
     }
  }
  if (accessCPUBus != oldaccessCPUBus) {
    if (accessCPUBus != 0) {
      SH2SetCPUConcurrency(MSH2,A_BUS_ACCESS);
      SH2SetCPUConcurrency(SSH2,A_BUS_ACCESS);
    } else {
      SH2ClearCPUConcurrency(MSH2,A_BUS_ACCESS);
      SH2ClearCPUConcurrency(SSH2,A_BUS_ACCESS);
    }
  }
}
static int isOnVDp1Ram(u32 addr) {
  addr &= 0x1FFFFFFF;
  if ((addr >= 0x5C00000) && (addr < 0x5C80000)) return 1; //VDP1Ram
  return 0;
}

static void setupVdp1Concurrency(scudmainfo_struct * dma) {
  u8 oldaccessVdp1Ram = accessVdp1Ram;
  accessVdp1Ram &= ~(1<<dma->id);
  if (dma->TransferNumber > 0) {
    if (isOnVDp1Ram(dma->WriteAddress) || isOnVDp1Ram(dma->ReadAddress)) {
       accessVdp1Ram |= (1<<dma->id);
     }
  }
  if (accessVdp1Ram != oldaccessVdp1Ram) {
    if (accessVdp1Ram != 0) {
      Vdp1SetDMAConcurrency();
    } else {
      Vdp1ClearDMAConcurrency();
    }
  }
}

static void ScuDmaProc(scudmainfo_struct * dma, int time) {
  ScuDmaCheck(dma, time);
  setupBusConcurrency(dma);
  setupVdp1Concurrency(dma);
}

//////////////////////////////////////////////////////////////////////////////
void ScuExec(u32 timing) {

  if (needEvaluate != 0) ScuTestAllInterrupt();
  // Un canal DMA sans transfert en cours et sans verrou de bus posé n'a rien à faire :
  // ScuDmaProc ne changerait rien.
  const u8 dmaLocks = accessCPUBus | accessVdp1Ram;
  if ((ScuRegs->dma0.TransferNumber > 0) || (dmaLocks & (1 << ScuRegs->dma0.id)))
    ScuDmaProc(&ScuRegs->dma0, (int)timing - ScuRegs->dma0.consumedCycles);
  if ((ScuRegs->dma1.TransferNumber > 0) || ((accessCPUBus | accessVdp1Ram) & (1 << ScuRegs->dma1.id)))
    ScuDmaProc(&ScuRegs->dma1, (int)timing - ScuRegs->dma1.consumedCycles);
  if ((ScuRegs->dma2.TransferNumber > 0) || ((accessCPUBus | accessVdp1Ram) & (1 << ScuRegs->dma2.id)))
    ScuDmaProc(&ScuRegs->dma2, (int)timing - ScuRegs->dma2.consumedCycles);

  ScuRegs->dma0.consumedCycles = 0;
  ScuRegs->dma1.consumedCycles = 0;
  ScuRegs->dma2.consumedCycles = 0;

   // DSP : programme en cours, pas à pas ou DMA en cours
   if (ScuDsp->fEX | ScuDsp->fES | ScuDsp->fT0) {
     ScuDspRun(timing);
   }

   ScuTimer1Exec(timing);
}

//////////////////////////////////////////////////////////////////////////////

static char *disd1bussrc(u8 num)
{
   switch(num) {
      case 0x0:
         return "M0";
      case 0x1:
         return "M1";
      case 0x2:
         return "M2";
      case 0x3:
         return "M3";
      case 0x4:
         return "MC0";
      case 0x5:
         return "MC1";
      case 0x6:
         return "MC2";
      case 0x7:
         return "MC3";
      case 0x9:
         return "ALL";
      case 0xA:
         return "ALH";
      default: break;
   }

   return "??";
}

//////////////////////////////////////////////////////////////////////////////

static char *disd1busdest(u8 num)
{
   switch(num) {
      case 0x0:
         return "MC0";
      case 0x1:
         return "MC1";
      case 0x2:
         return "MC2";
      case 0x3:
         return "MC3";
      case 0x4:
         return "RX";
      case 0x5:
         return "PL";
      case 0x6:
         return "RA0";
      case 0x7:
         return "WA0";
      case 0xA:
         return "LOP";
      case 0xB:
         return "TOP";
      case 0xC:
         return "CT0";
      case 0xD:
         return "CT1";
      case 0xE:
         return "CT2";
      case 0xF:
         return "CT3";
      default: break;
   }

   return "??";
}

//////////////////////////////////////////////////////////////////////////////

static char *disloadimdest(u8 num)
{
   switch(num) {
      case 0x0:
         return "MC0";
      case 0x1:
         return "MC1";
      case 0x2:
         return "MC2";
      case 0x3:
         return "MC3";
      case 0x4:
         return "RX";
      case 0x5:
         return "PL";
      case 0x6:
         return "RA0";
      case 0x7:
         return "WA0";
      case 0xA:
         return "LOP";
      case 0xC:
         return "PC";
      default: break;
   }

   return "??";
}

//////////////////////////////////////////////////////////////////////////////

static char *disdmaram(u8 num)
{
   switch(num)
   {
      case 0x0: // MC0
         return "MC0";
      case 0x1: // MC1
         return "MC1";
      case 0x2: // MC2
         return "MC2";
      case 0x3: // MC3
         return "MC3";
      case 0x4: // Program Ram
         return "PRG";
      default: break;
   }

   return "??";
}

//////////////////////////////////////////////////////////////////////////////

void ScuDspDisasm(u8 addr, char *outstring) {
   u32 instruction;
   u8 counter=0;
   u8 filllength=0;

   instruction = ScuDsp->ProgramRam[addr];

   sprintf(outstring, "%02X: ", addr);
   outstring+=strlen(outstring);

   if (instruction == 0)
   {
      sprintf(outstring, "NOP");
      return;
   }

   // Handle ALU commands
   switch (instruction >> 26)
   {
      case 0x0: // NOP
         break;
      case 0x1: // AND
         sprintf(outstring, "AND");
         counter = (u8)strlen(outstring);
         outstring+=(u8)strlen(outstring);
         break;
      case 0x2: // OR
         sprintf(outstring, "OR");
         counter = (u8)strlen(outstring);
         outstring+=(u8)strlen(outstring);
         break;
      case 0x3: // XOR
         sprintf(outstring, "XOR");
         counter = (u8)strlen(outstring);
         outstring+=(u8)strlen(outstring);
         break;
      case 0x4: // ADD
         sprintf(outstring, "ADD");
         counter = (u8)strlen(outstring);
         outstring+=(u8)strlen(outstring);
         break;
      case 0x5: // SUB
         sprintf(outstring, "SUB");
         counter = (u8)strlen(outstring);
         outstring+=(u8)strlen(outstring);
         break;
      case 0x6: // AD2
         sprintf(outstring, "AD2");
         counter = (u8)strlen(outstring);
         outstring+=(u8)strlen(outstring);
         break;
      case 0x8: // SR
         sprintf(outstring, "SR");
         counter = (u8)strlen(outstring);
         outstring+=(u8)strlen(outstring);
         break;
      case 0x9: // RR
         sprintf(outstring, "RR");
         counter = (u8)strlen(outstring);
         outstring+=(u8)strlen(outstring);
         break;
      case 0xA: // SL
         sprintf(outstring, "SL");
         counter = (u8)strlen(outstring);
         outstring+=(u8)strlen(outstring);
         break;
      case 0xB: // RL
         sprintf(outstring, "RL");
         counter = (u8)strlen(outstring);
         outstring+=(u8)strlen(outstring);
         break;
      case 0xF: // RL8
         sprintf(outstring, "RL8");
         counter = (u8)strlen(outstring);
         outstring+=(u8)strlen(outstring);
         break;
      default: break;
   }

   switch (instruction >> 30) {
      case 0x00: // Operation Commands
         filllength = 5 - counter;
         memset((void  *)outstring, 0x20, filllength);
         counter += filllength;
         outstring += filllength;

         if ((instruction >> 23) & 0x4)
         {
            sprintf(outstring, "MOV %s, X", disd1bussrc((instruction >> 20) & 0x7));
            counter+=(u8)strlen(outstring);
            outstring+=(u8)strlen(outstring);
         }

         filllength = 16 - counter;
         memset((void  *)outstring, 0x20, filllength);
         counter += filllength;
         outstring += filllength;

         switch ((instruction >> 23) & 0x3)
         {
            case 2:
               sprintf(outstring, "MOV MUL, P");
               counter+=(u8)strlen(outstring);
               outstring+=(u8)strlen(outstring);
               break;
            case 3:
               sprintf(outstring, "MOV %s, P", disd1bussrc((instruction >> 20) & 0x7));
               counter+=(u8)strlen(outstring);
               outstring+=(u8)strlen(outstring);
               break;
            default: break;
         }

         filllength = 27 - counter;
         memset((void  *)outstring, 0x20, filllength);
         counter += filllength;
         outstring += filllength;

         // Y-bus
         if ((instruction >> 17) & 0x4)
         {
            sprintf(outstring, "MOV %s, Y", disd1bussrc((instruction >> 14) & 0x7));
            counter+=(u8)strlen(outstring);
            outstring+=(u8)strlen(outstring);
         }

         filllength = 38 - counter;
         memset((void  *)outstring, 0x20, filllength);
         counter += filllength;
         outstring += filllength;

         switch ((instruction >> 17) & 0x3)
         {
            case 1:
               sprintf(outstring, "CLR A");
               counter+=(u8)strlen(outstring);
               outstring+=(u8)strlen(outstring);
               break;
            case 2:
               sprintf(outstring, "MOV ALU, A");
               counter+=(u8)strlen(outstring);
               outstring+=(u8)strlen(outstring);
               break;
            case 3:
               sprintf(outstring, "MOV %s, A", disd1bussrc((instruction >> 14) & 0x7));
               counter+=(u8)strlen(outstring);
               outstring+=(u8)strlen(outstring);
               break;
            default: break;
         }

         filllength = 50 - counter;
         memset((void  *)outstring, 0x20, filllength);
         counter += filllength;
         outstring += filllength;

         // D1-bus
         switch ((instruction >> 12) & 0x3)
         {
            case 1:
               sprintf(outstring, "MOV #$%02X, %s", (unsigned int)instruction & 0xFF, disd1busdest((instruction >> 8) & 0xF));
               outstring+=(u8)strlen(outstring);
               break;
            case 3:
               sprintf(outstring, "MOV %s, %s", disd1bussrc(instruction & 0xF), disd1busdest((instruction >> 8) & 0xF));
               outstring+=(u8)strlen(outstring);
               break;
            default:
               outstring[0] = 0x00;
               break;
         }

         break;
      case 0x02: // Load Immediate Commands
         if ((instruction >> 25) & 1)
         {
            switch ((instruction >> 19) & 0x3F) {
               case 0x01:
                  sprintf(outstring, "MVI #$%05X,%s,NZ", (unsigned int)instruction & 0x7FFFF, disloadimdest((instruction >> 26) & 0xF));
                  break;
               case 0x02:
                  sprintf(outstring, "MVI #$%05X,%s,NS", (unsigned int)instruction & 0x7FFFF, disloadimdest((instruction >> 26) & 0xF));
                  break;
               case 0x03:
                  sprintf(outstring, "MVI #$%05X,%s,NZS", (unsigned int)instruction & 0x7FFFF, disloadimdest((instruction >> 26) & 0xF));
                  break;
               case 0x04:
                  sprintf(outstring, "MVI #$%05X,%s,NC", (unsigned int)instruction & 0x7FFFF, disloadimdest((instruction >> 26) & 0xF));
                  break;
               case 0x08:
                  sprintf(outstring, "MVI #$%05X,%s,NT0", (unsigned int)instruction & 0x7FFFF, disloadimdest((instruction >> 26) & 0xF));
                  break;
               case 0x21:
                  sprintf(outstring, "MVI #$%05X,%s,Z", (unsigned int)instruction & 0x7FFFF, disloadimdest((instruction >> 26) & 0xF));
                  break;
               case 0x22:
                  sprintf(outstring, "MVI #$%05X,%s,S", (unsigned int)instruction & 0x7FFFF, disloadimdest((instruction >> 26) & 0xF));
                  break;
               case 0x23:
                  sprintf(outstring, "MVI #$%05X,%s,ZS", (unsigned int)instruction & 0x7FFFF, disloadimdest((instruction >> 26) & 0xF));
                  break;
               case 0x24:
                  sprintf(outstring, "MVI #$%05X,%s,C", (unsigned int)instruction & 0x7FFFF, disloadimdest((instruction >> 26) & 0xF));
                  break;
               case 0x28:
                  sprintf(outstring, "MVI #$%05X,%s,T0", (unsigned int)instruction & 0x7FFFF, disloadimdest((instruction >> 26) & 0xF));
                  break;
               default: break;
            }
         }
         else
         {
           //sprintf(outstring, "MVI #$%08X,%s", (instruction & 0xFFFFFF) | ((instruction & 0x1000000) ? 0xFF000000 : 0x00000000), disloadimdest((instruction >> 26) & 0xF));
           sprintf(outstring, "MVI #$%08X,%s", (instruction & 0x1FFFFFF) << 2,disloadimdest((instruction >> 26) & 0xF));
         }

         break;
      case 0x03: // Other
         switch((instruction >> 28) & 0x3) {
            case 0x00: // DMA Commands
            {
               int addressAdd;

               if (instruction & 0x1000)
                  addressAdd = (instruction >> 15) & 0x7;
               else
                  addressAdd = (instruction >> 15) & 0x1;

               switch(addressAdd)
               {
                  case 0: // Add 0
                     addressAdd = 0;
                     break;
                  case 1: // Add 1
                     addressAdd = 1;
                     break;
                  case 2: // Add 2
                     addressAdd = 2;
                     break;
                  case 3: // Add 4
                     addressAdd = 4;
                     break;
                  case 4: // Add 8
                     addressAdd = 8;
                     break;
                  case 5: // Add 16
                     addressAdd = 16;
                     break;
                  case 6: // Add 32
                     addressAdd = 32;
                     break;
                  case 7: // Add 64
                     addressAdd = 64;
                     break;
                  default:
                     addressAdd = 0;
                     break;
               }

               LOG("DMA Add = %X, addressAdd = %d", (instruction >> 15) & 0x7, addressAdd);

               // Write Command name
               sprintf(outstring, "DMA");
               outstring+=(u8)strlen(outstring);

               // Is h bit set?
               if (instruction & 0x4000)
               {
                  outstring[0] = 'H';
                  outstring++;
               }

               sprintf(outstring, "%d ", addressAdd);
               outstring+=(u8)strlen(outstring);

               if (instruction & 0x2000)
               {
                  // Command Format 2
                  if (instruction & 0x1000)
                     sprintf(outstring, "%s, D0, %s", disdmaram((instruction >> 8) & 0x7), disd1bussrc(instruction & 0x7));
                  else
                     sprintf(outstring, "D0, %s, %s", disdmaram((instruction >> 8) & 0x7), disd1bussrc(instruction & 0x7));
               }
               else
               {
                  // Command Format 1
                  if (instruction & 0x1000)
                     sprintf(outstring, "%s, D0, #$%02X", disdmaram((instruction >> 8) & 0x7), (int)(instruction & 0xFF));
                  else
                     sprintf(outstring, "D0, %s, #$%02X", disdmaram((instruction >> 8) & 0x7), (int)(instruction & 0xFF));
               }

               break;
            }
            case 0x01: // Jump Commands
               switch ((instruction >> 19) & 0x7F) {
                  case 0x00:
                     sprintf(outstring, "JMP $%02X", (unsigned int)instruction & 0xFF);
                     break;
                  case 0x41:
                     sprintf(outstring, "JMP NZ,$%02X", (unsigned int)instruction & 0xFF);
                     break;
                  case 0x42:
                     sprintf(outstring, "JMP NS,$%02X", (unsigned int)instruction & 0xFF);
                     break;
                  case 0x43:
                     sprintf(outstring, "JMP NZS,$%02X", (unsigned int)instruction & 0xFF);
                     break;
                  case 0x44:
                     sprintf(outstring, "JMP NC,$%02X", (unsigned int)instruction & 0xFF);
                     break;
                  case 0x48:
                     sprintf(outstring, "JMP NT0,$%02X", (unsigned int)instruction & 0xFF);
                     break;
                  case 0x61:
                     sprintf(outstring, "JMP Z,$%02X", (unsigned int)instruction & 0xFF);
                     break;
                  case 0x62:
                     sprintf(outstring, "JMP S,$%02X", (unsigned int)instruction & 0xFF);
                     break;
                  case 0x63:
                     sprintf(outstring, "JMP ZS,$%02X", (unsigned int)instruction & 0xFF);
                     break;
                  case 0x64:
                     sprintf(outstring, "JMP C,$%02X", (unsigned int)instruction & 0xFF);
                     break;
                  case 0x68:
                     sprintf(outstring, "JMP T0,$%02X", (unsigned int)instruction & 0xFF);
                     break;
                  default:
                     sprintf(outstring, "Unknown JMP");
                     break;
               }
               break;
            case 0x02: // Loop bottom Commands
               if (instruction & 0x8000000)
                  sprintf(outstring, "LPS");
               else
                  sprintf(outstring, "BTM");

               break;
            case 0x03: // End Commands
               if (instruction & 0x8000000)
                  sprintf(outstring, "ENDI");
               else
                  sprintf(outstring, "END");

               break;
            default: break;
         }
         break;
      default:
         sprintf(outstring, "Invalid opcode");
         break;
   }
}

//////////////////////////////////////////////////////////////////////////////

void ScuDspStep(void) {
   if (ScuDsp)
      ScuDspRun(2);
}

//////////////////////////////////////////////////////////////////////////////

int ScuDspSaveProgram(const char *filename) {
   FILE *fp;
   u32 i;
   u8 *buffer;

   if (!filename)
      return -1;

   if ((fp = fopen(filename, "wb")) == NULL)
      return -1;

   if ((buffer = (u8 *)malloc(sizeof(ScuDsp->ProgramRam))) == NULL)
   {
      fclose(fp);
      return -2;
   }

   for (i = 0; i < 256; i++)
   {
      buffer[i * 4] = (u8)(ScuDsp->ProgramRam[i] >> 24);
      buffer[(i * 4)+1] = (u8)(ScuDsp->ProgramRam[i] >> 16);
      buffer[(i * 4)+2] = (u8)(ScuDsp->ProgramRam[i] >> 8);
      buffer[(i * 4)+3] = (u8)ScuDsp->ProgramRam[i];
   }

   fwrite((void *)buffer, 1, sizeof(ScuDsp->ProgramRam), fp);
   fclose(fp);
   free(buffer);

   return 0;
}

//////////////////////////////////////////////////////////////////////////////

int ScuDspSaveMD(const char *filename, int num) {
   FILE *fp;
   u32 i;
   u8 *buffer;

   if (!filename)
      return -1;

   if ((fp = fopen(filename, "wb")) == NULL)
      return -1;

   if ((buffer = (u8 *)malloc(sizeof(ScuDsp->MD[num]))) == NULL)
   {
      fclose(fp);
      return -2;
   }

   for (i = 0; i < 64; i++)
   {
      buffer[i * 4] = (u8)(ScuDsp->MD[num][i] >> 24);
      buffer[(i * 4)+1] = (u8)(ScuDsp->MD[num][i] >> 16);
      buffer[(i * 4)+2] = (u8)(ScuDsp->MD[num][i] >> 8);
      buffer[(i * 4)+3] = (u8)ScuDsp->MD[num][i];
   }

   fwrite((void *)buffer, 1, sizeof(ScuDsp->MD[num]), fp);
   fclose(fp);
   free(buffer);

   return 0;
}

//////////////////////////////////////////////////////////////////////////////

void ScuDspGetRegisters(scudspregs_struct *regs) {
   if (regs != NULL) {
      ScuDspSyncPublic();
      memcpy(regs, ScuDsp, sizeof(scudspregs_struct));
      // Pour le débogueur, PC est l'adresse de la prochaine instruction exécutée.
      regs->ProgControlPort.part.P = regs->PC = ScuDsp->PC - 1;
   }
}

//////////////////////////////////////////////////////////////////////////////

void ScuDspSetRegisters(scudspregs_struct *regs) {
   if (regs != NULL) {
      memcpy(ScuDsp->ProgramRam, regs->ProgramRam, sizeof(u32) * 256);
      memcpy(ScuDsp->MD, regs->MD, sizeof(u32) * 64 * 4);

      ScuDsp->ProgControlPort.all = regs->ProgControlPort.all;
      ScuDsp->PC = regs->ProgControlPort.part.P;
      ScuDsp->TOP = regs->TOP;
      ScuDsp->LOP = regs->LOP;
      ScuDsp->jmpaddr = 0xFFFFFFFF;
      ScuDsp->delayed = 0;
      ScuDsp->DataRamPage = regs->DataRamPage;
      ScuDsp->DataRamReadAddress = regs->DataRamReadAddress;
      memcpy(ScuDsp->CT, regs->CT, sizeof(u8) * 4);
      ScuDsp->RX = regs->RX;
      ScuDsp->RY = regs->RY;
      ScuDsp->RA0 = regs->RA0;
      ScuDsp->WA0 = regs->WA0;

      ScuDsp->AC.all = regs->AC.all;
      ScuDsp->P.all = regs->P.all;
      // Même convention qu'une ancienne sauvegarde : PC = prochaine instruction exécutée.
      ScuDspFromOldState();
   }
}

//////////////////////////////////////////////////////////////////////////////

void ScuDspSetBreakpointCallBack(void (*func)(u32)) {
   ScuBP->BreakpointCallBack = func;
}

//////////////////////////////////////////////////////////////////////////////

int ScuDspAddCodeBreakpoint(u32 addr) {
   int i;

   if (ScuBP->numcodebreakpoints < MAX_BREAKPOINTS) {
      // Make sure it isn't already on the list
      for (i = 0; i < ScuBP->numcodebreakpoints; i++)
      {
         if (addr == ScuBP->codebreakpoint[i].addr)
            return -1;
      }

      ScuBP->codebreakpoint[ScuBP->numcodebreakpoints].addr = addr;
      ScuBP->numcodebreakpoints++;

      return 0;
   }

   return -1;
}

//////////////////////////////////////////////////////////////////////////////

static void ScuDspSortCodeBreakpoints(void) {
   int i, i2;
   u32 tmp;

   for (i = 0; i < (MAX_BREAKPOINTS-1); i++)
   {
      for (i2 = i+1; i2 < MAX_BREAKPOINTS; i2++)
      {
         if (ScuBP->codebreakpoint[i].addr == 0xFFFFFFFF &&
            ScuBP->codebreakpoint[i2].addr != 0xFFFFFFFF)
         {
            tmp = ScuBP->codebreakpoint[i].addr;
            ScuBP->codebreakpoint[i].addr = ScuBP->codebreakpoint[i2].addr;
            ScuBP->codebreakpoint[i2].addr = tmp;
         }
      }
   }
}

//////////////////////////////////////////////////////////////////////////////

int ScuDspDelCodeBreakpoint(u32 addr) {
   int i;

   if (ScuBP->numcodebreakpoints > 0) {
      for (i = 0; i < ScuBP->numcodebreakpoints; i++) {
         if (ScuBP->codebreakpoint[i].addr == addr)
         {
            ScuBP->codebreakpoint[i].addr = 0xFFFFFFFF;
            ScuDspSortCodeBreakpoints();
            ScuBP->numcodebreakpoints--;
            return 0;
         }
      }
   }

   return -1;
}

//////////////////////////////////////////////////////////////////////////////

scucodebreakpoint_struct *ScuDspGetBreakpointList(void) {
   return ScuBP->codebreakpoint;
}

//////////////////////////////////////////////////////////////////////////////

void ScuDspClearCodeBreakpoints(void) {
   int i;
   for (i = 0; i < MAX_BREAKPOINTS; i++)
      ScuBP->codebreakpoint[i].addr = 0xFFFFFFFF;

   ScuBP->numcodebreakpoints = 0;
}

//////////////////////////////////////////////////////////////////////////////

u8 FASTCALL ScuReadByte(SH2_struct *sh, u8* mem, u32 addr) {
   addr &= 0xFF;

   switch(addr) {
      case 0xA7:
         return (ScuRegs->IST & 0xFF);
      default:
         LOG("Unhandled SCU Register byte read %08X\n", addr);
         return 0;
   }

   return 0;
}

//////////////////////////////////////////////////////////////////////////////

u16 FASTCALL ScuReadWord(SH2_struct *sh, u8* mem, u32 addr) {
   addr &= 0xFF;
   LOG("Unhandled SCU Register word read %08X\n", addr);

   return 0;
}

//////////////////////////////////////////////////////////////////////////////

u32 FASTCALL ScuReadLong(SH2_struct *sh, u8* mem, u32 addr) {
   addr &= 0xFF;
   //LOG("scu: read  %08X @ %08X", addr, CurrentSH2->regs.PC);
   switch(addr) {
      case 0:
         return ScuRegs->D0R & 0x07FFFFFF;
      case 4:
         return ScuRegs->D0W & 0x07FFFFFF;
      case 8:
         return ScuRegs->D0C;
      case 0x20:
         return ScuRegs->D1R & 0x07FFFFFF;
      case 0x24:
         return ScuRegs->D1W & 0x07FFFFFF;
      case 0x28:
         return ScuRegs->D1C;
      case 0x40:
         return ScuRegs->D2R & 0x07FFFFFF;
      case 0x44:
         return ScuRegs->D2W & 0x07FFFFFF;
      case 0x48:
         return ScuRegs->D2C;
      case 0x7C: {
        if (ScuRegs->dma0.TransferNumber > 0) { ScuRegs->DSTA |= 0x10; }else{ ScuRegs->DSTA &= ~0x10;  }
        if (ScuRegs->dma1.TransferNumber > 0) { ScuRegs->DSTA |= 0x100; }else{ ScuRegs->DSTA &= ~0x100;  }
        if (ScuRegs->dma2.TransferNumber > 0) { ScuRegs->DSTA |= 0x1000; }else{ ScuRegs->DSTA &= ~0x1000; }
        return ScuRegs->DSTA;
      }
      case 0x80: // DSP Program Control Port
      case 0x8C: // DSP Data Ram Data Port
         return ScuDspReadPort(addr);
      case 0xA4:
         return ScuRegs->IST & 0xFFFF3FFF;
      case 0xC4:
         return ScuRegs->RSEL;
      case 0xC8:
         return ScuRegs->VER;
      default:
         LOG("Unhandled SCU Register long read %08X\n", addr);
         return 0;
   }
}

//////////////////////////////////////////////////////////////////////////////
struct intCtrl {
  unsigned int vector;
  unsigned int mask;
  unsigned int status;
  unsigned int level;
};

enum {
  VBLANK_IN = 0,
  VBLANK_OUT,
  HBLANK_IN,
  TIMER_0,
  TIMER_1,
  DSP_END,
  SOUND_REQ,
  SYS_MANAGER,
  PAD_INT,
  EXT_00,
  EXT_01,
  EXT_02,
  EXT_03,
  LVL2_DMA,
  LVL1_DMA,
  LVL0_DMA,
  EXT_04,
  EXT_05,
  EXT_06,
  EXT_07,
  DMA_ILL,
  SPRITE_END,
  EXT_08,
  EXT_09,
  EXT_10,
  EXT_11,
  EXT_12,
  EXT_13,
  EXT_14,
  EXT_15
};

//SCU ST-97-R5-072694 p27
struct intCtrl ScuInterrupt[30] = {
  {0x40, 0x0001, 0x00000001, 0xF}, //VBlankIn
  {0x41, 0x0002, 0x00000002, 0xE}, //VBlankOut
  {0x42, 0x0004, 0x00000004, 0xD}, //HBlankin
  {0x43, 0x0008, 0x00000008, 0xC}, //Timer0
  {0x44, 0x0010, 0x00000010, 0xB}, //Timer1
  {0x45, 0x0020, 0x00000020, 0xA}, //DSP end
  {0x46, 0x0040, 0x00000040, 0x9}, //SoundRequest
  {0x47, 0x0080, 0x00000080, 0x8}, //System Manager
  {0x48, 0x0100, 0x00000100, 0x8}, //PAD Interrupt
  {0x50, 0x8000, 0x00010000, 0x7}, //External 00
  {0x51, 0x8000, 0x00020000, 0x7}, //External 01
  {0x52, 0x8000, 0x00040000, 0x7}, //External 02
  {0x53, 0x8000, 0x00080000, 0x7}, //External 03
  {0x49, 0x0200, 0x00000200, 0x6}, //Level-2 DMA End
  {0x4A, 0x0400, 0x00000400, 0x6}, //Level-1 DMA End
  {0x4B, 0x0800, 0x00000800, 0x5}, //Level-0 DMA End
  {0x54, 0x8000, 0x00100000, 0x4}, //External 04
  {0x55, 0x8000, 0x00200000, 0x4}, //External 05
  {0x56, 0x8000, 0x00400000, 0x4}, //External 06
  {0x57, 0x8000, 0x00800000, 0x4}, //External 07
  {0x4C, 0x1000, 0x00001000, 0x3}, //DMA-illegal
  {0x4D, 0x2000, 0x00002000, 0x2}, //Sprite Draw End
  {0x58, 0x8000, 0x01000000, 0x1}, //External 08
  {0x59, 0x8000, 0x02000000, 0x1}, //External 09
  {0x5A, 0x8000, 0x04000000, 0x1}, //External 10
  {0x5B, 0x8000, 0x08000000, 0x1}, //External 11
  {0x5C, 0x8000, 0x10000000, 0x1}, //External 12
  {0x5D, 0x8000, 0x20000000, 0x1}, //External 13
  {0x5E, 0x8000, 0x40000000, 0x1}, //External 14
  {0x5F, 0x8000, 0x80000000, 0x1}, //External 15

};

void FASTCALL ScuWriteByte(SH2_struct *sh, u8* mem, u32 addr, u8 val) {
   addr &= 0xFF;
   switch(addr) {
      case 0xA7:
         ScuRegs->IST &= (0xFFFFFF00 | val);
         ScuRegs->ITEdge = ScuRegs->IST;
         needEvaluate = 1;
         return;
      default:
         LOG("Unhandled SCU Register byte write %08X\n", addr);
         return;
   }
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL ScuWriteWord(SH2_struct *sh, u8* mem, u32 addr, UNUSED u16 val) {
   addr &= 0xFF;
   LOG("Unhandled SCU Register word write %08X\n", addr);
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL ScuWriteLong(SH2_struct *sh, u8* mem, u32 addr, u32 val) {
   addr &= 0xFF;
  LOG("scu: write %08X:%08X\n", addr, val);
   switch(addr) {
      case 0:
         ScuRegs->D0R = val & 0x07FFFFFF;
         break;
      case 4:
         ScuRegs->D0W = val & 0x07FFFFFF;
         break;
      case 8:
         ScuRegs->D0C = val & 0x000FFFFF;
         break;
      case 0xC:
         ScuRegs->D0AD = val & 0x00000107;
         break;
      case 0x10:
      if (((val & 0x101) == 0x101) && ((ScuRegs->D0MD & 0x7) == 0x7))  // lancement direct : validation et départ
         {
            if (ScuRegs->dma0.TransferNumber != 0) {
              ScuDmaProc(&ScuRegs->dma0, 0x7FFFFFFF);
            }
            ScuRegs->dma0.mode = 0;
            ScuRegs->dma0.ReadAddress = ScuRegs->D0R;
            ScuRegs->dma0.WriteAddress = ScuRegs->D0W;
            ScuRegs->dma0.TransferNumber = ScuRegs->D0C;
            ScuRegs->dma0.AddValue = ScuRegs->D0AD;
            ScuRegs->dma0.ModeAddressUpdate = ScuRegs->D0MD;
            ScuSetAddValue(&ScuRegs->dma0);
            ScuRegs->dma0.consumedCycles = (sh->target_cycles - sh->cycles)/2;
            ScuDmaProc(&ScuRegs->dma0, ScuRegs->dma0.consumedCycles);
         }
         ScuRegs->D0EN = val & 0x00000101;
         break;
      case 0x14:
         ScuRegs->D0MD = val & 0x01010107;
         break;
      case 0x20:
         ScuRegs->D1R = val & 0x07FFFFFF;
         break;
      case 0x24:
         ScuRegs->D1W = val & 0x07FFFFFF;
         break;
      case 0x28:
         ScuRegs->D1C = val & 0x00000FFF;
         break;
      case 0x2C:
         ScuRegs->D1AD = val & 0x00000107;
         break;
      case 0x30:
      if (((val & 0x101) == 0x101) && ((ScuRegs->D1MD & 0x7) == 0x7))  // lancement direct : validation et départ
         {
            if (ScuRegs->dma1.TransferNumber != 0) {
              ScuDmaProc(&ScuRegs->dma1, 0x7FFFFFFF);
            }

            ScuRegs->dma1.mode = 1;
            ScuRegs->dma1.ReadAddress = ScuRegs->D1R;
            ScuRegs->dma1.WriteAddress = ScuRegs->D1W;
            ScuRegs->dma1.TransferNumber = ScuRegs->D1C;
            ScuRegs->dma1.AddValue = ScuRegs->D1AD;
            ScuRegs->dma1.ModeAddressUpdate = ScuRegs->D1MD;
            ScuSetAddValue(&ScuRegs->dma1);
            ScuRegs->dma1.consumedCycles = (sh->target_cycles - sh->cycles)/2;
            ScuDmaProc(&ScuRegs->dma1, ScuRegs->dma1.consumedCycles);
         }
         ScuRegs->D1EN = val & 0x00000101;
         break;
      case 0x34:
         ScuRegs->D1MD = val & 0x01010107;
         break;
      case 0x40:
         ScuRegs->D2R = val & 0x07FFFFFF;
         break;
      case 0x44:
         ScuRegs->D2W = val & 0x07FFFFFF;
         break;
      case 0x48:
         ScuRegs->D2C = val & 0x00000FFF;
         break;
      case 0x4C:
         ScuRegs->D2AD = val & 0x00000107;
         break;
      case 0x50:
      if (((val & 0x101) == 0x101) && ((ScuRegs->D2MD & 0x7) == 0x7))  // lancement direct : validation et départ
         {

            if (ScuRegs->dma2.TransferNumber != 0) {
              ScuDmaProc(&ScuRegs->dma2, 0x7FFFFFFF);
            }

            ScuRegs->dma2.mode = 2;
            ScuRegs->dma2.ReadAddress = ScuRegs->D2R;
            ScuRegs->dma2.WriteAddress = ScuRegs->D2W;
            ScuRegs->dma2.TransferNumber = ScuRegs->D2C;
            ScuRegs->dma2.AddValue = ScuRegs->D2AD;
            ScuRegs->dma2.ModeAddressUpdate = ScuRegs->D2MD;
            ScuSetAddValue(&ScuRegs->dma2);
            ScuRegs->dma2.consumedCycles = (sh->target_cycles - sh->cycles)/2;
            ScuDmaProc(&ScuRegs->dma2, ScuRegs->dma2.consumedCycles);
         }
         ScuRegs->D2EN = val & 0x00000101;
         break;
      case 0x54:
         ScuRegs->D2MD = val & 0x01010107;
         break;
      case 0x60:
         ScuRegs->DSTP = val;
         break;
      case 0x7C:
        // DSTA ne s'écrit pas
        break;
      case 0x80: // DSP Program Control Port
      case 0x84: // DSP Program Ram Data Port
      case 0x88: // DSP Data Ram Address Port
      case 0x8C: // DSP Data Ram Data Port
         ScuDspWritePort(addr, val);
         break;
      case 0x90:
         ScuRegs->T0C = val & 0x3FF;
         ScuTimer0Check();
         break;
      case 0x94:
         ScuRegs->T1S = val & 0x1FF;
         ScuRegs->timer1_preset = val;
         break;
      case 0x98:
         if ((val & 0x1) && !(ScuRegs->T1MD & 0x1)) {
           // validation : le compteur de lignes repart de zéro, et une égalité compte comme un front
           ScuRegs->timer0 = 0;
           ScuRegs->timer1_set &= ~1u;
         }
         ScuRegs->T1MD = val & 0x101;
         ScuTimer0Check();
         ScuTimer1Allow();
         needEvaluate = 1;
         break;
      case 0xA0:
         //remove Interrupt which were not maked but masked now
         if (needEvaluate != 0) {
           ScuTestAllInterrupt();
         }
         ScuRegs->IMS = val & 0xBFFF;
         ScuTimer1Allow();
         needEvaluate = 1;
         break;
      case 0xA4:
         //remove Interrupt which occured and for which status has been cleared
         if (needEvaluate != 0) {
           ScuTestAllInterrupt();
         }
         ScuRegs->IST &= val;
         ScuRegs->ITEdge = ScuRegs->IST;
         needEvaluate = 1;
         break;
      case 0xA8:
         ScuRegs->AIACK = val & 1;
         needEvaluate = 1;
         break;
      case 0xB0:
         ScuRegs->ASR0 = val;
         break;
      case 0xB4:
         ScuRegs->ASR1 = val;
         break;
      case 0xB8:
         ScuRegs->AREF = val;
         break;
      case 0xC4:
         ScuRegs->RSEL = val & 1;
         break;
      default:
         LOG("Unhandled SCU Register long write %08X\n", addr);
         break;
   }
}

/* Interruptions, d'après le cœur MiSTer et Mednafen (d'accord entre eux) :
   - un bit de IST est une interruption en attente ; elle n'est présentée au SH-2 que si elle
     n'est pas masquée et qu'aucune autre n'est déjà présentée, la plus prioritaire d'abord ;
   - à ce moment son bit de IST retombe ;
   - quand le SH-2 la prend (lecture du vecteur), IMS revient à BFFFH : tout est masqué
     jusqu'à ce que le programme récrive IMS. */
void ScuAcceptInterrupt(SH2_struct *sh) {
  ScuRegs->IMS = 0xBFFF;
  ScuTimer1Allow();
  currentInterrupt = 0xFF;
  needEvaluate = 1;
}

static void ScuTestAllInterrupt()
{
  int i;
  needEvaluate = 0;
  if (currentInterrupt != 0xFF) return;   // une interruption est déjà présentée au SH-2
  for (i = 0; i <= EXT_15; i++)
  {
    const unsigned int mask = ScuInterrupt[i].mask;
    if ((ScuRegs->IST & ScuInterrupt[i].status) == 0) continue;
    if (mask == 0x8000) {
      // bus A : il faut aussi l'acquittement AIACK
      if (!ScuRegs->AIACK || (ScuRegs->IMS & 0x8000)) continue;
    } else if (ScuRegs->IMS & mask) continue;
    if (i == TIMER_1 && !(ScuRegs->timer1_set & 2)) continue;   // minuterie 1 synchronisée : attend
    if (i == TIMER_0) { ScuRegs->timer1_set &= ~2u; ScuTimer1Allow(); }
    currentInterrupt = i;
    ScuRegs->IST &= ~ScuInterrupt[i].status;
    ScuRegs->ITEdge = ScuRegs->IST;
    SH2IntcSetIrl(MSH2, ScuInterrupt[i].level, ScuInterrupt[i].vector);
    if ((i == VBLANK_IN) && (yabsys.IsSSH2Running)) SH2IntcSetIrl(SSH2, 6, 0x43); //Slave is in auto vector mode
    if ((i == HBLANK_IN) && (yabsys.IsSSH2Running)) SH2IntcSetIrl(SSH2, 2, 0x41);
    return;
  }
}

static void ScuTestInterruptMask(u8 i)
{
  ScuTestAllInterrupt();
}

//////////////////////////////////////////////////////////////////////////////

static INLINE void SetInterrupt(u8 id) {
  ScuRegs->IST |= ScuInterrupt[id].status;
  ScuRegs->ITEdge = ScuRegs->IST;
  ScuTestAllInterrupt();
}

// 3.2 DMA control register
static INLINE void ScuChekIntrruptDMA(int id){

  if ((ScuRegs->D0EN & 0x100) && (ScuRegs->D0MD & 0x07) == id){
    if (ScuRegs->dma0.TransferNumber > 0) {
      ScuDmaProc(&ScuRegs->dma0, 0x7FFFFFFF);
    }
    ScuRegs->dma0.mode = 0;
    ScuRegs->dma0.ReadAddress = ScuRegs->D0R;
    ScuRegs->dma0.WriteAddress = ScuRegs->D0W;
    ScuRegs->dma0.TransferNumber = ScuRegs->D0C;
    ScuRegs->dma0.AddValue = ScuRegs->D0AD;
    ScuRegs->dma0.ModeAddressUpdate = ScuRegs->D0MD;
    ScuSetAddValue(&ScuRegs->dma0);
    ScuRegs->D0EN = 0;
  }
  if ((ScuRegs->D1EN & 0x100) && (ScuRegs->D1MD & 0x07) == id){
    if (ScuRegs->dma1.TransferNumber > 0) {
      ScuDmaProc(&ScuRegs->dma1, 0x7FFFFFFF);
    }
    ScuRegs->dma1.mode = 1;
    ScuRegs->dma1.ReadAddress = ScuRegs->D1R;
    ScuRegs->dma1.WriteAddress = ScuRegs->D1W;
    ScuRegs->dma1.TransferNumber = ScuRegs->D1C;
    ScuRegs->dma1.AddValue = ScuRegs->D1AD;
    ScuRegs->dma1.ModeAddressUpdate = ScuRegs->D1MD;
    ScuSetAddValue(&ScuRegs->dma1);
    ScuRegs->D1EN = 0;
  }
  if ((ScuRegs->D2EN & 0x100) && (ScuRegs->D2MD & 0x07) == id){
    if (ScuRegs->dma2.TransferNumber > 0) {
      ScuDmaProc(&ScuRegs->dma2, 0x7FFFFFFF);
    }
    ScuRegs->dma2.mode = 2;
    ScuRegs->dma2.ReadAddress = ScuRegs->D2R;
    ScuRegs->dma2.WriteAddress = ScuRegs->D2W;
    ScuRegs->dma2.TransferNumber = ScuRegs->D2C;
    ScuRegs->dma2.AddValue = ScuRegs->D2AD;
    ScuRegs->dma2.ModeAddressUpdate = ScuRegs->D2MD;
    ScuSetAddValue(&ScuRegs->dma2);
    ScuRegs->D2EN = 0;
  }
}

//////////////////////////////////////////////////////////////////////////////

void ScuSendVBlankIN(void) {
   SetInterrupt(VBLANK_IN);
   ScuChekIntrruptDMA(0);
}

//////////////////////////////////////////////////////////////////////////////

void ScuSendVBlankOUT(void) {
   SetInterrupt(VBLANK_OUT);
   ScuRegs->timer0 = 0;
   ScuTimer0Check();
   ScuChekIntrruptDMA(1);
}

//////////////////////////////////////////////////////////////////////////////


void ScuSendHBlankIN(void) {
  SetInterrupt(HBLANK_IN);
   ScuRegs->timer0_set = 0;
   if (ScuRegs->T1MD & 0x1)
   {
     ScuRegs->timer0 = (ScuRegs->timer0 + 1) & 0x3FF;
     if (ScuRegs->timer1_counter <= 0)
       ScuRegs->timer1_counter = ScuRegs->T1S ? (s32)(ScuRegs->T1S << 2) : 0x800;
   }
   ScuTimer0Check();
   ScuChekIntrruptDMA(2);
}

//////////////////////////////////////////////////////////////////////////////

void ScuSendTimer0(void) {
   SetInterrupt(TIMER_0);
   ScuChekIntrruptDMA(3);
}

//////////////////////////////////////////////////////////////////////////////

void ScuSendTimer1(void) {
   SetInterrupt(TIMER_1);
   ScuChekIntrruptDMA(4);
}

//////////////////////////////////////////////////////////////////////////////

void ScuSendDSPEnd(void) {
   SetInterrupt(DSP_END);
}

//////////////////////////////////////////////////////////////////////////////

void ScuSendSoundRequest(void) {
   SetInterrupt(SOUND_REQ);
   ScuChekIntrruptDMA(5);
}

//////////////////////////////////////////////////////////////////////////////

void ScuSendSystemManager(void) {
   SetInterrupt(SYS_MANAGER);
}

//////////////////////////////////////////////////////////////////////////////

void ScuSendPadInterrupt(void) {
   SetInterrupt(PAD_INT);
}

//////////////////////////////////////////////////////////////////////////////

void ScuSendLevel2DMAEnd(void) {
   SetInterrupt(LVL2_DMA);
}

//////////////////////////////////////////////////////////////////////////////

void ScuSendLevel1DMAEnd(void) {
   SetInterrupt(LVL1_DMA);
}

//////////////////////////////////////////////////////////////////////////////

void ScuSendLevel0DMAEnd(void) {
   SetInterrupt(LVL0_DMA);
}

//////////////////////////////////////////////////////////////////////////////

void ScuSendDMAIllegal(void) {
   SetInterrupt(DMA_ILL);
}

//////////////////////////////////////////////////////////////////////////////

void ScuSendDrawEnd(void) {
   SetInterrupt(SPRITE_END);
   ScuChekIntrruptDMA(6);
}

//////////////////////////////////////////////////////////////////////////////

void ScuSendExternalInterrupt00(void) {
   SetInterrupt(EXT_00);
}

//////////////////////////////////////////////////////////////////////////////

void ScuSendExternalInterrupt01(void) {
   SetInterrupt(EXT_01);
}

//////////////////////////////////////////////////////////////////////////////

void ScuSendExternalInterrupt02(void) {
   SetInterrupt(EXT_02);
}

//////////////////////////////////////////////////////////////////////////////

void ScuSendExternalInterrupt03(void) {
   SetInterrupt(EXT_03);
}

//////////////////////////////////////////////////////////////////////////////

void ScuSendExternalInterrupt04(void) {
   SetInterrupt(EXT_04);
}

//////////////////////////////////////////////////////////////////////////////

void ScuSendExternalInterrupt05(void) {
   SetInterrupt(EXT_05);
}

//////////////////////////////////////////////////////////////////////////////

void ScuSendExternalInterrupt06(void) {
   SetInterrupt(EXT_06);
}

//////////////////////////////////////////////////////////////////////////////

void ScuSendExternalInterrupt07(void) {
   SetInterrupt(EXT_07);
}

//////////////////////////////////////////////////////////////////////////////

void ScuSendExternalInterrupt08(void) {
   SetInterrupt(EXT_08);
}

//////////////////////////////////////////////////////////////////////////////

void ScuSendExternalInterrupt09(void) {
   SetInterrupt(EXT_09);
}

//////////////////////////////////////////////////////////////////////////////

void ScuSendExternalInterrupt10(void) {
   SetInterrupt(EXT_10);
}

//////////////////////////////////////////////////////////////////////////////

void ScuSendExternalInterrupt11(void) {
   SetInterrupt(EXT_11);
}

//////////////////////////////////////////////////////////////////////////////

void ScuSendExternalInterrupt12(void) {
   SetInterrupt(EXT_12);
}

//////////////////////////////////////////////////////////////////////////////

void ScuSendExternalInterrupt13(void) {
   SetInterrupt(EXT_13);
}

//////////////////////////////////////////////////////////////////////////////

void ScuSendExternalInterrupt14(void) {
   SetInterrupt(EXT_14);
}

//////////////////////////////////////////////////////////////////////////////

void ScuSendExternalInterrupt15(void) {
   SetInterrupt(EXT_15);
}

//////////////////////////////////////////////////////////////////////////////

/* Sauvegarde d'état, section « SCU » (docs/SAVESTATE.md) : registres, minuteries,
   interruptions en attente, moteur de DMA, DSP. Le décodage du programme du DSP est
   refait au chargement. */
static void ScuDmaInfoStateSync(scudmainfo_struct *d, StateIO *io)
{
   STS32(io, d->mode);
   ST32(io, d->ReadAddress); ST32(io, d->WriteAddress);
   STS32(io, d->TransferNumber);
   ST32(io, d->AddValue); ST32(io, d->ModeAddressUpdate);
   ST32(io, d->ReadAdd); ST32(io, d->WriteAdd);
   ST32(io, d->InDirectAdress); ST32(io, d->id); ST32(io, d->consumedCycles);
}

void ScuStateSync(StateIO *io)
{
   Scu *r = ScuRegs;
   scudspregs_struct *d = ScuDsp;
   int i;

   ScuDspSyncPublic();   // champs publics du DSP remis d'accord avec son état interne

   ST32(io, r->D0R); ST32(io, r->D0W); ST32(io, r->D0C); ST32(io, r->D0AD); ST32(io, r->D0EN); ST32(io, r->D0MD);
   ST32(io, r->D1R); ST32(io, r->D1W); ST32(io, r->D1C); ST32(io, r->D1AD); ST32(io, r->D1EN); ST32(io, r->D1MD);
   ST32(io, r->D2R); ST32(io, r->D2W); ST32(io, r->D2C); ST32(io, r->D2AD); ST32(io, r->D2EN); ST32(io, r->D2MD);
   ST32(io, r->DSTP); ST32(io, r->DSTA);
   ST32(io, r->PPAF); ST32(io, r->PPD); ST32(io, r->PDA); ST32(io, r->PDD);
   ST32(io, r->T0C); ST32(io, r->T1S); ST32(io, r->T1MD);
   ST32(io, r->IMS); ST32(io, r->IST);
   ST32(io, r->AIACK); ST32(io, r->ASR0); ST32(io, r->ASR1); ST32(io, r->AREF);
   ST32(io, r->RSEL); ST32(io, r->VER);
   ST32(io, r->timer0); ST32(io, r->timer1);
   for (i = 0; i < 30; i++) {
      ST8(io, r->interrupts[i].vector); ST8(io, r->interrupts[i].level);
      ST16(io, r->interrupts[i].mask); ST32(io, r->interrupts[i].statusbit);
   }
   ST32(io, r->NumberOfInterrupts);
   STS32(io, r->timer1_counter);
   ST32(io, r->timer0_set); ST32(io, r->timer1_set);
   STS32(io, r->timer1_preset);
   STS32(io, r->dma0_time); STS32(io, r->dma1_time); STS32(io, r->dma2_time);
   STS32(io, r->ITEdge);
   ScuDmaInfoStateSync(&r->dma0, io);
   ScuDmaInfoStateSync(&r->dma1, io);
   ScuDmaInfoStateSync(&r->dma2, io);

   // DSP
   STA32(io, d->ProgramRam, 256);
   for (i = 0; i < 4; i++) STA32(io, d->MD[i], 64);
   ST32(io, d->ProgControlPort.all);
   ST8(io, d->PC); ST8(io, d->TOP); ST16(io, d->LOP);
   STS32(io, d->jmpaddr); STS32(io, d->delayed);
   ST8(io, d->DataRamPage); ST8(io, d->DataRamReadAddress);
   STBYTES(io, d->CT, 4);
   STS32(io, d->RX); STS32(io, d->RY);
   ST32(io, d->RA0); ST32(io, d->WA0);
   STS64(io, d->AC.all); STS64(io, d->P.all); STS64(io, d->ALU.all); STS64(io, d->MUL.all);
   ST32(io, d->dsp_dma_instruction);
   STS32(io, d->dsp_dma_wait);
   ST32(io, d->dsp_dma_size);
   ST32(io, d->WA0M); ST32(io, d->RA0M); ST32(io, d->dmy);
   ST32(io, d->IC);
   ST8(io, d->fS); ST8(io, d->fZ); ST8(io, d->fC); ST8(io, d->fV); ST8(io, d->fE);
   ST8(io, d->fEX); ST8(io, d->fEP); ST8(io, d->fES); ST8(io, d->fLE); ST8(io, d->fT0);
   ST8(io, d->paused); ST8(io, d->lps_exe); ST8(io, d->dma_prg); ST8(io, d->dma_bank);
   ST8(io, d->demi_cycle); ST8(io, d->ic_latch); ST8(io, d->ic_adr);
   STS32(io, d->dma_reste);
   ST32(io, d->dma_prg_count);
   STA32(io, d->dma_prg_buf, 256);
   ST32(io, d->RA0B); ST32(io, d->WA0B);
   ST8(io, d->dma_add); ST8(io, d->dma_hold);

   // Moteur de DMA et interruptions
   for (i = 0; i < 3; i++) {
      scudmastate_struct *m = &dmastate[i];
      STS32(io, m->actif); STS32(io, m->indirect); STS32(io, m->final);
      STS32(io, m->read_add); STS32(io, m->write_add);
      STS32(io, m->read_bus); STS32(io, m->write_bus); STS32(io, m->table_bus);
      ST32(io, m->read_base); ST32(io, m->read_sub);
      ST32(io, m->write_addr); ST32(io, m->count);
      ST32(io, m->table_addr);
      ST64(io, m->buffer);
      ST32(io, m->tab);
   }
   ST8(io, currentInterrupt); ST8(io, needEvaluate);
   ST8(io, accessCPUBus); ST8(io, accessVdp1Ram);

   if (io->loading) ScuDspDecodeAll();
}

//////////////////////////////////////////////////////////////////////////////
