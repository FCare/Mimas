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
static void ScuDmaEngineReset(void);

static u8 accessCPUBus;
extern void (*SH2CacheStateHook)(SH2_struct *context);   // sh2core.c : le dynarec rend la main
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
   SH2BusSetASR0(0);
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
   ScuDmaEngineReset();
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
  u32 qpb;              // coût du transfert en cours, en quarts de cycle du SH-2 par octet (ScuDmaQpb)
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

/* Durée des DMA, en cycles du SH-2 (28,6 MHz), mesurée sur le SH7604 et la SCU du cœur MiSTer
   simulés (outils/temps-sh7604/scu, prog_dma.S : PROG=prog_dma.S RESUME=resume_dma.py
   lancer_scu.sh), registres d'attente du bus A comme le BIOS (ASR0 = 1FF01FF0H). Durée d'activité
   des bus pour 16, 256 et 4096 octets :
     bus B (VDP2) -> RAM haute      21, 141, 2073     soit 2 cycles par 4 octets
     RAM haute -> bus B (pas de 2)  18, 138, 2079     2 cycles par 4 octets
     RAM haute -> bus B (pas de 4)  256 : 389          6 cycles par 4 octets (pas de rafale)
     RAM haute -> SCSP (pas de 2)   256 : 643          10 par 4 octets côté SCU, cible prête
     cartouche (A, CS0) -> RAM haute 169, 2569, 40969  40 par 4 octets (20 par mot de 16 bits)
     RAM haute -> cartouche          156, 2436, 38916  38 par 4 octets (19 par mot)
     cartouche -> bus B              163, 2563, 40966  comme la lecture du bus A
     port de données du CD -> RAM haute 89, 1289, 20489 20 par 4 octets (10 par mot ; attente du
                                    bloc CD recopiée de YGR019.sv dans le banc)
     niveaux 1 et 2 : comme le niveau 0.
   Lecture : le côté bus A ou bus B fixe la cadence, le bus C (RAM haute) se fait en même temps ;
   entre bus A et bus B, le plus lent des deux. Mise en route : 4 à 13 cycles, 10 retenus.
   Mednafen (scu.inc, ABusRW_DB, BBusRW_DB, dma_time_thing) donne les mêmes valeurs pour le bus B
   (1 cycle par mot de 16 bits pour le VDP1 et le VDP2) et pour la lecture du bus A en CS0/CS1
   (5 + nombre d'attentes + bit 13 de ASR, par mot) ; il diffère sur l'écriture du bus A (5 + ...,
   MiSTer 4 + ...) et sur le CD (8 par mot, MiSTer 10) ; le manuel de la SCU (ST-097-R5, 3.x, ASR0)
   donne le sens des bits (attentes, précharge) mais pas de cycles exploitables : MiSTer.
   Le SCSP impose sa propre attente (créneaux de sa mémoire, SCSP.sv : SCU_RRDY/SCU_WRDY), non
   simulée dans le banc : 13 cycles par mot de Mednafen, au-dessus du minimum de 5 côté SCU.
   VDP1 prêt tout de suite : le processeur et le DMA passent avant le tracé (VDP1.sv, VS_IDLE).
   À FAIRE : créneaux de la VRAM du VDP2 pour le DMA (le processeur les a en mode exact, vdp2.c ; le
   DMA écrit par la file du VDP2, non mesurée) ; mode rafale du bus A (ASR bits 2-3, formule de
   Mednafen, aucun jeu connu) ; écriture en CS2 (8, Mednafen). */
#define SCU_DMA_START 10   // cycles de mise en route d'un transfert
static u32 ScuDmaSide16(u32 a, int write, int step) {   // cycles par mot de 16 bits côté bus A ou B
  a &= 0x07FFFFFF;
  if (a >= 0x02000000 && a <= 0x04FFFFFF) {
    const u32 cfg = ScuRegs->ASR0 >> ((a & 0x04000000) ? 0 : 16);
    if ((cfg >> 2) & 3) return 2 + ((cfg >> 8) & 0xF);                       // rafale (Mednafen)
    return (write ? 4 : 5) + ((cfg >> 4) & 0xF) + ((cfg >> (13 + write)) & 1);
  }
  if (a >= 0x05000000 && a <= 0x057FFFFF) return 16;                         // zone vide du bus A (Mednafen)
  if (a >= 0x05800000 && a <= 0x058FFFFF) return write ? 8 : 10;             // CS2 : bloc CD
  if (a >= 0x05A00000 && a <= 0x05BFFFFF) return 13;                         // SCSP
  if (a >= 0x05C00000 && a <= 0x05FDFFFF) return (write && step != 1) ? 3 : 1;   // VDP1, VDP2
  return 0;                                                                  // bus C
}
static u32 ScuDmaQpb(u32 ra, u32 wa, int write_add) {
  const u32 r = ScuDmaSide16(ra, 0, 1), w = ScuDmaSide16(wa, 1, write_add);
  return 2 * (r > w ? r : w);   // quarts de cycle par octet
}
/* Mode indirect (prog_dma.S, essais 60 à 62 : 1, 2, 4 entrées de 16 octets, bus B -> bus C, table en
   RAM haute) : activité des bus 32, 77, 167 cycles contre 21 par transfert direct. Lecture de la table
   (trois mots longs sur le bus C) : 11 cycles ; d'une entrée à la suivante : 24 cycles (table comprise),
   soit 13 de remise en route. Table sur le bus A ou B : 20 quarts plus six mots de 16 bits au coût du
   côté (déduit, non mesuré). */
#define SCU_DMA_NEXT 13   // remise en route entre deux entrées du mode indirect
static u32 ScuDmaTableQ(int bus) { return bus == 2 ? 44 : 20 + 4 * 6 * (bus == 0 ? 20 : 1); }

static int ScuDmaBegin(scudmastate_struct *d, u32 ra, u32 wa, u32 bc) {
  const int rb = ScuDmaBus(ra), wb = ScuDmaBus(wa);
  if (rb < 0 || wb < 0 || rb == wb) return 0;
  d->qpb = ScuDmaQpb(ra, wa, d->write_add);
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

/* Moteur de DMA daté (docs/BUS_CYCLE_ETAPE_D.md).
   La SCU n'a qu'un moteur. Priorité : niveau 2, puis 1, puis 0 ; un niveau plus haut lancé pendant
   qu'un plus bas transfère attend un moment (DxWT) puis l'interrompt (DxBK), et le plus bas reprend
   quand il a fini ; un niveau plus bas lancé pendant un plus haut attend (manuel de la SCU ST-097-R5,
   « DMA Status Register » et figure 3.15 ; Mednafen, UpdateDMA, du niveau 2 au niveau 0, d'accord).
   MiSTer (SCU.sv, DMA_IDLE) prend les niveaux dans l'ordre 0, 1, 2 sans interrompre : règle de
   Francois du 6 décembre 2026, le manuel clair l'emporte sur MiSTer seul. PROVISOIRE : l'interruption
   se fait à la fin de l'unité en cours, et la reprise coûte SCU_DMA_NEXT (durées non mesurées,
   MiSTer n'interrompant pas).
   Les registres d'un niveau sont lus quand il démarre réellement (MiSTer : DMA_RA <= DR[n] à la
   sortie de DMA_IDLE).
   Temps : en cycles du SH-2 depuis le début de l'image (scuNow = fin de la dernière tranche
   passée à ScuExec), le moteur en quarts de cycle (dmaTq). */
u8 g_scu_dma_busy = 0;         // un DMA est en cours (lu par SH2_DMA_STALL)
static u32 scuNow;             // fin de la dernière tranche, cycles depuis le début de l'image
static u32 scuEvalAt;          // instant de l'accès d'un SH-2 qui a demandé de réévaluer les interruptions (ScuCpuEvaluate)
static s32 dmaLevel = -1;      // niveau en cours, -1 : moteur libre
static u8 dmaPend;             // niveaux lancés en attente (bit n : niveau n)
static u8 dmaBk;               // niveaux interrompus par un plus haut (DSTA : DxBK)
static u32 dmaTq;              // où en est le moteur, en quarts de cycle depuis le début de l'image
static u32 dmaStartT;          // début du DMA en cours (cycles)
static u32 dmaEnd;             // fin du DMA en cours (cycles), calculée au départ
static u8 dmaCbus;             // le DMA en cours tient le bus C

static scudmainfo_struct *ScuDmaInfo(int level) {
  return level == 0 ? &ScuRegs->dma0 : (level == 1 ? &ScuRegs->dma1 : &ScuRegs->dma2);
}

// Durée totale, en quarts de cycle, du transfert qui vient d'être préparé (mode indirect : toute
// la table, lue d'avance ; elle est dans la mémoire du processeur, qui ne peut pas y écrire
// pendant le DMA quand elle est sur le bus C).
static u32 ScuDmaDurationQ(const scudmastate_struct *d0) {
  scudmastate_struct d = *d0;
  u32 q = d.count * d.qpb;
  int guard = 0;
  while (d.indirect && !d.final && guard++ < 4096) {
    if (!ScuDmaNextIndirect(&d)) break;
    q += SCU_DMA_NEXT * 4 + ScuDmaTableQ(d.table_bus) + d.count * d.qpb;
  }
  return q;
}

static void ScuDmaConcurrency(void) {
  const int busy = dmaLevel >= 0;
  if (busy != g_scu_dma_busy) {
    g_scu_dma_busy = (u8)busy;
    if (busy) {
      // ExecSave tant que le DMA dure (instruction rejouée sur attente), et le code natif du
      // dynarec rend la main tout de suite (SH2CacheStateHook ne fait que lever son drapeau)
      SH2SetCPUConcurrency(MSH2, A_BUS_ACCESS);
      SH2SetCPUConcurrency(SSH2, A_BUS_ACCESS);
      if (SH2CacheStateHook) { SH2CacheStateHook(MSH2); SH2CacheStateHook(SSH2); }
    } else {
      SH2ClearCPUConcurrency(MSH2, A_BUS_ACCESS);
      SH2ClearCPUConcurrency(SSH2, A_BUS_ACCESS);
    }
  }
  {
    u8 v = 0;
    if (busy) {
      const scudmastate_struct *d = &dmastate[dmaLevel];
      const u32 r = (d->read_base & 0x07FFFFFF), w = (d->write_addr & 0x07FFFFFF);
      v = (r >= 0x05C00000 && r < 0x05C80000) || (w >= 0x05C00000 && w < 0x05C80000);
    }
    if (v != accessVdp1Ram) { accessVdp1Ram = v; if (v) Vdp1SetDMAConcurrency(); else Vdp1ClearDMAConcurrency(); }
  }
}

// Le moteur est libre à l'instant t (cycles) : démarre le premier niveau en attente.
static void ScuDmaStartNext(u32 t) {
  while (dmaLevel < 0 && (dmaPend | dmaBk)) {
    const u8 all = dmaPend | dmaBk;
    const int level = (all & 4) ? 2 : ((all & 2) ? 1 : 0);
    scudmainfo_struct *dma = ScuDmaInfo(level);
    if (dmaBk & (1 << level)) {   // reprise d'un niveau interrompu, là où il en était
      dmaBk &= (u8)~(1 << level);
      dmaLevel = level;
      dmaStartT = t;
      dmaTq = t * 4 + SCU_DMA_NEXT * 4;
      dmaEnd = (dmaTq + ScuDmaDurationQ(&dmastate[level]) + 3) / 4;
      dmaCbus = dmastate[level].read_bus == 2 || dmastate[level].write_bus == 2 ||
                (dmastate[level].indirect && dmastate[level].table_bus == 2);
      break;
    }
    dmaPend &= (u8)~(1 << level);
    dma->mode = level;
    dma->ReadAddress = level == 0 ? ScuRegs->D0R : (level == 1 ? ScuRegs->D1R : ScuRegs->D2R);
    dma->WriteAddress = level == 0 ? ScuRegs->D0W : (level == 1 ? ScuRegs->D1W : ScuRegs->D2W);
    dma->TransferNumber = level == 0 ? ScuRegs->D0C : (level == 1 ? ScuRegs->D1C : ScuRegs->D2C);
    dma->AddValue = level == 0 ? ScuRegs->D0AD : (level == 1 ? ScuRegs->D1AD : ScuRegs->D2AD);
    dma->ModeAddressUpdate = level == 0 ? ScuRegs->D0MD : (level == 1 ? ScuRegs->D1MD : ScuRegs->D2MD);
    ScuSetAddValue(dma);
    if (!dmastate[level].actif) continue;   // DMA illégal : rien à transférer
    dmaLevel = level;
    dmaStartT = t;
    dmaTq = t * 4 + SCU_DMA_START * 4;
    if (dmastate[level].indirect) dmaTq += ScuDmaTableQ(dmastate[level].table_bus);
    dmaEnd = (dmaTq + ScuDmaDurationQ(&dmastate[level]) + 3) / 4;
    dmaCbus = dmastate[level].read_bus == 2 || dmastate[level].write_bus == 2 ||
              (dmastate[level].indirect && dmastate[level].table_bus == 2);
  }
  ScuDmaConcurrency();
}

// Un niveau est lancé à l'instant t (écriture de DxEN par un SH-2, ou facteur de départ).
static void ScuDmaAdvance(u32 t);
static void ScuDmaLaunch(int level, u32 t) {
  if ((s32)(t - scuNow) < 0) t = scuNow;
  dmaPend |= (u8)(1 << level);
  if (dmaLevel >= 0 && level > dmaLevel) {
    ScuDmaAdvance(t);   // le niveau en cours transfère jusqu'à t (fin d'unité)
    if (dmaLevel >= 0 && level > dmaLevel) {
      const u32 tu = (dmaTq + 3) / 4;
      dmaBk |= (u8)(1 << dmaLevel);
      dmaLevel = -1;
      ScuDmaStartNext((s32)(tu - t) > 0 ? tu : t);
      return;
    }
  }
  if (dmaLevel < 0) ScuDmaStartNext(t);
}

// Fin du niveau en cours : registres d'adresse (RUP, WUP), interruption de fin.
static void ScuDmaFinish(int level, scudmainfo_struct *dma) {
  scudmastate_struct *d = &dmastate[level];
  const u32 ra = (d->read_base + d->read_sub) & 0x07FFFFFF;
  const u32 wa = (d->indirect ? d->table_addr : d->write_addr) & 0x07FFFFFF;
  const int rup = (dma->ModeAddressUpdate & 0x10000) && !d->indirect;
  const int wup = (dma->ModeAddressUpdate & 0x100) != 0;
  dma->TransferNumber = 0;
  switch (level) {
    case 0: if (rup) ScuRegs->D0R = ra; if (wup) ScuRegs->D0W = wa; ScuSendLevel0DMAEnd(); break;
    case 1: if (rup) ScuRegs->D1R = ra; if (wup) ScuRegs->D1W = wa; ScuSendLevel1DMAEnd(); break;
    default: if (rup) ScuRegs->D2R = ra; if (wup) ScuRegs->D2W = wa; ScuSendLevel2DMAEnd(); break;
  }
}

/* Fait avancer le moteur jusqu'à l'instant t (cycles). Chaque écriture de n octets coûte
   n * qpb quarts de cycle : le dernier octet tombe à dmaEnd. */
static void ScuDmaAdvance(u32 t) {
  const u32 tq = t * 4;
  while (dmaLevel >= 0 && (s32)(dmaTq - tq) < 0) {
    const int level = dmaLevel;
    scudmainfo_struct *dma = ScuDmaInfo(level);
    scudmastate_struct *d = &dmastate[level];
    u32 lo = 0xFFFFFFFF, hi = 0;
    while (d->actif && (s32)(dmaTq - tq) < 0) {
      const scudmatab_struct *e = DMATAB(d);
      const u32 n = e->size;
      if (n) {
        if (d->write_bus == 2) { const u32 a = d->write_addr & ~3u; if (a < lo) lo = a; if (a + 4 > hi) hi = a + 4; }
        ScuDmaPut(d, n, ScuDmaTake(d, n));
      }
      dmaTq += n * d->qpb;
      d->write_addr += e->delta;
      if (d->count <= (u32)(s8)e->compare) d->tab++;
      if (!d->count || !n) {
        if (d->indirect && !d->final) {
          if (!ScuDmaNextIndirect(d)) d->actif = 0;
          else dmaTq += SCU_DMA_NEXT * 4 + ScuDmaTableQ(d->table_bus);
        } else {
          d->actif = 0;
        }
      }
    }
    if (lo < hi) SH2WriteNotify(NULL, lo, hi - lo);
    ScuDmaSync(dma, d);
    if (d->actif) break;
    // fini : le dernier octet est tombé à dmaTq
    dmaLevel = -1;
    ScuDmaFinish(level, dma);
    ScuDmaStartNext((dmaTq + 3) / 4);
  }
  ScuDmaConcurrency();
}

/* Accès d'un SH-2 au temps t (cycles de l'image) vers une zone de genre kind (sh2MemKind) :
   instant où il peut se faire. Un DMA qui tient le bus C retient tout accès externe ; un DMA
   entre bus A et bus B retient les accès aux bus A et B (genres 5 et plus). Un accès qui tombe
   après la fin prévue fait d'abord finir le transfert. Voir SH2DmaStall (sh2core.c). */
u32 ScuDmaBusWait(u32 t, int kind) {
  int guard = 0;
  while (dmaLevel >= 0 && guard++ < 8) {
    if ((s32)(t - dmaStartT) < 0) return t;          // le DMA n'a pas encore démarré
    if (!dmaCbus && kind < 5) return t;               // il ne touche pas à ce bus
    if ((s32)(t - dmaEnd) < 0) return dmaEnd;
    ScuDmaAdvance(t);                                 // fini à t : le transfert est fait
  }
  return t;
}

/* Remise à zéro du moteur (ScuReset). DSTP n'arrête rien : la SCU de MiSTer ne le câble pas
   (SCU.sv, écriture de DSTP en commentaire). */
static void ScuDmaEngineReset(void) {
  dmaLevel = -1; dmaPend = 0; dmaBk = 0; dmaTq = scuNow * 4; dmaStartT = dmaEnd = scuNow; dmaCbus = 0;
  ScuDmaConcurrency();
}

/* Mode exact de l'ordonnanceur (yabause.c) : instant (cycles de l'image) du prochain changement de
   la SCU qu'un SH-2 peut voir sans y accéder lui-même. Une instruction qui commence à t doit trouver
   la SCU avancée jusqu'à t (référence à un cycle) : un SH-2 peut exécuter d'un coup les instructions
   qui commencent avant cet instant.
   - fin du DMA en cours : faite par ScuDmaAdvance au premier tour où le temps dépasse le départ de
     la dernière écriture, qui coûte au plus 4 x qpb quarts de cycle (minorant) ;
   - minuterie 1 : décompte jusqu'à 2 ;
   - DSP en marche ou DMA du DSP : chaque cycle (pas de fenêtre). */
u32 ScuNextEvent(void) {
  u32 t = scuNow + 0x10000000u;
  if (dmaLevel >= 0) {
    const scudmastate_struct *d = &dmastate[dmaLevel];
    const u32 eq = dmaEnd * 4, m = 4 * d->qpb + 4;
    u32 h = (eq > m) ? (eq - m) / 4 : 0;
    if ((s32)(h - scuNow) <= 0) h = scuNow + 1;
    if ((s32)(h - t) < 0) t = h;
  }
  if (ScuRegs->timer1_counter > 2) {
    const u32 h = scuNow + (u32)(ScuRegs->timer1_counter - 2);
    if ((s32)(h - t) < 0) t = h;
  }
  if (ScuDsp->fEX | ScuDsp->fES | ScuDsp->fT0) t = scuNow + 1;
  // réévaluation des interruptions en attente (ScuCpuEvaluate) : vue des instructions qui commencent après
  if (needEvaluate && (s32)(scuEvalAt + 1 - t) < 0) t = ((s32)(scuEvalAt - scuNow) > 0) ? scuEvalAt + 1 : scuNow + 1;
  return t;
}

/* Début d'image : les temps repartent de zéro (yabause.c remet les cycles des SH-2 à zéro). */
void ScuFrameStart(void) {
  dmaTq -= scuNow * 4;
  dmaStartT -= scuNow;
  dmaEnd -= scuNow;
  scuEvalAt -= scuNow;
  scuNow = 0;
}
u32 ScuNow(void) { return scuNow; }
// KRONOS_ETRACE (yabause.c) : réévaluation des interruptions en attente, -1 sinon
int ScuEvalPending(void) { return needEvaluate ? (int)scuEvalAt : -1; }

//////////////////////////////////////////////////////////////////////////////
static void ScuExecBody(u32 timing);
void ScuExec(u32 timing) {
  if (needEvaluate != 0) {
    if ((s32)(scuEvalAt - scuNow) > 0) {
      const u32 avant = scuEvalAt - scuNow;   // réévaluation au pas qui commence à scuEvalAt
      if (avant >= timing) { ScuExecBody(timing); return; }
      ScuExecBody(avant);
      timing -= avant;
    }
    ScuTestAllInterrupt();
  }
  ScuExecBody(timing);
}
static void ScuExecBody(u32 timing) {
  scuNow += timing;
  if (dmaLevel >= 0) ScuDmaAdvance(scuNow);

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
        // DSTA à l'instant de la lecture : DxMV en cours, DxWT en attente (disposition de SCU_PKG.sv)
        int l;
        if (dmaLevel >= 0 && sh != NULL) ScuDmaAdvance(sh->cycles + (u32)sh->frameOff);
        ScuRegs->DSTA &= ~0x33333u;
        for (l = 0; l < 3; l++) {
          if (dmaLevel == l) ScuRegs->DSTA |= 0x10u << (4 * l);
          if (dmaPend & (1 << l)) ScuRegs->DSTA |= 0x20u << (4 * l);
          if (dmaBk & (1 << l)) ScuRegs->DSTA |= 0x10000u << l;   // DxBK (bits 16, 17)
        }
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

/* Un SH-2 écrit un registre qui fera réévaluer les interruptions (masque, état, acquittement) ou en
   accepte une. Avec le bus partagé (g_bus_arb : référence à un cycle et mode exact), la réévaluation
   a lieu au pas de la SCU qui commence à l'instant de l'accès (scuEvalAt) : dans la référence, c'est
   le ScuExec(1) qui suit le tour où l'instruction s'exécute ; le mode exact, qui avance la SCU par
   morceaux, coupe le morceau à cet instant (ScuExec) et borne les fenêtres juste après
   (ScuNextEvent). Sans cela Sega Rally divergeait à l'image 684 : le maître démasque HBLANK-IN (IMS)
   et l'esclave, qui reçoit aussi cette interruption, la prenait une instruction trop tôt. */
static void ScuCpuEvaluate(SH2_struct *sh) {
  needEvaluate = 1;
  scuEvalAt = sh ? sh->cycles + (u32)sh->frameOff : scuNow;
  if (g_exact_mode) SH2ExactBreak();
}
/* Mode exact : la SCU avance par morceaux (yabause.c, scuAdvanceTo au début de chaque fenêtre) ; une
   fenêtre longue d'un SH-2 la laisse à son début. Avant qu'une écriture change son état (départ du
   DSP, minuteries...), elle est amenée à l'instant de l'instruction, comme dans la référence à un
   cycle où la SCU est à l'instant du tour où l'instruction commence. Rien ne peut arriver dans la SCU
   entre les deux : ScuNextEvent borne la fenêtre. Quake (image 1236, avance privée de l'esclave) :
   le DSP lancé par le maître partait au début de sa fenêtre, quelques cycles trop tôt. */
static void ScuCatchUp(SH2_struct *sh) {
  if (g_exact_mode && sh) {
    const u32 t = sh->unitStart + (u32)sh->frameOff;
    if ((s32)(t - scuNow) > 0) ScuExec(t - scuNow);
  }
}
void FASTCALL ScuWriteByte(SH2_struct *sh, u8* mem, u32 addr, u8 val) {
   addr &= 0xFF;
   ScuCatchUp(sh);
   switch(addr) {
      case 0xA7:
         ScuRegs->IST &= (0xFFFFFF00 | val);
         ScuRegs->ITEdge = ScuRegs->IST;
         ScuCpuEvaluate(sh);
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
   ScuCatchUp(sh);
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
         ScuDmaLaunch(0, sh ? sh->cycles + (u32)sh->frameOff : scuNow);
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
         ScuDmaLaunch(1, sh ? sh->cycles + (u32)sh->frameOff : scuNow);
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
         ScuDmaLaunch(2, sh ? sh->cycles + (u32)sh->frameOff : scuNow);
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
         ScuCpuEvaluate(sh);
         break;
      case 0xA0:
         //remove Interrupt which were not maked but masked now
         if (needEvaluate != 0) {
           ScuTestAllInterrupt();
         }
         ScuRegs->IMS = val & 0xBFFF;
         ScuTimer1Allow();
         ScuCpuEvaluate(sh);
         break;
      case 0xA4:
         //remove Interrupt which occured and for which status has been cleared
         if (needEvaluate != 0) {
           ScuTestAllInterrupt();
         }
         ScuRegs->IST &= val;
         ScuRegs->ITEdge = ScuRegs->IST;
         ScuCpuEvaluate(sh);
         break;
      case 0xA8:
         ScuRegs->AIACK = val & 1;
         ScuCpuEvaluate(sh);
         break;
      case 0xB0:
         ScuRegs->ASR0 = val;
         SH2BusSetASR0(val);   // attentes du bus A vues du SH-2 (sh2core.c)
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
  ScuCpuEvaluate(sh);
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
  // départ par un facteur (lignes de suppression, minuteries, son, fin de tracé) : le niveau est
  // mis en attente au temps de la SCU ; DxEN retombe (banc tests/scu, SCU du cœur MiSTer)
  if ((ScuRegs->D0EN & 0x100) && (ScuRegs->D0MD & 0x07) == id) { ScuRegs->D0EN = 0; ScuDmaLaunch(0, scuNow); }
  if ((ScuRegs->D1EN & 0x100) && (ScuRegs->D1MD & 0x07) == id) { ScuRegs->D1EN = 0; ScuDmaLaunch(1, scuNow); }
  if ((ScuRegs->D2EN & 0x100) && (ScuRegs->D2MD & 0x07) == id) { ScuRegs->D2EN = 0; ScuDmaLaunch(2, scuNow); }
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
   if (io->version >= 2) {   // moteur de DMA daté (section SCU version 2)
      for (i = 0; i < 3; i++) ST32(io, dmastate[i].qpb);
      ST32(io, scuNow); STS32(io, dmaLevel); ST8(io, dmaPend);
      ST32(io, dmaTq); ST32(io, dmaStartT); ST32(io, dmaEnd); ST8(io, dmaCbus);
      ST32(io, scuEvalAt);   // réévaluation des interruptions en attente (ScuCpuEvaluate)
      ST8(io, dmaBk);        // niveaux interrompus
   } else if (io->loading) {
      // ancienne sauvegarde : niveaux actifs repris tels quels, le premier devient le niveau en cours
      dmaLevel = -1; dmaPend = 0;
      for (i = 0; i < 3; i++) if (dmastate[i].actif) { if (dmaLevel < 0) dmaLevel = i; else dmastate[i].actif = 0; }
      if (dmaLevel >= 0) dmastate[dmaLevel].qpb = 2;
      dmaTq = scuNow * 4; dmaStartT = scuNow; dmaEnd = scuNow; dmaCbus = 1;
   }
   if (io->loading) { g_scu_dma_busy = (u8)!(dmaLevel >= 0); ScuDmaConcurrency(); SH2BusSetASR0(r->ASR0); }

   if (io->loading) ScuDspDecodeAll();
}

//////////////////////////////////////////////////////////////////////////////
