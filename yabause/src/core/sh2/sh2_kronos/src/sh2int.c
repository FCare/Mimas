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

#include "savestate.h"
#include "sh2core.h"
#include "debug.h"
#include "error.h"
#include "memory.h"
#include "yabause.h"
#include "sh2int_kronos.h"
#include "sh2dyn.h"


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
u8 sh2FetchQ[0x1000];
void (*SH2CacheStateHook)(SH2_struct *context) = NULL;   // appelé quand le bit CE d'un SH-2 change (sh2core.c)
u8 cacheId[0x1000];
//static opcode_func kropcodes[0x10000];

//////////////////////////////////////////////////////////////////////////////

static u16 FASTCALL FetchBios(SH2_struct *context, u32 addr)
{
   return SH2MappedMemoryFetchWord(context,addr);
}

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

const int cacheMask[9] = {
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

const int cacheSize[9] = {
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

opcode_func* cacheCode[2][9] = {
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

// Pages of the decoded code table covered by compiled blocks of the dynarec (sh2dyn.c).
u16 *sh2dynPageUse[2][9];

/* Pages de code décodé : pour chaque processeur et chaque zone, le nombre d'entrées de
   cacheCode différentes de `decode` dans chaque page de CODE_PAGE_ENTRIES entrées (4 Ko
   d'adresses). Une écriture dans une page dont le compte est nul n'a rien à invalider :
   c'est le cas courant (données, piles, tampons). Toute écriture dans cacheCode passe par
   cacheSet pour tenir ce compte. */
#define CODE_PAGE_SHIFT 11
#define CODE_PAGE_ENTRIES (1 << CODE_PAGE_SHIFT)
static u16 codePages[2][9][0x200000 >> CODE_PAGE_SHIFT];

static INLINE void cacheSet(int cpu, int cid, u32 idx, opcode_func f);
/* For the dynarec: pages of the high work RAM (zone 6) where one of the processors has
   decoded code. Its generated code writes to the other pages without calling notify. */
#define CODE_PAGE_HW(cid, page) do { if ((cid) == 6) SH2DynMem.hwCode[page] = (u8)((codePages[0][6][page] | codePages[1][6][page]) != 0); } while (0)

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
    if (f != decode) { codePages[cpu][cid][idx >> CODE_PAGE_SHIFT]++; CODE_PAGE_HW(cid, idx >> CODE_PAGE_SHIFT); }
  } else if (f == decode) {
    codePages[cpu][cid][idx >> CODE_PAGE_SHIFT]--; CODE_PAGE_HW(cid, idx >> CODE_PAGE_SHIFT);
  }
  if (*p != f) {
    const opcode_func old = *p;
    *p = f;
    // the dynarec keeps its compiled blocks consistent with the table
    if ((sh2dynPageUse[cpu][cid] != NULL) && (sh2dynPageUse[cpu][cid][idx >> SH2DYN_PAGE_SHIFT] != 0))
      SH2DynCacheWrite(cpu, cid, idx, old, f);
  }
}
void SH2KronosCacheSet(int cpu, int zone, u32 idx, opcode_func f) { cacheSet(cpu, zone, idx, f); }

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
  cacheSet(context->isslave, cacheId[id], (context->regs.PC >> 1) & cacheMask[cacheId[id]], opcodeTable[opcode]);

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
  cacheSet(context->isslave, cacheId[id], (context->regs.PC >> 1) & cacheMask[cacheId[id]], opcodeTable[opcode]);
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
  cacheSet(context->isslave, cacheId[id], (context->regs.PC >> 1) & cacheMask[cacheId[id]], opcodeTable[opcode]);
  if (context->regs.PC != oldPC) {
    //There was an interrupt to execute
    //Update the command to execute
    id = (context->regs.PC >> 20) & 0xFFF;
    opcode = krfetchlist[id](context, context->regs.PC);
    cacheSet(context->isslave, cacheId[id], (context->regs.PC >> 1) & cacheMask[cacheId[id]], opcodeTable[opcode]);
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

// A hook is a table entry that is neither "not decoded yet" nor an instruction handler.
int SH2KronosIsHook(opcode_func f)
{
  int i;
  if ((f == decodeInt) || (f == outOfInt) || (f == BUPDetectInit) || (f == BUPInstallHooks)) return 1;
  for (i = 0; i < 10; i++) if (f == BUPEntries[i]) return 1;
  return 0;
}

FASTCALL void SH2KronosInterpreterExecSave(SH2_struct *context, u32 cycles, sh2regs_struct *oldRegs);
static sh2regs_struct aheadRegs;
static void interpAhead(SH2_struct *context, u32 cycles) { SH2KronosInterpreterExecSave(context, cycles, &aheadRegs); }
int SH2KronosInterpreterInit(void)
{
   SH2AheadExecHook = interpAhead;
   SH2LoadUseInit();

   int i,j;
   SH2SetExecSet(0);
   if ((SH2Core->id == SH2CORE_KRONOS_INTERPRETER) || (SH2Core->id == SH2CORE_KRONOS_DYNAREC)) {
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
   // Comptes par page : aucune entrée décodée, sauf la zone non décodée (toutes ses entrées
   // valent SH2undecoded, qu'une écriture remplace par decode comme avant)
   memset(codePages, 0, sizeof(codePages));
   memset(SH2DynMem.hwCode, 0, sizeof(SH2DynMem.hwCode));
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
            krfetchlist[i] = SH2MappedMemoryFetchWord;
            cacheId[i] = 1;
            break;
          case 0x020: // CS0
            krfetchlist[i] = SH2MappedMemoryFetchWord;
            cacheId[i] = 2;
            break;
          case 0x05a: // SoundRam
            krfetchlist[i] = SH2MappedMemoryFetchWord;
            cacheId[i] = 3;
            break;
          case 0x05c: // Fighting Viper
            krfetchlist[i] = SH2MappedMemoryFetchWord;
            cacheId[i] = 4;
            break;
          case 0x05e: // PGA Tour 97
            krfetchlist[i] = SH2MappedMemoryFetchWord;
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
            krfetchlist[i] = SH2MappedMemoryFetchWord;
            cacheId[i] = 6;
            break;
          default:
            krfetchlist[i] = FetchInvalid;
            cacheId[i] = 8;
            break;
        }
     }
     if ((i>>8) == 0xC) {
       krfetchlist[i] = SH2MappedMemoryFetchWord;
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

/* KRONOS_ITRACE=<fichier> KRONOS_ITRACE_FRAME=<image> : une ligne par instruction exécutée par
   l'interpréteur pendant cette image (temps de l'image, processeur, PC, R0-R15, SR), pour trouver
   la première instruction où deux ordonnancements divergent (mode exact contre référence). */
static FILE *itraceFile; static int itraceOn = -1; static u32 itraceFrame;
static char itraceAhead[1 << 20]; static int itraceAheadLen;
/* KRONOS_DUMP_PC=<adresse> (hexadécimal, interpréteur) : au premier passage du maître sur cette adresse,
   écrit KRONOS_DUMP_FICHIER (défaut kronos-dump.bin) : RAM haute puis RAM basse (1 Mo chacune, octets
   dans l'ordre de la Saturn), puis pour le maître et l'esclave R0-R15, PC, PR, SR, GBR, VBR, MACH, MACL
   (mots de 32 bits gros-boutistes). Sert à rejouer un passage sur le banc à deux SH7604 de MiSTer
   (outils/temps-sh7604/scu/lancer_jeu.sh). Demande KRONOS_ITRACE (par exemple /dev/null) et KRONOS_SH2=interp. */
static void dump_pc(SH2_struct *c) {
  static int etat = -1; static u32 pc;
  if (etat < 0) { const char *e = getenv("KRONOS_DUMP_PC"); etat = e ? 1 : 0; pc = e ? (u32)strtoul(e, NULL, 16) : 0; }
  if (etat != 1 || c->isslave || c->regs.PC != pc) return;
  etat = 2;
  {
    const char *n = getenv("KRONOS_DUMP_FICHIER");
    FILE *f = fopen(n ? n : "kronos-dump.bin", "wb");
    u32 a; int k, i;
    if (!f) return;
    for (a = 0; a < 0x100000; a++) fputc(T2ReadByte(HighWram, a), f);
    for (a = 0; a < 0x100000; a++) fputc(T2ReadByte(LowWram, a), f);
    for (k = 0; k < 2; k++) {
      const SH2_struct *s = k ? SSH2 : MSH2;
      u32 v[23];
      for (i = 0; i < 16; i++) v[i] = s->regs.R[i];
      v[16] = s->regs.PC; v[17] = s->regs.PR; v[18] = s->regs.SR.all; v[19] = s->regs.GBR; v[20] = s->regs.VBR;
      v[21] = s->regs.MACH; v[22] = s->regs.MACL;
      for (i = 0; i < 23; i++) { fputc(v[i] >> 24, f); fputc(v[i] >> 16, f); fputc(v[i] >> 8, f); fputc(v[i], f); }
    }
    fclose(f);
    fprintf(stderr, "[dump] image %u : état écrit au PC %08x\n", yabsys.frame_count, pc);
  }
}

static void itrace(SH2_struct *c) {
  dump_pc(c);
  if (itraceOn < 0) { const char *f = getenv("KRONOS_ITRACE"); itraceOn = f && (itraceFile = fopen(f, "w")); itraceFrame = getenv("KRONOS_ITRACE_FRAME") ? (u32)atoi(getenv("KRONOS_ITRACE_FRAME")) : 0; }
  if (!itraceOn) return;
  /* KRONOS_PC_GUET=a,b,... (hexadécimal) : une ligne « image pc r4 r5 r6 r7 pr r0-r3 » (préfixe E pour l'esclave) à chaque passage du
     maître ou de l'esclave sur ces adresses, toutes images (étude d'un programme) */
  { static int ng = -1; static u32 guet[32];
    if (ng < 0) { const char *e = getenv("KRONOS_PC_GUET"); ng = 0;
      while (e && *e && ng < 32) { guet[ng++] = (u32)strtoul(e, (char **)&e, 16); if (*e == ',') e++; } }
    if (ng > 0) {
      int i;
      for (i = 0; i < ng; i++) if (c->regs.PC == guet[i])
        fprintf(itraceFile, "%s%u %08x %08x %08x %08x %08x pr=%08x r0-r3=%08x %08x %08x %08x\n", c->isslave ? "E " : "", yabsys.frame_count, c->regs.PC, c->regs.R[4], c->regs.R[5], c->regs.R[6], c->regs.R[7], c->regs.PR, c->regs.R[0], c->regs.R[1], c->regs.R[2], c->regs.R[3]);
      return;
    }
  }
  /* KRONOS_ITRACE_COMPLET=<dernière image> : de KRONOS_ITRACE_FRAME à cette image, une ligne par
     instruction du maître avec l'instruction et tous les registres (étude du code d'un programme) */
  { static int complet = -2; static u32 fin;
    if (complet == -2) { const char *e = getenv("KRONOS_ITRACE_COMPLET"); complet = e != NULL; fin = e ? (u32)atoi(e) : 0; }
    if (complet) {
      int i;
      if (c->isslave || yabsys.frame_count < itraceFrame || yabsys.frame_count > fin) return;
      fprintf(itraceFile, "%u %08x %04x", yabsys.frame_count, c->regs.PC, krfetchlist[(c->regs.PC >> 20) & 0x0FFF](c, c->regs.PC));
      for (i = 0; i < 16; i++) fprintf(itraceFile, " %08x", c->regs.R[i]);
      fprintf(itraceFile, " pr=%08x sr=%03x\n", c->regs.PR, c->regs.SR.all);
      return;
    }
  }
  if (yabsys.frame_count != itraceFrame) return;
  { int i; u32 h = 0; for (i = 0; i < 16; i++) h = h * 31 + c->regs.R[i];
    if (c == g_ahead_cpu) {   // avance privée : gardé jusqu'à ce qu'elle soit acquise (ou défaite)
      char line[64]; const int n = snprintf(line, sizeof line, "%u %d %08x %08x %03x %08x\n", c->cycles + (u32)c->frameOff, c->isslave, c->regs.PC, h, c->regs.SR.all, c->regs.R[0]);
      if (itraceAheadLen + n < (int)sizeof itraceAhead) { memcpy(itraceAhead + itraceAheadLen, line, n); itraceAheadLen += n; }
    } else
    fprintf(itraceFile, "%u %d %08x %08x %03x %08x\n", c->cycles + (u32)c->frameOff, c->isslave, c->regs.PC, h, c->regs.SR.all, c->regs.R[0]); }
}
void SH2ItraceAhead(int keep) {   // yabause.c : avance acquise (1) ou défaite (0)
  if (keep && itraceOn > 0 && itraceAheadLen) fwrite(itraceAhead, 1, itraceAheadLen, itraceFile);
  itraceAheadLen = 0;
}
#define ITRACE(c) do { if (itraceOn) itrace(c); } while (0)
/* Interruption devenue présente pendant la tranche du processeur lui-même (fin d'un DMA du SCU
   rattrapée par un de ses accès au bus, écriture d'un registre...) : prise à la frontière
   d'instruction suivante, comme sur la console (manuel SH7604, 5.4 : une interruption est acceptée
   à la fin de l'instruction en cours, sauf après une instruction qui l'interdit), et non au début
   de la tranche suivante, jusqu'à 128 cycles plus tard. Wipeout (portage libyaul) se figeait ainsi :
   la fin du DMA de la liste VDP1 tombait dans une lecture-écriture non protégée de vdp1_sync_interval_set,
   une centaine de cycles après la fin réelle du DMA. En mode exact, SH2ExactBreak a déjà fini la
   fenêtre (test placé après) : rien ne change. */
#define SH2_INTERRUPTION_EN_COURS(c) do { if (UNLIKELY((c)->intPriority != 0) && !(c)->doNotInterrupt) SH2HandleInterrupts(c); } while (0)
FASTCALL void SH2KronosInterpreterExec(SH2_struct *context, u32 cycles)
{
  int units = 0;
  context->target_cycles = context->cycles + cycles;
    SH2HandleInterrupts(context);
  while ((context->cycles < context->target_cycles) || (context->doNotInterrupt != 0)) {
    /* mode exact (yabause.c) : la référence à un cycle finit une tranche après chaque unité
       (instruction et sa case de retard) ; les minuteries lues se ramènent à cet instant
       (SH2TimersCatchUp), et une fenêtre s'arrête quand g_exact_break est posé */
    if (g_exact_mode && !context->doNotInterrupt) {
      if (g_exact_break && units) break;
      context->timersEnd = context->cycles;
      units++;
    }
    SH2_INTERRUPTION_EN_COURS(context);
    context->doNotInterrupt = 0;
    if (UNLIKELY(context->aeVec != 0)) SH2AddressErrorTake(context);   // erreur d'adresse de l'instruction précédente (ou du DMAC)
    //NOTE: it can happen that next cachecode is generating a SH2HandleInterrupts which is normally forbidden when context->doNotInterrupt is not 0
    //Not sure it has a functionnal effect anyway
    // if (context == SSH2) YuiMsg("%x\n", context->regs.PC);
    u32 id = cacheId[(context->regs.PC >> 20) & 0xFFF];
    context->unitStart = context->cycles;
    ITRACE(context);
    SH2InstrFetch(context, context->regs.PC);
    cacheCode[context->isslave][id][(context->regs.PC >> 1) & cacheMask[id]](context);
    if (context->blockingMask & A_BUS_ACCESS) { SH2KronosInterpreterExecSaveRest(context); break; }   // un DMA du SCU vient de démarrer
  }
  context->target_cycles = 0;
}

static void execSaveLoop(SH2_struct *context, sh2regs_struct *oldRegs);
FASTCALL void SH2KronosInterpreterExecSave(SH2_struct *context, u32 cycles, sh2regs_struct *oldRegs)
{
  context->target_cycles = context->cycles + cycles;
  SH2HandleInterrupts(context);
  execSaveLoop(context, oldRegs);
}
static void execSaveLoop(SH2_struct *context, sh2regs_struct *oldRegs)
{
  int units = 0;
  while ((context->cycles < context->target_cycles) || (context->doNotInterrupt != 0)) {
    if (g_exact_mode && !context->doNotInterrupt) {   // voir SH2KronosInterpreterExec
      if (g_exact_break && units) break;
      context->timersEnd = context->cycles;
      units++;
    }
    SH2_INTERRUPTION_EN_COURS(context);
    const u8 dni0 = context->doNotInterrupt;   // avance privée défaite : la chaîne non interruptible reste à finir
    context->doNotInterrupt = 0;
    if (UNLIKELY(context->aeVec != 0)) SH2AddressErrorTake(context);   // voir SH2KronosInterpreterExec
    //NOTE: it can happen that next cachecode is generating a SH2HandleInterrupts which is normally forbidden when context->doNotInterrupt is not 0
    //Not sure it has a functionnal effect anyway
    memcpy(oldRegs, &context->regs, sizeof(sh2regs_struct));
    const u8 ae0 = context->aeVec;   // une instruction défaite (rejouée) n'a pas encore fait son erreur d'adresse
    const u8 busQ0 = context->busQ;
    const u32 busUntil0 = context->busUntil, scuUntil0 = context->scuUntil, multUntil0 = context->multUntil;
    const u32 fetchNext0 = context->fetchNext;   // une instruction rejouée relit comme la première fois (SH2CacheFetch)
    context->instrStart = context->cycles;
    int id = (context->regs.PC >> 20) & 0xFFF;
    // if (context == SSH2) YuiMsg("%x\n", context->regs.PC);
    context->inReplayable = 1;
    context->unitStart = context->cycles;
    ITRACE(context);
    SH2InstrFetch(context, context->regs.PC);
    if(context->isBlocked == 0) { u16 opcode = krfetchlist[id](context, context->regs.PC); opcodeTable[opcode](context); }
    context->inReplayable = 0;
    if(context->isBlocked != 0) {
      memcpy(&context->regs, oldRegs, sizeof(sh2regs_struct));
      context->aeVec = ae0;
      if (g_ahead_stop) {
        /* avance privée (yabause.c) : l'instruction voulait sortir ; elle est défaite et attendra que
           l'autre processeur ait rattrapé son instant */
        context->busQ = busQ0; context->busUntil = busUntil0; context->scuUntil = scuUntil0; context->multUntil = multUntil0;
        context->fetchNext = fetchNext0;
        context->cycles = context->instrStart;
        context->doNotInterrupt = dni0;
        if (dni0) g_ahead_chain = context->timersEnd + (u32)context->frameOff;   // début de la chaîne (yabause.c)
        context->isBlocked = 0;
        context->target_cycles = 0;
        return;
      }
      if (context->dmaStall) {
        /* Attente de la fin d'un DMA du SCU (SH2DmaStall) : l'instruction est reprise de façon que
           son accès au bus tombe à l'instant où le DMA rend le bus ; ce qu'elle avait compté
           avant est refait. */
        context->busQ = busQ0; context->busUntil = busUntil0; context->scuUntil = scuUntil0; context->multUntil = multUntil0;
        context->fetchNext = fetchNext0;
        context->cycles = context->dmaStallTo;
        context->dmaStall = 0;
        SH2UpdateBlockedState(context);
        if (context->isBlocked == 0) continue;   // reprise ici, ou à la tranche suivante si l'instant est passé
        context->cycles = context->target_cycles > context->cycles ? context->target_cycles : context->cycles;
      } else {
        context->cycles = context->target_cycles;
      }
      context->target_cycles = 0;
      return;
    }
  }
  context->target_cycles = 0;
}

/* Fin de la tranche en cours par ExecSave, sans nouvelle prise d'interruption : un DMA du SCU vient
   de démarrer pendant que le SH-2 tournait hors d'ExecSave (dynarec ou interpréteur simple). */
static sh2regs_struct restRegs;
void SH2KronosInterpreterExecSaveRest(SH2_struct *context)
{
  const u32 target = context->target_cycles;
  if ((s32)(target - context->cycles) <= 0) return;
  execSaveLoop(context, &restRegs);
  context->target_cycles = target;
}

FASTCALL void SH2KronosDebugInterpreterExecSave(SH2_struct *context, u32 cycles, sh2regs_struct *oldRegs) {
  context->target_cycles = context->cycles + cycles;

    SH2HandleInterrupts(context);

   while ((context->cycles < context->target_cycles) || (context->doNotInterrupt != 0))
   {
     context->doNotInterrupt = 0;
     if (UNLIKELY(context->aeVec != 0)) SH2AddressErrorTake(context);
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
          context->inReplayable = 1;
          opcodeTable[context->instruction](context);
          context->inReplayable = 0;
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
  if (SH2MappedMemoryFetchWord(context, context->regs.PC) == 0x1B) {
    //SH2 on a sleep command, wake it up
    context->regs.PC+=2;
    /* veille profonde (SBY de SBYCR) : la NMI la quitte avec le FRT remis à zéro et les registres de
       commande du DMAC aussi (manuel SH7604, table 14.3). PROVISOIRE : les autres interruptions la
       quittent aussi ici (sur la console, seules la NMI et les remises à zéro). */
    if ((context->onchip.SBYCR & 0x80) && context->intVector == 0xB) {
      SH2FrtReset(context);
      context->onchip.CHCR0 = 0; context->onchip.CHCR1 = 0; context->onchip.DMAOR = 0;
    }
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

/* Une écriture en mémoire ne change pas ce qu'un processeur exécute depuis son cache : pour un
   processeur au cache émulé allumé dont le cache contient la ligne écrite, le code décodé est
   gardé, sauf si c'est lui qui a écrit par la zone cachée (sa ligne a alors été mise à jour,
   8.4.2). Une écriture par la zone sans cache ne met pas la ligne à jour (8.4.3). */
static int keepCached[2];
static INLINE int keepLine(int cpu, u32 a) {
  return keepCached[cpu] && SH2CacheHasLine(cpu ? SSH2 : MSH2, a);
}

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
      if ((*p != outOfInt) && (*p != decode) && !keepLine(cpu, a)) {
        const opcode_func old = *p;
        *p = decode;
        codePages[cpu][cid][page]--;
        CODE_PAGE_HW(cid, page);
        tm_notify_reset++;
        if ((sh2dynPageUse[cpu][cid] != NULL) && (sh2dynPageUse[cpu][cid][idx >> SH2DYN_PAGE_SHIFT] != 0))
          SH2DynCacheWrite(cpu, cid, idx, old, decode);
      }
    }
    i += 2;
  }
  tm_notify_pages += hit;
}

/* Une écriture en mémoire invalide le code décodé des deux processeurs. Les adresses avec
   et sans cache (0x0 et 0x2 en tête) désignent les mêmes entrées : un seul passage.
   `context` ne sert pas : l'appelant (SH2WriteNotify) n'appelle qu'une fois. */
/* Une ligne entre dans le cache de ce processeur ou en sort (sh2core.c) : ce qui a été décodé
   pour ses 16 octets est oublié. */
void SH2KronosCodeLineChanged(SH2_struct *context, u32 addr) {
  const int cpu = context->isslave;
  int k;
  for (k = 0; k < 16; k += 2) {
    const u32 a = (addr & ~0xFu) + (u32)k;
    const int cid = cacheId[(a >> 20) & 0xFFF];
    const u32 idx = (a >> 1) & cacheMask[cid];
    const opcode_func f = cacheCode[cpu][cid][idx];
    if (cid != 8 && f != decode && !SH2KronosIsHook(f)) cacheSet(cpu, cid, idx, decode);
  }
}

/* Sauvegarde d'état (sh2core.c, SH2StateSync) : les crochets posés dans la table de code
   décodé font partie de l'état de la machine (retour d'interruption, interruption notifiée
   qui attend la prochaine instruction, fonctions de sauvegarde du BIOS détournées). Ils sont
   écrits comme une liste (zone, indice, genre). Le reste de la table se déduit de la mémoire :
   au chargement tout est remis à « pas encore décodé », puis les crochets sont reposés.
   Zone 8 (adresses sans mémoire) : non écrite. Une écriture y fait passer l'entrée de
   SH2undecoded à decode, ce qui ne compte que pour un processeur qui exécuterait du code
   hors de toute mémoire ; au chargement elle revient à SH2undecoded. */
static opcode_func hookOfKind(u32 kind) {
  if (kind == 0) return decode;
  if (kind == 1) return decodeInt;
  if (kind == 2) return outOfInt;
  if (kind == 3) return BUPDetectInit;
  if (kind == 4) return BUPInstallHooks;
  if (kind >= 5 && kind < 15) return BUPEntries[kind - 5];
  return NULL;
}
static int kindOfHook(opcode_func f) {
  int i;
  if (f == decodeInt) return 1;
  if (f == outOfInt) return 2;
  if (f == BUPDetectInit) return 3;
  if (f == BUPInstallHooks) return 4;
  for (i = 0; i < 10; i++) if (f == BUPEntries[i]) return 5 + i;
  return -1;
}
static INLINE u32 zonePages(int cid) { const u32 n = (u32)cacheSize[cid] >> CODE_PAGE_SHIFT; return n ? n : 1; }

void SH2KronosStateHooks(SH2_struct *context, StateIO *io) {
  const int cpu = context->isslave;
  u32 count = 0, n = 0;
  int cid, pass;
  if (io->loading) {
    // tout oublier, pour ce processeur
    for (cid = 0; cid < 9; cid++) {
      const opcode_func blank = (cid == 8) ? SH2undecoded : decode;
      u32 page, j;
      for (page = 0; page < zonePages(cid); page++) {
        if (cid != 8 && codePages[cpu][cid][page] == 0) continue;
        for (j = 0; j < CODE_PAGE_ENTRIES; j++) {
          const u32 idx = (page << CODE_PAGE_SHIFT) + j;
          if (idx >= (u32)cacheSize[cid]) break;
          if (cacheCode[cpu][cid][idx] != blank) cacheSet(cpu, cid, idx, blank);
        }
      }
    }
    ST32(io, count);
    for (n = 0; n < count && !io->error; n++) {
      u32 zone = 0, idx = 0, kind = 0;
      opcode_func f;
      ST8(io, zone); ST32(io, idx); ST8(io, kind);
      f = hookOfKind(kind);
      if (zone < 8 && kind != 0 && idx < (u32)cacheSize[zone] && f != NULL) cacheSet(cpu, (int)zone, idx, f);
      else io->error = 1;
    }
    return;
  }
  // écriture : première passe pour compter, seconde pour écrire
  for (pass = 0; pass < 2; pass++) {
    if (pass == 1) ST32(io, count);
    for (cid = 0; cid < 8; cid++) {
      u32 page, j;
      for (page = 0; page < zonePages(cid); page++) {
        if (codePages[cpu][cid][page] == 0) continue;
        for (j = 0; j < CODE_PAGE_ENTRIES; j++) {
          const u32 idx = (page << CODE_PAGE_SHIFT) + j;
          opcode_func f;
          int kind;
          if (idx >= (u32)cacheSize[cid]) break;
          f = cacheCode[cpu][cid][idx];
          kind = (f != decode) ? kindOfHook(f) : -1;
          if (kind < 0) continue;
          if (pass == 0) count++;
          else { u32 zone = (u32)cid, at = idx, k = (u32)kind; ST8(io, zone); ST32(io, at); ST8(io, k); }
        }
      }
    }
  }
}

void SH2KronosWriteNotify(SH2_struct *context, u32 start, u32 length){
  int id = start>>29;
  if((id == 0x0) || (id == 0x1)) {
    //in case of standard access
    // context : le processeur qui écrit (NULL pour un DMA)
    keepCached[0] = MSH2 && MSH2->cacheOn && !((context == MSH2) && (id == 0));
    keepCached[1] = SSH2 && SSH2->cacheOn && !((context == SSH2) && (id == 0));
    /* Les lignes gardées peuvent maintenant différer de la mémoire : notées (cacheKept), pour
       que leur code décodé soit oublié quand elles quitteront le cache (sh2core.c). Toutes
       les lignes touchées, décodées ou non : un décodage ultérieur lira la ligne en cache. */
    {
      const u32 a0 = start & 0x1FFFFFF0u, a1 = (start & 0x1FFFFFFFu) + length;
      u32 a;
      for (a = a0; a < a1; a += 16) {
        if (keepCached[0]) SH2CacheKeepLine(MSH2, a);
        if (keepCached[1]) SH2CacheKeepLine(SSH2, a);
      }
    }
    notify(start & 0x1FFFFFFF, length);
    keepCached[0] = keepCached[1] = 0;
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
// Same core with compiled blocks (sh2dyn.c); everything but Init, DeInit and Exec is the interpreter.
extern int SH2KronosDynarecInit(void);
extern void SH2KronosDynarecDeInit(void);
extern FASTCALL void SH2KronosDynarecExec(SH2_struct *context, u32 cycles);

SH2Interface_struct SH2KronosDynarec = {
   SH2CORE_KRONOS_DYNAREC,
   "SH2 Dynarec",

   SH2KronosDynarecInit,
   SH2KronosDynarecDeInit,
   SH2KronosInterpreterReset,
   SH2KronosDynarecExec,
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
