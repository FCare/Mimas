/*  Copyright 2005 Guillaume Duhamel
    Copyright 2005-2006 Theo Berkau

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

/*! \file memory.c
    \brief Memory access functions.
*/

#ifdef PSP  // see FIXME in T1MemoryInit()
# include <stdint.h>
#endif
#include <stdio.h>
#include <stdlib.h>

#include "memory.h"
#include "sh2dyn.h"
#include "cs0.h"
#include "cs1.h"
#include "cs2.h"
#include "debug.h"
#include "error.h"
#include "sh2core.h"
#include "scsp.h"
#include "scu.h"
#include "smpc.h"
#include "vdp1.h"
#include "vdp2.h"
#include "yabause.h"
#include "yui.h"
#include "bios.h"
#include "peripheral.h"
#include "savestate.h"


//////////////////////////////////////////////////////////////////////////////

u8** MemoryBuffer[0x1000];

writebytefunc WriteByteList[0x1000];
writewordfunc WriteWordList[0x1000];
writelongfunc WriteLongList[0x1000];

readbytefunc ReadByteList[0x1000];
readwordfunc ReadWordList[0x1000];
readlongfunc ReadLongList[0x1000];

readbytefunc CacheReadByteList[0x1000];
readwordfunc CacheReadWordList[0x1000];
readlongfunc CacheReadLongList[0x1000];
writebytefunc CacheWriteByteList[0x1000];
writewordfunc CacheWriteWordList[0x1000];
writelongfunc CacheWriteLongList[0x1000];

#define EXTENDED_BACKUP_SIZE 0x00800000
#define EXTENDED_BACKUP_ADDR 0x08000000

u32 backup_file_addr = EXTENDED_BACKUP_ADDR;
u32 backup_file_size = EXTENDED_BACKUP_SIZE;
static const char *bupfilename = NULL;

u8 *HighWram;
u8 *LowWram;
u8 *BiosRom;
u8 *BupRam;

u8* VoidMem = NULL;

/* This flag is set to 1 on every write to backup RAM.  Ports can freely
 * check or clear this flag to determine when backup RAM has been written,
 * e.g. for implementing autosave of backup RAM. */
u8 BupRamWritten;


//////////////////////////////////////////////////////////////////////////////

u8 * T1MemoryInit(u32 size)
{
#ifdef PSP  // FIXME: could be ported to all arches, but requires stdint.h
            //        for uintptr_t
   u8 * base;
   u8 * mem;

   if ((base = calloc((size * sizeof(u8)) + sizeof(u8 *) + 64, 1)) == NULL)
      return NULL;

   mem = base + sizeof(u8 *);
   mem = mem + (64 - ((uintptr_t) mem & 63));
   *(u8 **)(mem - sizeof(u8 *)) = base; // Save base pointer below memory block

   return mem;
#else
   return (u8*)calloc(size, sizeof(u8));
#endif
}

//////////////////////////////////////////////////////////////////////////////

void T1MemoryDeInit(u8 * mem)
{
#ifdef PSP
   if (mem)
      free(*(u8 **)(mem - sizeof(u8 *)));
#else
   free(mem);
#endif
}

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

static u8 FASTCALL UnhandledMemoryReadByte(SH2_struct *context, UNUSED u8* memory, USED_IF_DEBUG u32 addr)
{
   LOG("Unhandled byte read %08X\n", (unsigned int)addr);
   return 0;
}

//////////////////////////////////////////////////////////////////////////////

static u16 FASTCALL UnhandledMemoryReadWord(SH2_struct *context, UNUSED u8* memory, USED_IF_DEBUG u32 addr)
{
   LOG("Unhandled word read %08X\n", (unsigned int)addr);
   return 0;
}

//////////////////////////////////////////////////////////////////////////////

static u32 FASTCALL UnhandledMemoryReadLong(SH2_struct *context, UNUSED u8* memory, USED_IF_DEBUG u32 addr)
{
   LOG("Unhandled long read %08X\n", (unsigned int)addr);
   return 0;
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL UnhandledMemoryWriteByte(SH2_struct *context, UNUSED u8* memory, USED_IF_DEBUG u32 addr, UNUSED u8 val)
{
   LOG("Unhandled byte write %08X\n", (unsigned int)addr);
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL UnhandledMemoryWriteWord(SH2_struct *context, UNUSED u8* memory, USED_IF_DEBUG u32 addr, UNUSED u16 val)
{
   LOG("Unhandled word write %08X\n", (unsigned int)addr);
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL UnhandledMemoryWriteLong(SH2_struct *context, UNUSED u8* memory, USED_IF_DEBUG u32 addr, UNUSED u32 val)
{
   LOG("Unhandled long write %08X\n", (unsigned int)addr);
}

//////////////////////////////////////////////////////////////////////////////

static u32 lastHWRamBankCol = 0;

/* Accès directs du dynarec à la RAM haute : voir SH2DynMemRefresh. Pour une écriture, il faut
   en plus que la page ne contienne pas de code décodé (SH2DynMem.hwCode). */
static int hwDirect = 0;
#define HW_BANK_SET(rowBank) do { lastHWRamBankCol = (rowBank); } while (0)
void SH2DynMemRefresh(void);

static u8 FASTCALL HighWramMemoryReadByte(SH2_struct *context, u8* mem, u32 addr)
{
  int rowBank = ((addr>>10)&0x3FF);
  if (rowBank != lastHWRamBankCol) {
   HW_BANK_SET(rowBank);
  }
  return T2ReadByte(mem, addr & 0xFFFFF);
}

//////////////////////////////////////////////////////////////////////////////

static u16 FASTCALL HighWramMemoryReadWord(SH2_struct *context, u8* mem, u32 addr)
{
    int rowBank = ((addr>>10)&0x3FF);
    if (rowBank != lastHWRamBankCol) {
     HW_BANK_SET(rowBank);
    }
   return T2ReadWord(mem, addr & 0xFFFFF);
}

//////////////////////////////////////////////////////////////////////////////

static u32 FASTCALL HighWramMemoryReadLong(SH2_struct *context, u8* mem, u32 addr)
{
  int rowBank = ((addr>>10)&0x3FF);
  if (rowBank != lastHWRamBankCol) {
   HW_BANK_SET(rowBank);
  }
   return T2ReadLong(mem, addr & 0xFFFFF);
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL HighWramMemoryWriteByte(SH2_struct *context, u8* mem, u32 addr, u8 val)
{
  int rowBank = ((addr>>10)&0x3FF);
  if (rowBank != lastHWRamBankCol) {
   HW_BANK_SET(rowBank);
  }
   T2WriteByte(mem, addr & 0xFFFFF, val);
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL HighWramMemoryWriteWord(SH2_struct *context, u8* mem, u32 addr, u16 val)
{
  int rowBank = ((addr>>10)&0x3FF);
  if (rowBank != lastHWRamBankCol) {
   HW_BANK_SET(rowBank);
  }
   T2WriteWord(mem, addr & 0xFFFFF, val);
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL HighWramMemoryWriteLong(SH2_struct *context, u8* mem, u32 addr, u32 val)
{
  int rowBank = ((addr>>10)&0x3FF);
  if (rowBank != lastHWRamBankCol) {
   HW_BANK_SET(rowBank);
  }
   T2WriteLong(mem, addr & 0xFFFFF, val);
}

//////////////////////////////////////////////////////////////////////////////

static u32 lastLWRamBankCol = 0;

static u8 FASTCALL LowWramMemoryReadByte(SH2_struct *context, UNUSED u8* memory, u32 addr)
{
    int rowBank = ((addr>>11)&0x1FF);
    if (rowBank != lastLWRamBankCol) {
     lastLWRamBankCol = rowBank;
    }
   return T2ReadByte(memory, addr & 0xFFFFF);
}

//////////////////////////////////////////////////////////////////////////////

static u16 FASTCALL LowWramMemoryReadWord(SH2_struct *context, UNUSED u8* memory, u32 addr)
{
  int rowBank = ((addr>>11)&0x1FF);
  if (rowBank != lastLWRamBankCol) {
   lastLWRamBankCol = rowBank;
  }
   return T2ReadWord(memory, addr & 0xFFFFF);
}

//////////////////////////////////////////////////////////////////////////////

static u32 FASTCALL LowWramMemoryReadLong(SH2_struct *context, UNUSED u8* memory, u32 addr)
{
  int rowBank = ((addr>>11)&0x1FF);
  if (rowBank != lastLWRamBankCol) {
   lastLWRamBankCol = rowBank;
  }
   return T2ReadLong(memory, addr & 0xFFFFF);
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL LowWramMemoryWriteByte(SH2_struct *context, UNUSED u8* memory, u32 addr, u8 val)
{
  int rowBank = ((addr>>11)&0x1FF);
  if (rowBank != lastLWRamBankCol) {
   lastLWRamBankCol = rowBank;
  }
   T2WriteByte(memory, addr & 0xFFFFF, val);
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL LowWramMemoryWriteWord(SH2_struct *context, UNUSED u8* memory, u32 addr, u16 val)
{
  int rowBank = ((addr>>11)&0x1FF);
  if (rowBank != lastLWRamBankCol) {
   lastLWRamBankCol = rowBank;
  }
   T2WriteWord(memory, addr & 0xFFFFF, val);
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL LowWramMemoryWriteLong(SH2_struct *context, UNUSED u8* memory, u32 addr, u32 val)
{
  int rowBank = ((addr>>11)&0x1FF);
  if (rowBank != lastLWRamBankCol) {
   lastLWRamBankCol = rowBank;
  }
   T2WriteLong(memory, addr & 0xFFFFF, val);
}

//////////////////////////////////////////////////////////////////////////////

static u8 FASTCALL BiosRomMemoryReadByte(SH2_struct *context, UNUSED u8* memory,  u32 addr)
{
   return T2ReadByte(memory, addr & 0x7FFFF);
}

//////////////////////////////////////////////////////////////////////////////

static u16 FASTCALL BiosRomMemoryReadWord(SH2_struct *context, u8* memory, u32 addr)
{
   return T2ReadWord(memory, addr & 0x7FFFF);
}

//////////////////////////////////////////////////////////////////////////////

static u32 FASTCALL BiosRomMemoryReadLong(SH2_struct *context, u8* memory, u32 addr)
{
   return T2ReadLong(memory, addr & 0x7FFFF);
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL BiosRomMemoryWriteByte(SH2_struct *context, UNUSED u8* memory,UNUSED u32 addr, UNUSED u8 val)
{
   // read-only
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL BiosRomMemoryWriteWord(SH2_struct *context, UNUSED u8* memory,UNUSED u32 addr, UNUSED u16 val)
{
   // read-only
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL BiosRomMemoryWriteLong(SH2_struct *context, UNUSED u8* memory,UNUSED u32 addr, UNUSED u32 val)
{
   // read-only
}

//////////////////////////////////////////////////////////////////////////////

static u8 FASTCALL BupRamMemoryReadByte(SH2_struct *context, UNUSED u8* memory, u32 addr)
{
  addr = addr & ((backup_file_size<<1) - 1);
  if (addr & 0x1) {
    return T1ReadByte(memory, addr>>1);
  }
  return 0xFF;
}

//////////////////////////////////////////////////////////////////////////////

/* Mémoire sauvegardée : un octet par mot de 16 bits, dans l'octet bas ; l'octet haut se relit FFH, une
   écriture de mot range son octet bas, un accès de 32 bits passe en deux mots (Mednafen, ss.cpp ; le
   cœur MiSTer range aussi la donnée dans l'octet bas ; banc matériel, rom/sauvegarde.c). Avant : le mot
   relu portait l'octet en haut, l'écriture de mot rangeait l'octet haut, et la lecture de 32 bits
   rendait 0 ou 1 (« || »). */
static u16 FASTCALL BupRamMemoryReadWord(SH2_struct *context, UNUSED u8* memory, USED_IF_DEBUG u32 addr)
{
   return (u16)(0xFF00 | BupRamMemoryReadByte(context, memory, addr | 0x1));
}

//////////////////////////////////////////////////////////////////////////////

static u32 FASTCALL BupRamMemoryReadLong(SH2_struct *context, UNUSED u8* memory, USED_IF_DEBUG u32 addr)
{
   return ((u32)BupRamMemoryReadWord(context, memory, addr) << 16) | BupRamMemoryReadWord(context, memory, addr + 2);
}

//////////////////////////////////////////////////////////////////////////////
static void FASTCALL BupRamMemoryWriteByte(SH2_struct *context, UNUSED u8* memory, u32 addr, u8 val)
{
  addr = addr & ((backup_file_size<<1) - 1);
  if (addr & 0x1) {
    T1WriteByte(memory, addr>>1, val);
  }
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL BupRamMemoryWriteWord(SH2_struct *context, UNUSED u8* memory, USED_IF_DEBUG u32 addr, UNUSED u16 val)
{
   BupRamMemoryWriteByte(context, memory, addr | 0x1, val & 0xFF);   // octet bas du mot (voir plus haut)
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL BupRamMemoryWriteLong(SH2_struct *context, UNUSED u8* memory, USED_IF_DEBUG u32 addr, UNUSED u32 val)
{
   BupRamMemoryWriteByte(context, memory, addr | 0x1, (val>>16) & 0xFF);   // mot haut à l'adresse
   BupRamMemoryWriteByte(context, memory, addr | 0x3, val & 0xFF);         // mot bas à l'adresse + 2
}

//////////////////////////////////////////////////////////////////////////////

static u8 FASTCALL HighWramMemoryReadByte(SH2_struct *context, u8* mem, u32 addr);
static u16 FASTCALL HighWramMemoryReadWord(SH2_struct *context, u8* mem, u32 addr);
static u32 FASTCALL HighWramMemoryReadLong(SH2_struct *context, u8* mem, u32 addr);
static void FASTCALL HighWramMemoryWriteByte(SH2_struct *context, u8* mem, u32 addr, u8 val);
static void FASTCALL HighWramMemoryWriteWord(SH2_struct *context, u8* mem, u32 addr, u16 val);
static void FASTCALL HighWramMemoryWriteLong(SH2_struct *context, u8* mem, u32 addr, u32 val);
void SH2DynMemRefresh(void)
{
   int i;
   hwDirect = 1;
   for (i = 0x600; i < 0x610; i++)
      if ((CacheReadByteList[i] != HighWramMemoryReadByte) || (CacheReadWordList[i] != HighWramMemoryReadWord) ||
          (CacheReadLongList[i] != HighWramMemoryReadLong) || (CacheWriteByteList[i] != HighWramMemoryWriteByte) ||
          (CacheWriteWordList[i] != HighWramMemoryWriteWord) || (CacheWriteLongList[i] != HighWramMemoryWriteLong) ||
          (MemoryBuffer[i] != &HighWram)) hwDirect = 0;
   SH2DynMem.hwBase = HighWram;
   /* Accès directs du dynarec à la RAM haute (zone cachée 0x06000000-0x07FFFFFF : adresse >> 25
      vaut 3), quand les gestionnaires sont ceux d'origine. Le code produit compte le même coût
      qu'ici (succès de cache sans émulation, écriture qui occupe le bus) et ne s'en sert que
      cache émulé éteint et bus déjà marqué occupé. */
   SH2DynMem.hwKey = (hwDirect && (HighWram != NULL)) ? 3u : 0xFFFFFFFFu;
   /* bus partagé (g_bus_arb, mode exact) : chaque accès doit passer par SH2BusRead/Write */
   if (g_bus_arb) SH2DynMem.hwKey = 0xFFFFFFFFu;
}

static void FillMemoryArea(unsigned short start, unsigned short end,
                           readbytefunc r8func, readwordfunc r16func,
                           readlongfunc r32func, writebytefunc w8func,
                           writewordfunc w16func, writelongfunc w32func, u8** memory)
{
   int i;

   for (i=start; i < (end+1); i++)
   {
      MemoryBuffer[i] = memory;
      ReadByteList[i] = r8func;
      ReadWordList[i] = r16func;
      ReadLongList[i] = r32func;
      WriteByteList[i] = w8func;
      WriteWordList[i] = w16func;
      WriteLongList[i] = w32func;

      CacheReadByteList[i] = r8func;
      CacheReadWordList[i] = r16func;
      CacheReadLongList[i] = r32func;
      CacheWriteByteList[i] = w8func;
      CacheWriteWordList[i] = w16func;
      CacheWriteLongList[i] = w32func;
   }
   SH2DynMemRefresh();
}

//////////////////////////////////////////////////////////////////////////////

/* Zones de la partition 000 dont les accès passent par le cache du SH-2 quand il est allumé
   (index : bits 27 à 16 de l'adresse). Toute la partition, comme le dit le manuel (8.3). */
static u8 sh2CachedArea[0x1000];
/* Écriture d'un SH-2 en RAM de travail par la zone sans cache (0x2...) : c'est ainsi que les
   deux SH-2 se parlent (leurs caches ne se voient pas). sh2RunSpan resserre l'entrelacement
   quand il en voit une (ORDONNANCEUR.md, « Mass Destruction »). */
int g_sh2_signal = 0;
u8 g_ahead_nodata = 0;   // étude : MIMAS_AHEAD_NODATA=1, aucune lecture de donnée pendant l'avance (yabause.c)
u8 sh2MemKind[0x1000];   // genre de mémoire pour les temps d'accès (sh2core.h)
extern u8 sh2FetchQ[0x1000];

void MappedMemoryInit()
{
   { int a; memset(sh2CachedArea, 0, sizeof(sh2CachedArea));
     for (a = 0; a < 0x1000; a++) sh2CachedArea[a] = 1;   // toute la partition 000 (8.3)
     /* temps d'accès (sh2core.c) et coût d'une lecture d'instruction cache éteint, en quarts
        de cycle (sh2int.c) : CACHE_SH2.md. Les autres zones (code hors du BIOS et des RAM de
        travail, que les jeux n'exécutent pas) ne coûtent rien de plus : À FAIRE si un jeu le fait. */
     memset(sh2MemKind, 0, sizeof(sh2MemKind)); memset(sh2FetchQ, 0, 0x1000);
     for (a = 0x00; a < 0x10; a++) { sh2MemKind[a] = 1; sh2FetchQ[a] = 38; }   // BIOS : mesuré avec l'attente de DCC.sv
     /* RAM basse : mesuré (outils/temps-sh7604, prog.S, troisième tour : code recopié en RAM basse,
        cache éteint, attente de DCC.sv) : 16 NOP en 151 cycles, soit 8,44 cycles de lecture par
        instruction (BIOS 10,56 - 1, RAM haute 5,375 - 1, ce que donnent 38 et 17) */
     for (a = 0x20; a < 0x30; a++) { sh2MemKind[a] = 2; sh2FetchQ[a] = 34; }
     for (a = 0x600; a < 0x800; a++) { sh2MemKind[a] = 3; sh2FetchQ[a] = 17; }
     /* derrière le SCU (outils/temps-sh7604/scu) */
     for (a = 0x200; a < 0x400; a++) sh2MemKind[a] = 7;   // bus A, CS0 (cartouche)
     for (a = 0x400; a < 0x580; a++) sh2MemKind[a] = 11;  // bus A, CS1 et zone vide
     for (a = 0x580; a < 0x590; a++) sh2MemKind[a] = 5;   // bus A, CS2 : bloc CD
     sh2MemKind[0x581] = 6;                               // port de données du bloc CD
     for (a = 0x5A0; a < 0x5C0; a++) sh2MemKind[a] = 10;  // SCSP
     for (a = 0x5C0; a < 0x5D8; a++) sh2MemKind[a] = 8;   // VDP1
     for (a = 0x5E0; a < 0x5FC; a++) sh2MemKind[a] = 9;   // VDP2
     sh2MemKind[0x5FE] = 4; }                             // registres du SCU
   // Initialize everyting to unhandled to begin with
   FillMemoryArea(0x000, 0xFFF, &UnhandledMemoryReadByte,
                                &UnhandledMemoryReadWord,
                                &UnhandledMemoryReadLong,
                                &UnhandledMemoryWriteByte,
                                &UnhandledMemoryWriteWord,
                                &UnhandledMemoryWriteLong,
                                &VoidMem);

   // Fill the rest
   FillMemoryArea(0x000, 0x00F, &BiosRomMemoryReadByte,
                                &BiosRomMemoryReadWord,
                                &BiosRomMemoryReadLong,
                                &BiosRomMemoryWriteByte,
                                &BiosRomMemoryWriteWord,
                                &BiosRomMemoryWriteLong,
                                &BiosRom);
   FillMemoryArea(0x010, 0x017, &SmpcReadByte,
                                &SmpcReadWord,
                                &SmpcReadLong,
                                &SmpcWriteByte,
                                &SmpcWriteWord,
                                &SmpcWriteLong,
                                &VoidMem);
   FillMemoryArea(0x020, 0x02F, &LowWramMemoryReadByte,
                                &LowWramMemoryReadWord,
                                &LowWramMemoryReadLong,
                                &LowWramMemoryWriteByte,
                                &LowWramMemoryWriteWord,
                                &LowWramMemoryWriteLong,
                                &LowWram);
   FillMemoryArea(0x040, 0x041, &IOPortReadByte,
                                &IOPortReadWord,
                                &UnhandledMemoryReadLong,
                                &IOPortWriteByte,
                                &UnhandledMemoryWriteWord,
                                &UnhandledMemoryWriteLong,
                                &VoidMem);
   FillMemoryArea(0x100, 0x17F, &UnhandledMemoryReadByte,
                                &UnhandledMemoryReadWord,
                                &UnhandledMemoryReadLong,
                                &UnhandledMemoryWriteByte,
                                &SSH2InputCaptureWriteWord,
                                &UnhandledMemoryWriteLong,
                                &VoidMem);
   FillMemoryArea(0x180, 0x1FF, &UnhandledMemoryReadByte,
                                &UnhandledMemoryReadWord,
                                &UnhandledMemoryReadLong,
                                &UnhandledMemoryWriteByte,
                                &MSH2InputCaptureWriteWord,
                                &UnhandledMemoryWriteLong,
                                &VoidMem);
   FillMemoryArea(0x200, 0x3FF, CartridgeArea->Cs0ReadByte,
                                CartridgeArea->Cs0ReadWord,
                                CartridgeArea->Cs0ReadLong,
                                CartridgeArea->Cs0WriteByte,
                                CartridgeArea->Cs0WriteWord,
                                CartridgeArea->Cs0WriteLong,
                                &CartridgeArea->rom); //A voir ici
   FillMemoryArea(0x400, 0x4FF, &Cs1ReadByte,
                                &Cs1ReadWord,
                                &Cs1ReadLong,
                                &Cs1WriteByte,
                                &Cs1WriteWord,
                                &Cs1WriteLong,
                                &VoidMem); //A voir ici
   FillMemoryArea(0x580, 0x58F, &Cs2ReadByte,
                                &Cs2ReadWord,
                                &Cs2ReadLong,
                                &Cs2WriteByte,
                                &Cs2WriteWord,
                                &Cs2WriteLong,
                                &VoidMem); //A voir ici
   FillMemoryArea(0x5A0, 0x5AF, &SoundRamReadByte,
                                &SoundRamReadWord,
                                &SoundRamReadLong,
                                &SoundRamWriteByte,
                                &SoundRamWriteWord,
                                &SoundRamWriteLong,
                                &SoundRam);
   FillMemoryArea(0x5B0, 0x5BF, &scsp_r_b,
                                &scsp_r_w,
                                &scsp_r_d,
                                &scsp_w_b,
                                &scsp_w_w,
                                &scsp_w_d,
                                &VoidMem);
   FillMemoryArea(0x5C0, 0x5C7, &Vdp1RamReadByte,
                                &Vdp1RamReadWord,
                                &Vdp1RamReadLong,
                                &Vdp1RamWriteByte,
                                &Vdp1RamWriteWord,
                                &Vdp1RamWriteLong,
                                &Vdp1Ram);
   FillMemoryArea(0x5C8, 0x5CB, &Vdp1FrameBuffer16bReadByte,
                                &Vdp1FrameBuffer16bReadWord,
                                &Vdp1FrameBuffer16bReadLong,
                                &Vdp1FrameBuffer16bWriteByte,
                                &Vdp1FrameBuffer16bWriteWord,
                                &Vdp1FrameBuffer16bWriteLong,
                                &VoidMem);
   FillMemoryArea(0x5D0, 0x5D7, &Vdp1ReadByte,
                                &Vdp1ReadWord,
                                &Vdp1ReadLong,
                                &Vdp1WriteByte,
                                &Vdp1WriteWord,
                                &Vdp1WriteLong,
                                &VoidMem);
   FillMemoryArea(0x5E0, 0x5EF, &Vdp2RamReadByte,
                                &Vdp2RamReadWord,
                                &Vdp2RamReadLong,
                                &Vdp2RamWriteByte,
                                &Vdp2RamWriteWord,
                                &Vdp2RamWriteLong,
                                &Vdp2Ram);
   FillMemoryArea(0x5F0, 0x5F7, &Vdp2ColorRamReadByte,
                                &Vdp2ColorRamReadWord,
                                &Vdp2ColorRamReadLong,
                                &Vdp2ColorRamWriteByte,
                                &Vdp2ColorRamWriteWord,
                                &Vdp2ColorRamWriteLong,
                                &Vdp2ColorRam);
   FillMemoryArea(0x5F8, 0x5FB, &Vdp2ReadByte,
                                &Vdp2ReadWord,
                                &Vdp2ReadLong,
                                &Vdp2WriteByte,
                                &Vdp2WriteWord,
                                &Vdp2WriteLong,
                                &VoidMem);
   FillMemoryArea(0x5FE, 0x5FE, &ScuReadByte,
                                &ScuReadWord,
                                &ScuReadLong,
                                &ScuWriteByte,
                                &ScuWriteWord,
                                &ScuWriteLong,
                                &VoidMem);
   FillMemoryArea(0x600,  0x7FF, &HighWramMemoryReadByte,
                                &HighWramMemoryReadWord,
                                &HighWramMemoryReadLong,
                                &HighWramMemoryWriteByte,
                                &HighWramMemoryWriteWord,
                                &HighWramMemoryWriteLong,
                                &HighWram);

     FillMemoryArea( ((backup_file_addr >> 16) & 0xFFF) , (((backup_file_addr + (backup_file_size<<1)-1) >> 16) & 0xFFF), &BupRamMemoryReadByte,
     &BupRamMemoryReadWord,
     &BupRamMemoryReadLong,
     &BupRamMemoryWriteByte,
     &BupRamMemoryWriteWord,
     &BupRamMemoryWriteLong,
     &BupRam);
}

void switchFB16bit()
{
  FillMemoryArea(0x5C8, 0x5CB,
    &Vdp1FrameBuffer16bReadByte,
    &Vdp1FrameBuffer16bReadWord,
    &Vdp1FrameBuffer16bReadLong,
    &Vdp1FrameBuffer16bWriteByte,
    &Vdp1FrameBuffer16bWriteWord,
    &Vdp1FrameBuffer16bWriteLong,
    &VoidMem);
}

void switchFB8bit()
{
  FillMemoryArea(0x5C8, 0x5CB,
    &Vdp1FrameBuffer8bReadByte,
    &Vdp1FrameBuffer8bReadWord,
    &Vdp1FrameBuffer8bReadLong,
    &Vdp1FrameBuffer8bWriteByte,
    &Vdp1FrameBuffer8bWriteWord,
    &Vdp1FrameBuffer8bWriteLong,
    &VoidMem);
}

/* Accès directs (étape 3 de SH2_VITESSE.md) : pour la RAM haute, la RAM basse et le BIOS,
   le gestionnaire est appelé en ligne au lieu de passer par le pointeur de fonction. C'est
   le même code (pénalité de changement de rangée comprise) ; les autres zones, ou une
   zone dont le gestionnaire a été remplacé (cache émulé, point d'arrêt), gardent l'appel
   par pointeur. Le test d'accès au bus n'appelle SH2UpdateABusAccess que si l'état change,
   ce que la fonction faisait elle-même. */
#define ABUS_ACCESS(ctx, on) do { if ((ctx)->isAccessingCPUBUS != (on)) SH2UpdateABusAccess((ctx), (on)); } while (0)

#define DIRECT_READ(name, type, ftype) \
static INLINE type Direct##name(ftype f, SH2_struct *context, u8* mem, u32 addr) { \
  if (f == HighWramMemory##name) return HighWramMemory##name(context, mem, addr); \
  if (f == LowWramMemory##name) return LowWramMemory##name(context, mem, addr); \
  if (f == BiosRomMemory##name) return BiosRomMemory##name(context, mem, addr); \
  return f(context, mem, addr); \
}
DIRECT_READ(ReadByte, u8, readbytefunc)
DIRECT_READ(ReadWord, u16, readwordfunc)
DIRECT_READ(ReadLong, u32, readlongfunc)

#define DIRECT_WRITE(name, type, ftype) \
static INLINE void Direct##name(ftype f, SH2_struct *context, u8* mem, u32 addr, type val) { \
  if (f == HighWramMemory##name) { HighWramMemory##name(context, mem, addr, val); return; } \
  if (f == LowWramMemory##name) { LowWramMemory##name(context, mem, addr, val); return; } \
  f(context, mem, addr, val); \
}
DIRECT_WRITE(WriteByte, u8, writebytefunc)
DIRECT_WRITE(WriteWord, u16, writewordfunc)
DIRECT_WRITE(WriteLong, u32, writelongfunc)

u8 FASTCALL DMAMappedMemoryReadByte(u32 addr) {
   return ReadByteList[(addr >> 16) & 0xFFF](NULL, *(MemoryBuffer[(addr >> 16) & 0xFFF]), addr);
}

u8 FASTCALL SH2MappedMemoryReadByte(SH2_struct *context, u32 addr) {
  /* avance privée (mode exact) : seuls les succès de cache et les registres internes ne sortent pas */
  if (context != NULL && context == g_ahead_cpu && (addr >> 29) != 7 && (addr >> 29) != 3 && (addr >> 29) != 6
      && !((addr >> 29) == 0 && context->cacheOn && !g_ahead_nodata && SH2CacheHasLine(context, addr)) && SH2AheadBlock(context)) return 0;
CACHE_LOG("rb %x %x\n", addr, addr >> 29);
   switch (addr >> 29)
   {
      case 0x1:
      {
        ABUS_ACCESS(context, 1); SH2_DMA_STALL(context, addr); //When cpu access CPU-BUs at the same time as SCU, there might be a penalty
        if (SH2_BUS_STALLED(context)) return 0;   /* rejouée plus tard (SH2_BUS_STALLED) */
        { const u8 k_ = sh2MemKind[(addr >> 16) & 0xFFF]; if (k_ && context) SH2BusReadA(context, k_, 1, addr); }
        return DirectReadByte(ReadByteList[(addr >> 16) & 0xFFF], context, *(MemoryBuffer[(addr >> 16) & 0xFFF]), addr);
      }
      case 0x0:
      case 0x4:
      {
         ABUS_ACCESS(context, context->cacheOn ? 0 : 1); if (!(context->cacheOn && sh2CachedArea[(addr >> 16) & 0xFFF])) SH2_DMA_STALL(context, addr);
         if (SH2_BUS_STALLED(context)) return 0;   /* rejouée plus tard (SH2_BUS_STALLED) */
         if (context->cacheOn && sh2CachedArea[(addr >> 16) & 0xFFF]) return CacheReadByte(context, *(MemoryBuffer[(addr >> 16) & 0xFFF]), addr);
         { const u8 k_ = sh2MemKind[(addr >> 16) & 0xFFF]; if (k_) { if (context->cacheCE && sh2CachedArea[(addr >> 16) & 0xFFF]) SH2BusHit(context); else SH2BusReadA(context, k_, 1, addr); } }
         return DirectReadByte(ReadByteList[(addr >> 16) & 0xFFF], context, *(MemoryBuffer[(addr >> 16) & 0xFFF]), addr);
      }
      case 0x2:
         return 0xFF;
      //case 0x4:
      case 0x6:
         // Data Array
       LOG("DAta Byte R %x\n", addr);
         return DataArrayReadByte(context, addr);
      case 0x7:
      {
         if (addr >= 0xFFFFFE00)
         {
            // Onchip modules
            addr &= 0x1FF;
            return OnchipReadByte(context, addr);
         }
         else if (addr >= 0xFFFF8000 && addr < 0xFFFFC000)
         {
            // SDRAM
         }
         else
         {
            // Garbage data
         }
         break;
      }
      default:
      {
LOG("Unhandled Byte R %x\n", addr);
         return UnhandledMemoryReadByte(context, *(MemoryBuffer[(addr >> 16) & 0xFFF]), addr);
      }
   }

   return 0;
}


u16 FASTCALL DMAMappedMemoryReadWord(u32 addr) {
  return ReadWordList[(addr >> 16) & 0xFFF](NULL, *(MemoryBuffer[(addr >> 16) & 0xFFF]), addr);
}


/* Lecture d'une instruction par l'interpréteur (décodage, créneau de retard). Son coût est
   compté à part (coût de lecture d'instruction cache éteint, sh2int_mimas.h), et elle ne
   passe pas par le cache de données. L'état d'accès au bus est tenu comme pour une donnée. */
/* Lecture d'un mot d'instruction pour le décodage. Le décodage est propre à l'émulateur (il
   n'a lieu qu'une fois par adresse, ou après un changement) : il ne touche pas à l'état du bus,
   le coût de la lecture d'instruction est compté par SH2InstrFetch à chaque exécution. */
u16 FASTCALL SH2MappedMemoryFetchWord(SH2_struct *context, u32 addr)
{
   switch (addr >> 29) {
      case 0x1:
         return DirectReadWord(ReadWordList[(addr >> 16) & 0xFFF], context, *(MemoryBuffer[(addr >> 16) & 0xFFF]), addr);
      case 0x0:
         if (context->cacheOn && sh2CachedArea[(addr >> 16) & 0xFFF]) {
            u16 op;
            if (SH2CacheLineWord(context, addr, &op)) return op;   // ligne en cache : son contenu
         }
         return DirectReadWord(ReadWordList[(addr >> 16) & 0xFFF], context, *(MemoryBuffer[(addr >> 16) & 0xFFF]), addr);
      default:
         return SH2MappedMemoryReadWord(context, addr);
   }
}

/* Erreur d'adresse du processeur (manuel SH7604, 4.3, table 4.6) : mot à une adresse impaire, mot long
   hors d'une limite de mot long. Le cycle de bus a lieu (son effet n'est pas décrit par le manuel :
   PROVISOIRE, l'accès est fait comme avant) ; l'exception (vecteur 9) est prise à la fin de
   l'instruction, par la boucle d'exécution (SH2AddressErrorTake). Le recompilateur rend la main
   (SH2CacheStateHook lève son drapeau de sortie). */
extern void (*SH2CacheStateHook)(SH2_struct *context);
static void sh2AddressError(SH2_struct *context)
{
   if (context->aeVec != 0) return;
   context->aeVec = 9;
   if (SH2CacheStateHook) SH2CacheStateHook(context);
}
#define SH2_ALIGN_CHECK(context, addr, m) do { if (UNLIKELY(((addr) & (m)) != 0) && (context) != NULL) sh2AddressError(context); } while (0)

u16 FASTCALL SH2MappedMemoryReadWord(SH2_struct *context, u32 addr)
{
  SH2_ALIGN_CHECK(context, addr, 1);
  /* avance privée (mode exact) : seuls les succès de cache et les registres internes ne sortent pas */
  if (context != NULL && context == g_ahead_cpu && (addr >> 29) != 7 && (addr >> 29) != 3 && (addr >> 29) != 6
      && !((addr >> 29) == 0 && context->cacheOn && !g_ahead_nodata && SH2CacheHasLine(context, addr)) && SH2AheadBlock(context)) return 0;
    int id = addr >> 29;
    if (context == NULL) id =1;
    switch (id)
   {
      case 0x1:
      {
        ABUS_ACCESS(context, 1); SH2_DMA_STALL(context, addr);; //When cpu access CPU-BUs at the same time as SCU, there might be a penalty
        if (SH2_BUS_STALLED(context)) return 0;   /* rejouée plus tard (SH2_BUS_STALLED) */
        { const u8 k_ = sh2MemKind[(addr >> 16) & 0xFFF]; if (k_ && context) SH2BusReadA(context, k_, 2, addr); }
        return DirectReadWord(ReadWordList[(addr >> 16) & 0xFFF], context, *(MemoryBuffer[(addr >> 16) & 0xFFF]), addr);
      }
      case 0x0: //0x0 cache
      ABUS_ACCESS(context, context->cacheOn ? 0 : 1); if (!(context->cacheOn && sh2CachedArea[(addr >> 16) & 0xFFF])) SH2_DMA_STALL(context, addr);
      if (SH2_BUS_STALLED(context)) return 0;   /* rejouée plus tard (SH2_BUS_STALLED) */
           if (context->cacheOn && sh2CachedArea[(addr >> 16) & 0xFFF]) return CacheReadWord(context, *(MemoryBuffer[(addr >> 16) & 0xFFF]), addr);
         { const u8 k_ = sh2MemKind[(addr >> 16) & 0xFFF]; if (k_) { if (context->cacheCE && sh2CachedArea[(addr >> 16) & 0xFFF]) SH2BusHit(context); else SH2BusReadA(context, k_, 2, addr); } }
         return DirectReadWord(ReadWordList[(addr >> 16) & 0xFFF], context, *(MemoryBuffer[(addr >> 16) & 0xFFF]), addr);
      case 0x2:
      case 0x5:
         return 0xFFFF;
      //case 0x4:
      case 0x6:
         // Data Array
       CACHE_LOG("DAta Word R %x\n", addr);
         return DataArrayReadWord(context, addr);
      case 0x7:
      {
         if ((addr >= 0xFFFFFE00) && (context != NULL))
         {
            // Onchip modules
            addr &= 0x1FF;
            return OnchipReadWord(context, addr);
         }
         else if (addr >= 0xFFFF8000 && addr < 0xFFFFC000)
         {
            // SDRAM
         }
         else
         {
            // Garbage data
         }
         break;
      }
      default:
      {
LOG("Unhandled Word R %x\n", addr);
         return UnhandledMemoryReadWord(context, *(MemoryBuffer[(addr >> 16) & 0xFFF]), addr);
      }
   }

   return 0;
}

u32 FASTCALL DMAMappedMemoryReadLong(u32 addr)
{
  return ReadLongList[(addr >> 16) & 0xFFF](NULL, *(MemoryBuffer[(addr >> 16) & 0xFFF]), addr);
}

u32 FASTCALL SH2MappedMemoryReadLong(SH2_struct *context, u32 addr)
{
  SH2_ALIGN_CHECK(context, addr, 3);
  /* avance privée (mode exact) : seuls les succès de cache et les registres internes ne sortent pas */
  if (context != NULL && context == g_ahead_cpu && (addr >> 29) != 7 && (addr >> 29) != 3 && (addr >> 29) != 6
      && !((addr >> 29) == 0 && context->cacheOn && !g_ahead_nodata && SH2CacheHasLine(context, addr)) && SH2AheadBlock(context)) return 0;
  int id = addr >> 29;
  if (context == NULL) id =1;
  switch (id)
   {
      case 0x1: //0x0 no cache
      {
        ABUS_ACCESS(context, 1); SH2_DMA_STALL(context, addr); //When cpu access CPU-BUs at the same time as SCU, there might be a penalty
        if (SH2_BUS_STALLED(context)) return 0;   /* rejouée plus tard (SH2_BUS_STALLED) */
        { const u8 k_ = sh2MemKind[(addr >> 16) & 0xFFF]; if (k_ && context) SH2BusReadA(context, k_, 4, addr); }
        return DirectReadLong(ReadLongList[(addr >> 16) & 0xFFF], context, *(MemoryBuffer[(addr >> 16) & 0xFFF]), addr);
      }
      case 0x0:
      {
        ABUS_ACCESS(context, context->cacheOn ? 0 : 1); if (!(context->cacheOn && sh2CachedArea[(addr >> 16) & 0xFFF])) SH2_DMA_STALL(context, addr);
        if (SH2_BUS_STALLED(context)) return 0;   /* rejouée plus tard (SH2_BUS_STALLED) */
         if (context->cacheOn && sh2CachedArea[(addr >> 16) & 0xFFF]) return CacheReadLong(context, *(MemoryBuffer[(addr >> 16) & 0xFFF]), addr);
         { const u8 k_ = sh2MemKind[(addr >> 16) & 0xFFF]; if (k_) { if (context->cacheCE && sh2CachedArea[(addr >> 16) & 0xFFF]) SH2BusHit(context); else SH2BusReadA(context, k_, 4, addr); } }
         return DirectReadLong(ReadLongList[(addr >> 16) & 0xFFF], context, *(MemoryBuffer[(addr >> 16) & 0xFFF]), addr);
      }
      case 0x2:
      case 0x5:
         return 0xFFFFFFFF;
      case 0x3:
      {
         // Address Array
         return AddressArrayReadLong(context, addr);
      }
      //case 0x4:
      case 0x6:
         // Data Array
       CACHE_LOG("Data Long R %x\n", addr);
         return DataArrayReadLong(context, addr);
      case 0x7:
      {
         if (addr >= 0xFFFFFE00)
         {
            // Onchip modules
            addr &= 0x1FF;
            return OnchipReadLong(context, addr);
         }
         else if (addr >= 0xFFFF8000 && addr < 0xFFFFC000)
         {
            // SDRAM
         }
         else
         {
            // Garbage data
         }
         break;
      }
      default:
      {
LOG("Unhandled SH2 Long R %x %d\n", addr,(addr >> 29));
         return UnhandledMemoryReadLong(context, *(MemoryBuffer[(addr >> 16) & 0xFFF]), addr);
      }
   }
   return 0;
}

void FASTCALL DMAMappedMemoryWriteByte(u32 addr, u8 val)
{
  SH2WriteNotify(NULL, addr, 1);
    WriteByteList[(addr >> 16) & 0xFFF](NULL, *(MemoryBuffer[(addr >> 16) & 0xFFF]), addr, val);
}

/* MIMAS_WATCH=<adresse hexa> : écrit sur la sortie d'erreur chaque écriture d'un SH-2 dans le
   mot long de cette adresse (qui, d'où, quelle valeur, quelle ligne). Outil d'étude ; à utiliser avec
   MIMAS_SH2=interp, le code du dynarec écrivant la RAM haute sans passer par ici. */
u32 g_watch_addr = 0;
static void watch_hit(SH2_struct *context, u32 addr, u32 val)
{
   static unsigned long n = 0;
   static long from = -1;
   if (from < 0) from = getenv("MIMAS_WATCH_FROM") ? atol(getenv("MIMAS_WATCH_FROM")) : 0;  /* première image suivie */
   if ((long)yabsys.frame_count >= from && n++ < 400)
      fprintf(stderr, "[watch] %s écrit %08x en %08x, PC %08x PR %08x, image %u ligne %d, cache %d\n", (context == SSH2) ? "esclave" : "maître",
              val, addr, context ? context->regs.PC : 0, context ? context->regs.PR : 0, yabsys.frame_count, yabsys.LineCount, context ? context->cacheOn : 0);
}

void FASTCALL SH2MappedMemoryWriteByte(SH2_struct *context, u32 addr, u8 val)
{
   if (SH2AheadBlock(context)) return;   // avance privée : écriture rejouée plus tard
   if ((g_watch_addr != 0) && ((addr & 0x1FFFFFFC) == g_watch_addr)) watch_hit(context, addr, val);
   int id = addr >> 29;
   if (context == NULL) id =1;
   SH2WriteNotify(context, addr, 1);
   if (context && (id == 0 || id == 1)) { const u8 k_ = sh2MemKind[(addr >> 16) & 0xFFF]; if (k_) SH2BusWriteA(context, k_, 1, addr); }
   switch (id)
   {
      case 0x1:
      {
        ABUS_ACCESS(context, 1); SH2_DMA_STALL(context, addr); //When cpu access CPU-BUs at the same time as SCU, there might be a penalty
        if (SH2_BUS_STALLED(context)) return;   /* rejouée plus tard (SH2_BUS_STALLED) */
        if (context && (sh2MemKind[(addr >> 16) & 0xFFF] == 2 || sh2MemKind[(addr >> 16) & 0xFFF] == 3)) g_sh2_signal = 1;   /* signal entre SH-2 (yabause.c) */
        DirectWriteByte(WriteByteList[(addr >> 16) & 0xFFF], context, *(MemoryBuffer[(addr >> 16) & 0xFFF]), addr, val);
        return;
      }
      case 0x0:
      {
        CACHE_LOG("wb %x %x\n", addr, addr >> 29);
        ABUS_ACCESS(context, context->cacheOn ? 0 : 1); if (!(context->cacheOn && sh2CachedArea[(addr >> 16) & 0xFFF])) SH2_DMA_STALL(context, addr);
        if (SH2_BUS_STALLED(context)) return;   /* rejouée plus tard (SH2_BUS_STALLED) */
         if (context->cacheOn && sh2CachedArea[(addr >> 16) & 0xFFF]) CacheWriteByte(context, *(MemoryBuffer[(addr >> 16) & 0xFFF]), addr, val);
         else DirectWriteByte(WriteByteList[(addr >> 16) & 0xFFF], context, *(MemoryBuffer[(addr >> 16) & 0xFFF]), addr, val);
         return;
      }

      case 0x2:
      {
         // Purge Area
         CacheInvalidate(context, addr);
         return;
      }

      //case 0x4:
      case 0x6:
         // Data Array
         DataArrayWriteByte(context, addr, val);
         return;
      case 0x7:
      {
         if (addr >= 0xFFFFFE00)
         {
            // Onchip modules
            addr &= 0x1FF;
            OnchipWriteByte(context, addr, val);
            return;
         }
         else if (addr >= 0xFFFF8000 && addr < 0xFFFFC000)
         {
            // SDRAM
         }
         else
         {
            // Garbage data
         }
         return;
      }
      default:
      {
LOG("Unhandled Byte W %x\n", addr);
         UnhandledMemoryWriteByte(context, *(MemoryBuffer[(addr >> 16) & 0xFFF]), addr, val);
         return;
      }
   }
}

void FASTCALL DMAMappedMemoryWriteWord(u32 addr, u16 val)
{
  SH2WriteNotify(NULL, addr, 2);
  WriteWordList[(addr >> 16) & 0xFFF](NULL, *(MemoryBuffer[(addr >> 16) & 0xFFF]), addr, val);
}

void FASTCALL SH2MappedMemoryWriteWord(SH2_struct *context, u32 addr, u16 val)
{
   SH2_ALIGN_CHECK(context, addr, 1);
   if (SH2AheadBlock(context)) return;   // avance privée : écriture rejouée plus tard
   if ((g_watch_addr != 0) && ((addr & 0x1FFFFFFC) == g_watch_addr)) watch_hit(context, addr, val);
   int id = addr >> 29;
   if (context == NULL) id =1;
   SH2WriteNotify(context, addr, 2);
   if (context && (id == 0 || id == 1)) { const u8 k_ = sh2MemKind[(addr >> 16) & 0xFFF]; if (k_) SH2BusWriteA(context, k_, 2, addr); }
   switch (id)
   {
      case 0x1:
      {
        ABUS_ACCESS(context, 1); SH2_DMA_STALL(context, addr); //When cpu access CPU-BUs at the same time as SCU, there might be a penalty
        if (SH2_BUS_STALLED(context)) return;   /* rejouée plus tard (SH2_BUS_STALLED) */
        if (context && (sh2MemKind[(addr >> 16) & 0xFFF] == 2 || sh2MemKind[(addr >> 16) & 0xFFF] == 3)) g_sh2_signal = 1;   /* signal entre SH-2 (yabause.c) */
        DirectWriteWord(WriteWordList[(addr >> 16) & 0xFFF], context, *(MemoryBuffer[(addr >> 16) & 0xFFF]), addr, val);
        return;
      }
      case 0x0:
      {
CACHE_LOG("ww %x %x\n", addr, addr >> 29);
         // Cache/Non-Cached
         ABUS_ACCESS(context, context->cacheOn ? 0 : 1); if (!(context->cacheOn && sh2CachedArea[(addr >> 16) & 0xFFF])) SH2_DMA_STALL(context, addr);
         if (SH2_BUS_STALLED(context)) return;   /* rejouée plus tard (SH2_BUS_STALLED) */
         if (context->cacheOn && sh2CachedArea[(addr >> 16) & 0xFFF]) CacheWriteWord(context, *(MemoryBuffer[(addr >> 16) & 0xFFF]), addr, val);
         else DirectWriteWord(WriteWordList[(addr >> 16) & 0xFFF], context, *(MemoryBuffer[(addr >> 16) & 0xFFF]), addr, val);
         return;
      }

      case 0x2:
      {
         // Purge Area
         CacheInvalidate(context, addr);
         return;
      }

      //case 0x4:
      case 0x6:
         // Data Array

         DataArrayWriteWord(context, addr, val);
         return;
      case 0x7:
      {
         if ((addr >= 0xFFFFFE00) && (context != NULL))
         {
            // Onchip modules
            addr &= 0x1FF;
            OnchipWriteWord(context, addr, val);
            return;
         }
         else if (addr >= 0xFFFF8000 && addr < 0xFFFFC000)
         {
            // SDRAM setup
         }
         else
         {
            // Garbage data
         }
         return;
      }
      default:
      {
LOG("Unhandled Word W %x\n", addr);
         UnhandledMemoryWriteWord(context, *(MemoryBuffer[(addr >> 16) & 0xFFF]), addr, val);
         return;
      }
   }
}

void FASTCALL DMAMappedMemoryWriteLong(u32 addr, u32 val)
{
  SH2WriteNotify(NULL, addr, 4);
  WriteLongList[(addr >> 16) & 0xFFF](NULL, *(MemoryBuffer[(addr >> 16) & 0xFFF]), addr, val);
}

void FASTCALL SH2MappedMemoryWriteLong(SH2_struct *context, u32 addr, u32 val)
{
   SH2_ALIGN_CHECK(context, addr, 3);
   if (SH2AheadBlock(context)) return;   // avance privée : écriture rejouée plus tard
   int id = addr >> 29;
   if ((g_watch_addr != 0) && ((addr & 0x1FFFFFFC) == g_watch_addr)) watch_hit(context, addr, val);
   if (context == NULL) id =1;
   SH2WriteNotify(context, addr, 4);
   if (context && (id == 0 || id == 1)) { const u8 k_ = sh2MemKind[(addr >> 16) & 0xFFF]; if (k_) SH2BusWriteA(context, k_, 4, addr); }
   switch (id)
   {
      case 0x1:
      {
        ABUS_ACCESS(context, 1); SH2_DMA_STALL(context, addr); //When cpu access CPU-BUs at the same time as SCU, there might be a penalty
        if (SH2_BUS_STALLED(context)) return;   /* rejouée plus tard (SH2_BUS_STALLED) */
        if (context && (sh2MemKind[(addr >> 16) & 0xFFF] == 2 || sh2MemKind[(addr >> 16) & 0xFFF] == 3)) g_sh2_signal = 1;   /* signal entre SH-2 (yabause.c) */
        DirectWriteLong(WriteLongList[(addr >> 16) & 0xFFF], context, *(MemoryBuffer[(addr >> 16) & 0xFFF]), addr, val);
        return;
      }
      case 0x0:
      {
CACHE_LOG("wl %x %x\n", addr, addr >> 29);
         // Cache/Non-Cached
         ABUS_ACCESS(context, context->cacheOn ? 0 : 1); if (!(context->cacheOn && sh2CachedArea[(addr >> 16) & 0xFFF])) SH2_DMA_STALL(context, addr);
         if (SH2_BUS_STALLED(context)) return;   /* rejouée plus tard (SH2_BUS_STALLED) */
         if (context->cacheOn && sh2CachedArea[(addr >> 16) & 0xFFF]) CacheWriteLong(context, *(MemoryBuffer[(addr >> 16) & 0xFFF]), addr, val);
         else DirectWriteLong(WriteLongList[(addr >> 16) & 0xFFF], context, *(MemoryBuffer[(addr >> 16) & 0xFFF]), addr, val);
         return;
      }
      case 0x2:
      {
         // Purge Area
         CacheInvalidate(context, addr);
         return;
      }
      case 0x3:
      {
         // Address Array
         AddressArrayWriteLong(context, addr, val);
         return;
      }
      //case 0x4:
      case 0x6:

         // Data Array
         DataArrayWriteLong(context, addr, val);
         return;
      case 0x7:
      {
         if (addr >= 0xFFFFFE00)
         {
            // Onchip modules
            addr &= 0x1FF;
            OnchipWriteLong(context, addr, val);
            return;
         }
         else if (addr >= 0xFFFF8000 && addr < 0xFFFFC000)
         {
            // SDRAM
         }
         else
         {
            // Garbage data
         }
         return;
      }
      default:
      {
LOG("Unhandled Long W %x\n", addr);
         UnhandledMemoryWriteLong(context, *(MemoryBuffer[(addr >> 16) & 0xFFF]), addr, val);
         return;
      }
   }
}

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

int BackupHandled(SH2_struct * sh, u32 addr) {
   if ((addr & 0xFFFFF) == 0x7d600) {
     if (sh == NULL) return 1;
     BiosBUPInit(sh);
     return 1;
   }
   if (((addr & 0xFFFFF) >= 0x0384 && (addr & 0xFFFFF) <= 0x03A8) || ((addr & 0xFFFFF) == 0x358) ) {
     if (sh == NULL) return 1;
     return BiosHandleFunc(sh); //replace by NOP
   }
   return 0;
}

static YabAutoSave bup_autosave;

int BackupInit(const char* path, int extended) {
  int currentSaveSize = TSize(path);
  int forceFormat = 0;
  if (currentSaveSize != -1) {
    int isNormalSize = (currentSaveSize == 0x8000);
    int isExtendedSize = (currentSaveSize == EXTENDED_BACKUP_SIZE);
    if (extended && isNormalSize) {
      extended = 0; //Force to use small save format
      YuiMsg("Internal backup file format is detected as standard save format - Force to use standard save format\n");
    }
    if (!extended && isExtendedSize) {
      extended = 1; //Force to use large save format
      YuiMsg("Internal backup file format is detected as extended save format - Force to use extended save format\n");
    }
    if (!((!extended && isNormalSize)||(extended && isExtendedSize))) {
      YuiMsg("Internal backup file format is bad - Force format to %s save format\n", (extended?"extended":"standard") );
      forceFormat =1; //Size is not the good one - Format
    }
  }
  if (!extended) {
    backup_file_addr = 0x00180000;
    backup_file_size = 0x8000;
  } else {
    backup_file_addr = EXTENDED_BACKUP_ADDR;
    backup_file_size = EXTENDED_BACKUP_SIZE;
  }

  if ((BupRam = T1MemoryInit(backup_file_size)) == NULL)
       return -1;

  if ((LoadBackupRam(path) != 0) || (forceFormat))
       FormatBackupRam(BupRam, backup_file_size);
  BupRamWritten = 0;
  bupfilename = path;
  BackupAutoSave();   // relevé du contenu lu : une écriture du jeu dès les premières images sera vue
  return 0;
}

void BackupFlush() {
  if (BupRam)
  {
      if (T123SaveAtomic(BupRam, backup_file_size, 1, bupfilename) != 0)
        YabSetError(YAB_ERR_FILEWRITE, (void *)bupfilename);
  }
}

void BackupDeinit() {
   if (BupRam)
   {
       if (T123SaveAtomic(BupRam, backup_file_size, 1, bupfilename) != 0)
        YabSetError(YAB_ERR_FILEWRITE, (void *)bupfilename);
       T1MemoryDeInit(BupRam);
   }
   BupRam = NULL;
   YabAutoSaveFree(&bup_autosave);
}

// Réinitialisation : mémoire interne écrite si le jeu l'a modifiée depuis la dernière écriture
// (pas d'écrasement d'un fichier remplacé à la main entre-temps), puis libérée ; BackupInit la
// relit ensuite.
void BackupRelease(void) {
   if (BupRam)
   {
      YabAutoSaveFlushChanged(&bup_autosave, BupRam, backup_file_size, 1, bupfilename);
      T1MemoryDeInit(BupRam);
   }
   BupRam = NULL;
   YabAutoSaveFree(&bup_autosave);
}

void BackupAutoSave(void) {
   if (BupRam) YabAutoSaveCheck(&bup_autosave, BupRam, backup_file_size, 1, bupfilename);
}

//////////////////////////////////////////////////////////////////////////////

int T123SaveAtomic(void *mem, u32 size, int type, const char *filename)
{
   char tmp[4096];
   if (filename == NULL || filename[0] == 0) return 0;
   /* Fichier du frontal (saf://…, Android) : rename ne le connaît pas, écriture directe. */
   if (strstr(filename, "://")) return T123Save(mem, size, type, filename);
   if (snprintf(tmp, sizeof(tmp), "%s.tmp", filename) >= (int)sizeof(tmp)) return -1;
   if (T123Save(mem, size, type, tmp) != 0) { remove(tmp); return -1; }
   if (rename(tmp, filename) != 0) { remove(tmp); return -1; }
   return 0;
}

static u64 autosave_hash(const u8 *mem, u32 size)
{
   u64 h = 0xcbf29ce484222325ULL;   /* FNV-1a, huit octets à la fois */
   u32 i = 0;
   for (; i + 8 <= size; i += 8) {
      u64 w;
      memcpy(&w, mem + i, 8);
      h = (h ^ w) * 0x100000001b3ULL;
   }
   for (; i < size; i++) h = (h ^ mem[i]) * 0x100000001b3ULL;
   return h;
}

void YabAutoSaveFree(YabAutoSave *s)
{
   free(s->shadow);
   memset(s, 0, sizeof(*s));
}

void YabAutoSaveCheck(YabAutoSave *s, u8 *mem, u32 size, int type, const char *filename)
{
   u64 h;
   if (mem == NULL || size == 0 || filename == NULL || filename[0] == 0) return;
   if (s->mem != mem || s->size != size) {
      /* Premier appel : le contenu est celui du fichier lu au démarrage (ou une mémoire neuve
         formatée, écrite à la première modification ou à l'arrêt). */
      YabAutoSaveFree(s);
      if ((s->shadow = (u8 *)malloc(size)) == NULL) return;
      memcpy(s->shadow, mem, size);
      s->mem = mem;
      s->size = size;
      return;
   }
   if (memcmp(mem, s->shadow, size) == 0) { s->pending = 0; return; }
   h = autosave_hash(mem, size);
   if (!s->pending || h != s->hash) {
      /* Le jeu est peut-être en train d'écrire : on attend que le contenu ne bouge plus. */
      s->pending = 1;
      s->hash = h;
      return;
   }
   if (T123SaveAtomic(mem, size, type, filename) != 0) {
      YabSetError(YAB_ERR_FILEWRITE, (void *)filename);
      return;
   }
   memcpy(s->shadow, mem, size);
   s->pending = 0;
}

// Écrit la mémoire si elle diffère de ce qui a été lu ou écrit en dernier (YabAutoSaveCheck) ;
// sans relevé (aucun contrôle encore fait), elle est écrite.
void YabAutoSaveFlushChanged(YabAutoSave *s, u8 *mem, u32 size, int type, const char *filename)
{
   if (mem == NULL || size == 0 || filename == NULL || filename[0] == 0) return;
   if (s->mem == mem && s->size == size && s->shadow && memcmp(mem, s->shadow, size) == 0) return;
   if (T123SaveAtomic(mem, size, type, filename) != 0)
      YabSetError(YAB_ERR_FILEWRITE, (void *)filename);
}

/* Chargement d'une sauvegarde d'état : la mémoire de sauvegarde (interne ou cartouche) reprend le
   contenu du fichier d'état, puis l'écriture automatique le porte sur disque (décision de Francois :
   déterminisme d'abord). Un état ancien effacerait ainsi les sauvegardes faites depuis, et avec la
   cartouche partagée celles des autres jeux : quand le contenu change, la mémoire d'avant est d'abord
   copiée dans <fichier>.avant-etat (une seule copie, remplacée au chargement suivant). */
void YabStateLoadBackup(StateIO *io, u8 *mem, u32 size, const char *filename)
{
   u8 *tmp = (u8 *)malloc(size);
   if (tmp == NULL) { STBYTES(io, mem, size); return; }
   STBYTES(io, tmp, size);
   if (!io->error && memcmp(tmp, mem, size) != 0) {
      if (filename && filename[0]) {
         char copie[4096];
         if (snprintf(copie, sizeof(copie), "%s.avant-etat", filename) < (int)sizeof(copie))
            T123SaveAtomic(mem, size, 1, copie);
      }
      memcpy(mem, tmp, size);
   }
   free(tmp);
}

//////////////////////////////////////////////////////////////////////////////

int LoadBios(const char *filename)
{
  int ret = 0;
  if (yabsys.isSTV == 0) ret = T123Load(BiosRom, 0x80000, 2, filename); //Saturn
  if (yabsys.isSTV) YuiMsg("ST-V Emulation mode\n");
  else YuiMsg("Saturn Emulation mode\n");
  return ret;
}

//////////////////////////////////////////////////////////////////////////////

int LoadBackupRam(const char *filename)
{
   return T123Load(BupRam, backup_file_size, 1, filename);
}

static u8 header[16] = {
  'B', 'a', 'c', 'k',
  'U', 'p', 'R', 'a',
  'm', ' ', 'F', 'o',
  'r', 'm', 'a', 't'
};

//////////////////////////////////////////////////////////////////////////////

void FormatBackupRam(u8 *mem, u32 size)
{
   int i, i2;
   u32 i3;

   // Fill in header
   for(i2 = 0; i2 < 4; i2++)
      for(i = 0; i < 16; i++)
         T1WriteByte(mem, (i2 * 16) + i, header[i]);

   // Clear the rest
   for(i3 = 0x80; i3 < size; i3++)
   {
      T1WriteByte(mem, i3, 0x00);
   }
}

//////////////////////////////////////////////////////////////////////////////

/* Sauvegardes d'état : le format est celui de sys/state (docs/SAVESTATE.md). Les fonctions
   ci-dessous gardent les noms hérités de Yabause pour leurs appelants. */

int YabSaveStateBuffer(void ** buffer, size_t * size)
{
   return YabStateSave(buffer, size);
}

int YabLoadStateBuffer(const void * buffer, size_t size)
{
   return YabStateLoad(buffer, size);
}

/* Section « MEM » : RAM de travail haute et basse, mémoire de sauvegarde interne.
   Les RAM sont écrites dans la disposition mémoire de Mimas sur hôte petit-boutiste
   (mots de 16 bits de la console rangés dans l'ordre de l'hôte). La mémoire de sauvegarde
   est restaurée elle aussi : le jeu la lit, la suite de l'émulation en dépend. */
void MemoryStateSync(StateIO *io)
{
   u32 bupsize = backup_file_size;
   STBYTES(io, HighWram, 0x100000);
   STBYTES(io, LowWram, 0x100000);
   ST32(io, bupsize);
   if (bupsize == backup_file_size && BupRam != NULL) {
      if (io->loading) YabStateLoadBackup(io, BupRam, bupsize, bupfilename);
      else STBYTES(io, BupRam, bupsize);
      if (io->loading) BupRamWritten = 1;
   } else if (io->loading) {
      YuiMsg("Sauvegarde d'état : mémoire de sauvegarde de taille différente (%u octets, ici %u), laissée telle quelle\n", bupsize, backup_file_size);
      io->pos += bupsize;
   }
}

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

static INLINE int SearchIncrementAndCheckBounds(result_struct *prevresults,
                                                u32 *maxresults,
                                                u32 numresults, u32 *i,
                                                u32 inc, u32 *newaddr,
                                                u32 endaddr)
{
   if (prevresults)
   {
      if (i[0] >= maxresults[0])
      {
         maxresults[0] = numresults;
         return 1;
      }
      newaddr[0] = prevresults[i[0]].addr;
      i[0]++;
   }
   else
   {
      newaddr[0] = inc;

      if (newaddr[0] > endaddr || numresults >= maxresults[0])
      {
         maxresults[0] = numresults;
         return 1;
      }
   }

   return 0;
}

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////
