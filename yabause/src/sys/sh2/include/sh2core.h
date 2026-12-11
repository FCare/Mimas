/*  Copyright 2003-2005 Guillaume Duhamel
    Copyright 2004-2006, 2013 Theo Berkau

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

#ifndef SH2CORE_H
#define SH2CORE_H

#include "core.h"
#include "threads.h"

#ifdef __cplusplus
extern "C" {
#endif


#define SH2CORE_DEFAULT     -1

#ifdef MACH
#undef MACH
#endif

//#define DMPHISTORY
#define MAX_DMPHISTORY (512)

// UBC Flags
#define BBR_CPA_NONE			(0 << 6)
#define BBR_CPA_CPU				(1 << 6)
#define BBR_CPA_PER				(2 << 6)

#define BBR_IDA_NONE			(0 << 4)
#define BBR_IDA_INST	 		(1 << 4)
#define BBR_IDA_DATA			(2 << 4)

#define BBR_RWA_NONE			(0 << 2)
#define BBR_RWA_READ	 		(1 << 2)
#define BBR_RWA_WRITE			(2 << 2)

#define BBR_SZA_NONE			(0 << 0)
#define BBR_SZA_BYTE	 		(1 << 0)
#define BBR_SZA_WORD			(2 << 0)
#define BBR_SZA_LONGWORD	 	(3 << 0)

#define BRCR_CMFCA				(1 << 15)
#define BRCR_CMFPA				(1 << 14)
#define BRCR_EBBA				(1 << 13)
#define BRCR_UMD				(1 << 12)
#define BRCR_PCBA				(1 << 10)

#define BRCR_CMFCB				(1 << 7)
#define BRCR_CMFPB				(1 << 6)
#define BRCR_SEQ				(1 << 4)
#define BRCR_DBEB				(1 << 3)
#define BRCR_PCBB				(1 << 2)

typedef struct
{
   u32 R[16];

#ifdef WORDS_BIGENDIAN
  union {
    struct {
      u32 reserved1:22;
      u32 M:1;
      u32 Q:1;
      u32 I:4;
      u32 reserved0:2;
      u32 S:1;
      u32 T:1;
    } part;
    u32 all;
  } SR;
#else
  union {
    struct {
      u32 T:1;
      u32 S:1;
      u32 reserved0:2;
      u32 I:4;
      u32 Q:1;
      u32 M:1;
      u32 reserved1:22;
    } part;
    u32 all;
  } SR;
#endif

   u32 GBR;
   u32 VBR;
   u32 MACH;
   u32 MACL;
   u32 PR;
   u32 PC;
} sh2regs_struct;

typedef struct
{
   u8 SMR;     // 0xFFFFFE00
   u8 BRR;     // 0xFFFFFE01
   u8 SCR;     // 0xFFFFFE02
   u8 TDR;     // 0xFFFFFE03
   u8 SSR;     // 0xFFFFFE04
   u8 RDR;     // 0xFFFFFE05
   u8 TIER;    // 0xFFFFFE10
   u8 FTCSR;   // 0xFFFFFE11
   u8 FTCSRM;   // 0xFFFFFE11 //Mask

#ifdef WORDS_BIGENDIAN
  union {
    struct {
      u16 H:8; // 0xFFFFFE12
      u16 L:8; // 0xFFFFFE13
    } part;
    u16 all;
  } FRC;
#else
  union {
    struct {
      u16 L:8; // 0xFFFFFE13
      u16 H:8; // 0xFFFFFE12
    } part;
    u16 all;
  } FRC;
#endif
   u16 OCRA;   // 0xFFFFFE14/0xFFFFFE15
   u16 OCRB;   // 0xFFFFFE14/0xFFFFFE15
   u8 TCR;     // 0xFFFFFE16
   u8 TOCR;    // 0xFFFFFE17
   u16 FICR;   // 0xFFFFFE18
               // 0xFFFFFE19
   u16 IPRB;   // 0xFFFFFE60
   u16 VCRA;   // 0xFFFFFE62
   u16 VCRB;   // 0xFFFFFE64
   u16 VCRC;   // 0xFFFFFE66
   u16 VCRD;   // 0xFFFFFE68
   u8 DRCR0;   // 0xFFFFFE71
   u8 DRCR1;   // 0xFFFFFE72
   u8 WTCSR;   // 0xFFFFFE80
   u32 WTCSRM;   // 0xFFFFFE80 mirror
   u8 WTCNT;   // 0xFFFFFE81
   u8 RSTCSR;  // 0xFFFFFE83
   u8 SBYCR;   // 0xFFFFFE91
   u8 CCR;     // 0xFFFFFE92
   u16 ICR;    // 0xFFFFFEE0
   u16 IPRA;   // 0xFFFFFEE2
   u16 VCRWDT; // 0xFFFFFEE4
   u32 DVSR;   // 0xFFFFFF00
   u32 DVDNT;  // 0xFFFFFF04
   u32 DVCR;   // 0xFFFFFF08
   u32 VCRDIV; // 0xFFFFFF0C
   u32 DVDNTH; // 0xFFFFFF10
   u32 DVDNTL; // 0xFFFFFF14
   u32 DVDNTUH; // 0xFFFFFF18
   u32 DVDNTUL; // 0xFFFFFF1C
#ifdef WORDS_BIGENDIAN
  union {
    struct {
      u32 H:16; // 0xFFFFFF40
      u32 L:16; // 0xFFFFFF42
    } part;
    u16 all;
  } BARA;

  union {
    struct {
      u32 H:16; // 0xFFFFFF44
      u32 L:16; // 0xFFFFFF46
    } part;
    u16 all;
  } BAMRA;
#else
  union {
    struct {
      u32 L:16; // 0xFFFFFF42
      u32 H:16; // 0xFFFFFF40
    } part;
    u16 all;
  } BARA;

  union {
    struct {
      u32 L:16; // 0xFFFFFF46
      u32 H:16; // 0xFFFFFF44
    } part;
    u16 all;
  } BAMRA;
#endif
   u32 BBRA;   // 0xFFFFFF48
#ifdef WORDS_BIGENDIAN
  union {
    struct {
      u32 H:16; // 0xFFFFFF60
      u32 L:16; // 0xFFFFFF62
    } part;
    u16 all;
  } BARB;

  union {
    struct {
      u32 H:16; // 0xFFFFFF64
      u32 L:16; // 0xFFFFFF66
    } part;
    u16 all;
  } BAMRB;
#else
  union {
    struct {
      u32 L:16; // 0xFFFFFF62
      u32 H:16; // 0xFFFFFF60
    } part;
    u16 all;
  } BARB;

  union {
    struct {
      u32 L:16; // 0xFFFFFF66
      u32 H:16; // 0xFFFFFF64
    } part;
    u16 all;
  } BAMRB;
#endif
   u32 BBRB;   // 0xFFFFFF68
#ifdef WORDS_BIGENDIAN
  union {
    struct {
      u32 H:16; // 0xFFFFFF70
      u32 L:16; // 0xFFFFFF72
    } part;
    u16 all;
  } BDRB;

  union {
    struct {
      u32 H:16; // 0xFFFFFF74
      u32 L:16; // 0xFFFFFF76
    } part;
    u16 all;
  } BDMRB;
#else
  union {
    struct {
      u32 L:16; // 0xFFFFFF72
      u32 H:16; // 0xFFFFFF70
    } part;
    u16 all;
  } BDRB;

  union {
    struct {
      u32 L:16; // 0xFFFFFF76
      u32 H:16; // 0xFFFFFF74
    } part;
    u16 all;
  } BDMRB;
#endif
   u32 BRCR;   // 0xFFFFFF78
   u32 SAR0;   // 0xFFFFFF80
   u32 DAR0;   // 0xFFFFFF84
   u32 TCR0;   // 0xFFFFFF88
   u32 CHCR0;  // 0xFFFFFF8C
   u32 SAR1;   // 0xFFFFFF90
   u32 DAR1;   // 0xFFFFFF94
   u32 TCR1;   // 0xFFFFFF98
   u32 CHCR1;  // 0xFFFFFF9C
   u32 CHCR1M;
   u32 VCRDMA0;// 0xFFFFFFA0
   u32 VCRDMA1;// 0xFFFFFFA8
   u32 DMAOR;  // 0xFFFFFFB0
   u16 BCR1;   // 0xFFFFFFE0
   u16 BCR2;   // 0xFFFFFFE4
   u16 WCR;    // 0xFFFFFFE8
   u16 MCR;    // 0xFFFFFFEC
   u16 RTCSR;  // 0xFFFFFFF0
   u16 RTCNT;  // 0xFFFFFFF4
   u16 RTCOR;  // 0xFFFFFFF8
   u32 CHCR0M;
} Onchip_struct;

typedef struct {
   u8 vector;
   u8 level;
} onchip_interrupt_struct;


typedef struct
{
  u8 nmi;
  u8 d;
  u8 irl;
} intc_s;

enum SH2STEPTYPE
{
   SH2ST_STEPOVER,
   SH2ST_STEPOUT
};

typedef struct
{
   u32 addr;
   u64 count;
} tilInfo_struct;

typedef struct {
  u32 * CHCR;
  u32 * SAR;
  u32 * DAR;
  u32 * TCR;
  u32 * CHCRM;
  u32 * VCRDMA;
  int copy_clock;
} Dmac;


//DEBUG stuff

typedef struct SH2_struct_s SH2_struct;

#define BREAK_BYTEREAD  0x1
#define BREAK_WORDREAD  0x2
#define BREAK_LONGREAD  0x4
#define BREAK_BYTEWRITE 0x8
#define BREAK_WORDWRITE 0x10
#define BREAK_LONGWRITE 0x20

#define MAX_BREAKPOINTS 10


#define A_BUS_ACCESS 0x1
#define VDP2_RAM_A0_LOCK 0x2
#define VDP2_RAM_A1_LOCK 0x4
#define VDP2_RAM_B0_LOCK 0x8
#define VDP2_RAM_B1_LOCK 0x10
#define VDP2_RAM_LOCK (VDP2_RAM_A0_LOCK|VDP2_RAM_A1_LOCK|VDP2_RAM_B0_LOCK|VDP2_RAM_B1_LOCK)

typedef void (FASTCALL *writebytefunc)(SH2_struct *context, u8*, u32, u8);
typedef void (FASTCALL *writewordfunc)(SH2_struct *context, u8*, u32, u16);
typedef void (FASTCALL *writelongfunc)(SH2_struct *context, u8*, u32, u32);

typedef u8(FASTCALL *readbytefunc)(SH2_struct *context, u8*, u32);
typedef u16(FASTCALL *readwordfunc)(SH2_struct *context, u8*, u32);
typedef u32(FASTCALL *readlongfunc)(SH2_struct *context, u8*, u32);

typedef struct
{
  u32 addr;
} codebreakpoint_struct;

typedef struct
{
  u32 addr;
  u32 flags;
  readbytefunc oldreadbyte;
  readwordfunc oldreadword;
  readlongfunc oldreadlong;
  writebytefunc oldwritebyte;
  writewordfunc oldwriteword;
  writelongfunc oldwritelong;
} memorybreakpoint_struct;


typedef struct
{
  u32 PCAddress;
  u32 BPAddress;
} breakpoint_userdata;

void SH2ClearCodeBreakpoints(SH2_struct *context);

void SH2HandleBackTrace(SH2_struct *context);

void SH2HandleStepOverOut(SH2_struct *context);

void SH2ClearMemoryBreakpoints(SH2_struct *context);
void SH2HandleTrackInfLoop(SH2_struct *context);
void SH2HandleBackTrace(SH2_struct *context);


int SH2TrackInfLoopInit(SH2_struct *context);
void SH2TrackInfLoopDeInit(SH2_struct *context);
void SH2AddressErrorTake(SH2_struct *context);   // sh2_opcodes.c : exception d'erreur d'adresse en attente (aeVec)

typedef struct
{
   codebreakpoint_struct codebreakpoint[MAX_BREAKPOINTS];
   int numcodebreakpoints;
   memorybreakpoint_struct memorybreakpoint[MAX_BREAKPOINTS];
   int nummemorybreakpoints;
   void (*BreakpointCallBack)(void *, u32, void *);
   breakpoint_userdata BreakpointUserData;
   int inbreakpoint;
} breakpoint_struct;

typedef struct
{
   u32 addr[256];
   int numbacktrace;
} backtrace_struct;
//END debug


void SH2IntcSetIrl(SH2_struct *sh, u8 irl, u8 d);
void SH2IntcSetNmi(SH2_struct *sh);
void SH2EvaluateInterrupt(SH2_struct *sh);
void SH2FrtReset(SH2_struct *context);   // FRT à son état de départ (MSTP1, veille profonde)

typedef struct SH2_struct_s
{
   sh2regs_struct regs;
   Onchip_struct onchip;
   u8 isAccessingCPUBUS;
   u8 isAccessingVram;
   u8 isBlocked;
   u8 inReplayable;   // instruction en cours sous ExecSave, rejouée si l'accès au bus est suspendu

   struct
   {
      u32 leftover;
      u32 shift;
   } frc;
   u8 frtTemp;  // registre TEMP du FRT (accès octet à FRC, OCRA/B, FICR) ; dans les sauvegardes (section SH-2 version 2)

   struct
   {
        int isenable;
        int isinterval;
        u32 leftover;
        u32 shift;
   } wdt;

   intc_s intc;
   u8 intVector;
   u8 intPriority;
   u32 AddressArray[0x100];
   u8 DataArray[0x1000];
   u32 target_cycles;
   u32 cycles;
   u8 isslave;
   u8 isSleeping;
   u16 instruction;
   s16 branchDepth;
   u8 doNotInterrupt;
   u8 aeVec;   // erreur d'adresse en attente : 9 processeur, 10 DMAC, 0 aucune (SH2AddressErrorTake) ; section SH-2 version 3

#ifdef DMPHISTORY
   u32 pchistory[MAX_DMPHISTORY];
   sh2regs_struct regshistory[MAX_DMPHISTORY];
   u32 pchistory_index;
#endif

   void * ext;

   u8 cacheOn;                 // cache émulé actif : bit CE de CCR et option « cache émulé »
   u8 cacheCE;                 // bit CE de CCR seul : décide des temps d'accès (cache allumé ou éteint)
   // Cache du SH7604 (manuel matériel, section 8) : 64 entrées, 4 voies de 16 octets.
   // cacheData est aussi le tableau de données (zone 0xC0000000) : voie v en v * 0x400.
   u8 nbCacheWay;
   u8 cacheLRU[64];            // 6 bits de LRU par entrée
   u8 cacheValid[64];          // bit v : la voie v de l'entrée est valide
   u8 cacheKept[64];           // bit v : la voie v peut différer de la mémoire (écriture gardée hors cache, tableau de données)
   u8 cacheData[64][4][16];
   u32 cacheTagArray[64][4];   // étiquette (bits 28 à 10 de l'adresse) de chaque voie
   u32 cycleFrac;
   u32 cycleLost;
   int cdiff;
   u32 interruptReturnAddress;
   u32 itTriggerCycles;
    u32 frtcycles;
    u32 wdtcycles;
    u32 rtccycles, rtcleft;   // compteur de rafraîchissement du BSC (SH2RtcSync, hors sauvegarde d'état)
    // Compteurs FRT et WDT avancés seulement quand un événement est dû (voir SH2Exec)
    u32 timersEnd;  // cycles à la fin de la dernière tranche
    u32 frtWake;    // cycles depuis frtcycles à partir desquels FRTExec doit vraiment tourner (0 : toujours)
    u8 wdtStale;    // wdtcycles n'a pas suivi les dernières tranches (WDT à l'arrêt)

    Dmac dma_ch0;
    Dmac dma_ch1;

//DEBUG Stuff
    backtrace_struct bt;
    breakpoint_struct bp;
    u8 breakpointEnabled;
    u8 backtraceEnabled;
    struct {
             u8 enabled;
             tilInfo_struct *match;
             int num;
             int maxNum;
          } trackInfLoop;
    struct {
             u8 enabled;
             void (*callBack)(void *, u32, void *);
             enum SH2STEPTYPE type;
             union
             {
                s32 levels;
                u32 address;
             };
          } stepOverOut;
    u32 BUPTableAddr;
    void (*SH2InterruptibleExec)(struct SH2_struct_s *context, u32 cycles);
    u32 blockingMask;
    u32 isDelayed;
    u32 divcycles;
    u32 multUntil;   // fin de l'opération en cours dans le multiplieur (SH2MultUse), en cycles de l'image
    // Temps d'accès au bus (docs/modernisation/CACHE_SH2.md) : reste en quarts de cycle,
    // fin d'occupation du bus par la dernière écriture, défauts de cache.
    u8 busQ;
    u32 busUntil;
    u32 scuUntil;   // fin des écritures en tampon dans le SCU (zones derrière le SCU)
    u32 cacheMisses;
    u32 fetchNext;      // adresse de l'instruction suivante attendue (lecture d'instruction par le cache)
    // Attente d'un DMA du SCU (docs/BUS_CYCLE_ETAPE_D.md) : temps de l'image = cycles + frameOff
    // (frameOff posé au début de chaque image, yabause.c) ; une instruction dont l'accès au bus
    // tombe pendant un DMA qui tient le bus est rejouée à l'instant où il le rend (dmaStallTo).
    s32 frameOff;
    u32 unitStart; // début de l'instruction en cours (et de sa case de retard) : mode exact, avance privée (yabause.c)
    u32 dmacArm;   // cycles à la dernière écriture d'un registre interne (mise en marche du DMAC en cours de tranche, SH2Exec)
    u32 instrStart;     // cycles au début de l'instruction en cours (ExecSave)
    u32 dmaStallTo;
    u8 dmaStall;
//ENd debug
} SH2_struct;

typedef struct
{
   int id;
   const char *Name;

   int (*Init)(void);
   void (*DeInit)(void);
   void (*Reset)(SH2_struct *context);
   void FASTCALL (*Exec)(SH2_struct *context, u32 cycles);
   void FASTCALL (*ExecSave)(SH2_struct *context, u32 cycles, sh2regs_struct *oldRegs);
   void FASTCALL (*TestExec)(SH2_struct *context, u32 cycles);

   void (*GetRegisters)(SH2_struct *context, sh2regs_struct *regs);
   u32 (*GetGPR)(SH2_struct *context, int num);
   u32 (*GetSR)(SH2_struct *context);
   u32 (*GetGBR)(SH2_struct *context);
   u32 (*GetVBR)(SH2_struct *context);
   u32 (*GetMACH)(SH2_struct *context);
   u32 (*GetMACL)(SH2_struct *context);
   u32 (*GetPR)(SH2_struct *context);
   u32 (*GetPC)(SH2_struct *context);

   void (*SetRegisters)(SH2_struct *context, const sh2regs_struct *regs);
   void (*SetGPR)(SH2_struct *context, int num, u32 value);
   void (*SetSR)(SH2_struct *context, u32 value);
   void (*SetGBR)(SH2_struct *context, u32 value);
   void (*SetVBR)(SH2_struct *context, u32 value);
   void (*SetMACH)(SH2_struct *context, u32 value);
   void (*SetMACL)(SH2_struct *context, u32 value);
   void (*SetPR)(SH2_struct *context, u32 value);
   void (*SetPC)(SH2_struct *context, u32 value);
   void (*OnFrame)(SH2_struct *context);
   void (*notifyInterrupt)(SH2_struct *context);

   void (*WriteNotify)(SH2_struct *context, u32 start, u32 length);
   void(*AddCycle)(SH2_struct *context, u32 value);
   void(*updateInterruptReturnHandling)(SH2_struct *context);
} SH2Interface_struct;

static INLINE int SH2HandleBreakpoints(SH2_struct *context)
{
   int i;
   if (context->bp.inbreakpoint == 0) {
     for (i=0; i < context->bp.numcodebreakpoints; i++) {
       if (context->regs.PC == context->bp.codebreakpoint[i].addr)  {
         context->bp.inbreakpoint = 1;
         context->bp.BreakpointUserData.PCAddress = (context->isDelayed != 0)?context->isDelayed:context->regs.PC;
         context->bp.BreakpointUserData.BPAddress = (context->isDelayed != 0)?context->isDelayed:context->regs.PC;
         return 1;
       }
     }
   }
   return 0;
}

extern SH2_struct *MSH2;
extern SH2_struct *SSH2;
extern SH2Interface_struct *SH2Core;

int SH2Init(int coreid);
void SH2DeInit(void);
void SH2Reset(SH2_struct *context);
void SH2PowerOn(SH2_struct *context);
void FASTCALL SH2Exec(SH2_struct *context, u32 cycles);
void SH2TimersCatchUp(SH2_struct *context);

/* Temps d'accès au bus, en quarts de cycle, d'après le SH7604 du cœur MiSTer
   (docs/modernisation/CACHE_SH2.md, outils/temps-sh7604). Genre de mémoire : 0 autre,
   1 BIOS, 2 RAM basse (bus de 16 bits), 3 RAM haute (SDRAM) ; derrière le SCU : 4 registres
   du SCU, 5 bloc CD, 6 port de données du bloc CD, 7 reste du bus A (cartouche), 8 VDP1,
   9 VDP2, 10 SCSP, 11 reste du bus A (CS1, zone vide). */
#define SH2_MEMKINDS 12   // 11 : bus A, CS1 et zone vide
static INLINE void SH2BusQuarters(SH2_struct *sh, u32 q) {
  const u32 t = (u32)sh->busQ + q;
  sh->cycles += t >> 2;
  sh->busQ = (u8)(t & 3);
}
/* Multiplieur (manuel de programmation SH-1/SH-2, 7.4, figures 7.29 à 7.73 ; SH7604 de MiSTer simulé,
   outils/temps-sh7604/prog_durees.S ; banc matériel rom/sh2_durees.c). Après le dernier accès d'une
   multiplication au multiplieur (MA), celui-ci calcule encore pendant mm cycles : 4 pour MUL.L,
   DMULS.L, DMULU.L et MAC.L, 2 pour MAC.W, 1 pour MULS.W et MULU.W (MULT.sv). Une instruction qui
   accède au multiplieur pendant ce temps (autre multiplication ou MAC, STS, STS.L, LDS, LDS.L de
   MACH/MACL, CLRMAC) voit son MA prolongé jusqu'à la fin du calcul et un cycle de plus (« the MA is
   extended until the mm ends »). SH2MultUse(sh, c, mm) se place avant que l'instruction compte ses c
   cycles : elle ajoute l'attente, et note la fin du calcul qu'elle lance (mm = 0 : aucun). Le
   recouvrement des étages MA et IF (lecture des instructions) n'est pas compté, comme partout dans
   Kronos : les suites mesurées restent un peu plus courtes que sur MiSTer (tests/materiel/ECARTS.md). */
static INLINE void SH2MultUse(SH2_struct *sh, u32 c, u32 mm) {
  const s32 w = (s32)(sh->multUntil + 1 - (sh->cycles + c));
  if (w > 0) sh->cycles += (u32)w;
  if (mm) sh->multUntil = sh->cycles + c + mm;
}
static INLINE void SH2BusWait(SH2_struct *sh) {   // attend la fin de l'écriture en cours
  if ((s32)(sh->busUntil - sh->cycles) > 0) sh->cycles = sh->busUntil;
}
/* Bus partagé entre les deux SH-2 (docs/BUS_CYCLE_ETAPE_D.md, outils/temps-sh7604/scu/banc_2sh.sv) :
   instant, en quarts de cycle depuis le début de l'image, où le bus du maître se libère. Tenu
   seulement quand les accès sont faits dans l'ordre du temps (g_bus_arb : mode exact de
   l'ordonnanceur et référence à un cycle) ; dans la sauvegarde (section SYS version 2). */
extern u8 g_bus_arb;
extern u32 g_bus_free_q;
void SH2BusClaim(SH2_struct *sh, u32 occQ);              // attend le bus partagé, le tient occQ quarts
void SH2BusFrameStart(u32 frame_cycles);                 // début d'image : le temps repart de zéro
/* Avance privée d'un SH-2 en mode exact (yabause.c, docs/BUS_CYCLE_ETAPE_D.md) : pendant qu'elle
   tourne, g_ahead_cpu est ce processeur ; tout accès qui n'est pas privé (écriture, lecture qui ne
   trouve pas sa ligne dans le cache, accès hors du cache) arrête l'instruction avant tout effet
   (SH2AheadBlock) et elle sera rejouée. SH2AheadHook (posé par yabause.c) est prévenu quand
   l'autre processeur agit sur celui qui est en avance (capture d'entrée du FRT : what 0 ; niveau
   d'interruption : what 1) : il revient en arrière et diffère l'effet (rend 1) ou rend 0. */
extern SH2_struct *g_ahead_cpu;
extern u8 g_ahead_stop;
/* instruction défaite par l'avance alors qu'elle suivait sans interruption possible la précédente
   (doNotInterrupt resté posé) : instant du début de cette chaîne, où la référence l'aurait exécutée */
extern u32 g_ahead_chain;
extern int (*SH2AheadHook)(SH2_struct *target, int what, u32 lim, u8 irl, u8 vec);
extern void (*SH2AheadExecHook)(SH2_struct *sh, u32 cycles);   // interpréteur, exécution rejouable (sh2int.c)
static INLINE int SH2AheadBlock(SH2_struct *c) {
  if (c != NULL && c == g_ahead_cpu) { c->isBlocked = 1; g_ahead_stop = 1; return 1; }
  return 0;
}
void SH2ExecAhead(SH2_struct *context, u32 cycles);
void SH2InputCapture(SH2_struct *target);               // effet d'une écriture en 0x21000000 / 0x21800000
void SH2IntcSetIrlNow(SH2_struct *sh, u8 irl, u8 d);     // SH2IntcSetIrl sans le crochet d'avance
u64 *SH2BusFrameBase(void);                              // début de l'image depuis le début de l'émulation (phase du SCSP)
void SH2BusRead(SH2_struct *sh, int kind, int size);   // lecture qui sort sur le bus
void SH2BusReadA(SH2_struct *sh, int kind, int size, u32 addr);   // id., adresse connue (attentes de la VRAM du VDP2)
extern u32 (*SH2VramWaitHook)(u32 t, u32 addr);   // attente de la VRAM du VDP2 (vdp2.c), NULL sans VDP2
void SH2BusWrite(SH2_struct *sh, int kind, int size);  // écriture (toujours sur le bus)
void SH2BusWriteA(SH2_struct *sh, int kind, int size, u32 addr);  // idem, avec l'adresse (SCSP : mémoire ou registres)
void SH2BusHit(SH2_struct *sh);                         // lecture servie par le cache
void SH2BusSetASR0(u32 asr0);                           // attentes du bus A (registre ASR0 de la SCU)
/* Accès qui sort du processeur pendant un DMA du SCU (scu.c, g_scu_dma_busy) : attend que le
   DMA rende le bus. Sous ExecSave, l'instruction est rejouée à cet instant (SH2_BUS_STALLED) ;
   ailleurs, le processeur saute à cet instant et le DMA est fini sur-le-champ. */
extern u8 g_scu_dma_busy;
extern u8 g_exact_mode, g_exact_break;   // mode exact de l'ordonnanceur (sh2core.c, yabause.c)
void SH2ExactBreak(void);
void SH2DmaStall(SH2_struct *sh, int kind);
#define SH2_DMA_STALL(ctx, addr) do { if (g_scu_dma_busy && (ctx) != NULL) { const u8 k__ = sh2MemKind[((addr) >> 16) & 0xFFF]; if (k__) SH2DmaStall((ctx), k__); } } while (0)
extern u8 sh2MemKind[0x1000];
int SH2CacheHasLine(SH2_struct *context, u32 addr);
int SH2CacheReadFast(SH2_struct *context, u32 addr, int size, u32 *val);   // succès de cache seulement (recompilateur)
int SH2CacheKeepLine(SH2_struct *context, u32 addr);
int SH2CacheLineWord(SH2_struct *context, u32 addr, u16 *op);
void SH2CacheFetch(SH2_struct *context, u32 pc);                          // genre de mémoire par tranche de 64 Ko (memory.c)

void SH2TimersFrameEnd(SH2_struct *context);
void SH2NMI(SH2_struct *context);

void SH2SetExecSet(int debug);

void SH2GetRegisters(SH2_struct *context, sh2regs_struct * r);
void SH2SetRegisters(SH2_struct *context, sh2regs_struct * r);
void SH2WriteNotify(SH2_struct *context, u32 start, u32 length);


int SH2TrackInfLoopInit(SH2_struct *context);
void SH2TrackInfLoopDeInit(SH2_struct *context);

void SH2Disasm(u32 v_addr, u16 op, int mode, sh2regs_struct *r, char *string);
void SH2DumpHistory(SH2_struct *context);

void SH2UpdateBlockedState(SH2_struct *context);
void SH2UpdateABusAccess(SH2_struct *context, int on);
/* Accès au bus suspendu (DMA de la SCU sur le bus du processeur, créneau VDP2 refusé) :
   ExecSave rendra au SH-2 ses registres d'avant l'instruction et la rejouera en entier
   quand le bus sera libre. L'accès en cours ne doit donc pas atteindre le périphérique :
   une lecture de FIFO (port de données du bloc CD) ou de registre compterait deux fois.
   Seulement pendant une instruction exécutée par ExecSave (inReplayable) : l'entrée en
   interruption, faite hors de l'instruction, n'est pas rejouée et garde ses accès. */
#define SH2_BUS_STALLED(c) ((c) != NULL && (c)->inReplayable && (c)->isBlocked)
void SH2SetVRamAccess(SH2_struct *context, int mask);
void SH2ClearVRamAccess(SH2_struct *context, int mask);
void SH2SetCPUConcurrency(SH2_struct *context, u8 mask);
void SH2ClearCPUConcurrency(SH2_struct *context, u8 mask);

int BackupHandled(SH2_struct * sh, u32 addr);

#ifdef USE_CACHE
u8 CacheReadByte(SH2_struct *context, u8* mem, u32 addr);
u16 CacheReadWord(SH2_struct *context, u8* mem, u32 addr);
u32 CacheReadLong(SH2_struct *context, u8* mem, u32 addr);
void CacheWriteByte(SH2_struct *context, u8* mem, u32 addr, u8 val);
void CacheWriteWord(SH2_struct *context, u8* mem, u32 addr, u16 val);
void CacheWriteLong(SH2_struct *context, u8* mem, u32 addr, u32 val);
#endif
void CacheInvalidate(SH2_struct *context,u32 addr);

void DMAExec(SH2_struct *context);

u8 FASTCALL OnchipReadByte(SH2_struct *context, u32 addr);
u16 FASTCALL OnchipReadWord(SH2_struct *context, u32 addr);
u32 FASTCALL OnchipReadLong(SH2_struct *context, u32 addr);
void FASTCALL OnchipWriteByte(SH2_struct *context, u32 addr, u8 val);
void FASTCALL OnchipWriteWord(SH2_struct *context, u32 addr, u16 val);
void FASTCALL OnchipWriteLong(SH2_struct *context, u32 addr, u32 val);

u32 FASTCALL AddressArrayReadLong(SH2_struct *context, u32 addr);
void FASTCALL AddressArrayWriteLong(SH2_struct *context, u32 addr, u32 val);

u8 FASTCALL DataArrayReadByte(SH2_struct *context, u32 addr);
u16 FASTCALL DataArrayReadWord(SH2_struct *context, u32 addr);
u32 FASTCALL DataArrayReadLong(SH2_struct *context, u32 addr);
void FASTCALL DataArrayWriteByte(SH2_struct *context, u32 addr, u8 val);
void FASTCALL DataArrayWriteWord(SH2_struct *context, u32 addr, u16 val);
void FASTCALL DataArrayWriteLong(SH2_struct *context, u32 addr, u32 val);

void FASTCALL MSH2InputCaptureWriteWord(SH2_struct *context, UNUSED u8* mem, u32 addr, u16 data);
void FASTCALL SSH2InputCaptureWriteWord(SH2_struct *context, UNUSED u8* mem, u32 addr, u16 data);

struct StateIO;
void SH2StateSync(SH2_struct *context, struct StateIO *io);   // sauvegarde d'état (docs/SAVESTATE.md)

extern SH2Interface_struct SH2Dyn;
extern SH2Interface_struct SH2DynDebug;

extern SH2Interface_struct SH2KronosInterpreter;
extern SH2Interface_struct SH2KronosDebugInterpreter;

#ifdef __cplusplus
}
#endif

#endif
