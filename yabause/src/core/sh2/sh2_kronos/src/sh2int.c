/*  Copyright 2003-2005 Guillaume Duhamel
    Copyright 2004-2007, 2013 Theo Berkau
    Copyright 2005 Fabien Coulon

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


/*! \file sh2int.c
    \brief SH2 interpreter interface
*/

#include "sh2core.h"
#include "cs0.h"
#include "debug.h"
#include "error.h"
#include "memory.h"
#include "bios.h"
#include "yabause.h"
#include "sh2int_kronos.h"

#include "cs2.h"

#include <yui.h>

#define LOCK(A)
#define UNLOCK(A)

extern void SH2undecoded(SH2_struct * sh);
extern void SH2InfiniteLoop(SH2_struct * sh);

static void SH2KronosNotifyInterrupt(SH2_struct *context);
static void insertInterruptReturnHandling(SH2_struct *context);

static void BUPDetectInit(SH2_struct *context);

extern void BiosBUPSelectPartition(SH2_struct * context);
extern void BiosBUPFormat(SH2_struct * context);
extern void BiosBUPStatus(SH2_struct * context);
extern void BiosBUPWrite(SH2_struct * context);
extern void BiosBUPRead(SH2_struct * context);
extern void BiosBUPDelete(SH2_struct * context);
extern void BiosBUPDirectory(SH2_struct * context);
extern void BiosBUPVerify(SH2_struct * context);
extern void BiosBUPGetDate(SH2_struct * context);
extern void BiosBUPSetDate(SH2_struct * context);

//SH2 hardware manual says that interrupt takes 13 cycles at least before execution due to decoding process
#define INTERRUPT_HANDLING_DELAY 13

void decode(SH2_struct *context);

//////////////////////////////////////////////////////////////////////////////

void SH2ExecCb(SH2_struct *context) {
  if (SH2Core->id == SH2CORE_KRONOS_DEBUG_INTERPRETER) {
    SH2HandleBreakpoints(context);
    SH2HandleBackTrace(context);
    SH2HandleStepOverOut(context);
    SH2HandleTrackInfLoop(context);
  }
}

static void showCPUState(SH2_struct *context)
{
  int i;

  YuiMsg("=================== %s ===================\n", (context == MSH2)?"MSH2":"SSH2");
  YuiMsg("PC = 0x%x\n", context->regs.PC);
  YuiMsg("PR = 0x%x\n", context->regs.PR);
  YuiMsg("SR = 0x%x\n", context->regs.SR);
  YuiMsg("GBR = 0x%x\n", context->regs.GBR);
  YuiMsg("VBR = 0x%x\n", context->regs.VBR);
  YuiMsg("MACH = 0x%x\n", context->regs.MACH);
  YuiMsg("MACL = 0x%x\n", context->regs.MACL);
  for (int i = 0; i<16; i++)
    YuiMsg("R[%d] = 0x%x\n", i, context->regs.R[i]);
}

void SH2KronosIOnFrame(SH2_struct *context) {
}

//////////////////////////////////////////////////////////////////////////////

void SH2HandleInterrupts(SH2_struct *context)
{
  LOCK(context);
  if (context->intPriority != 0x0)
  {
    u32 oldpc = context->regs.PC;
    u32 persr = context->regs.SR.part.I;
    context->regs.R[15] -= 4;
    SH2MappedMemoryWriteLong(context, context->regs.R[15], context->regs.SR.all);
    context->regs.R[15] -= 4;
    SH2MappedMemoryWriteLong(context, context->regs.R[15], context->regs.PC);
    context->regs.SR.part.I = context->intPriority;

    context->intPriority = 0; //Flag for next IT
    context->branchDepth = 0;
    insertInterruptReturnHandling(context); //Insert a new interrupt handling once this one will have been executed
    // force the next PC (or PC+2?) to be decodeWithInterrupt so that next interrupt is evaluated when back from IT
    context->regs.PC = SH2MappedMemoryReadLong(context,context->regs.VBR + (context->intVector << 2));
    if (SH2Core->id == SH2CORE_KRONOS_DEBUG_INTERPRETER) {
      //Show the interrupt as a JSR
      context->instruction = 0x400B;
      SH2HandleBackTrace(context);
    }
    context->isSleeping = 0;
  }
  UNLOCK(context);
}
fetchfunc krfetchlist[0x1000];
static u8 cacheId[0x1000];
//static opcode_func kropcodes[0x10000];

//////////////////////////////////////////////////////////////////////////////

static u16 FASTCALL FetchBios(SH2_struct *context, u32 addr)
{
   return SH2MappedMemoryReadWord(context,addr);
}

//////////////////////////////////////////////////////////////////////////////

static u16 FASTCALL FetchLWram(SH2_struct *context, u32 addr)
{
	return SH2MappedMemoryReadWord(context,addr);
}

//////////////////////////////////////////////////////////////////////////////

static u16 FASTCALL FetchHWram(SH2_struct *context, u32 addr)
{
	return SH2MappedMemoryReadWord(context,addr);
}

static u16 FASTCALL FetchVram(SH2_struct *context, u32 addr)
{
  return SH2MappedMemoryReadWord(context, addr);
}

static const int cacheMask[9] = {
  0x3FFFF, //Bios
  0x7FFFF, //LowWram
  0x1FFFFF, //CS0
  0x7FFFF, //SoundRam
  0x3FFFF, //VDP1Ram
  0x3FFFF, //VDP2Ram
  0x7FFFF, //HighWRam
  0x7FF, //Data Array
  0x7FFFF //Undecoded
};

static const int cacheSize[9] = {
  0x40000, //Bios
  0x80000, //LowWram
  0x200000, //CS0
  0x80000, //SoundRam
  0x40000, //VDP1Ram
  0x40000, //VDP2Ram
  0x80000, //HighWRam
  0x800, //Data Array
  0x80000 //Undecoded
};

static opcode_func cache_master_bios[0x40000];
static opcode_func cache_slave_bios[0x40000];
static opcode_func cache_master_lowram[0x80000];
static opcode_func cache_slave_lowram[0x80000];
static opcode_func cache_master_cs0[0x200000];
static opcode_func cache_slave_cs0[0x200000];
static opcode_func cache_master_sound[0x80000];
static opcode_func cache_slave_sound[0x80000];
static opcode_func cache_master_vdp1[0x40000];
static opcode_func cache_master_vdp2[0x40000];
static opcode_func cache_slave_vdp1[0x40000];
static opcode_func cache_slave_vdp2[0x40000];
static opcode_func cache_master_hiram[0x80000];
static opcode_func cache_slave_hiram[0x80000];
static opcode_func cache_master_array[0x800];
static opcode_func cache_slave_array[0x800];
static opcode_func cache_master_undecoded[0x80000];
static opcode_func cache_slave_undecoded[0x80000];

static opcode_func* cacheCode[2][9] = {
  {
    cache_master_bios,
    cache_master_lowram,
    cache_master_cs0,
    cache_master_sound,
    cache_master_vdp1,
    cache_master_vdp2,
    cache_master_hiram,
    cache_master_array,
    cache_master_undecoded
  },
  {
    cache_slave_bios,
    cache_slave_lowram,
    cache_slave_cs0,
    cache_slave_sound,
    cache_slave_vdp1,
    cache_slave_vdp2,
    cache_slave_hiram,
    cache_slave_array,
    cache_slave_undecoded
  }
};

/* Pages de code décodé : pour chaque processeur et chaque zone, le nombre d'entrées de
   cacheCode différentes de `decode` dans chaque page de CODE_PAGE_ENTRIES entrées (4 Ko
   d'adresses). Une écriture dans une page dont le compte est nul n'a rien à invalider :
   c'est le cas courant (données, piles, tampons). Toute écriture dans cacheCode passe par
   cacheSet pour tenir ce compte. */
#define CODE_PAGE_SHIFT 11
#define CODE_PAGE_ENTRIES (1 << CODE_PAGE_SHIFT)
static u16 codePages[2][9][0x200000 >> CODE_PAGE_SHIFT];

static INLINE void cacheSet(int cpu, int cid, u32 idx, opcode_func f);

/* Codes des instructions décodées (étape 4 de SH2_VITESSE.md).
   Quand une entrée de cacheCode reçoit le gestionnaire d'une instruction (opcodeTable[code]),
   son code est noté à la même place dans opPages ; toute autre écriture dans l'entrée
   (retour à decode, crochet d'interruption, BUP) efface la note.
   Invariant : opPages[...][i] != 0 implique cacheCode[...][i] == opcodeTable[ce code].
   L'interpréteur s'en sert pour reconnaître les boucles d'attente (voir
   SH2KronosInterpreterExec) et pour savoir qu'aucun crochet n'est posé dans une boucle.
   Pages de CODE_PAGE_ENTRIES codes, allouées à la demande. */
static const u16 opNone[CODE_PAGE_ENTRIES];               // page sans instruction décodée
static u16 *opPages[2][9][0x200000 >> CODE_PAGE_SHIFT];   // NULL : aucune instruction notée dans la page
static int loopSkipEnabled = 1;                           // KRONOS_SH2_BOUCLES=0 : pas d'avance rapide
static unsigned long long tm_loop_dt, tm_loop_dt_iter, tm_loop_fix, tm_loop_fix_iter;  // mesure (KRONOS_TIMING)

static INLINE void opClear(int cpu, int cid, u32 idx) {
  u16 *page = opPages[cpu][cid][idx >> CODE_PAGE_SHIFT];
  if (page != NULL) page[idx & (CODE_PAGE_ENTRIES - 1)] = 0;
}

static void opSet(int cpu, int cid, u32 idx, u16 opcode) {
  u16 **page = &opPages[cpu][cid][idx >> CODE_PAGE_SHIFT];
  if (*page == NULL) {
    *page = (u16 *)calloc(CODE_PAGE_ENTRIES, sizeof(u16));
    if (*page == NULL) return;
  }
  (*page)[idx & (CODE_PAGE_ENTRIES - 1)] = opcode;
}

opcode_func BUPEntries[10] = {
  BiosBUPSelectPartition,
  BiosBUPFormat,
  BiosBUPStatus,
  BiosBUPWrite,
  BiosBUPRead,
  BiosBUPDelete,
  BiosBUPDirectory,
  BiosBUPVerify,
  BiosBUPGetDate,
  BiosBUPSetDate
};
//////////////////////////////////////////////////////////////////////////////

static u16 FASTCALL FetchInvalid(SH2_struct *context, UNUSED u32 addr)
{
   return 0xFFFF;
}

static INLINE void cacheSet(int cpu, int cid, u32 idx, opcode_func f) {
  opcode_func *p = &cacheCode[cpu][cid][idx];
  if (*p == decode) {
    if (f != decode) codePages[cpu][cid][idx >> CODE_PAGE_SHIFT]++;
  } else if (f == decode) {
    codePages[cpu][cid][idx >> CODE_PAGE_SHIFT]--;
  }
  *p = f;
  opClear(cpu, cid, idx);
}

/* Installe le gestionnaire de l'instruction `opcode` dans l'entrée et note son code. */
static INLINE void cacheSetOp(int cpu, int cid, u32 idx, u16 opcode) {
  cacheSet(cpu, cid, idx, opcodeTable[opcode]);
  opSet(cpu, cid, idx, opcode);
}

static void BUPInstallHooks(SH2_struct *context) {

  LOG_BUP("BUPInstallHooks\n");
  u32 startTableAdress = context->BUPTableAddr+0x4;
  for (int i =0; i<10; i++) {
    u32 addr = startTableAdress+i*0x4;
    u32 vector = DMAMappedMemoryReadLong(addr);
    LOG_BUP("BUPInstallHooks replace vector @0x%x pointed @0x%x\n", vector, addr);
    int id = (vector >> 20) & 0xFFF;
    cacheSet(context->isslave, cacheId[id], (vector>>1) & cacheMask[cacheId[id]], BUPEntries[i]);
  }

  //Free the hook
  int id = (context->regs.PC >> 20) & 0xFFF;
  u16 opcode = krfetchlist[id](context, context->regs.PC);
  cacheSetOp(context->isslave, cacheId[id], (context->regs.PC >> 1) & cacheMask[cacheId[id]], opcode);

  //And finally execute the code
  context->instruction = opcode;
  if (SH2Core->id == SH2CORE_KRONOS_DEBUG_INTERPRETER) {
    SH2HandleBackTrace(context);
    SH2HandleStepOverOut(context);
    SH2HandleTrackInfLoop(context);
  }
  opcodeTable[opcode](context);
}

static void BUPDetectInit(SH2_struct *context)
{
  //Execute a dedicated task on BackupMemory Init

   LOG_BUP("BiosBUPInit. arg1 = %08X, arg2 = %08X, arg3 = %08X PR=0x%x\n", context->regs.R[4], context->regs.R[5], context->regs.R[6], context->regs.PR);
   //Store the Backup function adress table
   context->BUPTableAddr = context->regs.R[5];

   //Wait for the function to return to setup all the hooks
   int id = (context->regs.PR >> 20) & 0xFFF;
   int addr = context->regs.PR >> 1;
   cacheSet(context->isslave, cacheId[id], addr & cacheMask[cacheId[id]], BUPInstallHooks);

   //And finally execute the code
   context->instruction = krfetchlist[id](context, context->regs.PC);
   if (SH2Core->id == SH2CORE_KRONOS_DEBUG_INTERPRETER) {
     SH2HandleBackTrace(context);
     SH2HandleStepOverOut(context);
     SH2HandleTrackInfLoop(context);
   }
   opcodeTable[context->instruction](context);
}

//////////////////////////////////////////////////////////////////////////////
void decode(SH2_struct *context) {
  int id = (context->regs.PC >> 20) & 0xFFF;
  u16 opcode = krfetchlist[id](context, context->regs.PC);

// if (cacheId[id] == 6) YabErrorMsg("Decode intstructions from Data array\n");
if (cacheId[id] == 7) YabErrorMsg("Decode intstructions from unxpected area @0x%x\n", context->regs.PC);
  cacheSetOp(context->isslave, cacheId[id], (context->regs.PC >> 1) & cacheMask[cacheId[id]], opcode);
  context->instruction = opcode;
  if (SH2Core->id == SH2CORE_KRONOS_DEBUG_INTERPRETER) {
    SH2HandleBackTrace(context);
    SH2HandleStepOverOut(context);
    SH2HandleTrackInfLoop(context);
  }
  opcodeTable[opcode](context);
}

static void executeLastPC(SH2_struct *context) {
  int id = (context->regs.PC >> 20) & 0xFFF;
  u16 opcode = krfetchlist[id](context, context->regs.PC);
  u32 oldPC = context->regs.PC;
  cacheSetOp(context->isslave, cacheId[id], (context->regs.PC >> 1) & cacheMask[cacheId[id]], opcode);
  if (context->regs.PC != oldPC) {
    //There was an interrupt to execute
    //Update the command to execute
    id = (context->regs.PC >> 20) & 0xFFF;
    opcode = krfetchlist[id](context, context->regs.PC);
    cacheSetOp(context->isslave, cacheId[id], (context->regs.PC >> 1) & cacheMask[cacheId[id]], opcode);
  }
  context->instruction = opcode;
  if (SH2Core->id == SH2CORE_KRONOS_DEBUG_INTERPRETER) {
    SH2HandleBackTrace(context);
    SH2HandleStepOverOut(context);
    SH2HandleTrackInfLoop(context);
  }
  opcodeTable[opcode](context);
}

static void decodeInt(SH2_struct *context) {
  executeLastPC(context);
  if (context->itTriggerCycles >= context->cycles) SH2KronosNotifyInterrupt(context);
  else SH2HandleInterrupts(context);
}

static void outOfInt(SH2_struct *context) {
  context->interruptReturnAddress = 0;
  executeLastPC(context);
}

int SH2KronosInterpreterInit(void)
{

   int i,j;
   SH2SetExecSet(0);
   if (SH2Core->id == SH2CORE_KRONOS_INTERPRETER) {
     //Optimize while(1) loop
     opcodeTable[0xAFFE] = SH2InfiniteLoop;
  }

   for (i = 0; i < 8; i++) {
       for (j = 0; j < cacheSize[i]; j++) {
           cacheCode[0][i][j] = decode;
           cacheCode[1][i][j] = decode;
       }
   }

   for (j = 0; j < cacheSize[8]; j++) {
       cacheCode[0][8][j] = SH2undecoded;
       cacheCode[1][8][j] = SH2undecoded;
   }
   // Codes des instructions décodées : pages remises à zéro
   loopSkipEnabled = 1;
   { const char *e = getenv("KRONOS_SH2_BOUCLES"); if (e && (atoi(e) == 0)) loopSkipEnabled = 0; }
   for (i = 0; i < 9; i++)
     for (j = 0; j < (0x200000 >> CODE_PAGE_SHIFT); j++) {
       if (opPages[0][i][j] != NULL) memset(opPages[0][i][j], 0, CODE_PAGE_ENTRIES * sizeof(u16));
       if (opPages[1][i][j] != NULL) memset(opPages[1][i][j], 0, CODE_PAGE_ENTRIES * sizeof(u16));
     }
   // Comptes par page : aucune entrée décodée, sauf la zone non décodée (toutes ses entrées
   // valent SH2undecoded, qu'une écriture remplace par decode comme avant)
   memset(codePages, 0, sizeof(codePages));
   for (j = 0; j < (cacheSize[8] >> CODE_PAGE_SHIFT); j++) {
       codePages[0][8][j] = CODE_PAGE_ENTRIES;
       codePages[1][8][j] = CODE_PAGE_ENTRIES;
   }

   for (i = 0; i < 0x1000; i++)
   {
      krfetchlist[i] = FetchInvalid;
      cacheId[i] = 8;
      if (((i>>8) == 0x0) || ((i>>8) == 0x2)) {
        switch (i&0xFF)
        {
          case 0x000: // Bios
            krfetchlist[i] = FetchBios;
            cacheId[i] = 0;
            break;
          case 0x002: // Low Work Ram
            krfetchlist[i] = SH2MappedMemoryReadWord;
            cacheId[i] = 1;
            break;
          case 0x020: // CS0
            krfetchlist[i] = SH2MappedMemoryReadWord;
            cacheId[i] = 2;
            break;
          case 0x05a: // SoundRam
            krfetchlist[i] = SH2MappedMemoryReadWord;
            cacheId[i] = 3;
            break;
          case 0x05c: // Fighting Viper
            krfetchlist[i] = SH2MappedMemoryReadWord;
            cacheId[i] = 4;
            break;
          case 0x05e: // PGA Tour 97
            krfetchlist[i] = SH2MappedMemoryReadWord;
            cacheId[i] = 5;
            break;
          case 0x060: // High Work Ram
          case 0x061:
          case 0x062:
          case 0x063:
          case 0x064:
          case 0x065:
          case 0x066:
          case 0x067:
          case 0x068:
          case 0x069:
          case 0x06A:
          case 0x06B:
          case 0x06C:
          case 0x06D:
          case 0x06E:
          case 0x06F:
            krfetchlist[i] = SH2MappedMemoryReadWord;
            cacheId[i] = 6;
            break;
          default:
            krfetchlist[i] = FetchInvalid;
            cacheId[i] = 8;
            break;
        }
     }
     if ((i>>8) == 0xC) {
       krfetchlist[i] = SH2MappedMemoryReadWord;
       cacheId[i] = 7;
     }
   }
   cacheSet(0, 0, 0x7d600>>1, BUPDetectInit);
   cacheSet(1, 0, 0x7d600>>1, BUPDetectInit);
   SH2ClearCodeBreakpoints(MSH2);
   SH2ClearCodeBreakpoints(SSH2);
   SH2ClearMemoryBreakpoints(MSH2);
   SH2ClearMemoryBreakpoints(SSH2);
   MSH2->breakpointEnabled = 0;
   SSH2->breakpointEnabled = 0;
   MSH2->backtraceEnabled = 0;
   SSH2->backtraceEnabled = 0;
   MSH2->stepOverOut.enabled = 0;
   SSH2->stepOverOut.enabled = 0;
   MSH2->isDelayed = SSH2->isDelayed = 0;

   return 0;
}

int SH2KronosInterpreterDebugInit(void)
{
  int ret = SH2KronosInterpreterInit();
  SH2SetExecSet(1);
  return ret;
}
//////////////////////////////////////////////////////////////////////////////

void SH2KronosInterpreterDeInit(void)
{
}

//////////////////////////////////////////////////////////////////////////////

void SH2KronosInterpreterReset(UNUSED SH2_struct *context)
{
}

//////////////////////////////////////////////////////////////////////////////

static INLINE void SH2UBCInterrupt(SH2_struct *context, u32 flag)
{
   if (15 > context->regs.SR.part.I) // Since UBC's interrupt are always level 15
   {
      context->regs.R[15] -= 4;
      SH2MappedMemoryWriteLong(context, context->regs.R[15], context->regs.SR.all);
      context->regs.R[15] -= 4;
      SH2MappedMemoryWriteLong(context, context->regs.R[15], context->regs.PC);
      context->regs.SR.part.I = 15;
      context->regs.PC = SH2MappedMemoryReadLong(context, context->regs.VBR + (12 << 2));
      LOG("interrupt successfully handled\n");
   }
   context->onchip.BRCR |= flag;
}

/* Avance rapide des boucles d'attente (étape 4 de SH2_VITESSE.md).

   Mesuré sur VF2, Sega Rally et Burning Rangers : 60 à 65 % des instructions exécutées
   sont des boucles de deux ou trois instructions où un SH-2 attend l'autre (il relit une
   case mémoire ou le drapeau de capture d'entrée du FRT et reboucle) ou décompte
   (dt ; bf). Dans une tranche, rien d'autre que ce SH-2 ne tourne : l'autre processeur,
   le SCU et les interruptions passent entre les tranches. On peut donc sauter des tours
   de boucle sans rien changer au résultat, pourvu que la tranche finisse sur la même
   instruction, au même cycle.

   1. Décompte « dt Rn ; bf sur lui-même » : k tours font Rn -= k, T = 0, cycles += 4k.
      k est borné pour que chaque tour sauté ait été exécuté en entier par la boucle
      d'origine (cycles < cible avant le bf) et que Rn n'atteigne pas zéro.
   2. Boucle quelconque revenue deux fois de suite au même point (deux débuts de bloc
      consécutifs à la même adresse, dans cet appel) avec le même état : registres, état
      interne (loopState) et aucun effet de bord entre les deux (memEffects compte toute
      écriture mémoire, toute lecture hors RAM et BIOS, toute réévaluation des
      interruptions). Le tour est alors un point fixe de coût C cycles : on saute k tours
      tels que cycles + k*C reste sous la cible, et la boucle normale exécute la fin. Si
      un crochet d'interruption est posé dans le corps de la boucle (entrée sans code
      noté), on ne saute pas : il se déplace d'instruction en instruction selon les cycles.
      Lecture de FTCSR dans le tour (frtPolls) : elle ne fait qu'avancer le FRT, ce qui
      est additif tant qu'aucun événement du FRT n'est dû (frtWake, voir SH2Exec) ; k est
      alors borné pour que la dernière lecture sautée tombe avant cet événement, et le
      FRT rattrape à la lecture suivante. La base de temps du FRT (FRC, reste, frtcycles,
      frtWake) n'entre donc pas dans la comparaison d'état.
   La première visite sert de référence et la seconde de preuve : chaque tranche exécute
   au moins un tour complet, ce qui relit la mémoire modifiée entre deux tranches. Une
   boucle qui échoue plusieurs tranches de suite (boucle de travail) n'est réessayée
   qu'une tranche sur huit.
   -DSH2_LOOP_CHECK : rien n'est sauté ; l'état prédit est comparé à l'état obtenu en
   exécutant les tours un à un. KRONOS_SH2_BOUCLES=0 : pas d'avance rapide. */
extern u32 lastHWRamBankCol, lastLWRamBankCol;
#ifndef NOINLINE
#define NOINLINE __attribute__((noinline))
#endif

typedef struct {
  sh2regs_struct regs;
  u32 memEffects;
  u32 rowH, rowL;
  u32 target_cycles, interruptReturnAddress, itTriggerCycles, wdtcycles, timersEnd, blockingMask, isDelayed, divcycles;
  u16 instruction;
  s16 branchDepth;
  u8 isAccessingCPUBUS, isAccessingVram, isBlocked, intVector, intPriority, isSleeping, doNotInterrupt, cacheOn, wdtStale, FTCSRM;
} loopState;

static INLINE void loopCapture(const SH2_struct *context, loopState *st) {
  st->regs = context->regs;
  st->memEffects = context->memEffects;
  st->rowH = lastHWRamBankCol;
  st->rowL = lastLWRamBankCol;
  st->target_cycles = context->target_cycles;
  st->interruptReturnAddress = context->interruptReturnAddress;
  st->itTriggerCycles = context->itTriggerCycles;
  st->wdtcycles = context->wdtcycles;
  st->timersEnd = context->timersEnd;
  st->blockingMask = context->blockingMask;
  st->isDelayed = context->isDelayed;
  st->divcycles = context->divcycles;
  st->instruction = context->instruction;
  st->branchDepth = context->branchDepth;
  st->isAccessingCPUBUS = context->isAccessingCPUBUS;
  st->isAccessingVram = context->isAccessingVram;
  st->isBlocked = context->isBlocked;
  st->intVector = context->intVector;
  st->intPriority = context->intPriority;
  st->isSleeping = context->isSleeping;
  st->doNotInterrupt = context->doNotInterrupt;
  st->cacheOn = context->cacheOn;
  st->wdtStale = context->wdtStale;
  st->FTCSRM = context->onchip.FTCSRM;
}

static INLINE int loopSame(const SH2_struct *context, const loopState *st) {
  return (st->memEffects == context->memEffects)
      && (memcmp(&st->regs, &context->regs, sizeof(st->regs)) == 0)
      && (st->rowH == lastHWRamBankCol) && (st->rowL == lastLWRamBankCol)
      && (st->target_cycles == context->target_cycles)
      && (st->interruptReturnAddress == context->interruptReturnAddress)
      && (st->itTriggerCycles == context->itTriggerCycles)
      && (st->wdtcycles == context->wdtcycles) && (st->timersEnd == context->timersEnd)
      && (st->blockingMask == context->blockingMask) && (st->isDelayed == context->isDelayed)
      && (st->divcycles == context->divcycles)
      && (st->instruction == context->instruction) && (st->branchDepth == context->branchDepth)
      && (st->isAccessingCPUBUS == context->isAccessingCPUBUS) && (st->isAccessingVram == context->isAccessingVram)
      && (st->isBlocked == context->isBlocked) && (st->intVector == context->intVector)
      && (st->intPriority == context->intPriority) && (st->isSleeping == context->isSleeping)
      && (st->doNotInterrupt == context->doNotInterrupt) && (st->cacheOn == context->cacheOn)
      && (st->wdtStale == context->wdtStale) && (st->FTCSRM == context->onchip.FTCSRM);
}

// Indices gardés d'une tranche à l'autre, par processeur : début et dernière instruction du
// dernier bloc, échecs de suite et tranches à passer sans essai. Ce ne sont que des indices.
static struct { u32 head, last; u8 miss, wait; } loopHint[2] = { { 1, 0, 0, 0 }, { 1, 0, 0, 0 } };   // head 1 : aucun (un PC est pair)
#define LOOP_BODY_MAX 16   /* instructions au plus dans le corps d'une boucle sautée */
#define LOOP_MISS_MAX 4    /* échecs de suite avant d'espacer les essais */
#define LOOP_MISS_WAIT 7   /* tranches passées sans essai ensuite */

#ifdef SH2_LOOP_CHECK
static struct { int active; u32 head; u32 left; u32 cycles; loopState st; u32 frc, leftover, frtcycles; u8 ftcsr; } loopChk[2];
static unsigned long long loopChkDone;
static void loopCheckVisit(SH2_struct *context, u32 pc) {
  int c = context->isslave;
  if (!loopChk[c].active) return;
  if (pc != loopChk[c].head) { YuiMsg("[verif] boucle à 0x%08X quittée avant les tours prédits (PC 0x%08X, reste %u)\n", loopChk[c].head, pc, loopChk[c].left); abort(); }
  if (--loopChk[c].left == 0) {
    // le FRT avancé jusqu'ici à partir de l'état d'avant doit donner l'état obtenu
    const u32 d = context->frtcycles - loopChk[c].frtcycles + loopChk[c].leftover;
    const u32 frc = loopChk[c].frc + (d >> context->frc.shift);
    const u32 left = d & ((1u << context->frc.shift) - 1);
    if (!loopSame(context, &loopChk[c].st) || (context->cycles != loopChk[c].cycles)
        || (frc != (u32)context->onchip.FRC.all) || (left != context->frc.leftover) || (loopChk[c].ftcsr != context->onchip.FTCSR)) {
      YuiMsg("[verif] boucle à 0x%08X : état prédit différent (cycles %u, prédits %u ; FRC %u, prédit %u)\n", pc, context->cycles, loopChk[c].cycles, (u32)context->onchip.FRC.all, frc);
      abort();
    }
    loopChk[c].active = 0;
    loopChkDone++;
  }
}
/* Fin de tranche : une prédiction en cours doit se terminer ici (le dernier bf d'un
   décompte peut finir la tranche, le retour au début de boucle n'est alors pas un début
   de bloc). */
static void loopCheckSliceEnd(SH2_struct *context) {
  int c = context->isslave;
  if (!loopChk[c].active) return;
  if ((loopChk[c].left != 1) || (context->regs.PC != loopChk[c].head)) {
    YuiMsg("[verif] tranche finie avant les tours prédits de la boucle à 0x%08X (reste %u, PC 0x%08X)\n", loopChk[c].head, loopChk[c].left, context->regs.PC);
    abort();
  }
  loopCheckVisit(context, context->regs.PC);
}
static void loopCheckExpect(SH2_struct *context, u32 pc, u32 k, const loopState *st, u32 cycles) {
  int c = context->isslave;
  loopChk[c].active = 1; loopChk[c].head = pc; loopChk[c].left = k; loopChk[c].st = *st; loopChk[c].cycles = cycles;
  loopChk[c].frc = context->onchip.FRC.all; loopChk[c].leftover = context->frc.leftover; loopChk[c].frtcycles = context->frtcycles;
  loopChk[c].ftcsr = context->onchip.FTCSR;
}
#endif

typedef struct {
  loopState ref;   // état à la visite de référence
  u32 cycles;      // cycles à la visite de référence
  u32 polls;       // lectures de FTCSR à la visite de référence
  int tries;       // captures d'état encore permises dans cet appel
  int tried, done; // un essai de point fixe a eu lieu ; une boucle d'attente a été reconnue
} loopCtl;

#define LOOP_OFF 0     /* plus rien à tenter pour cette boucle dans cet appel */
#define LOOP_CHECK 1   /* boucle à examiner à son prochain retour */
#define LOOP_ARMED 2   /* lc->ref contient l'état de la visite précédente, prise dans cet appel */
#define LOOP_END 3     /* la tranche est finie (retour de loopRepeat seulement) */

/* Retour au début `pc` d'un bloc qui vient de s'exécuter jusqu'à `last` sans autre
   branchement pris : un tour de boucle. Tente l'avance rapide (voir plus haut) et rend le
   nouvel état de la recherche. Hors de la boucle d'exécution pour ne pas l'alourdir. */
static NOINLINE int loopRepeat(SH2_struct *context, loopCtl *lc, u32 pc, u32 last, int mode)
{
  const int cpu = context->isslave;
  const u32 id = cacheId[(pc >> 20) & 0xFFF];
  const u32 idx = (pc >> 1) & cacheMask[id];
  const u16 *q = opPages[cpu][id][idx >> CODE_PAGE_SHIFT];
  if (q == NULL) return LOOP_OFF;   // rien de décodé noté ici : crochets ou première exécution
  q += idx & (CODE_PAGE_ENTRIES - 1);

  if (((q[0] & 0xF0FF) == 0x4010) && (last == pc + 2) && (q[1] == 0x8BFD)) {
    // 1. dt Rn ; bf sur le dt
    const u32 n = (q[0] >> 8) & 0xF;
    const u32 c = context->cycles;
    const u32 t = context->target_cycles;
    if ((c < t) && (t - c >= 2)) {
      u32 k = ((t - c - 2) >> 2) + 1;                               // tours dont le bf est exécuté avant la cible
      if (k > context->regs.R[n] - 1) k = context->regs.R[n] - 1;   // Rn ne doit pas atteindre zéro
      if (k > 0) {
        tm_loop_dt++;
        tm_loop_dt_iter += k;
#ifdef SH2_LOOP_CHECK
        if (!loopChk[cpu].active) {
          loopState st;
          loopCapture(context, &st);
          st.regs.R[n] -= k;
          st.regs.SR.part.T = 0;
          st.doNotInterrupt = 0;
          loopCheckExpect(context, pc, k, &st, c + 4 * k);
        }
        return LOOP_CHECK;
#else
        context->regs.R[n] -= k;
        context->regs.SR.part.T = 0;
        context->cycles = c + 4 * k;
        context->doNotInterrupt = 0;
        if (!(context->cycles < t)) return LOOP_END;   // la boucle d'origine s'arrêtait après ce bf
#endif
      }
    }
    return LOOP_OFF;   // il reste moins d'un tour dans la tranche
  }

  // 2. point fixe
  if ((mode == LOOP_ARMED) && loopSame(context, &lc->ref)) {
    const u32 c = context->cycles;
    const u32 t = context->target_cycles;
    const u32 cost = c - lc->cycles;
    const u32 body = ((last - pc) >> 1) + 1;   // instructions du corps
    int plain = (last >= pc) && (body <= LOOP_BODY_MAX);
    for (u32 i = 0; plain && (i < body); i++) if (q[i] == 0) plain = 0;   // crochet ou entrée non décodée
    lc->tried = 1;
    lc->done = 1;   // boucle d'attente reconnue, même si la tranche est trop avancée pour sauter
    if (plain && (cost > 0) && (c < t)) {
      u32 k = (t - 1 - c) / cost;   // tours entiers qui laissent cycles < cible
      if (context->frtPolls != lc->polls) {
        // Le tour lit FTCSR : la dernière lecture sautée (au plus tard à c + k*cost) doit
        // tomber avant le prochain événement du FRT.
        const u32 since = c - context->frtcycles;   // cycles depuis la dernière avance du FRT
        if ((context->frtWake == 0) || (since >= context->frtWake)) k = 0;
        else if (k > (context->frtWake - since - 1) / cost) k = (context->frtWake - since - 1) / cost;
      }
      if (k > 0) {
        tm_loop_fix++;
        tm_loop_fix_iter += k;
#ifdef SH2_LOOP_CHECK
        if (!loopChk[cpu].active) loopCheckExpect(context, pc, k, &lc->ref, c + k * cost);
#else
        context->cycles = c + k * cost;
#endif
      }
    }
    return LOOP_OFF;   // la fin de la tranche s'exécute normalement
  }
  if (lc->tries > 0) {
    lc->tries--;
    lc->tried = 1;
    loopCapture(context, &lc->ref);
    lc->cycles = context->cycles;
    lc->polls = context->frtPolls;
    return LOOP_ARMED;
  }
  return LOOP_OFF;
}

FASTCALL void SH2KronosInterpreterExec(SH2_struct *context, u32 cycles)
{
  context->target_cycles = context->cycles + cycles;
    SH2HandleInterrupts(context);
#ifdef SH2_LOOP_CHECK
  if (loopChk[context->isslave].active) { YuiMsg("[verif] tranche finie avant les tours prédits de la boucle à 0x%08X\n", loopChk[context->isslave].head); abort(); }
#endif
  if ((context->cycles < context->target_cycles) || (context->doNotInterrupt != 0)) {
    const int cpu = context->isslave;
    opcode_func ** const tabs = cacheCode[cpu];
    // Recherche des boucles d'attente : début et dernière instruction du bloc précédent.
    // À l'entrée, ceux de la tranche précédente : ce n'est qu'un indice pour reconnaître
    // la boucle dès le premier retour, la preuve (deux visites au même état) se fait
    // toujours dans cet appel.
    u32 loopHead = loopHint[cpu].head;
    u32 loopLast = loopHint[cpu].last;
    int loopMode = loopSkipEnabled ? LOOP_CHECK : LOOP_OFF;
    loopCtl lc;
    u32 pc;
    opcode_func *p;
    lc.tries = 2;
    lc.tried = lc.done = 0;
    if (loopHint[cpu].wait > 0) {   // boucle de travail connue : pas d'essai dans cette tranche
      loopHint[cpu].wait--;
      lc.tries = 0;
      loopMode = LOOP_OFF;          // vaut pour la boucle de l'indice ; une autre boucle repart de LOOP_CHECK
    }
    // Premier bloc : il reprend en général au milieu d'un tour, l'indice est gardé.
    pc = context->regs.PC;
    {
      const u32 id = cacheId[(pc >> 20) & 0xFFF];
      p = &tabs[id][(pc >> 1) & cacheMask[id]];
    }
#ifdef SH2_LOOP_CHECK
    loopCheckVisit(context, pc);
#endif
    if ((pc == loopHead) && (loopMode != LOOP_OFF)) {
      loopMode = loopRepeat(context, &lc, pc, loopLast, LOOP_CHECK);
      if (loopMode == LOOP_END) goto slice_done;
    }
    goto run_block;
    for (;;) {
      // Début d'un bloc : on cherche une fois l'entrée du PC courant dans la table du code
      // décodé, puis on avance d'entrée en entrée tant que le PC suit (pas de branchement
      // pris, pas d'interruption) et qu'on reste dans la même page de 4 Ko (les zones et
      // leurs masques sont des multiples de 4 Ko). Mêmes entrées lues au même moment que
      // la recherche à chaque instruction, et même test de fin de tranche après chacune :
      // la tranche s'arrête au même cycle.
      pc = context->regs.PC;
      {
        const u32 id = cacheId[(pc >> 20) & 0xFFF];
        p = &tabs[id][(pc >> 1) & cacheMask[id]];
      }
#ifdef SH2_LOOP_CHECK
      loopCheckVisit(context, pc);
#endif
      if (pc == loopHead) {
        // retour au début du bloc précédent : un tour de boucle vient de s'exécuter
        if (loopMode != LOOP_OFF) {
          loopMode = loopRepeat(context, &lc, pc, loopLast, loopMode);
          if (loopMode == LOOP_END) goto slice_done;
        }
      } else {
        loopHead = pc;
        loopMode = loopSkipEnabled ? LOOP_CHECK : LOOP_OFF;
      }
run_block:
      for (;;) {
        context->doNotInterrupt = 0;
        //NOTE: it can happen that next cachecode is generating a SH2HandleInterrupts which is normally forbidden when context->doNotInterrupt is not 0
        //Not sure it has a functionnal effect anyway
        (*p)(context);
        if (!((context->cycles < context->target_cycles) || (context->doNotInterrupt != 0))) {
#ifdef SH2_LOOP_CHECK
          loopCheckSliceEnd(context);
#endif
          goto slice_done;
        }
        pc += 2;
        p++;
        if ((context->regs.PC != pc) || ((pc & 0xFFF) == 0)) break;
      }
      loopLast = pc - 2;
    }
slice_done:
    loopHint[cpu].head = loopHead;
    loopHint[cpu].last = loopLast;
    if (lc.done) {
      loopHint[cpu].miss = 0;
    } else if (lc.tried) {
      // essai sans boucle d'attente reconnue : boucle de travail, on espace les essais
      if (loopHint[cpu].miss < LOOP_MISS_MAX) loopHint[cpu].miss++;
      else loopHint[cpu].wait = LOOP_MISS_WAIT;
    }
  }
  context->target_cycles = 0;
}

FASTCALL void SH2KronosInterpreterExecSave(SH2_struct *context, u32 cycles, sh2regs_struct *oldRegs)
{
  context->target_cycles = context->cycles + cycles;
  SH2HandleInterrupts(context);
  while ((context->cycles < context->target_cycles) || (context->doNotInterrupt != 0)) {
    context->doNotInterrupt = 0;
    //NOTE: it can happen that next cachecode is generating a SH2HandleInterrupts which is normally forbidden when context->doNotInterrupt is not 0
    //Not sure it has a functionnal effect anyway
    memcpy(oldRegs, &context->regs, sizeof(sh2regs_struct));
    int id = (context->regs.PC >> 20) & 0xFFF;
    // if (context == SSH2) YuiMsg("%x\n", context->regs.PC);
    u16 opcode = krfetchlist[id](context, context->regs.PC);
    if(context->isBlocked == 0) opcodeTable[opcode](context);
    if(context->isBlocked != 0) {
      context->cycles = context->target_cycles;
      memcpy(&context->regs, oldRegs, sizeof(sh2regs_struct));
      context->target_cycles = 0;
      return;
    }
  }
  context->target_cycles = 0;
}

static int enableTrace = 0;

FASTCALL void SH2KronosDebugInterpreterExecSave(SH2_struct *context, u32 cycles, sh2regs_struct *oldRegs) {
  context->target_cycles = context->cycles + cycles;

    SH2HandleInterrupts(context);

   while ((context->cycles < context->target_cycles) || (context->doNotInterrupt != 0))
   {
     context->doNotInterrupt = 0;
     //NOTE: it can happen that next cachecode is generating a SH2HandleInterrupts which is normally forbidden when context->doNotInterrupt is not 0
     //Not sure it has a functionnal effect anyway
#ifdef SH2_UBC
      int ubcinterrupt=0, ubcflag=0;
#endif

      if (SH2HandleBreakpoints(context)) {
        return;
      }

#ifdef SH2_UBC
      if (context->onchip.BBRA & (BBR_CPA_CPU | BBR_IDA_INST | BBR_RWA_READ)) // Break on cpu, instruction, read cycles
      {
         if (context->onchip.BARA.all == (context->regs.PC & (~context->onchip.BAMRA.all)))
         {
            LOG("Trigger UBC A interrupt: PC = %08X\n", context->regs.PC);
            if (!(context->onchip.BRCR & BRCR_PCBA))
            {
               // Break before instruction fetch
             SH2UBCInterrupt(context, BRCR_CMFCA);
            }
            else
            {
              // Break after instruction fetch
               ubcinterrupt=1;
               ubcflag = BRCR_CMFCA;
            }
         }
      }
      else if(context->onchip.BBRB & (BBR_CPA_CPU | BBR_IDA_INST | BBR_RWA_READ)) // Break on cpu, instruction, read cycles
      {
         if (context->onchip.BARB.all == (context->regs.PC & (~context->onchip.BAMRB.all)))
         {
            LOG("Trigger UBC B interrupt: PC = %08X\n", context->regs.PC);
            if (!(context->onchip.BRCR & BRCR_PCBB))
            {
               // Break before instruction fetch
               SH2UBCInterrupt(context, BRCR_CMFCB);
            }
            else
            {
               // Break after instruction fetch
               ubcinterrupt=1;
               ubcflag = BRCR_CMFCB;
            }
         }
      }
#endif

      memcpy(oldRegs, &context->regs, sizeof(sh2regs_struct));

      // Fetch Instruction
      int id = (context->regs.PC >> 20) & 0xFFF;
      uint8_t shallExecute = 1;
      if (cacheCode[context->isslave][cacheId[id]][(context->regs.PC >> 1) & cacheMask[cacheId[id]]] == BUPDetectInit) {
        shallExecute = 0;
        BUPDetectInit(context);
      }
      if (cacheCode[context->isslave][cacheId[id]][(context->regs.PC >> 1) & cacheMask[cacheId[id]]] == BUPInstallHooks) {
        shallExecute = 0;
        BUPInstallHooks(context);
      }
      for (int i = 0; i<10; i++) {
        if (cacheCode[context->isslave][cacheId[id]][(context->regs.PC >> 1) & cacheMask[cacheId[id]]] == BUPEntries[i]) {
          shallExecute = 0;
          BUPEntries[i](context);
          break;
        }
      }
      if (cacheCode[context->isslave][cacheId[id]][(context->regs.PC >> 1) & cacheMask[cacheId[id]]] == outOfInt) {
        //OutOfInt
        context->interruptReturnAddress = 0;
      }

#ifdef DMPHISTORY
    context->pchistory_index++;
    context->pchistory[context->pchistory_index & (MAX_DMPHISTORY - 1)] = context->regs.PC;
    context->regshistory[context->pchistory_index & (MAX_DMPHISTORY - 1)] = context->regs;
#endif


      // Execute it
      if (shallExecute != 0) {
        context->instruction = krfetchlist[id](context, context->regs.PC);
        cacheSet(context->isslave, cacheId[id], (context->regs.PC >> 1) & cacheMask[cacheId[id]], opcodeTable[context->instruction]);
        if(context->isBlocked == 0) {
          SH2HandleBackTrace(context);
          SH2HandleStepOverOut(context);
          SH2HandleTrackInfLoop(context);
          opcodeTable[context->instruction](context);
        }
      }
      if(context->isBlocked != 0) {
        context->cycles = context->target_cycles;
        memcpy(&context->regs, oldRegs, sizeof(sh2regs_struct));
        return;
      }
      if (context->bp.inbreakpoint) {
        return;
      }
#ifdef SH2_UBC
    if (ubcinterrupt)
       SH2UBCInterrupt(context, ubcflag);
#endif
   }
}


FASTCALL void SH2KronosDebugInterpreterExec(SH2_struct *context, u32 cycles)
{
  context->target_cycles = context->cycles + cycles;

    SH2HandleInterrupts(context);
   while ((context->cycles < context->target_cycles) || (context->doNotInterrupt != 0))

   {
     context->doNotInterrupt = 0;
     if (SH2HandleBreakpoints(context)) {
       return;
     }
#ifdef SH2_UBC
      int ubcinterrupt=0, ubcflag=0;
#endif

#ifdef SH2_UBC
      if (context->onchip.BBRA & (BBR_CPA_CPU | BBR_IDA_INST | BBR_RWA_READ)) // Break on cpu, instruction, read cycles
      {
         if (context->onchip.BARA.all == (context->regs.PC & (~context->onchip.BAMRA.all)))
         {
            LOG("Trigger UBC A interrupt: PC = %08X\n", context->regs.PC);
            if (!(context->onchip.BRCR & BRCR_PCBA))
            {
               // Break before instruction fetch
	           SH2UBCInterrupt(context, BRCR_CMFCA);
            }
            else
            {
            	// Break after instruction fetch
               ubcinterrupt=1;
               ubcflag = BRCR_CMFCA;
            }
         }
      }
      else if(context->onchip.BBRB & (BBR_CPA_CPU | BBR_IDA_INST | BBR_RWA_READ)) // Break on cpu, instruction, read cycles
      {
         if (context->onchip.BARB.all == (context->regs.PC & (~context->onchip.BAMRB.all)))
         {
            LOG("Trigger UBC B interrupt: PC = %08X\n", context->regs.PC);
            if (!(context->onchip.BRCR & BRCR_PCBB))
            {
          	   // Break before instruction fetch
       	       SH2UBCInterrupt(context, BRCR_CMFCB);
            }
            else
            {
               // Break after instruction fetch
               ubcinterrupt=1;
               ubcflag = BRCR_CMFCB;
            }
         }
      }
#endif

      // Fetch Instruction
      int id = (context->regs.PC >> 20) & 0xFFF;

#ifdef DMPHISTORY
	  context->pchistory_index++;
	  context->pchistory[context->pchistory_index & (MAX_DMPHISTORY - 1)] = context->regs.PC;
	  context->regshistory[context->pchistory_index & (MAX_DMPHISTORY - 1)] = context->regs;
#endif



      uint8_t shallExecute = 1;
      if (cacheCode[context->isslave][cacheId[id]][(context->regs.PC >> 1) & cacheMask[cacheId[id]]] == BUPDetectInit) {
        shallExecute = 0;
        BUPDetectInit(context);
      }
      if (cacheCode[context->isslave][cacheId[id]][(context->regs.PC >> 1) & cacheMask[cacheId[id]]] == BUPInstallHooks) {
        shallExecute = 0;
        BUPInstallHooks(context);
      }
      for (int i = 0; i<10; i++) {
        if (cacheCode[context->isslave][cacheId[id]][(context->regs.PC >> 1) & cacheMask[cacheId[id]]] == BUPEntries[i]) {
          shallExecute = 0;
          BUPEntries[i](context);
          break;
        }
      }
      if (cacheCode[context->isslave][cacheId[id]][(context->regs.PC >> 1) & cacheMask[cacheId[id]]] == outOfInt) {
        //OutOfInt
        context->interruptReturnAddress = 0;
      }
      // Execute it
      if (shallExecute != 0) {
        context->instruction = krfetchlist[id](context, context->regs.PC);
        SH2HandleBackTrace(context);
        SH2HandleStepOverOut(context);
        SH2HandleTrackInfLoop(context);
        cacheSet(context->isslave, cacheId[id], (context->regs.PC >> 1) & cacheMask[cacheId[id]], opcodeTable[context->instruction]);
        opcodeTable[context->instruction](context);
        if (context->bp.inbreakpoint) {
          return;
        }
      }

#ifdef SH2_UBC
	  if (ubcinterrupt)
	     SH2UBCInterrupt(context, ubcflag);
#endif
   }

}

FASTCALL void SH2KronosInterpreterTestExec(SH2_struct *context, u32 cycles)
{
  context->target_cycles = context->cycles + cycles;
  u32 id = cacheId[(context->regs.PC >> 20) & 0xFFF];
  cacheCode[context->isslave][id][(context->regs.PC >> 1) & cacheMask[id]](context);
  context->target_cycles = 0;
}


FASTCALL void SH2KronosInterpreterAddCycles(SH2_struct *context, u32 value)
{
  context->cycles += value;
}
//////////////////////////////////////////////////////////////////////////////

void SH2KronosInterpreterGetRegisters(SH2_struct *context, sh2regs_struct *regs)
{
   memcpy(regs, &context->regs, sizeof(sh2regs_struct));
}

//////////////////////////////////////////////////////////////////////////////

u32 SH2KronosInterpreterGetGPR(SH2_struct *context, int num)
{
    return context->regs.R[num];
}

//////////////////////////////////////////////////////////////////////////////

u32 SH2KronosInterpreterGetSR(SH2_struct *context)
{
    return context->regs.SR.all;
}

//////////////////////////////////////////////////////////////////////////////

u32 SH2KronosInterpreterGetGBR(SH2_struct *context)
{
    return context->regs.GBR;
}

//////////////////////////////////////////////////////////////////////////////

u32 SH2KronosInterpreterGetVBR(SH2_struct *context)
{
    return context->regs.VBR;
}

//////////////////////////////////////////////////////////////////////////////

u32 SH2KronosInterpreterGetMACH(SH2_struct *context)
{
    return context->regs.MACH;
}

//////////////////////////////////////////////////////////////////////////////

u32 SH2KronosInterpreterGetMACL(SH2_struct *context)
{
    return context->regs.MACL;
}

//////////////////////////////////////////////////////////////////////////////

u32 SH2KronosInterpreterGetPR(SH2_struct *context)
{
    return context->regs.PR;
}

//////////////////////////////////////////////////////////////////////////////

u32 SH2KronosInterpreterGetPC(SH2_struct *context)
{
    return context->regs.PC;
}

//////////////////////////////////////////////////////////////////////////////

void SH2KronosInterpreterSetRegisters(SH2_struct *context, const sh2regs_struct *regs)
{
   memcpy(&context->regs, regs, sizeof(sh2regs_struct));
   SH2HandleInterrupts(context);
}

//////////////////////////////////////////////////////////////////////////////

void SH2KronosInterpreterSetGPR(SH2_struct *context, int num, u32 value)
{
    context->regs.R[num] = value;
}

//////////////////////////////////////////////////////////////////////////////

void SH2KronosInterpreterSetSR(SH2_struct *context, u32 value)
{
    context->regs.SR.all = value;
}

//////////////////////////////////////////////////////////////////////////////

void SH2KronosInterpreterSetGBR(SH2_struct *context, u32 value)
{
    context->regs.GBR = value;
}

//////////////////////////////////////////////////////////////////////////////

void SH2KronosInterpreterSetVBR(SH2_struct *context, u32 value)
{
    context->regs.VBR = value;
}

//////////////////////////////////////////////////////////////////////////////

void SH2KronosInterpreterSetMACH(SH2_struct *context, u32 value)
{
    context->regs.MACH = value;
}

//////////////////////////////////////////////////////////////////////////////

void SH2KronosInterpreterSetMACL(SH2_struct *context, u32 value)
{
    context->regs.MACL = value;
}

//////////////////////////////////////////////////////////////////////////////

void SH2KronosInterpreterSetPR(SH2_struct *context, u32 value)
{
    context->regs.PR = value;
}

//////////////////////////////////////////////////////////////////////////////

void SH2KronosInterpreterSetPC(SH2_struct *context, u32 value)
{
    context->regs.PC = value;
}

void SH2KronosUpdateInterruptReturnHandling(SH2_struct *context) {
  //Clear previous hook
  int addr = context->interruptReturnAddress>>1;
  int id = (addr >> 19) & 0xFFF;
  cacheSet(context->isslave, cacheId[id], addr & cacheMask[cacheId[id]], decode);
  //update hook reference to new PC
  context->interruptReturnAddress = context->regs.PC;
  addr = (context->regs.PC)>>1;
  id = (addr >> 19) & 0xFFF;
  cacheSet(context->isslave, cacheId[id], addr & cacheMask[cacheId[id]], outOfInt);
}
void SH2KronosUpdateInterruptDebugReturnHandling(SH2_struct *context) {
  // while (context->branchDepth < 0) {
  //   //negative if coming from RTS
  //   //0 means we need to remove the trace of interrupt from RTS or RTE
  //   context->instruction = 0x000B; //Simulate rts to remove extra backtrace
  //   SH2HandleBackTrace(context);
  //   context->branchDepth++;
  // }
  SH2KronosUpdateInterruptReturnHandling(context);
}

//////////////////////////////////////////////////////////////////////////////

static void SH2KronosNotifyInterrupt(SH2_struct *context) {
  if (SH2MappedMemoryReadWord(context, context->regs.PC) == 0x1B) {
    //SH2 on a sleep command, wake it up
    context->regs.PC+=2;
  }

  if (context->interruptReturnAddress == 0) {
    int addr = (context->regs.PC + 2)>>1;
    if (context->target_cycles == 0)
      addr = context->regs.PC>>1;

    int id = (addr >> 19) & 0xFFF;
  context->itTriggerCycles = context->cycles + INTERRUPT_HANDLING_DELAY;
    cacheSet(context->isslave, cacheId[id], addr & cacheMask[cacheId[id]], decodeInt);
  }
}

static void insertInterruptReturnHandling(SH2_struct *context) {
  if (context->interruptReturnAddress == 0) {
    int addr = (context->regs.PC)>>1;
    int id = (addr >> 19) & 0xFFF;
    context->interruptReturnAddress = context->regs.PC;
    cacheSet(context->isslave, cacheId[id], addr & cacheMask[cacheId[id]], outOfInt);
  }
}

/* Mesure (KRONOS_TIMING) : appels à l'invalidation du code décodé, appels qui ont touché
   une page contenant du code décodé, entrées effacées. */
static unsigned long long tm_notify_calls, tm_notify_pages, tm_notify_reset;
void SH2TimingReport(void) {
  YuiMsg("[temps] invalidation du code décodé : %llu appels, %llu sur une page de code, %llu entrées effacées\n",
         tm_notify_calls, tm_notify_pages, tm_notify_reset);
  YuiMsg("[temps] boucles d'attente : décomptes %llu fois, %llu tours sautés ; points fixes %llu fois, %llu tours sautés\n",
         tm_loop_dt, tm_loop_dt_iter, tm_loop_fix, tm_loop_fix_iter);
#ifdef SH2_LOOP_CHECK
  YuiMsg("[verif] %llu prédictions de boucle comparées à l'exécution tour par tour, toutes exactes\n", loopChkDone);
#endif
}

/* Remet à `decode` les entrées des adresses [start, start+length[ pour les deux
   processeurs (sauf les retours d'interruption, outOfInt). Une page sans code décodé est
   sautée d'un bloc. */
#ifdef SH2_CODE_PAGE_CHECK
/* Vérification (compiler avec -DSH2_CODE_PAGE_CHECK) : les comptes par page sont recomptés
   de temps en temps et comparés. */
static void checkCodePages(void) {
  for (int cpu = 0; cpu < 2; cpu++)
    for (int cid = 0; cid < 9; cid++)
      for (int page = 0; page < (cacheSize[cid] >> CODE_PAGE_SHIFT) || (page == 0); page++) {
        int n = 0;
        for (int j = 0; j < CODE_PAGE_ENTRIES && ((page << CODE_PAGE_SHIFT) + j) < cacheSize[cid]; j++)
          if (cacheCode[cpu][cid][(page << CODE_PAGE_SHIFT) + j] != decode) n++;
        if (n != codePages[cpu][cid][page]) {
          YuiMsg("[verif] page de code fausse : cpu %d zone %d page %d compte %d réel %d\n", cpu, cid, page, codePages[cpu][cid][page], n);
          abort();
        }
      }
}
#endif

static void notify(u32 start, u32 length) {
  u32 i = 0;
  int hit = 0;
  tm_notify_calls++;
#ifdef SH2_CODE_PAGE_CHECK
  if ((tm_notify_calls & 0xFFFFFF) == 0) checkCodePages();
#endif
  while (i < length) {
    const u32 a = start + i;
    const int cid = cacheId[(a >> 20) & 0xFFF];
    const u32 idx = (a >> 1) & cacheMask[cid];
    const u32 page = idx >> CODE_PAGE_SHIFT;
    if ((codePages[0][cid][page] | codePages[1][cid][page]) == 0) {
      // rien de décodé dans cette page : on passe à la page suivante
      i += (CODE_PAGE_ENTRIES - (idx & (CODE_PAGE_ENTRIES - 1))) << 1;
      continue;
    }
    hit = 1;
    for (int cpu = 0; cpu < 2; cpu++) {
      opcode_func *p = &cacheCode[cpu][cid][idx];
      if ((*p != outOfInt) && (*p != decode)) {
        *p = decode;
        codePages[cpu][cid][page]--;
        opClear(cpu, cid, idx);
        tm_notify_reset++;
      }
    }
    i += 2;
  }
  tm_notify_pages += hit;
}

/* Une écriture en mémoire invalide le code décodé des deux processeurs. Les adresses avec
   et sans cache (0x0 et 0x2 en tête) désignent les mêmes entrées : un seul passage.
   `context` ne sert pas : l'appelant (SH2WriteNotify) n'appelle qu'une fois. */
void SH2KronosWriteNotify(SH2_struct *context, u32 start, u32 length){
  int id = start>>29;
  if((id == 0x0) || (id == 0x1)) {
    //in case of standard access
    notify(start & 0x1FFFFFFF, length);
  }
  else {
    if (id == 0x6) {
      //Data Array access
      notify(start, length);
    }
  }
//Need to add verification of cacheId in case non cacheable area is updated
//Maybe need to fix accessing equivalent non cacheable area in any case
}

//////////////////////////////////////////////////////////////////////////////
SH2Interface_struct SH2KronosInterpreter = {
   SH2CORE_KRONOS_INTERPRETER,
   "SH2 Performance",

   SH2KronosInterpreterInit,
   SH2KronosInterpreterDeInit,
   SH2KronosInterpreterReset,
   SH2KronosInterpreterExec,
   SH2KronosInterpreterExecSave,
   SH2KronosInterpreterTestExec,

   SH2KronosInterpreterGetRegisters,
   SH2KronosInterpreterGetGPR,
   SH2KronosInterpreterGetSR,
   SH2KronosInterpreterGetGBR,
   SH2KronosInterpreterGetVBR,
   SH2KronosInterpreterGetMACH,
   SH2KronosInterpreterGetMACL,
   SH2KronosInterpreterGetPR,
   SH2KronosInterpreterGetPC,

   SH2KronosInterpreterSetRegisters,
   SH2KronosInterpreterSetGPR,
   SH2KronosInterpreterSetSR,
   SH2KronosInterpreterSetGBR,
   SH2KronosInterpreterSetVBR,
   SH2KronosInterpreterSetMACH,
   SH2KronosInterpreterSetMACL,
   SH2KronosInterpreterSetPR,
   SH2KronosInterpreterSetPC,
   SH2KronosIOnFrame,

   SH2KronosNotifyInterrupt,

   SH2KronosWriteNotify,
   SH2KronosInterpreterAddCycles,
   SH2KronosUpdateInterruptReturnHandling
};

//////////////////////////////////////////////////////////////////////////////
SH2Interface_struct SH2KronosDebugInterpreter = {
   SH2CORE_KRONOS_DEBUG_INTERPRETER,
   "SH2 Debug",

   SH2KronosInterpreterDebugInit,
   SH2KronosInterpreterDeInit,
   SH2KronosInterpreterReset,
   SH2KronosDebugInterpreterExec,
   SH2KronosDebugInterpreterExecSave,
   SH2KronosInterpreterTestExec,

   SH2KronosInterpreterGetRegisters,
   SH2KronosInterpreterGetGPR,
   SH2KronosInterpreterGetSR,
   SH2KronosInterpreterGetGBR,
   SH2KronosInterpreterGetVBR,
   SH2KronosInterpreterGetMACH,
   SH2KronosInterpreterGetMACL,
   SH2KronosInterpreterGetPR,
   SH2KronosInterpreterGetPC,

   SH2KronosInterpreterSetRegisters,
   SH2KronosInterpreterSetGPR,
   SH2KronosInterpreterSetSR,
   SH2KronosInterpreterSetGBR,
   SH2KronosInterpreterSetVBR,
   SH2KronosInterpreterSetMACH,
   SH2KronosInterpreterSetMACL,
   SH2KronosInterpreterSetPR,
   SH2KronosInterpreterSetPC,
   SH2KronosIOnFrame,

   SH2KronosNotifyInterrupt,

   SH2KronosWriteNotify,
   SH2KronosInterpreterAddCycles,
   SH2KronosUpdateInterruptDebugReturnHandling
};
