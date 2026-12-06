#include <time.h>

/*  Copyright 2003-2005 Guillaume Duhamel
    Copyright 2004-2007 Theo Berkau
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

/*! \file vdp2.c
    \brief VDP2 emulation functions
*/

#include <stdlib.h>
#include "renderer.h"
#include "savestate.h"
#include "vdp2.h"
#include "debug.h"
#include "peripheral.h"
#include "scu.h"
#include "sh2core.h"
#include "smpc.h"
#include "vdp1.h"
#include "yabause.h"
#include "movie.h"
#include "osdcore.h"
#include "threads.h"
#include "yui.h"
#include "ygl.h"

u8 * Vdp2Ram;
u8 * Vdp2ColorRam;
/* Rendu Vulkan : les écritures en VRAM et CRAM partent aussi en messages datés vers le
   fil de préparation du VDP2 (vulkan/vk_vdp2_snap.c). g_vdp2_msg_write est renseigné
   par ce fil ; nul en OpenGL. vdp2_msg_resync : contenu changé autrement (reset, état). */
void (*g_vdp2_msg_write)(int cram, int size, u32 addr, u32 val) = NULL;
void (*g_vdp2_line_hook)(int line) = NULL;  /* fin d'une ligne visible (HBlankIN), même fil */
int g_vdp2_msg_resync = 1;
Vdp2 * Vdp2Regs;
Vdp2Internal_struct Vdp2Internal;
Vdp2External_struct Vdp2External;

static int nbAddrToUpdate = 0;


extern void waitVdp2DrawScreensEnd(int sync);
unsigned long long g_tm_vdp2_ns = 0, g_tm_compose_ns = 0;  /* mesure (KRONOS_TIMING) */

int isSkipped = 0;

u8 Vdp2ColorRamUpdated[512] = {0};
u8 Vdp2ColorRamToSync[512] = {0};
u8 Vdp2Ram_Updated = 0;

struct CellScrollData cell_scroll_data[270];
Vdp2 Vdp2Lines[270];

int vdp2_is_odd_frame = 0;

int g_frame_count = 0;

//#define LOG yprintf

static void updateCyclePattern();

//////////////////////////////////////////////////////////////////////////////

u8 Vdp2RamIsUpdated(void)
{
  return Vdp2Ram_Updated;
}

static int updateBlockedBank(int bank){
  int hasWaitState = 0;
  int hasAccessState = 0;
  int usedTimings = 8;
  int partitioned =
    ((bank == VDP2_VRAM_A0) || (bank == VDP2_VRAM_A1))?
      (Vdp2Regs->RAMCTL>>8)&0x1:
      (Vdp2Regs->RAMCTL>>9)&0x1;
  if ((Vdp2Regs->TVMD & 0x6)==0x2) usedTimings>>=1;
  for (int i = 0; i<usedTimings; i++) {
    switch (Vdp2External.AC_VRAM[bank][i]) {
      case 0x0:
      // NBG0 Pattern Name Data Read
      case 0x4:
      // NBG0 Character Pattern Data Read
      case 0xC:
      // NBG0 Vertical Cell Scroll Table Data Read
        // CPU can access if NBG0 is disabled
        hasAccessState = ((Vdp2Regs->BGON&0x1)==0);
        if (!hasAccessState) hasWaitState = 0;
      break;
      case 0x1:
      // NBG1 Pattern Name Data Read
      case 0x5:
      // NBG1 Character Pattern Data Read
      case 0xD:
      // NBG1 Vertical Cell Scroll Table Data Read
        // CPU can access if NBG1 is disabled
        hasAccessState = ((Vdp2Regs->BGON&0x2)==0);
        if (!hasAccessState) hasWaitState = 0;
      break;
      case 0x2:
      // NBG2 Pattern Name Data Read
      case 0x6:
      // NBG2 Character Pattern Data Read
        // CPU can access if NBG2 is disabled
        hasAccessState = ((Vdp2Regs->BGON&0x4)==0);
        if (!hasAccessState) hasWaitState = 0;
      break;
      case 0x3:
      // NBG3 Pattern Name Data Read
      break;
      case 0x7:
      // NBG3 Character Pattern Data Read
        // CPU can access if NBG3 is disabled
        hasAccessState = ((Vdp2Regs->BGON&0x8)==0);
        if (!hasAccessState) hasWaitState = 0;
      break;
      case 0xE:
      // CPU Read/Write
        hasAccessState = 1;
      break;
      case 0xF:
      // No
        if (hasWaitState || (!partitioned)) hasAccessState = 1;
        else
        hasWaitState = 1;
      break;
      case 0x8:
      // Setting not allowed
      case 0x9:
      // Setting not allowed
      case 0xA:
      // Setting not allowed
      case 0xB:
      // Setting not allowed
      default:
        hasWaitState = 0;
        hasAccessState = 0;
      break;
    }
    if (hasAccessState && !partitioned) return 0;
    if (hasAccessState && hasWaitState && partitioned) return 0;
  }
  return 1;
}

static void vdp2RamAccessCPUCheck(int bank){

  int wasBlocked = Vdp2External.vdp2_blocked[bank];
  if ((yabsys.LineCount < yabsys.VBlankLineCount) && (Vdp2Regs->TVSTAT & 0x0004) == 0) {
    Vdp2External.vdp2_blocked[bank] = updateBlockedBank(bank);
    if (wasBlocked != Vdp2External.vdp2_blocked[bank]) {
      if ( Vdp2External.vdp2_blocked[bank] != 0)
      {
        // Visible area, cpu shall have a valid time slot, otherwise it is blocked
        SH2SetCPUConcurrency(MSH2, VDP2_RAM_A0_LOCK << bank);
        SH2SetCPUConcurrency(SSH2, VDP2_RAM_A0_LOCK << bank);
      } else {
        SH2ClearCPUConcurrency(MSH2, VDP2_RAM_A0_LOCK << bank);
        SH2ClearCPUConcurrency(SSH2, VDP2_RAM_A0_LOCK << bank);
      }
    }
  } else {
    Vdp2External.vdp2_blocked[bank] = 0;
    if (wasBlocked != Vdp2External.vdp2_blocked[bank]) {
      SH2ClearCPUConcurrency(MSH2, VDP2_RAM_A0_LOCK << bank);
      SH2ClearCPUConcurrency(SSH2, VDP2_RAM_A0_LOCK << bank);
    }
  }
}

u8 FASTCALL Vdp2RamReadByte(SH2_struct *context, u8* mem, u32 addr) {
  if (Vdp2Regs->VRSIZE & 0x8000)
    addr &= 0xEFFFF;
  else
    addr &= 0x7FFFF;

  if (context) {
    int bank = Vdp2GetBank(Vdp2Regs, addr);
    if (Vdp2External.vdp2_blocked[bank]) {
      SH2SetVRamAccess(context, VDP2_RAM_A0_LOCK << bank);
    }
  }

  return T1ReadByte(mem, addr);
}

//////////////////////////////////////////////////////////////////////////////

u16 FASTCALL Vdp2RamReadWord(SH2_struct *context, u8* mem, u32 addr) {
  if (Vdp2Regs->VRSIZE & 0x8000)
    addr &= 0xEFFFF;
  else
    addr &= 0x7FFFF;

  if (context) {
    int bank = Vdp2GetBank(Vdp2Regs, addr);
    if (Vdp2External.vdp2_blocked[bank]) {
      SH2SetVRamAccess(context, VDP2_RAM_A0_LOCK << bank);
    }
  }

   return T1ReadWord(mem, addr);
}

//////////////////////////////////////////////////////////////////////////////

u32 FASTCALL Vdp2RamReadLong(SH2_struct *context, u8* mem, u32 addr) {
  if (Vdp2Regs->VRSIZE & 0x8000)
    addr &= 0xEFFFF;
  else
    addr &= 0x7FFFF;

  if (context) {
    int bank = Vdp2GetBank(Vdp2Regs, addr);
    if (Vdp2External.vdp2_blocked[bank]) {
      SH2SetVRamAccess(context, VDP2_RAM_A0_LOCK << bank);
    }
  }

   return T1ReadLong(mem, addr);
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL Vdp2RamWriteByte(SH2_struct *context, u8* mem, u32 addr, u8 val) {
  if (Vdp2Regs->VRSIZE & 0x8000)
    addr &= 0xEFFFF;
  else
    addr &= 0x7FFFF;

  if (context) {
    int bank = Vdp2GetBank(Vdp2Regs, addr);
    if (Vdp2External.vdp2_blocked[bank]) {
      SH2SetVRamAccess(context, VDP2_RAM_A0_LOCK << bank);
    }
  }
  Vdp2Ram_Updated = 1;
  T1WriteByte(mem, addr, val);
  if (g_vdp2_msg_write && mem == Vdp2Ram) g_vdp2_msg_write(0, 1, addr, val);
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL Vdp2RamWriteWord(SH2_struct *context, u8* mem, u32 addr, u16 val) {
  if (Vdp2Regs->VRSIZE & 0x8000)
    addr &= 0xEFFFF;
  else
    addr &= 0x7FFFF;

  if (context) {
    int bank = Vdp2GetBank(Vdp2Regs, addr);
    if (Vdp2External.vdp2_blocked[bank]) {
      SH2SetVRamAccess(context, VDP2_RAM_A0_LOCK << bank);
    }
  }
  Vdp2Ram_Updated = 1;
  T1WriteWord(mem, addr, val);
  if (g_vdp2_msg_write && mem == Vdp2Ram) g_vdp2_msg_write(0, 2, addr, val);
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL Vdp2RamWriteLong(SH2_struct *context, u8* mem, u32 addr, u32 val) {
  if (Vdp2Regs->VRSIZE & 0x8000)
    addr &= 0xEFFFF;
  else
    addr &= 0x7FFFF;

  if (context) {
    int bank = Vdp2GetBank(Vdp2Regs, addr);
    if (Vdp2External.vdp2_blocked[bank]) {
      SH2SetVRamAccess(context, VDP2_RAM_A0_LOCK << bank);
    }
  }
  Vdp2Ram_Updated = 1;
  T1WriteLong(mem, addr, val);
  if (g_vdp2_msg_write && mem == Vdp2Ram) g_vdp2_msg_write(0, 4, addr, val);
}

//////////////////////////////////////////////////////////////////////////////

u8 FASTCALL Vdp2ColorRamReadByte(SH2_struct *context, u8* mem, u32 addr) {
   addr &= 0xFFF;
   return T2ReadByte(mem, addr);
}

//////////////////////////////////////////////////////////////////////////////

u16 FASTCALL Vdp2ColorRamReadWord(SH2_struct *context, u8* mem, u32 addr) {
   addr &= 0xFFF;
   return T2ReadWord(mem, addr);
}

//////////////////////////////////////////////////////////////////////////////

u32 FASTCALL Vdp2ColorRamReadLong(SH2_struct *context, u8* mem, u32 addr) {
   addr &= 0xFFF;
   return T2ReadLong(mem, addr);
}

//////////////////////////////////////////////////////////////////////////////

// CRAM en mode 0 (1024 couleurs sur 15 bits) : une écriture va dans les deux moitiés de la mémoire,
// qui portent donc les mêmes couleurs (manuel VDP2, figure 3.10 ; cœur MiSTer, VDP2.sv, écriture de
// la CRAM en mode 0 ; Mednafen, vdp2.cpp, CRAM_MODE_RGB555_1024). Un indice de couleur qui dépasse
// 1024 (décalage CRAOFA/CRAOFB, 2048 couleurs, couleur de ligne) retombe ainsi sur la même couleur.
static INLINE int Vdp2ColorRamMirror(u8* mem) {
   return (Vdp2Internal.ColorMode == 0) && (mem == Vdp2ColorRam);
}

void FASTCALL Vdp2ColorRamWriteByte(SH2_struct *context, u8* mem, u32 addr, u8 val) {
   addr &= 0xFFF;
   // printf("[VDP2] Update Coloram Byte %08X:%08X\n", addr, val);
   if (val != T2ReadByte(mem, addr)) {
     T2WriteByte(mem, addr, val);
     nbAddrToUpdate = 1;
     if (g_vdp2_msg_write && mem == Vdp2ColorRam) g_vdp2_msg_write(1, 1, addr, val);
   }
   if (Vdp2ColorRamMirror(mem) && (val != T2ReadByte(mem, addr ^ 0x800))) {
     T2WriteByte(mem, addr ^ 0x800, val);
     nbAddrToUpdate = 1;
     if (g_vdp2_msg_write) g_vdp2_msg_write(1, 1, addr ^ 0x800, val);
   }
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL Vdp2ColorRamWriteWord(SH2_struct *context, u8* mem, u32 addr, u16 val) {
   addr &= 0xFFF;
   // printf("[VDP2] Update Coloram Word %08X:%08X\n", addr, val);
   if (val != T2ReadWord(mem, addr)) {
     T2WriteWord(mem, addr, val);
     nbAddrToUpdate = 1;
     if (g_vdp2_msg_write && mem == Vdp2ColorRam) g_vdp2_msg_write(1, 2, addr, val);
   }
   if (Vdp2ColorRamMirror(mem) && (val != T2ReadWord(mem, addr ^ 0x800))) {
     T2WriteWord(mem, addr ^ 0x800, val);
     nbAddrToUpdate = 1;
     if (g_vdp2_msg_write) g_vdp2_msg_write(1, 2, addr ^ 0x800, val);
   }
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL Vdp2ColorRamWriteLong(SH2_struct *context, u8* mem, u32 addr, u32 val) {
   addr &= 0xFFF;
   // printf("[VDP2] Update Coloram Long %08X:%08X\n", addr, val);
   T2WriteLong(mem, addr, val);
   if (g_vdp2_msg_write && mem == Vdp2ColorRam) g_vdp2_msg_write(1, 4, addr, val);
   if (Vdp2ColorRamMirror(mem)) {
     const u32 m0 = addr ^ 0x800, m1 = ((addr + 2) & 0xFFF) ^ 0x800;
     T2WriteWord(mem, m0, val >> 16);
     T2WriteWord(mem, m1, val & 0xFFFF);
     if (g_vdp2_msg_write) {
       g_vdp2_msg_write(1, 2, m0, val >> 16);
       g_vdp2_msg_write(1, 2, m1, val & 0xFFFF);
     }
   }
   nbAddrToUpdate = 1;
}

//////////////////////////////////////////////////////////////////////////////

/* Attente d'un accès du processeur à la VRAM du VDP2 (bus B), d'après le VDP2 du cœur MiSTer
   (VDP2.sv : le processeur n'a la VRAM qu'aux créneaux que les plans ne prennent pas) simulé par
   Verilator, son bus B piloté comme la SCU le pilote (outils/temps-sh7604/bbus, bbus.cpp ; mesures
   et méthode dans docs/BUS_CYCLE_ETAPE_D.md). Mednafen (vdp2.cpp, RecalcVRAMPenalty) n'ajoute aux
   accès du processeur qu'une pénalité moyenne (0 à 4 cycles selon le nombre de créneaux pris, et
   seulement pour le DMA de la SCU) : il diffère de MiSTer, MiSTer est retenu.
   Mesures (320 points, NTSC ; un créneau d'accès par point = 4 cycles du SH-2) :
   - VRAM libre : demande (REQ) -> prêt (RDY) = 10 - p cycles, p = phase de la demande dans le
     point (0 à 3) ;
   - lecture des plans d'une ligne affichée : points 403 à 426 de la ligne d'avant puis 0 à 303
     (noms de motif, défilement vertical) et 407 à 307 (caractères) ; créneau du point d : T0 à T7 =
     (d - 3) mod 8 à partir du point 397, d mod 8 avant (CELLX) ; il est pris quand son code (CYCxx)
     lit un plan allumé : 0-3 noms de motif, 4-7 caractères de NBG0-3, C-D défilement vertical ;
     E (processeur) et F (rien) sont libres ; chaque créneau pris coûte 4 cycles ; tous pris :
     attente jusqu'au point 304 (1306 cycles au plus) ;
   - VRAM A ou B : il faut un créneau libre dans A0 et A1 (ou B0 et B1) à la fois ; banc séparé
     (RAMCTL VRAMD, VRBMD) : un code F interdit le créneau (VCP_NA) du point 403 au point 319, et
     pendant la lecture des plans le créneau précédent doit être libre aussi (VRAMA_ALLOW) ; RBG0 prend
     tout banc que RAMCTL (RDBS) lui donne ;
   - sur toute ligne : points 320 à 323, 392 et 400 à 402 pris (lectures hors affichage, avec ou sans
     plan).
   Le modèle redonne les 1980 mesures de neuf réglages (modele.py, même calcul en Python).
   Repère de temps : l'interruption de début de retour de ligne (Vdp2HBlankIN_It, 1164 cycles après
   le début de la ligne dans yabause.c) tombe au point 323 (HBLANK de MiSTer, HCT = 143H) : le début
   de ligne de Kronos est au point 32. À FAIRE : haute résolution (640/704 points : deux créneaux
   par point, T0-T3), écritures (posées dans le VDP2 : non mesurées, voir le document), RBG1. */
static u32 vdp2LineStart;   // instant (cycles de l'image) du début de la ligne en cours
static int vdp2Line;        // ligne en cours (yabsys.LineCount)
void Vdp2BusLineStart(u32 t, int line) { vdp2LineStart = t; vdp2Line = line; }
static int vdp2SlotBusy(int bank, int d, int line) {
  const Vdp2 *r = Vdp2Regs;
  const int part = (r->RAMCTL >> (8 + bank)) & 1;
  int slot, b;
  if (((d >= 320) && (d <= 323)) || ((d >= 400) && (d <= 402)) || (d == 392)) return 1;
  if (!(r->TVMD & 0x8000) || (r->TVMD & 0x2)) return 0;          // affichage éteint ; haute résolution : À FAIRE
  if (d >= 397) line++;                                           // la fin de ligne lit la ligne suivante
  if (line >= yabsys.VBlankLineCount && line < yabsys.MaxLineCount) return 0;   // retour de trame
  if ((d >= 403 || d < 304) && (r->BGON & 0x10) && ((r->RAMCTL >> (bank * 4)) & 0xF)) return 1;   // RBG0 (RDBS)
  slot = (d >= 397) ? ((d - 3) & 7) : (d & 7);
  for (b = bank * 2; b < bank * 2 + 2; b++) {
    const u16 *cyc = &r->CYCA0L + ((b & 1) && !part ? b - 1 : b) * 2;   // A1/B1 non séparés : codes de A0/B0
    const int code = (cyc[slot >> 2] >> (12 - 4 * (slot & 3))) & 0xF;
    int k, win;
    if (code <= 3) { k = code; win = (d >= 403 || d < 304); }                   // noms de motif
    else if (code <= 7) { k = code & 3; win = (d >= 407 || d < 308); }          // caractères
    else if (code == 0xC || code == 0xD) { k = code - 0xC; win = (d >= 403 || d < 304); }   // défilement vertical
    else {
      if (part && code == 0xF && (d >= 403 || d < 320)) return 1;               // banc séparé : F interdit
      continue;
    }
    if (win && ((r->BGON >> k) & 1)) return 1;
  }
  return 0;
}
static int vdp2SlotFree(int bank, int d, int line) {
  if (vdp2SlotBusy(bank, d, line)) return 0;
  // banc séparé (RAMCTL VRAMD/VRBMD) : le créneau précédent doit être libre aussi (VRAMA_ALLOW)
  if (((Vdp2Regs->RAMCTL >> (8 + bank)) & 1) && (d >= 403 || d < 304))
    return !(d > 0 ? vdp2SlotBusy(bank, d - 1, line) : vdp2SlotBusy(bank, 426, line - 1));
  return 1;
}
/* Cycles entre la demande (REQ_N du bus B) et le prêt (RDY_N) d'une lecture de la VRAM du VDP2
   à l'instant t (cycles de l'image). */
u32 Vdp2VramReadWait(u32 t, u32 addr) {
  const u32 dt = t - vdp2LineStart;
  int d = (int)(dt >> 2) + 32, line = vdp2Line, n = 0;
  const int bank = (addr >> 18) & 1;
  if (Vdp2Regs == NULL) return 0;
  while (d >= 427) { d -= 427; line++; }
  while (!vdp2SlotFree(bank, d, line) && n < 512) { n++; if (++d >= 427) { d = 0; line++; } }
  return 10 - (dt & 3) + 4 * (u32)n;
}

int Vdp2Init(void) {
   if ((Vdp2Regs = (Vdp2 *) calloc(1, sizeof(Vdp2))) == NULL)
      return -1;

   if ((Vdp2Ram = T1MemoryInit(0x100000)) == NULL)
      return -1;

   if ((Vdp2ColorRam = T2MemoryInit(0x1000)) == NULL)
      return -1;

   Vdp2Reset();
   SH2VramWaitHook = Vdp2VramReadWait;

   memset(Vdp2ColorRam, 0xFF, 0x1000);
   g_vdp2_msg_resync = 1;
   nbAddrToUpdate = 1;
   syncVDP2ColorLine(0);

   return 0;
}

//////////////////////////////////////////////////////////////////////////////

void Vdp2DeInit(void) {
   if (Vdp2Regs)
      free(Vdp2Regs);
   Vdp2Regs = NULL;

   if (Vdp2Ram)
      T1MemoryDeInit(Vdp2Ram);
   Vdp2Ram = NULL;

   if (Vdp2ColorRam)
      T2MemoryDeInit(Vdp2ColorRam);
   Vdp2ColorRam = NULL;
}

//////////////////////////////////////////////////////////////////////////////

static unsigned long nextFrameTime = 0;

void Vdp2Reset(void) {
   Vdp2Regs->TVMD = 0x0000;
   Vdp2Regs->EXTEN = 0x0000;
   Vdp2Regs->TVSTAT = Vdp2Regs->TVSTAT & 0x1;
   Vdp2Regs->VRSIZE = 0x0000; // fix me(version should be set)
   Vdp2Regs->RAMCTL = 0x0000;
   Vdp2Regs->BGON = 0x0000;
   Vdp2Regs->CHCTLA = 0x0000;
   Vdp2Regs->CHCTLB = 0x0000;
   Vdp2Regs->BMPNA = 0x0000;
   Vdp2Regs->MPOFN = 0x0000;
   Vdp2Regs->MPABN2 = 0x0000;
   Vdp2Regs->MPCDN2 = 0x0000;
   Vdp2Regs->SCXIN0 = 0x0000;
   Vdp2Regs->SCXDN0 = 0x0000;
   Vdp2Regs->SCYIN0 = 0x0000;
   Vdp2Regs->SCYDN0 = 0x0000;
   Vdp2Regs->ZMXN0.all = 0x00000000;
   Vdp2Regs->ZMYN0.all = 0x00000000;
   Vdp2Regs->SCXIN1 = 0x0000;
   Vdp2Regs->SCXDN1 = 0x0000;
   Vdp2Regs->SCYIN1 = 0x0000;
   Vdp2Regs->SCYDN1 = 0x0000;
   Vdp2Regs->ZMXN1.all = 0x00000000;
   Vdp2Regs->ZMYN1.all = 0x00000000;
   Vdp2Regs->SCXN2 = 0x0000;
   Vdp2Regs->SCYN2 = 0x0000;
   Vdp2Regs->SCXN3 = 0x0000;
   Vdp2Regs->SCYN3 = 0x0000;
   Vdp2Regs->ZMCTL = 0x0000;
   Vdp2Regs->SCRCTL = 0x0000;
   Vdp2Regs->VCSTA.all = 0x00000000;
   Vdp2Regs->BKTAU = 0x0000;
   Vdp2Regs->BKTAL = 0x0000;
   Vdp2Regs->RPMD = 0x0000;
   Vdp2Regs->RPRCTL = 0x0000;
   Vdp2Regs->KTCTL = 0x0000;
   Vdp2Regs->KTAOF = 0x0000;
   Vdp2Regs->OVPNRA = 0x0000;
   Vdp2Regs->OVPNRB = 0x0000;
   Vdp2Regs->WPSX0 = 0x0000;
   Vdp2Regs->WPSY0 = 0x0000;
   Vdp2Regs->WPEX0 = 0x0000;
   Vdp2Regs->WPEY0 = 0x0000;
   Vdp2Regs->WPSX1 = 0x0000;
   Vdp2Regs->WPSY1 = 0x0000;
   Vdp2Regs->WPEX1 = 0x0000;
   Vdp2Regs->WPEY1 = 0x0000;
   Vdp2Regs->WCTLA = 0x0000;
   Vdp2Regs->WCTLB = 0x0000;
   Vdp2Regs->WCTLC = 0x0000;
   Vdp2Regs->WCTLD = 0x0000;
   Vdp2Regs->SPCTL = 0x0000;
   Vdp2Regs->SDCTL = 0x0000;
   Vdp2Regs->CRAOFA = 0x0000;
   Vdp2Regs->CRAOFB = 0x0000;
   Vdp2Regs->LNCLEN = 0x0000;
   Vdp2Regs->SFPRMD = 0x0000;
   Vdp2Regs->CCCTL = 0x0000;
   Vdp2Regs->SFCCMD = 0x0000;
   Vdp2Regs->PRISA = 0x0000;
   Vdp2Regs->PRISB = 0x0000;
   Vdp2Regs->PRISC = 0x0000;
   Vdp2Regs->PRISD = 0x0000;
   Vdp2Regs->PRINA = 0x0000;
   Vdp2Regs->PRINB = 0x0000;
   Vdp2Regs->PRIR = 0x0000;
   Vdp2Regs->CCRNA = 0x0000;
   Vdp2Regs->CCRNB = 0x0000;
   Vdp2Regs->CLOFEN = 0x0000;
   Vdp2Regs->CLOFSL = 0x0000;
   Vdp2Regs->COAR = 0x0000;
   Vdp2Regs->COAG = 0x0000;
   Vdp2Regs->COAB = 0x0000;
   Vdp2Regs->COBR = 0x0000;
   Vdp2Regs->COBG = 0x0000;
   Vdp2Regs->COBB = 0x0000;

   yabsys.VBlankLineCount = 225;
   Vdp2Internal.ColorMode = 0;

   Vdp2External.disptoggle = 0xFF;

   nextFrameTime = 0;
   updateCyclePattern();
}

//////////////////////////////////////////////////////////////////////////////

static int checkFrameSkip(void) {
#if 0
  int ret = 0;
  if (isAutoFrameSkip() != 0) return ret;
  unsigned long now = YabauseGetTicks();
  if (nextFrameTime == 0) nextFrameTime = YabauseGetTicks();
  if(nextFrameTime < now) ret = 1;
  return ret;
#endif
  return !(yabsys.frame_count % (yabsys.skipframe+1) == 0);
}

static void updateCyclePattern() {
  int i = 0;
  Vdp2External.AC_VRAM[0][0] = (Vdp2Regs->CYCA0L >> 12) & 0x0F;
  Vdp2External.AC_VRAM[0][1] = (Vdp2Regs->CYCA0L >> 8) & 0x0F;
  Vdp2External.AC_VRAM[0][2] = (Vdp2Regs->CYCA0L >> 4) & 0x0F;
  Vdp2External.AC_VRAM[0][3] = (Vdp2Regs->CYCA0L >> 0) & 0x0F;
  Vdp2External.AC_VRAM[0][4] = (Vdp2Regs->CYCA0U >> 12) & 0x0F;
  Vdp2External.AC_VRAM[0][5] = (Vdp2Regs->CYCA0U >> 8) & 0x0F;
  Vdp2External.AC_VRAM[0][6] = (Vdp2Regs->CYCA0U >> 4) & 0x0F;
  Vdp2External.AC_VRAM[0][7] = (Vdp2Regs->CYCA0U >> 0) & 0x0F;

  if (Vdp2Regs->RAMCTL & 0x100) {
    int fcnt = 0;
    Vdp2External.AC_VRAM[1][0] = (Vdp2Regs->CYCA1L >> 12) & 0x0F;
    Vdp2External.AC_VRAM[1][1] = (Vdp2Regs->CYCA1L >> 8) & 0x0F;
    Vdp2External.AC_VRAM[1][2] = (Vdp2Regs->CYCA1L >> 4) & 0x0F;
    Vdp2External.AC_VRAM[1][3] = (Vdp2Regs->CYCA1L >> 0) & 0x0F;
    Vdp2External.AC_VRAM[1][4] = (Vdp2Regs->CYCA1U >> 12) & 0x0F;
    Vdp2External.AC_VRAM[1][5] = (Vdp2Regs->CYCA1U >> 8) & 0x0F;
    Vdp2External.AC_VRAM[1][6] = (Vdp2Regs->CYCA1U >> 4) & 0x0F;
    Vdp2External.AC_VRAM[1][7] = (Vdp2Regs->CYCA1U >> 0) & 0x0F;

  }
  else {
    Vdp2External.AC_VRAM[1][0] = Vdp2External.AC_VRAM[0][0];
    Vdp2External.AC_VRAM[1][1] = Vdp2External.AC_VRAM[0][1];
    Vdp2External.AC_VRAM[1][2] = Vdp2External.AC_VRAM[0][2];
    Vdp2External.AC_VRAM[1][3] = Vdp2External.AC_VRAM[0][3];
    Vdp2External.AC_VRAM[1][4] = Vdp2External.AC_VRAM[0][4];
    Vdp2External.AC_VRAM[1][5] = Vdp2External.AC_VRAM[0][5];
    Vdp2External.AC_VRAM[1][6] = Vdp2External.AC_VRAM[0][6];
    Vdp2External.AC_VRAM[1][7] = Vdp2External.AC_VRAM[0][7];
  }

  Vdp2External.AC_VRAM[2][0] = (Vdp2Regs->CYCB0L >> 12) & 0x0F;
  Vdp2External.AC_VRAM[2][1] = (Vdp2Regs->CYCB0L >> 8) & 0x0F;
  Vdp2External.AC_VRAM[2][2] = (Vdp2Regs->CYCB0L >> 4) & 0x0F;
  Vdp2External.AC_VRAM[2][3] = (Vdp2Regs->CYCB0L >> 0) & 0x0F;
  Vdp2External.AC_VRAM[2][4] = (Vdp2Regs->CYCB0U >> 12) & 0x0F;
  Vdp2External.AC_VRAM[2][5] = (Vdp2Regs->CYCB0U >> 8) & 0x0F;
  Vdp2External.AC_VRAM[2][6] = (Vdp2Regs->CYCB0U >> 4) & 0x0F;
  Vdp2External.AC_VRAM[2][7] = (Vdp2Regs->CYCB0U >> 0) & 0x0F;

  if (Vdp2Regs->RAMCTL & 0x200) {
    int fcnt = 0;
    Vdp2External.AC_VRAM[3][0] = (Vdp2Regs->CYCB1L >> 12) & 0x0F;
    Vdp2External.AC_VRAM[3][1] = (Vdp2Regs->CYCB1L >> 8) & 0x0F;
    Vdp2External.AC_VRAM[3][2] = (Vdp2Regs->CYCB1L >> 4) & 0x0F;
    Vdp2External.AC_VRAM[3][3] = (Vdp2Regs->CYCB1L >> 0) & 0x0F;
    Vdp2External.AC_VRAM[3][4] = (Vdp2Regs->CYCB1U >> 12) & 0x0F;
    Vdp2External.AC_VRAM[3][5] = (Vdp2Regs->CYCB1U >> 8) & 0x0F;
    Vdp2External.AC_VRAM[3][6] = (Vdp2Regs->CYCB1U >> 4) & 0x0F;
    Vdp2External.AC_VRAM[3][7] = (Vdp2Regs->CYCB1U >> 0) & 0x0F;
  }
  else {
    Vdp2External.AC_VRAM[3][0] = Vdp2External.AC_VRAM[2][0];
    Vdp2External.AC_VRAM[3][1] = Vdp2External.AC_VRAM[2][1];
    Vdp2External.AC_VRAM[3][2] = Vdp2External.AC_VRAM[2][2];
    Vdp2External.AC_VRAM[3][3] = Vdp2External.AC_VRAM[2][3];
    Vdp2External.AC_VRAM[3][4] = Vdp2External.AC_VRAM[2][4];
    Vdp2External.AC_VRAM[3][5] = Vdp2External.AC_VRAM[2][5];
    Vdp2External.AC_VRAM[3][6] = Vdp2External.AC_VRAM[2][6];
    Vdp2External.AC_VRAM[3][7] = Vdp2External.AC_VRAM[2][7];
  }
  //unblock Bank
  vdp2RamAccessCPUCheck(VDP2_VRAM_A0);
  vdp2RamAccessCPUCheck(VDP2_VRAM_A1);
  vdp2RamAccessCPUCheck(VDP2_VRAM_B0);
  vdp2RamAccessCPUCheck(VDP2_VRAM_B1);
}

void resetFrameSkip(void) {
  nextFrameTime = 0;
}

void Vdp2VBlankIN_It(void) {
  Vdp2Regs->TVSTAT |= 0x0008;
  ScuSendVBlankIN();
}

void Vdp2VBlankIN(void) {
  FRAMELOG("***** VIN *****");

  if (Vdp2Regs->EXTEN & 0x200) // Should be revised for accuracy(should occur only occur on the line it happens at, etc.)
  {
    if ((SmpcRegs->EXLE & 0x8) == 0){
      // Use unused bit to detect latch already done
      // Only Latch if EXLTEN is enabled
      if (SmpcRegs->EXLE & 0x1){
        Vdp2SendExternalLatch(((PORTDATA1.data[2] & 0x40) == 0), (PORTDATA1.data[3]<<8)|PORTDATA1.data[4], (PORTDATA1.data[5]<<8)|PORTDATA1.data[6]);
      }
      if (SmpcRegs->EXLE & 0x2){
        Vdp2SendExternalLatch(((PORTDATA2.data[2] & 0x40) == 0), (PORTDATA2.data[3]<<8)|PORTDATA2.data[4], (PORTDATA2.data[5]<<8)|PORTDATA2.data[6]);
      }
      SmpcRegs->EXLE |= 0x8;
    }
  }

   /* this should be done after a frame change or a plot trigger */

   /* I'm not 100% sure about this, but it seems that when using manual change
   we should swap framebuffers in the "next field" and thus, clear the CEF...
   now we're lying a little here as we're not swapping the framebuffers. */
   //if (Vdp1External.manualchange) Vdp1Regs->EDSR >>= 1;

   if (checkFrameSkip() != 0) {
     dropFrameDisplay();
     isSkipped = 1;
   } else {
     struct timespec t0_, t1_;
     clock_gettime(CLOCK_MONOTONIC, &t0_);
     VIDCore->Vdp2Draw();
     clock_gettime(CLOCK_MONOTONIC, &t1_);
     g_tm_vdp2_ns += (unsigned long long)(t1_.tv_sec - t0_.tv_sec) * 1000000000ull + (t1_.tv_nsec - t0_.tv_nsec);
     isSkipped = 0;
   }
   nextFrameTime  += yabsys.OneFrameTime;

   VIDCore->Sync();

}

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////


void Vdp2HBlankIN_It(void) {
  if (yabsys.LineCount < yabsys.VBlankLineCount) {
    Vdp2Regs->TVSTAT |= 0x0004;
    ScuSendHBlankIN();
  }
  SH2UpdateABusAccess(MSH2, 0);
  SH2UpdateABusAccess(SSH2, 0);
  SH2ClearCPUConcurrency(MSH2, VDP2_RAM_LOCK);
  SH2ClearCPUConcurrency(SSH2, VDP2_RAM_LOCK);
}
void Vdp2HBlankIN(void) {

  if (yabsys.LineCount < yabsys.VBlankLineCount) {
    u32 cell_scroll_table_start_addr = (Vdp2Regs->VCSTA.all & 0x7FFFE) << 1;
    memcpy(Vdp2Lines + yabsys.LineCount, Vdp2Regs, sizeof(Vdp2));
    for (int i = 0; i < 88; i++)
    {
      cell_scroll_data[yabsys.LineCount].data[i] = Vdp2RamReadLong(NULL, Vdp2Ram, cell_scroll_table_start_addr + i * 4);
    }
    if (g_vdp2_line_hook) g_vdp2_line_hook(yabsys.LineCount);
  } else {
// Fix : Function doesn't exist without those defines
  if (isSkipped == 0) {
    struct timespec t0_, t1_;
    clock_gettime(CLOCK_MONOTONIC, &t0_);
    waitVdp2DrawScreensEnd(yabsys.LineCount == yabsys.VBlankLineCount);
    clock_gettime(CLOCK_MONOTONIC, &t1_);
    g_tm_compose_ns += (unsigned long long)(t1_.tv_sec - t0_.tv_sec) * 1000000000ull + (t1_.tv_nsec - t0_.tv_nsec);
  }
  }
}

extern int vdp1_clock;
void Vdp2StartVisibleLine(void) {
  if(yabsys.LineCount == 0) {
    //Mettre a jour la texture des index.
    //Copier la ligne 0 avec la derniere ligne
    if ((_Ygl->colorRamIndex!= 0)||(nbAddrToUpdate != 0)) {
      syncVDP2ColorLine(0);
      memset(_Ygl->colorRamIndexFull,0,512);
      nbAddrToUpdate = 0;
    }
  } else {
    _Ygl->colorRamIndexFull[yabsys.LineCount] = _Ygl->colorRamIndex;
    if (nbAddrToUpdate != 0){
      syncVDP2ColorLine(++_Ygl->colorRamIndex);
      nbAddrToUpdate = 0;
    }
  }

  if (yabsys.LineCount < yabsys.VBlankLineCount)
  {
    Vdp2Regs->TVSTAT &= ~0x0004;
  }
  if (yabsys.LineCount == 1) {
    updateCyclePattern();
  }
  if (yabsys.LineCount == yabsys.VBlankLineCount) {
    SH2SetVRamAccess(MSH2, VDP2_RAM_LOCK);
    SH2SetVRamAccess(SSH2, VDP2_RAM_LOCK);
    for (int bank = 0; bank < 4; bank++)
      vdp2RamAccessCPUCheck(bank);
  }
}

//////////////////////////////////////////////////////////////////////////////

Vdp2 * Vdp2RestoreRegs(int line, Vdp2* lines) {
   return line > 270 ? NULL : lines + line;
}

//////////////////////////////////////////////////////////////////////////////
void Vdp2VBlankOUT_It(void) {
  Vdp2Regs->TVSTAT = ((Vdp2Regs->TVSTAT & ~0x0008) & ~0x0002) | (vdp2_is_odd_frame << 1);
  ScuSendVBlankOUT();
}
void Vdp2VBlankOUT(void) {

  g_frame_count++;
  yabsys.VBlankLineCount = 225+(Vdp2Regs->TVMD & 0x30);
  if (yabsys.VBlankLineCount > 256) yabsys.VBlankLineCount = 256;

  FRAMELOG("***** VOUT %d *****", g_frame_count);

   if (_Ygl->interlace == NORMAL_INTERLACE){
     vdp2_is_odd_frame = 1;
   }else{ // p02_50.htm#TVSTAT_
     if (vdp2_is_odd_frame)
       vdp2_is_odd_frame = 0;
     else
       vdp2_is_odd_frame = 1;
   }

}

//////////////////////////////////////////////////////////////////////////////

void Vdp2SendExternalLatch(int trigger, int hcnt, int vcnt)
{
  if (trigger) {
    Vdp2Regs->HCNT = hcnt << 1; //pourquoi?
    Vdp2Regs->VCNT = vcnt;
    Vdp2Regs->TVSTAT |= 0x200;
  }
}

//////////////////////////////////////////////////////////////////////////////

u8 FASTCALL Vdp2ReadByte(SH2_struct *context, u8* mem, u32 addr) {
   YuiMsg("Non supported VDP2 register byte read = %08X\n", addr);
   addr &= 0x1FF;
   return 0;
}

//////////////////////////////////////////////////////////////////////////////

u16 FASTCALL Vdp2ReadWord(SH2_struct *context, u8* mem, u32 addr) {
  LOG("VDP2 register long read = %08X\n", addr);
   addr &= 0x1FF;

   switch (addr)
   {
      case 0x000:
         return Vdp2Regs->TVMD;
      case 0x002:
         if (!(Vdp2Regs->EXTEN & 0x200))
         {
            // Latch HV counter on read
            // Vdp2Regs->HCNT = (yabsys.DecilineCount * _Ygl->rwidth / DECILINE_STEP) << 1;
            Vdp2Regs->VCNT = yabsys.LineCount;
            Vdp2Regs->TVSTAT |= 0x200;
         }

         return Vdp2Regs->EXTEN;
      case 0x004:
      {
         u16 tvstat = Vdp2Regs->TVSTAT;

         // Clear External latch and sync flags
         Vdp2Regs->TVSTAT &= 0xFCFF;

         // if TVMD's DISP bit is cleared, TVSTAT's VBLANK bit is always set
         if ((Vdp2Regs->TVMD & 0x8000)!=0)
            return tvstat;
         else
            return (tvstat | 0x8);
      }
      case 0x006:
         return Vdp2Regs->VRSIZE;
      case 0x008:
		    return Vdp2Regs->HCNT;
      case 0x00A:
         return Vdp2Regs->VCNT;
     case 0x00E:
        return Vdp2Regs->RAMCTL;
      default:
      {
         YuiMsg("Unhandled VDP2 word read: %08X\n", addr);
         break;
      }
   }

   return 0;
}

//////////////////////////////////////////////////////////////////////////////

u32 FASTCALL Vdp2ReadLong(SH2_struct *context, u8* mem, u32 addr) {
   LOG("VDP2 register long read = %08X\n", addr);
   addr &= 0x1FF;
   u16 hi = Vdp2ReadWord(context, mem, addr);
   u16 lo = Vdp2ReadWord(context, mem, addr+2);
   return (hi<<16)|lo;
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL Vdp2WriteByte(SH2_struct *context, u8* mem, u32 addr, UNUSED u8 val) {
   LOG("VDP2 register byte write = %08X\n", addr);
   addr &= 0x1FF;
}

void FASTCALL Vdp2WriteWord(SH2_struct *context, u8* mem, u32 addr, u16 val) {
   addr &= 0x1FF;
   switch (addr)
   {
      case 0x000:
         Vdp2Regs->TVMD = val;
         if ((yabsys.LineCount < yabsys.VBlankLineCount) && (yabsys.LineCount < 225+(Vdp2Regs->TVMD & 0x30)) && ((Vdp2Regs->TVMD & 0x30)<(yabsys.VBlankLineCount - 225))) {
           //Safe to change right now
           yabsys.VBlankLineCount = 225+(Vdp2Regs->TVMD & 0x30);
           if (yabsys.VBlankLineCount > 256) yabsys.VBlankLineCount = 256;
         }
         Vdp1SetRaster(Vdp2Regs->TVMD & 0x1);
         updateCyclePattern();
         return;
      case 0x002:
         Vdp2Regs->EXTEN = val;
         return;
      case 0x004:
         // TVSTAT is read-only
         return;
      case 0x006:
         Vdp2Regs->VRSIZE = val;
         return;
      case 0x008:
         // HCNT is read-only
         return;
      case 0x00A:
         // VCNT is read-only
         return;
      case 0x00C:
         // Reserved
         return;
      case 0x00E:
         Vdp2Regs->RAMCTL = val;
         if (Vdp2Internal.ColorMode != ((val >> 12) & 0x3) ) {
           Vdp2Internal.ColorMode = (val >> 12) & 0x3;
           //A EXTRAIRE
           nbAddrToUpdate = 1;
         }
         updateCyclePattern();
         return;
      case 0x010:
         Vdp2Regs->CYCA0L = val;
         updateCyclePattern();
         return;
      case 0x012:
         Vdp2Regs->CYCA0U = val;
         updateCyclePattern();
         return;
      case 0x014:
         Vdp2Regs->CYCA1L = val;
         updateCyclePattern();
         return;
      case 0x016:
         Vdp2Regs->CYCA1U = val;
         updateCyclePattern();
         return;
      case 0x018:
         Vdp2Regs->CYCB0L = val;
         updateCyclePattern();
         return;
      case 0x01A:
         Vdp2Regs->CYCB0U = val;
         updateCyclePattern();
         return;
      case 0x01C:
         Vdp2Regs->CYCB1L = val;
         updateCyclePattern();
         return;
      case 0x01E:
         Vdp2Regs->CYCB1U = val;
         updateCyclePattern();
         return;
      case 0x020:
         Vdp2Regs->BGON = val;
         updateCyclePattern();
         return;
      case 0x022:
         Vdp2Regs->MZCTL = val;
         return;
      case 0x024:
         Vdp2Regs->SFSEL = val;
         return;
      case 0x026:
         Vdp2Regs->SFCODE = val;
         return;
      case 0x028:
         Vdp2Regs->CHCTLA = val;
         return;
      case 0x02A:
         Vdp2Regs->CHCTLB = val;
         return;
      case 0x02C:
         Vdp2Regs->BMPNA = val;
         return;
      case 0x02E:
         Vdp2Regs->BMPNB = val;
         return;
      case 0x030:
         Vdp2Regs->PNCN0 = val;
         return;
      case 0x032:
         Vdp2Regs->PNCN1 = val;
         return;
      case 0x034:
         Vdp2Regs->PNCN2 = val;
         return;
      case 0x036:
         Vdp2Regs->PNCN3 = val;
         return;
      case 0x038:
         Vdp2Regs->PNCR = val;
         return;
      case 0x03A:
         Vdp2Regs->PLSZ = val;
         return;
      case 0x03C:
         Vdp2Regs->MPOFN = val;
         return;
      case 0x03E:
         Vdp2Regs->MPOFR = val;
         return;
      case 0x040:
         Vdp2Regs->MPABN0 = val;
         return;
      case 0x042:
         Vdp2Regs->MPCDN0 = val;
         return;
      case 0x044:
         Vdp2Regs->MPABN1 = val;
         return;
      case 0x046:
         Vdp2Regs->MPCDN1 = val;
         return;
      case 0x048:
         Vdp2Regs->MPABN2 = val;
         return;
      case 0x04A:
         Vdp2Regs->MPCDN2 = val;
         return;
      case 0x04C:
         Vdp2Regs->MPABN3 = val;
         return;
      case 0x04E:
         Vdp2Regs->MPCDN3 = val;
         return;
      case 0x050:
         Vdp2Regs->MPABRA = val;
         return;
      case 0x052:
         Vdp2Regs->MPCDRA = val;
         return;
      case 0x054:
         Vdp2Regs->MPEFRA = val;
         return;
      case 0x056:
         Vdp2Regs->MPGHRA = val;
         return;
      case 0x058:
         Vdp2Regs->MPIJRA = val;
         return;
      case 0x05A:
         Vdp2Regs->MPKLRA = val;
         return;
      case 0x05C:
         Vdp2Regs->MPMNRA = val;
         return;
      case 0x05E:
         Vdp2Regs->MPOPRA = val;
         return;
      case 0x060:
         Vdp2Regs->MPABRB = val;
         return;
      case 0x062:
         Vdp2Regs->MPCDRB = val;
         return;
      case 0x064:
         Vdp2Regs->MPEFRB = val;
         return;
      case 0x066:
         Vdp2Regs->MPGHRB = val;
         return;
      case 0x068:
         Vdp2Regs->MPIJRB = val;
         return;
      case 0x06A:
         Vdp2Regs->MPKLRB = val;
         return;
      case 0x06C:
         Vdp2Regs->MPMNRB = val;
         return;
      case 0x06E:
         Vdp2Regs->MPOPRB = val;
         return;
      case 0x070:
         Vdp2Regs->SCXIN0 = val;
         return;
      case 0x072:
         Vdp2Regs->SCXDN0 = val;
         return;
      case 0x074:
         Vdp2Regs->SCYIN0 = val;
         return;
      case 0x076:
         Vdp2Regs->SCYDN0 = val;
         return;
      case 0x078:
         Vdp2Regs->ZMXN0.part.I = val;
         return;
      case 0x07A:
         Vdp2Regs->ZMXN0.part.D = val;
         return;
      case 0x07C:
         Vdp2Regs->ZMYN0.part.I = val;
         return;
      case 0x07E:
         Vdp2Regs->ZMYN0.part.D = val;
         return;
      case 0x080:
         Vdp2Regs->SCXIN1 = val;
         return;
      case 0x082:
         Vdp2Regs->SCXDN1 = val;
         return;
      case 0x084:
         Vdp2Regs->SCYIN1 = val;
         return;
      case 0x086:
         Vdp2Regs->SCYDN1 = val;
         return;
      case 0x088:
         Vdp2Regs->ZMXN1.part.I = val;
         return;
      case 0x08A:
         Vdp2Regs->ZMXN1.part.D = val;
         return;
      case 0x08C:
         Vdp2Regs->ZMYN1.part.I = val;
         return;
      case 0x08E:
         Vdp2Regs->ZMYN1.part.D = val;
         return;
      case 0x090:
         Vdp2Regs->SCXN2 = val;
         return;
      case 0x092:
         Vdp2Regs->SCYN2 = val;
         return;
      case 0x094:
         Vdp2Regs->SCXN3 = val;
         return;
      case 0x096:
         Vdp2Regs->SCYN3 = val;
         return;
      case 0x098:
         Vdp2Regs->ZMCTL = val;
         return;
      case 0x09A:
         Vdp2Regs->SCRCTL = val;
         return;
      case 0x09C:
         Vdp2Regs->VCSTA.part.U = val;
         return;
      case 0x09E:
         Vdp2Regs->VCSTA.part.L = val;
         return;
      case 0x0A0:
         Vdp2Regs->LSTA0.part.U = val;
         return;
      case 0x0A2:
         Vdp2Regs->LSTA0.part.L = val;
         return;
      case 0x0A4:
         Vdp2Regs->LSTA1.part.U = val;
         return;
      case 0x0A6:
         Vdp2Regs->LSTA1.part.L = val;
         return;
      case 0x0A8:
         Vdp2Regs->LCTA.part.U = val;
         return;
      case 0x0AA:
         Vdp2Regs->LCTA.part.L = val;
         return;
      case 0x0AC:
         Vdp2Regs->BKTAU = val;
         return;
      case 0x0AE:
         Vdp2Regs->BKTAL = val;
         return;
      case 0x0B0:
         Vdp2Regs->RPMD = val;
         return;
      case 0x0B2:
         Vdp2Regs->RPRCTL = val;
         return;
      case 0x0B4:
         Vdp2Regs->KTCTL = val;
         return;
      case 0x0B6:
         Vdp2Regs->KTAOF = val;
         return;
      case 0x0B8:
         Vdp2Regs->OVPNRA = val;
         return;
      case 0x0BA:
         Vdp2Regs->OVPNRB = val;
         return;
      case 0x0BC:
         Vdp2Regs->RPTA.part.U = val;
         return;
      case 0x0BE:
         Vdp2Regs->RPTA.part.L = val;
         return;
      case 0x0C0:
         Vdp2Regs->WPSX0 = val;
         return;
      case 0x0C2:
         Vdp2Regs->WPSY0 = val;
         return;
      case 0x0C4:
         Vdp2Regs->WPEX0 = val;
         return;
      case 0x0C6:
         Vdp2Regs->WPEY0 = val;
         return;
      case 0x0C8:
         Vdp2Regs->WPSX1 = val;
         return;
      case 0x0CA:
         Vdp2Regs->WPSY1 = val;
         return;
      case 0x0CC:
         Vdp2Regs->WPEX1 = val;
         return;
      case 0x0CE:
         Vdp2Regs->WPEY1 = val;
         return;
      case 0x0D0:
         Vdp2Regs->WCTLA = val;
         return;
      case 0x0D2:
         Vdp2Regs->WCTLB = val;
         return;
      case 0x0D4:
         Vdp2Regs->WCTLC = val;
         return;
      case 0x0D6:
         Vdp2Regs->WCTLD = val;
         return;
      case 0x0D8:
         Vdp2Regs->LWTA0.part.U = val;
         return;
      case 0x0DA:
         Vdp2Regs->LWTA0.part.L = val;
         return;
      case 0x0DC:
         Vdp2Regs->LWTA1.part.U = val;
         return;
      case 0x0DE:
         Vdp2Regs->LWTA1.part.L = val;
         return;
      case 0x0E0:
         Vdp2Regs->SPCTL = val;
         return;
      case 0x0E2:
         Vdp2Regs->SDCTL = val;
         return;
      case 0x0E4:
         Vdp2Regs->CRAOFA = val;
         return;
      case 0x0E6:
         Vdp2Regs->CRAOFB = val;
         return;
      case 0x0E8:
         Vdp2Regs->LNCLEN = val;
         return;
      case 0x0EA:
         Vdp2Regs->SFPRMD = val;
         return;
      case 0x0EC:
         Vdp2Regs->CCCTL = val;
         return;
      case 0x0EE:
         Vdp2Regs->SFCCMD = val;
         return;
      case 0x0F0:
         Vdp2Regs->PRISA = val;
         return;
      case 0x0F2:
         Vdp2Regs->PRISB = val;
         return;
      case 0x0F4:
         Vdp2Regs->PRISC = val;
         return;
      case 0x0F6:
         Vdp2Regs->PRISD = val;
         return;
      case 0x0F8:
         Vdp2Regs->PRINA = val;
         return;
      case 0x0FA:
         Vdp2Regs->PRINB = val;
         return;
      case 0x0FC:
         Vdp2Regs->PRIR = val;
         return;
      case 0x0FE:
         // Reserved
         return;
      case 0x100:
         Vdp2Regs->CCRSA = val;
         return;
      case 0x102:
         Vdp2Regs->CCRSB = val;
         return;
      case 0x104:
         Vdp2Regs->CCRSC = val;
         return;
      case 0x106:
         Vdp2Regs->CCRSD = val;
         return;
      case 0x108:
         Vdp2Regs->CCRNA = val;
         return;
      case 0x10A:
         Vdp2Regs->CCRNB = val;
         return;
      case 0x10C:
         Vdp2Regs->CCRR = val;
         return;
      case 0x10E:
         Vdp2Regs->CCRLB = val;
         return;
      case 0x110:
         Vdp2Regs->CLOFEN = val;
         return;
      case 0x112:
         Vdp2Regs->CLOFSL = val;
         return;
      case 0x114:
         Vdp2Regs->COAR = val;
         return;
      case 0x116:
         Vdp2Regs->COAG = val;
         return;
      case 0x118:
         Vdp2Regs->COAB = val;
         return;
      case 0x11A:
         Vdp2Regs->COBR = val;
         return;
      case 0x11C:
         Vdp2Regs->COBG = val;
         return;
      case 0x11E:
         Vdp2Regs->COBB = val;
         return;
      default:
      {
         LOG("Unhandled VDP2 word write: %08X\n", addr);
         break;
      }
   }
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL Vdp2WriteLong(SH2_struct *context, u8* mem, u32 addr, u32 val) {

   Vdp2WriteWord(context, mem, addr,val>>16);
   Vdp2WriteWord(context, mem, addr+2,val&0xFFFF);
   return;
}

//////////////////////////////////////////////////////////////////////////////

/* Sauvegarde d'état, section « VDP2 » (docs/SAVESTATE.md) : registres (un champ par
   registre, dans l'ordre des adresses), VRAM, CRAM, cycles d'accès à la VRAM, parité de
   trame. Les copies des registres par ligne (Vdp2Lines, cell_scroll_data) ne servent qu'au
   rendu de l'image en cours : entre deux images elles sont périmées, donc pas écrites. */
static void Vdp2RegsStateSync(Vdp2 *r, StateIO *io)
{
  ST16(io, r->TVMD); ST16(io, r->EXTEN); ST16(io, r->TVSTAT); ST16(io, r->VRSIZE); ST16(io, r->HCNT);
  ST16(io, r->VCNT); ST16(io, r->RAMCTL); ST16(io, r->CYCA0L); ST16(io, r->CYCA0U); ST16(io, r->CYCA1L);
  ST16(io, r->CYCA1U); ST16(io, r->CYCB0L); ST16(io, r->CYCB0U); ST16(io, r->CYCB1L); ST16(io, r->CYCB1U);
  ST16(io, r->BGON); ST16(io, r->MZCTL); ST16(io, r->SFSEL); ST16(io, r->SFCODE); ST16(io, r->CHCTLA);
  ST16(io, r->CHCTLB); ST16(io, r->BMPNA); ST16(io, r->BMPNB); ST16(io, r->PNCN0); ST16(io, r->PNCN1);
  ST16(io, r->PNCN2); ST16(io, r->PNCN3); ST16(io, r->PNCR); ST16(io, r->PLSZ); ST16(io, r->MPOFN);
  ST16(io, r->MPOFR); ST16(io, r->MPABN0); ST16(io, r->MPCDN0); ST16(io, r->MPABN1); ST16(io, r->MPCDN1);
  ST16(io, r->MPABN2); ST16(io, r->MPCDN2); ST16(io, r->MPABN3); ST16(io, r->MPCDN3); ST16(io, r->MPABRA);
  ST16(io, r->MPCDRA); ST16(io, r->MPEFRA); ST16(io, r->MPGHRA); ST16(io, r->MPIJRA); ST16(io, r->MPKLRA);
  ST16(io, r->MPMNRA); ST16(io, r->MPOPRA); ST16(io, r->MPABRB); ST16(io, r->MPCDRB); ST16(io, r->MPEFRB);
  ST16(io, r->MPGHRB); ST16(io, r->MPIJRB); ST16(io, r->MPKLRB); ST16(io, r->MPMNRB); ST16(io, r->MPOPRB);
  ST16(io, r->SCXIN0); ST16(io, r->SCXDN0); ST16(io, r->SCYIN0); ST16(io, r->SCYDN0); ST32(io, r->ZMXN0.all);
  ST32(io, r->ZMYN0.all); ST16(io, r->SCXIN1); ST16(io, r->SCXDN1); ST16(io, r->SCYIN1); ST16(io, r->SCYDN1);
  ST32(io, r->ZMXN1.all); ST32(io, r->ZMYN1.all); ST16(io, r->SCXN2); ST16(io, r->SCYN2); ST16(io, r->SCXN3);
  ST16(io, r->SCYN3); ST16(io, r->ZMCTL); ST16(io, r->SCRCTL); ST32(io, r->VCSTA.all); ST32(io, r->LSTA0.all);
  ST32(io, r->LSTA1.all); ST32(io, r->LCTA.all); ST16(io, r->BKTAU); ST16(io, r->BKTAL); ST16(io, r->RPMD);
  ST16(io, r->RPRCTL); ST16(io, r->KTCTL); ST16(io, r->KTAOF); ST16(io, r->OVPNRA); ST16(io, r->OVPNRB);
  ST32(io, r->RPTA.all); ST16(io, r->WPSX0); ST16(io, r->WPSY0); ST16(io, r->WPEX0); ST16(io, r->WPEY0);
  ST16(io, r->WPSX1); ST16(io, r->WPSY1); ST16(io, r->WPEX1); ST16(io, r->WPEY1); ST16(io, r->WCTLA);
  ST16(io, r->WCTLB); ST16(io, r->WCTLC); ST16(io, r->WCTLD); ST32(io, r->LWTA0.all); ST32(io, r->LWTA1.all);
  ST16(io, r->SPCTL); ST16(io, r->SDCTL); ST16(io, r->CRAOFA); ST16(io, r->CRAOFB); ST16(io, r->LNCLEN);
  ST16(io, r->SFPRMD); ST16(io, r->CCCTL); ST16(io, r->SFCCMD); ST16(io, r->PRISA); ST16(io, r->PRISB);
  ST16(io, r->PRISC); ST16(io, r->PRISD); ST16(io, r->PRINA); ST16(io, r->PRINB); ST16(io, r->PRIR);
  ST16(io, r->CCRSA); ST16(io, r->CCRSB); ST16(io, r->CCRSC); ST16(io, r->CCRSD); ST16(io, r->CCRNA);
  ST16(io, r->CCRNB); ST16(io, r->CCRR); ST16(io, r->CCRLB); ST16(io, r->CLOFEN); ST16(io, r->CLOFSL);
  ST16(io, r->COAR); ST16(io, r->COAG); ST16(io, r->COAB); ST16(io, r->COBR); ST16(io, r->COBG); ST16(io, r->COBB);
}

extern void VIDCSStateVdp2Loaded(void);   /* vulkan/vidcs.c */
extern int VIDCSStateDisplayRead(u8 **pix, unsigned *w, unsigned *h);       /* vulkan/vk_backend.c */
extern void VIDCSStateDisplayRestore(const u8 *pix, unsigned w, unsigned h);

void Vdp2StateSync(StateIO *io)
{
   Vdp2RegsStateSync(Vdp2Regs, io);
   STBYTES(io, Vdp2Ram, 0x100000);
   STBYTES(io, Vdp2ColorRam, 0x1000);   // disposition mémoire de Kronos (comme les RAM)
   STS32(io, Vdp2Internal.ColorMode);
   STS32(io, Vdp2External.disptoggle);
   STS32(io, Vdp2External.cpu_cycle_a); STS32(io, Vdp2External.cpu_cycle_b);
   STBYTES(io, Vdp2External.AC_VRAM, sizeof(Vdp2External.AC_VRAM));
   STBYTES(io, Vdp2External.vdp2_blocked, sizeof(Vdp2External.vdp2_blocked));
   STS32(io, vdp2_is_odd_frame);
   STS32(io, isSkipped);
   STS32(io, g_frame_count);

   if (io->loading) {
      // État déduit : le rendu reprend toute la VRAM et toute la CRAM
      g_vdp2_msg_resync = 1;
      Vdp2Ram_Updated = 1;
      nbAddrToUpdate = 1;
      VIDCSStateVdp2Loaded();
      VIDCSStateDisplayRestore(NULL, 0, 0);   /* la section AFFI, si elle est là, la remplit */
   }
}

/* Section « AFFI » : image affichée, utile seulement en entrelacé double densité (l'autre
   trame de la première image après un chargement). Pas un état de la machine : hors de
   l'empreinte de l'état (savestate.c). */
void DisplayStateSync(StateIO *io)
{
   u8 *pix = NULL;
   u32 w = 0, h = 0;
   if (!io->loading) {
      unsigned rw = 0, rh = 0;
      VIDCSStateDisplayRead(&pix, &rw, &rh);
      w = rw; h = rh;
   }
   ST32(io, w); ST32(io, h);
   if (w > 4096 || h > 4096) { io->error = 1; return; }
   if (io->loading && w && h) pix = (u8 *)malloc((size_t)w * h * 4);
   if (w && h && pix) STBYTES(io, pix, (size_t)w * h * 4);
   if (io->loading && !io->error) VIDCSStateDisplayRestore(pix, w, h);
   free(pix);
}

//////////////////////////////////////////////////////////////////////////////

void ToggleNBG0(void)
{
   Vdp2External.disptoggle ^= 0x1;
}

//////////////////////////////////////////////////////////////////////////////

void ToggleNBG1(void)
{
   Vdp2External.disptoggle ^= 0x2;
}

//////////////////////////////////////////////////////////////////////////////

void ToggleNBG2(void)
{
   Vdp2External.disptoggle ^= 0x4;
}

//////////////////////////////////////////////////////////////////////////////

void ToggleNBG3(void)
{
   Vdp2External.disptoggle ^= 0x8;
}

//////////////////////////////////////////////////////////////////////////////

void ToggleRBG0(void)
{
   Vdp2External.disptoggle ^= 0x10;
}

//////////////////////////////////////////////////////////////////////////////

void ToggleRBG1(void)
{
   Vdp2External.disptoggle ^= 0x20;
}

//////////////////////////////////////////////////////////////////////////////

void ToggleFullScreen(void)
{
   if (VIDCore->IsFullscreen())
   {
      VIDCore->Resize(0,0,320, 224, 0);
   }
   else
   {
      VIDCore->Resize(0,0,320, 224, 1);
   }
}
