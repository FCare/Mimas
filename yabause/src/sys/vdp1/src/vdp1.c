#include <time.h>
/*  Copyright 2003-2005 Guillaume Duhamel
    Copyright 2004 Lawrence Sebald
    Copyright 2004-2006 Theo Berkau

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

/*! \file vdp1.c
    \brief VDP1 emulation functions.
*/


#include <stdlib.h>
#include <math.h>
#include "yabause.h"
#include "renderer.h"
#include "savestate.h"
#include "vdp1.h"
#include "vdp1_exact.h"
#include "debug.h"
#include "scu.h"
#include "vdp2.h"
#include "threads.h"
#include "sh2core.h"
#include "ygl.h"
#include "yui.h"

// #define DEBUG_CMD_LIST
// #define FRAMELOG printf
#define FRAMELOG_CMD //printf
#define PRINT_FB //printf

u8 * Vdp1Ram;
int vdp1Ram_update_start;
/* Rendu Vulkan : écritures VRAM envoyées au fil VDP1 (vulkan/vk_vdp1_fil.c), VRAM à
   recopier après un chargement d'état. */
void (*g_vdp1_ram_hook)(int size, u32 addr, u32 val) = NULL;
void (*g_vdp1_resync_hook)(void) = NULL;
int vdp1Ram_update_end;
int VDP1_MASK = 0xFFFF;

extern u32* getVDP1WriteFramebuffer(int frame);
extern u32* getVDP1ReadFramebuffer();
extern void updateVdp1DrawingFBMem(int frame);
extern void YglGenerate();
extern void syncVdp1FBBuffer(u32 addr);

static int getVdp1CyclesPerLine(void);
void Vdp1ExactReset(void);

VideoInterface_struct *VIDCore=NULL;
extern VideoInterface_struct *VIDCoreList[];

Vdp1 * Vdp1Regs;
Vdp1External_struct Vdp1External;

int vdp1_clock = 0;

static int nbCmdToProcess = 0;
static int CmdListInLoop = 0;

static int needVdp1draw = 0;
static int oldNeedVdp1draw = 0;
static void Vdp1NoDraw(void);
static int Vdp1Draw(void);
static void FASTCALL Vdp1ReadCommand(vdp1cmd_struct *cmd, u32 addr, u8* ram);

extern void addVdp1Framecount ();

static void checkFBSync();

#define DEBUG_BAD_COORD //YuiMsg

int CONVERTCMD(s32 *A) {
  s32 toto = (*A);
  if ((((*A)>>12)&0x1)^(((*A)>>11)&0x1) != 0) {
    return 1;
  }
  if (((*A)>>11)&0x1) (*A) |= 0xF800;
  else (*A) &= ~0xF800;
  ((*A) = (s32)(s16)(*A));
  if (((*A)) < -2048) {
    DEBUG_BAD_COORD("Bad(-2048) %x (%d, 0x%x)\n", (*A), (*A), toto);
    return 1;
  }
  if (((*A)) > 2047) {
    DEBUG_BAD_COORD("Bad(2047) %x (%d, 0x%x)\n", (*A), (*A), toto);
    return 1;
  }
  return 0;
}

static void RequestVdp1ToDraw() {
  if (needVdp1draw == 0){
    needVdp1draw = 1;
    CmdListInLoop = 0;
  }
}


void Vdp1SetDMAConcurrency() {
  Vdp1External.blocked = 1;
}
void Vdp1ClearDMAConcurrency() {
  Vdp1External.blocked = 0;
}

static void abortVdp1() {
  if ((Vdp1External.status&VDP1_STATUS_MASK) == VDP1_STATUS_RUNNING) {
    FRAMELOG("Aborting VDP1 %d\n", yabsys.LineCount);
    // The vdp1 is still running and a new draw command request has been received
    // Abort the current command list
    Vdp1External.status &= ~VDP1_STATUS_MASK;
    Vdp1External.status |= VDP1_STATUS_IDLE;
    if (VIDCore->endVdp1Render) VIDCore->endVdp1Render();
    CmdListInLoop = 0;
    vdp1_clock = 0;
    nbCmdToProcess = 0;
    needVdp1draw = 0;
  }
}
//////////////////////////////////////////////////////////////////////////////
static u32 lastVRamBankCol = 0;

u8 FASTCALL Vdp1RamReadByte(SH2_struct *context, u8* mem, u32 addr) {
   addr &= 0x7FFFF;
   int rowBank = ((addr>>9)&0x3FF);
   if (rowBank != lastVRamBankCol) {
    lastVRamBankCol = rowBank;
    if ((context) && (!context->cacheOn)) context->cycles += 2;
   }
   return T1ReadByte(mem, addr);
}

//////////////////////////////////////////////////////////////////////////////

u16 FASTCALL Vdp1RamReadWord(SH2_struct *context, u8* mem, u32 addr) {
    addr &= 0x07FFFF;
    int rowBank = ((addr>>9)&0x3FF);
    if (rowBank != lastVRamBankCol) {
     lastVRamBankCol = rowBank;
     if ((context) && (!context->cacheOn)) context->cycles += 2;
    }
    return T1ReadWord(mem, addr);
}

//////////////////////////////////////////////////////////////////////////////

u32 FASTCALL Vdp1RamReadLong(SH2_struct *context, u8* mem, u32 addr) {
   addr &= 0x7FFFF;
   int rowBank = ((addr>>9)&0x3FF);
   if (rowBank != lastVRamBankCol) {
    lastVRamBankCol = rowBank;
    if ((context) && (!context->cacheOn)) context->cycles += 2;
   }
   return T1ReadLong(mem, addr);
}

//////////////////////////////////////////////////////////////////////////////

static int Vdp1LoopAddr = -1;
void FASTCALL Vdp1RamWriteByte(SH2_struct *context, u8* mem, u32 addr, u8 val) {
   addr &= 0x7FFFF;
   int rowBank = ((addr>>9)&0x3FF);
   if (rowBank != lastVRamBankCol) {
    lastVRamBankCol = rowBank;
    if (context) context->cycles += 2;
   }
   if (context)context->cycles += 1;

   // printf("Write 0x%x @ 0x%x (%d %d)\n", val, addr, yabsys.LineCount, yabsys.DecilineCount);
   Vdp1External.updateVdp1Ram = 1;
   if( (Vdp1External.status&VDP1_STATUS_MASK) == VDP1_STATUS_RUNNING) vdp1_clock -= 1;
   if (vdp1Ram_update_start > addr) vdp1Ram_update_start = addr;
   if (vdp1Ram_update_end < addr+1) vdp1Ram_update_end = addr + 1;
   T1WriteByte(mem, addr, val);
   if (g_vdp1_ram_hook && mem == Vdp1Ram) g_vdp1_ram_hook(1, addr, val);
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL Vdp1RamWriteWord(SH2_struct *context, u8* mem, u32 addr, u16 val) {
   addr &= 0x7FFFF;
   int rowBank = ((addr>>9)&0x3FF);
   if (rowBank != lastVRamBankCol) {
    lastVRamBankCol = rowBank;
    if (context) context->cycles += 2;
   }
   if (context)context->cycles += 1;
   // printf("Write 0x%x @ 0x%x (%d %d)\n", val, addr, yabsys.LineCount, yabsys.DecilineCount);
   Vdp1External.updateVdp1Ram = 1;
   if( (Vdp1External.status&VDP1_STATUS_MASK) == VDP1_STATUS_RUNNING) vdp1_clock -= 2;
   if (vdp1Ram_update_start > addr) vdp1Ram_update_start = addr;
   if (vdp1Ram_update_end < addr+2) vdp1Ram_update_end = addr + 2;
   T1WriteWord(mem, addr, val);
   if (g_vdp1_ram_hook && mem == Vdp1Ram) g_vdp1_ram_hook(2, addr, val);
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL Vdp1RamWriteLong(SH2_struct *context, u8* mem, u32 addr, u32 val) {
   addr &= 0x7FFFF;
   int rowBank = ((addr>>9)&0x3FF);
   if (rowBank != lastVRamBankCol) {
    lastVRamBankCol = rowBank;
    if (context) context->cycles += 2;
   }
   if (context)context->cycles += 3;
   // printf("Write 0x%x @ 0x%x (%d %d)\n", val, addr, yabsys.LineCount, yabsys.DecilineCount);
   Vdp1External.updateVdp1Ram = 1;
   if( (Vdp1External.status&VDP1_STATUS_MASK) == VDP1_STATUS_RUNNING) vdp1_clock -= 4;
   if (vdp1Ram_update_start > addr) vdp1Ram_update_start = addr;
   if (vdp1Ram_update_end < addr+4) vdp1Ram_update_end = addr + 4;
   T1WriteLong(mem, addr, val);
   if (g_vdp1_ram_hook && mem == Vdp1Ram) g_vdp1_ram_hook(4, addr, val);
}

//////////////////////////////////////////////////////////////////////////////

u8 FASTCALL Vdp1FrameBuffer16bReadByte(SH2_struct *context, u8* mem, u32 addr) {
   addr &= 0x3FFFF;
   //Bad limitation, FB shall be different size depending mode
   u32 pixIdx = addr>>1;
   if (pixIdx/512 >= 256) return 0;
   u32* buf = getVDP1ReadFramebuffer();
   vdp1_clock -= 2;
   if (context != NULL) context->cycles += 2;
   PRINT_FB("R B 0x%x@0x%x\n", buf[pixIdx]&0xFF,addr);
   //take care of half pixel.
   return T1ReadLong((u8*)buf, pixIdx*4) & 0xFF;
}

//////////////////////////////////////////////////////////////////////////////

u16 FASTCALL Vdp1FrameBuffer16bReadWord(SH2_struct *context, u8* mem, u32 addr) {
   addr &= 0x3FFFF;
   //Bad limitation, FB shall be different size depending mode
   u32 pixIdx = addr>>1;
   if (pixIdx/512 >= 256) return 0;
   u32* buf = getVDP1ReadFramebuffer();
   vdp1_clock -= 2;
   if (context != NULL) context->cycles += 2;
   PRINT_FB("R W 0x%x@0x%x (%d, %d)\n", T1ReadLong((u8*)buf, pixIdx*4) & 0xFFFF, addr, yabsys.LineCount, yabsys.DecilineCount);
   return T1ReadLong((u8*)buf, pixIdx*4) & 0xFFFF;
}

//////////////////////////////////////////////////////////////////////////////

u32 FASTCALL Vdp1FrameBuffer16bReadLong(SH2_struct *context, u8* mem, u32 addr) {
   PRINT_FB("FB R L 16b @%x\n", addr);
   addr &= 0x3FFFF;
   //Bad limitation, FB shall be different size depending mode
   u32 pixIdx = addr>>1;
   if (pixIdx/512 >= 256) {
     return 0;
   }
   u32* buf = getVDP1ReadFramebuffer();
   vdp1_clock -= 4;
   if (context != NULL) context->cycles += 4;
   u16 val1 = T1ReadLong((u8*)buf, pixIdx*4) & 0xFFFF;
   u16 val2 = T1ReadLong((u8*)buf, (pixIdx+1)*4) & 0xFFFF;
   return (val1<<16) | val2;
}

//////////////////////////////////////////////////////////////////////////////

/* Rendu oracle (vk_oracle_vdp1.c, mode B) : écritures du processeur dans le tampon d'image,
   en octets d'adresse et taille d'accès (1, 2, 4), au moment où elles ont lieu. */
void (*g_vdp1_fb_hook)(u32 addr, u32 val, int size) = NULL;

void FASTCALL Vdp1FrameBuffer16bWriteByte(SH2_struct *context, u8* mem, u32 addr, u8 val) {
   addr &= 0x3FFFF;
  if (g_vdp1_fb_hook) g_vdp1_fb_hook(addr, val, 1);
   //Bad limitation, FB shall be different size depending mode
   u32 pixIdx = addr>>1;
   if (pixIdx/512 >= 256) return;
   u32* buf = getVDP1WriteFramebuffer(_Ygl->drawframe);
   PRINT_FB("W B 0x%x@0x%x line %d(%d) frame %d\n", val, pixIdx, yabsys.LineCount, yabsys.DecilineCount, _Ygl->drawframe);
   buf[pixIdx] = (val&0xFF)|0xFF000000;
   syncVdp1FBBuffer(pixIdx);
   vdp1_clock -= 2;
   if (context != NULL) context->cycles += 2;
   _Ygl->FBDirty[_Ygl->drawframe] = 1;
   _Ygl->vdp1IsNotEmpty[_Ygl->drawframe] = yabsys.LineCount;
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL Vdp1FrameBuffer16bWriteWord(SH2_struct *context, u8* mem, u32 addr, u16 val) {
  addr &= 0x3FFFF;
  if (g_vdp1_fb_hook) g_vdp1_fb_hook(addr, val, 2);
  //Bad limitation, FB shall be different size depending mode
  u32 pixIdx = addr>>1;
  if (pixIdx/512 >= 256) return;
  u32* buf = getVDP1WriteFramebuffer(_Ygl->drawframe);
  PRINT_FB("W W 0x%x@0x%x line %d(%d) frame %d\n", val, pixIdx, yabsys.LineCount, yabsys.DecilineCount, _Ygl->drawframe);
  buf[pixIdx] = (val&0xFFFF)|0xFF000000;
  syncVdp1FBBuffer(pixIdx);
  vdp1_clock -= 2;
  if (context != NULL) context->cycles += 2;
  _Ygl->FBDirty[_Ygl->drawframe] = 1;
  _Ygl->vdp1IsNotEmpty[_Ygl->drawframe] = yabsys.LineCount;
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL Vdp1FrameBuffer16bWriteLong(SH2_struct *context, u8* mem, u32 addr, u32 val) {
  addr &= 0x3FFFF;
  if (g_vdp1_fb_hook) g_vdp1_fb_hook(addr, val, 4);
  //Bad limitation, FB shall be different size depending mode
  u32 pixIdx = addr>>1;
  if (pixIdx/512 >= 256) return;
  u32* buf = getVDP1WriteFramebuffer(_Ygl->drawframe);
  PRINT_FB("W L 0x%x@0x%x line %d(%d) frame %d %s\n", val, addr, yabsys.LineCount, yabsys.DecilineCount, _Ygl->drawframe, (context==NULL)?"DMA":"CPU");
  buf[pixIdx] = ((val>>16)&0xFFFF)|0xFF000000;
  syncVdp1FBBuffer(pixIdx);
  buf[pixIdx+1] = ((val)&0xFFFF)|0xFF000000;
  syncVdp1FBBuffer(pixIdx+1);
  vdp1_clock -= 4;
  if (context != NULL) context->cycles += 4;
  _Ygl->FBDirty[_Ygl->drawframe] = 1;
  _Ygl->vdp1IsNotEmpty[_Ygl->drawframe] = yabsys.LineCount;
}

//////////////////////////////////////////////////////////////////////////////

u8 FASTCALL Vdp1FrameBuffer8bReadByte(SH2_struct *context, u8* mem, u32 addr) {
   addr &= 0x3FFFF;
   //Bad limitation, FB shall be different size depending mode
   u32 pixIdx = addr;
   if (pixIdx >= 0x40000)  /* 8 bits : tout le tampon de 256 Ko (1024 x 256 ou 512 x 512 octets) */ return 0;
   u32* buf = getVDP1ReadFramebuffer();
   vdp1_clock -= 2;
   if (context != NULL) context->cycles += 2;
   PRINT_FB("R B 0x%x@0x%x\n", buf[pixIdx]&0xFF,addr);
   return T1ReadLong((u8*)buf, pixIdx*4) & 0xFF;
}

//////////////////////////////////////////////////////////////////////////////

u16 FASTCALL Vdp1FrameBuffer8bReadWord(SH2_struct *context, u8* mem, u32 addr) {
   addr &= 0x3FFFF;
   //Bad limitation, FB shall be different size depending mode
   u32 pixIdx = addr;
   if (pixIdx >= 0x40000)  /* 8 bits : tout le tampon de 256 Ko (1024 x 256 ou 512 x 512 octets) */ return 0;
   u32* buf = getVDP1ReadFramebuffer();
   vdp1_clock -= 2;
   if (context != NULL) context->cycles += 2;
   PRINT_FB("R W 0x%x@0x%x (%d, %d)\n", T1ReadLong((u8*)buf, pixIdx*4) & 0xFFFF, addr, yabsys.LineCount, yabsys.DecilineCount);
   u8 val1 = T1ReadLong((u8*)buf, pixIdx*4) & 0xFF;
   u8 val2 = T1ReadLong((u8*)buf, (pixIdx+1)*4) & 0xFF;
   return (val1<<8) | val2;
}

//////////////////////////////////////////////////////////////////////////////

u32 FASTCALL Vdp1FrameBuffer8bReadLong(SH2_struct *context, u8* mem, u32 addr) {
   PRINT_FB("FB R L 8b @%x\n", addr);
   addr &= 0x3FFFF;
   //Bad limitation, FB shall be different size depending mode
   u32 pixIdx = addr;
   if (pixIdx >= 0x40000)  /* 8 bits : tout le tampon de 256 Ko (1024 x 256 ou 512 x 512 octets) */ return 0;
   u32* buf = getVDP1ReadFramebuffer();
   vdp1_clock -= 4;
   if (context != NULL) context->cycles += 4;
   u8 val1 = T1ReadLong((u8*)buf, pixIdx*4) & 0xFF;
   u8 val2 = T1ReadLong((u8*)buf, (pixIdx+1)*4) & 0xFF;
   u8 val3 = T1ReadLong((u8*)buf, (pixIdx+2)*4) & 0xFF;
   u8 val4 = T1ReadLong((u8*)buf, (pixIdx+3)*4) & 0xFF;
   PRINT_FB("R L 0x%x@0x%x\n", (val1<<24) | (val2<<16) | (val3<<8) | (val4),addr);
   return (val1<<24) | (val2<<16) | (val3<<8) | (val4) ;
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL Vdp1FrameBuffer8bWriteByte(SH2_struct *context, u8* mem, u32 addr, u8 val) {
   addr &= 0x3FFFF;
  if (g_vdp1_fb_hook) g_vdp1_fb_hook(addr, val, 1);
   //Bad limitation, FB shall be different size depending mode
   u32 pixIdx = addr;
   if (pixIdx >= 0x40000)  /* 8 bits : tout le tampon de 256 Ko (1024 x 256 ou 512 x 512 octets) */ return;
   u32* buf = getVDP1WriteFramebuffer(_Ygl->drawframe);
   PRINT_FB("W B 0x%x@0x%x line %d(%d) frame %d\n", val, pixIdx, yabsys.LineCount, yabsys.DecilineCount, _Ygl->drawframe);
   buf[pixIdx] = (val&0xFF)|0xFF000000;
   syncVdp1FBBuffer(pixIdx);
   vdp1_clock -= 2;
   if (context != NULL) context->cycles += 2;
   _Ygl->FBDirty[_Ygl->drawframe] = 1;
   _Ygl->vdp1IsNotEmpty[_Ygl->drawframe] = yabsys.LineCount;
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL Vdp1FrameBuffer8bWriteWord(SH2_struct *context, u8* mem, u32 addr, u16 val) {
  addr &= 0x3FFFF;
  if (g_vdp1_fb_hook) g_vdp1_fb_hook(addr, val, 2);
  //Bad limitation, FB shall be different size depending mode
  u32 pixIdx = addr;
  if (pixIdx >= 0x40000)  /* 8 bits : tout le tampon de 256 Ko (1024 x 256 ou 512 x 512 octets) */ return;
  u32* buf = getVDP1WriteFramebuffer(_Ygl->drawframe);
  PRINT_FB("W W 0x%x@0x%x line %d(%d) frame %d\n", val, pixIdx, yabsys.LineCount, yabsys.DecilineCount, _Ygl->drawframe);
  buf[pixIdx] = ((val>>8)&0xFF)|0xFF000000;
  syncVdp1FBBuffer(pixIdx);
  buf[pixIdx+1] = (val&0xFF)|0xFF000000;
  syncVdp1FBBuffer(pixIdx+1);
  vdp1_clock -= 2;
  if (context != NULL) context->cycles += 2;
  _Ygl->FBDirty[_Ygl->drawframe] = 1;
  _Ygl->vdp1IsNotEmpty[_Ygl->drawframe] = yabsys.LineCount;
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL Vdp1FrameBuffer8bWriteLong(SH2_struct *context, u8* mem, u32 addr, u32 val) {
  addr &= 0x3FFFF;
  if (g_vdp1_fb_hook) g_vdp1_fb_hook(addr, val, 4);
  //Bad limitation, FB shall be different size depending mode
  u32 pixIdx = addr;
  if (pixIdx >= 0x40000)  /* 8 bits : tout le tampon de 256 Ko (1024 x 256 ou 512 x 512 octets) */ return;
  u32* buf = getVDP1WriteFramebuffer(_Ygl->drawframe);
  PRINT_FB("W L 0x%x@0x%x line %d(%d) frame %d %s\n", val, pixIdx, yabsys.LineCount, yabsys.DecilineCount, _Ygl->drawframe, (context==NULL)?"DMA":"CPU");
  buf[pixIdx] = ((val>>24)&0xFF)|0xFF000000;
  syncVdp1FBBuffer(pixIdx);
  buf[pixIdx+1] = ((val>>16)&0xFF)|0xFF000000;
  syncVdp1FBBuffer(pixIdx+1);
  buf[pixIdx+2] = ((val>>8)&0xFF)|0xFF000000;
  syncVdp1FBBuffer(pixIdx+2);
  buf[pixIdx+3] = (val&0xFF)|0xFF000000;
  syncVdp1FBBuffer(pixIdx+3);
  vdp1_clock -= 4;
  if (context != NULL) context->cycles += 4;
  _Ygl->FBDirty[_Ygl->drawframe] = 1;
  _Ygl->vdp1IsNotEmpty[_Ygl->drawframe] = yabsys.LineCount;
}
//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

int Vdp1Init(void) {
   if ((Vdp1Regs = (Vdp1 *) calloc(1, sizeof(Vdp1))) == NULL)   // tout à zéro : systemclipX1/Y1 ne sont jamais écrits
      return -1;

   if ((Vdp1Ram = T1MemoryInit(0x80000)) == NULL)
      return -1;

   Vdp1External.disptoggle = 1;
   Vdp1External.blocked = 0;

   Vdp1Regs->TVMR = 0;
   Vdp1Regs->FBCR = 0;
   Vdp1Regs->PTMR = 0;

   Vdp1Regs->userclipX1=0;
   Vdp1Regs->userclipY1=0;
   Vdp1Regs->userclipX2=1024;
   Vdp1Regs->userclipY2=512;

   Vdp1Regs->localX=0;
   Vdp1Regs->localY=0;

   VDP1_MASK = 0xFFFF;

   vdp1Ram_update_start = 0x80000;
   vdp1Ram_update_end = 0x0;

   _Ygl->shallVdp1Erase[0] = 1;
   _Ygl->shallVdp1Erase[1] = 1;

   return 0;
}

//////////////////////////////////////////////////////////////////////////////

void Vdp1DeInit(void) {
   if (Vdp1Regs)
      free(Vdp1Regs);
   Vdp1Regs = NULL;

   if (Vdp1Ram)
      T1MemoryDeInit(Vdp1Ram);
   Vdp1Ram = NULL;

}

//////////////////////////////////////////////////////////////////////////////

int VideoInit(int coreid) {
   return VideoChangeCore(coreid);
}

//////////////////////////////////////////////////////////////////////////////

int VideoChangeCore(int coreid)
{
   int i;

   // Make sure the old core is freed
   VideoDeInit();

   // So which core do we want?
   if (coreid == VIDCORE_DEFAULT)
      coreid = 0; // Assume we want the first one

   // Go through core list and find the id
   for (i = 0; VIDCoreList[i] != NULL; i++)
   {
      if (VIDCoreList[i]->id == coreid)
      {
         // Set to current core
         VIDCore = VIDCoreList[i];
         break;
      }
   }

   if (VIDCore == NULL)
      return -1;

   if (VIDCore->Init() != 0)
      return -1;

   // Reset resolution/priority variables
   if (Vdp2Regs)
   {
      VIDCore->Vdp1Reset();
   }

   return 0;
}

//////////////////////////////////////////////////////////////////////////////

void VideoDeInit(void) {
   if (VIDCore)
      VIDCore->DeInit();
   VIDCore = NULL;
}

//////////////////////////////////////////////////////////////////////////////

void Vdp1Reset(void) {
   FRAMELOG("Reset Vdp1\n");
   Vdp1Regs->PTMR = 0;
   Vdp1Regs->MODR = 0x1000; // VDP1 Version 1
   Vdp1Regs->TVMR = 0;
   switchFB16bit();
   Vdp1Regs->ENDR = 0;
   VDP1_MASK = 0xFFFF;
   VIDCore->Vdp1Reset();
   vdp1_clock = 0;
   Vdp1ExactReset();
}

int VideoSetSetting( int type, int value )
{
	if (VIDCore) VIDCore->SetSettingValue( type, value );
	return 0;
}


//////////////////////////////////////////////////////////////////////////////

u8 FASTCALL Vdp1ReadByte(SH2_struct *context, u8* mem, u32 addr) {
   addr &= 0xFF;
   LOG("trying to byte-read a Vdp1 register\n");
   return 0;
}

//////////////////////////////////////////////////////////////////////////////
u16 FASTCALL Vdp1ReadWord(SH2_struct *context, u8* mem, u32 addr) {
   addr &= 0xFF;
   switch(addr) {
      case 0x10:
        FRAMELOG("Read EDSR %X line = %d (%d)\n", Vdp1Regs->EDSR, yabsys.LineCount, yabsys.DecilineCount);
        if (Vdp1External.checkEDSR == 0) {
          if (VIDCore != NULL)
            if (VIDCore->FinsihDraw != NULL)
              VIDCore->FinsihDraw();
        }
        Vdp1External.checkEDSR = 1;
        return Vdp1Regs->EDSR;
      case 0x12:
        FRAMELOG("Read LOPR %X line = %d\n", Vdp1Regs->LOPR, yabsys.LineCount);
         return Vdp1Regs->LOPR;
      case 0x14:
        FRAMELOG("Read COPR %X line = %d\n", Vdp1Regs->COPR, yabsys.LineCount);
         return Vdp1Regs->COPR;
      case 0x16:
         return 0x1000 | ((Vdp1Regs->PTMR & 2) << 7) | ((Vdp1Regs->FBCR & 0x1E) << 3) | (Vdp1Regs->TVMR & 0xF);
      default:
         LOG("trying to read a Vdp1 write-only register\n");
   }
   return 0;
}

//////////////////////////////////////////////////////////////////////////////

u32 FASTCALL Vdp1ReadLong(SH2_struct *context, u8* mem, u32 addr) {
   addr &= 0xFF;
   LOG("trying to long-read a Vdp1 register - %08X\n", addr);
   return 0;
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL Vdp1WriteByte(SH2_struct *context, u8* mem, u32 addr, UNUSED u8 val) {
   addr &= 0xFF;
   LOG("trying to byte-write a Vdp1 register - %08X\n", addr);
}

//////////////////////////////////////////////////////////////////////////////

static u8 FBCRChangeUpdated = 0;
static void updateFBCRChange() {
  if (FBCRChangeUpdated == 0) return;
  Vdp1External.manualchange = 0;
  Vdp1External.onecyclechange = 0;
  if (((Vdp1Regs->TVMR >> 3) & 0x01) == 1){ //VBE is set
    if ((Vdp1Regs->FBCR & 3) == 3) {
      Vdp1External.manualchange = 1;
    } else {
      //VBE can be one only when FCM and FCT are 1
      LOG("Prohibited FBCR/TVMR values\n");
      // Assume prohibited modes behave like if VBE/FCT/FCM were all 1
      Vdp1External.manualchange = 1;
    }
  } else {
    //Manual erase shall not be reseted but need to save its current value
    // Only at frame change the order is executed.
    //This allows to have both a manual clear and a manual change at the same frame without continuously clearing the VDP1
    //The mechanism is used by the official bios animation
    Vdp1External.onecyclechange = ((Vdp1Regs->FBCR & 3) == 0) || ((Vdp1Regs->FBCR & 3) == 1);
    Vdp1External.manualchange = ((Vdp1Regs->FBCR & 3) == 3);
  }
  FBCRChangeUpdated = 0;
}

static u8 FBCREraseUpdated = 0;
static void updateFBCRErase() {
  if (FBCREraseUpdated == 0) return;
  Vdp1External.onecycleerase = 0;
  Vdp1External.manualerase = 0;
  if (((Vdp1Regs->TVMR >> 3) & 0x01) != 1){ //VBE is not set
    //Manual erase shall not be reseted but need to save its current value
    // Only at frame change the order is executed.
    //This allows to have both a manual clear and a manual change at the same frame without continuously clearing the VDP1
    //The mechanism is used by the official bios animation
    Vdp1External.onecycleerase = ((Vdp1Regs->FBCR & 3) == 0) || ((Vdp1Regs->FBCR & 3) == 1) || Vdp1External.onelasterase;
    Vdp1External.onelasterase = 0;
    Vdp1External.manualerase = ((Vdp1Regs->FBCR & 3) == 2);
  }
  FBCREraseUpdated = 0;
}
static void updateFBCRVBE() {
  Vdp1External.useVBlankErase = 0;
  if (((Vdp1Regs->TVMR >> 3) & 0x01) == 1){ //VBE is set
    if ((Vdp1Regs->FBCR & 3) == 3) {
      Vdp1External.useVBlankErase = 1;
    } else {
      //VBE can be one only when FCM and FCT are 1
      LOG("Prohibited FBCR/TVMR values\n");
      // Assume prohibited modes behave like if VBE/FCT/FCM were all 1
      Vdp1External.useVBlankErase = 1;
    }
  }
}

static int edsrShifted = 0;
static void Vdp1TryDraw(void) {
  /* les deux lignes avant l'échange des tampons (Vdp1FrameChange, ligne 0 de Kronos,
     déciligne VDP1_FRAME_CHANGE_STEP) */
  if ((yabsys.LineCount == yabsys.MaxLineCount-1) || (yabsys.LineCount == 0 && yabsys.DecilineCount < VDP1_FRAME_CHANGE_STEP)) {
    // Le tracé ne partira qu'après ces deux lignes, mais CEF tombe dès la demande (cœur MiSTer,
    // VDP1.sv, START_DRAW_PEND : EDSR.CEF <= 0). Sinon un programme qui écrit PTMR = 1 ici puis
    // attend CEF = 1 lit le CEF du tracé précédent et relit le tampon avant le tracé (banc
    // matériel, DECOUPE SYSTEME 0 0, selon la ligne où tombe l'écriture).
    if ((oldNeedVdp1draw == 0) && (needVdp1draw != 0) && !edsrShifted) {
      Vdp1Regs->EDSR >>= 1;
      edsrShifted = 1;
    }
    return;
  }
  if ((oldNeedVdp1draw == 0) && (needVdp1draw != 0)) {
    FRAMELOG("Shift EDSR\n");
    if (!edsrShifted) Vdp1Regs->EDSR >>= 1;
    edsrShifted = 0;
    checkFBSync();
    FRAMELOG("Will drawn on frame %d\n",_Ygl->drawframe);
  }
  oldNeedVdp1draw = needVdp1draw;
  if (needVdp1draw == 1) {
    CmdListInLoop = 0;
    needVdp1draw = Vdp1Draw();
  }
}

static int Vdp1FBDraw(void) {
  if (VIDCore->Vdp1FBDraw){
    VIDCore->Vdp1FBDraw();
  }
  return 1;
}

static void checkFBSync() {
  int needClearFB = 0;
  if (_Ygl->vdp1IsNotEmpty[_Ygl->drawframe] != -1) {
    //FB has been accessed
    FRAMELOG("Update FB Direct access on frame %d line %d(%d)\n", _Ygl->drawframe, yabsys.LineCount, yabsys.DecilineCount);
    updateVdp1DrawingFBMem(_Ygl->drawframe);
    needClearFB = 1;
    Vdp1FBDraw();
    _Ygl->vdp1IsNotEmpty[_Ygl->drawframe] = -1;
    if (needClearFB != 0) clearVDP1Framebuffer(_Ygl->drawframe);
  }
}

/* Enregistrement pour le rejeu sur le VDP1 de MiSTer simulé (KRONOS_V1_REJEU=<fichier>,
   tests/materiel/modele/vdp1_mister/vdp1rejeu.cpp) : instants en lignes (image, ligne, déciligne),
   écritures des registres du VDP1 et, avant chaque ordre de tracé (PTMR) et chaque changement de tampon,
   les mots de la VRAM changés depuis la fois précédente. Lignes de texte :
     « R image ligne déciligne registre valeur » et « V image ligne déciligne n » suivie de n lignes
     « adresse(mots) valeur ». Sans effet sur l'émulation. */
static FILE *v1_rejeu;
static int v1_rejeu_init, v1_rejeu_image, v1_rejeu_ligne_av = -1;
static u16 *v1_rejeu_vram;
static int v1_rejeu_ouvert(void) {
  if (!v1_rejeu_init) {
    const char *f = getenv("KRONOS_V1_REJEU");
    v1_rejeu_init = 1;
    if (f && (v1_rejeu = fopen(f, "w")) != NULL) v1_rejeu_vram = (u16 *)calloc(0x40000, 2);
  }
  if (v1_rejeu && yabsys.LineCount < v1_rejeu_ligne_av) v1_rejeu_image++;
  if (v1_rejeu) v1_rejeu_ligne_av = yabsys.LineCount;
  return v1_rejeu != NULL;
}
static void v1_rejeu_vram_diff(void) {
  u32 i, n = 0;
  if (!v1_rejeu_ouvert()) return;
  for (i = 0; i < 0x40000; i++) if (T1ReadWord(Vdp1Ram, i * 2) != v1_rejeu_vram[i]) n++;
  fprintf(v1_rejeu, "V %d %d %d %u\n", v1_rejeu_image, yabsys.LineCount, yabsys.DecilineCount, n);
  for (i = 0; i < 0x40000; i++) {
    const u16 w = T1ReadWord(Vdp1Ram, i * 2);
    if (w != v1_rejeu_vram[i]) { fprintf(v1_rejeu, "%x %x\n", i, w); v1_rejeu_vram[i] = w; }
  }
}
static void v1_rejeu_reg(u32 reg, u16 val) {
  if (!v1_rejeu_ouvert()) return;
  if (reg == 4) v1_rejeu_vram_diff();
  fprintf(v1_rejeu, "R %d %d %d %x %x\n", v1_rejeu_image, yabsys.LineCount, yabsys.DecilineCount, reg, val);
}

void FASTCALL Vdp1WriteWord(SH2_struct *context, u8* mem, u32 addr, u16 val) {
  u16 oldVal = 0;
  addr &= 0xFF;
  if (addr <= 0xC) v1_rejeu_reg(addr, val);
  switch(addr) {
    case 0x0:
      if ((Vdp1Regs->FBCR & 3) != 3) val = (val & (~0x4));
      if ((val & 0x1)!=(Vdp1Regs->TVMR & 0x1)) {
        if (val & 0x1) switchFB8bit();
        else switchFB16bit();
        if (VIDCore->startVdp1Render) VIDCore->startVdp1Render();
      }
      Vdp1Regs->TVMR = val;
      FRAMELOG("TVMR => Write VBE=%d FCM=%d FCT=%d line = %d (%d)\n", (Vdp1Regs->TVMR >> 3) & 0x01, (Vdp1Regs->FBCR & 0x02) >> 1, (Vdp1Regs->FBCR & 0x01),  yabsys.LineCount, yabsys.DecilineCount);
    break;
    case 0x2:
      if (((Vdp1Regs->FBCR & 0x2)==0) && ((val & 0x2)!=0) && (((Vdp1Regs->TVMR >> 3) & 0x01) != 1))
      {
        //Need a last erase
        Vdp1External.onelasterase = 1;
      }
      Vdp1Regs->FBCR = val;
      FRAMELOG("FBCR => Write %x VBE=%d FCM=%d FCT=%d line = %d (%d) (VBlank %d, max %d)\n", val, (Vdp1Regs->TVMR >> 3) & 0x01, (Vdp1Regs->FBCR & 0x02) >> 1, (Vdp1Regs->FBCR & 0x01),  yabsys.LineCount, yabsys.DecilineCount, yabsys.VBlankLineCount, yabsys.MaxLineCount);
      FBCREraseUpdated = 1;
      FBCRChangeUpdated = 1;
      break;
    case 0x4:
      FRAMELOG("Write PTMR = %X line = %d (%d) %d\n", val, yabsys.LineCount, yabsys.DecilineCount, yabsys.VBlankLineCount);
      if ((val & 0x3)==0x3) {
        //Skeleton warriors is writing 0xFFF to PTMR. It looks like the behavior is 0x2
          val = 0x2;
      }
      oldVal = Vdp1Regs->PTMR;
      Vdp1Regs->PTMR = val;
      if (val == 1){
        FRAMELOG("VDP1: VDPEV_DIRECT_DRAW\n");
        checkFBSync();
        abortVdp1();
        vdp1_clock += getVdp1CyclesPerLine();
        RequestVdp1ToDraw();
        Vdp1TryDraw();
      }
      break;
      case 0x6:
         Vdp1Regs->EWDR = val;
         break;
      case 0x8:
         Vdp1Regs->EWLR = val;
         break;
      case 0xA:
         Vdp1Regs->EWRR = val;
         break;
      case 0xC:
         Vdp1Regs->ENDR = val;
         FRAMELOG("Abort from ENDR %d\n", yabsys.LineCount);
         abortVdp1();
         break;
      default:
         LOG("trying to write a Vdp1 read-only register - %08X\n", addr);
   }
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL Vdp1WriteLong(SH2_struct *context, u8* mem, u32 addr, UNUSED u32 val) {
   addr &= 0xFF;
   LOG("trying to long-write a Vdp1 register - %08X\n", addr);
}

static void printCommand(vdp1cmd_struct *cmd) {
  printf("===== CMD =====\n");
  printf("CMDCTRL = 0x%x\n",cmd->CMDCTRL );
  printf("CMDLINK = 0x%x\n",cmd->CMDLINK );
  printf("CMDPMOD = 0x%x\n",cmd->CMDPMOD );
  printf("CMDCOLR = 0x%x\n",cmd->CMDCOLR );
  printf("CMDSRCA = 0x%x\n",cmd->CMDSRCA );
  printf("CMDSIZE = 0x%x\n",cmd->CMDSIZE );
  printf("CMDXA = 0x%x\n",cmd->CMDXA );
  printf("CMDYA = 0x%x\n",cmd->CMDYA );
  printf("CMDXB = 0x%x\n",cmd->CMDXB );
  printf("CMDYB = 0x%x\n",cmd->CMDYB );
  printf("CMDXC = 0x%x\n",cmd->CMDXC );
  printf("CMDYC = 0x%x\n",cmd->CMDYC );
  printf("CMDXD = 0x%x\n",cmd->CMDXD );
  printf("CMDYD = 0x%x\n",cmd->CMDYD );
  printf("CMDGRDA = 0x%x\n",cmd->CMDGRDA );
}

static int emptyCmd(vdp1cmd_struct *cmd) {
  return (
    (cmd->CMDCTRL == 0) &&
    (cmd->CMDLINK == 0) &&
    (cmd->CMDPMOD == 0) &&
    (cmd->CMDCOLR == 0) &&
    (cmd->CMDSRCA == 0) &&
    (cmd->CMDSIZE == 0) &&
    (cmd->CMDXA == 0) &&
    (cmd->CMDYA == 0) &&
    (cmd->CMDXB == 0) &&
    (cmd->CMDYB == 0) &&
    (cmd->CMDXC == 0) &&
    (cmd->CMDYC == 0) &&
    (cmd->CMDXD == 0) &&
    (cmd->CMDYD == 0) &&
    (cmd->CMDGRDA == 0));
}

//////////////////////////////////////////////////////////////////////////////

static int getNormalCycles(vdp1cmd_struct *cmd) {
  int rw = MAX(cmd->w, 1);
  if (Vdp1Regs->TVMR & 0x1) rw >>= 1;
  return rw * MAX(cmd->h, 1);
}

#define CAP(L,A,H) (((A)<(L))?(L):(((A)>(H))?(H):(A)))

static int getScaledCycles(vdp1cmd_struct *cmd) {
  int ax = cmd->CMDXA;
  int ay = cmd->CMDYA;
  int bx = cmd->CMDXB;
  int dy = cmd->CMDYD;
  if (!(cmd->CMDPMOD & 0x800)) {
    int lx = Vdp1Regs->userclipX1;
    int hx = Vdp1Regs->userclipX2;
    int ly = Vdp1Regs->userclipY1;
    int hy = Vdp1Regs->userclipY2;
    ax = CAP(lx,ax,hx);
    bx = CAP(lx,bx,hx);
    ay = CAP(ly,ay,hy);
    dy = CAP(ly,dy,hy);
  }
  int cmdW = MAX(cmd->w, 1);
   switch ((cmd->CMDPMOD >> 3) & 0x7) {
    case 0:
    case 1:
      // 4 pixels per 16 bits
      cmdW  = cmdW >> 2;
      break;
    case 2:
    case 3:
    case 4:
      // 2 pixels per 16 bits
      cmdW = cmdW >> 1;
      break;
    default:
      break;
  }
  int rh = abs(dy - ay);
  int rw = abs(bx - ax);
  if (Vdp1Regs->TVMR & 0x1) rw >>= 1;
  if (((cmd->CMDPMOD>>12)&0x1) && (rw < cmd->w)) cmdW >>= 1; //HSS
  return MAX(rw, cmdW) * MAX(rh, 1);
}

static int getDistortedCycles(vdp1cmd_struct *cmd) {
  int ax = cmd->CMDXA;
  int ay = cmd->CMDYA;
  int bx = cmd->CMDXB;
  int by = cmd->CMDYB;
  int cx = cmd->CMDXC;
  int cy = cmd->CMDYC;
  int dx = cmd->CMDXD;
  int dy = cmd->CMDYD;
  if (!(cmd->CMDPMOD & 0x800)) {
    int lx = Vdp1Regs->userclipX1;
    int hx = Vdp1Regs->userclipX2;
    int ly = Vdp1Regs->userclipY1;
    int hy = Vdp1Regs->userclipY2;
    ax = CAP(lx,ax,hx);
    bx = CAP(lx,bx,hx);
    cx = CAP(lx,cx,hx);
    dx = CAP(lx,dx,hx);
    ay = CAP(ly,ay,hy);
    by = CAP(ly,by,hy);
    cy = CAP(ly,cy,hy);
    dy = CAP(ly,dy,hy);
  }

  int rw = (abs(bx-ax)
          + abs(cx-dx)
           )/2;
  if (Vdp1Regs->TVMR & 0x1) rw >>= 1;
  int cmdW = cmd->w;
  switch ((cmd->CMDPMOD >> 3) & 0x7) {
   case 0:
   case 1:
     // 4 pixels per 16 bits
     cmdW  = cmdW >> 2;
     break;
   case 2:
   case 3:
   case 4:
     // 2 pixels per 16 bits
     cmdW = cmdW >> 1;
     break;
   default:
     break;
 }
  if (((cmd->CMDPMOD>>12)&0x1) && (rw < cmd->w))  cmdW >>= 1; //HSS
  rw = MAX(cmdW, rw);
  int rh = MAX(abs(ay-dy),
               abs(cy-by)
              );

  return (int)((float)MAX(rw, 1) * (float)MAX(rh, 1));
}

static int getPolygonCycles(vdp1cmd_struct *cmd) {
  int lx = -1024;
  int ly = -1024;
  int hx = 1023;
  int hy = 1023;
  if (!(cmd->CMDPMOD & 0x800)) {
    lx = Vdp1Regs->userclipX1;
    hx = Vdp1Regs->userclipX2;
    ly = Vdp1Regs->userclipY1;
    hy = Vdp1Regs->userclipY2;
  }
  int rw = (abs(cmd->CMDXB-cmd->CMDXA)
          + abs(cmd->CMDXC-cmd->CMDXD)
           )/2;
  if (Vdp1Regs->TVMR & 0x1) rw >>= 1;
  int rh = MAX(abs(cmd->CMDYA-cmd->CMDYD),
               abs(cmd->CMDYC-cmd->CMDYB)
              );
  return (int)((float)MAX(rw, 1) * (float)MAX(rh, 1));
}

static int Vdp1NormalSpriteDraw(vdp1cmd_struct *cmd, u8 * ram, Vdp1 * regs){
  Vdp2 *varVdp2Regs = &Vdp2Lines[0];
  int ret = 1;
  if (emptyCmd(cmd)) {
    // damaged data
    yabsys.vdp1cycles += 70;
    return -1;
  }

  if ((cmd->CMDSIZE & 0x8000)) {
    yabsys.vdp1cycles += 70;
    return -1; // BAD Command
  }
  if (((cmd->CMDPMOD >> 3) & 0x7) > 5) {
    // damaged data
    yabsys.vdp1cycles += 70;
    return -1;
  }
  cmd->w = ((cmd->CMDSIZE >> 8) & 0x3F) * 8;
  cmd->h = cmd->CMDSIZE & 0xFF;
  if ((cmd->w == 0) || (cmd->h == 0)) {
    yabsys.vdp1cycles += 70;
    ret = 0;
  }

  cmd->flip = (cmd->CMDCTRL & 0x30) >> 4;

  if ( CONVERTCMD(&cmd->CMDXA) ||
       CONVERTCMD(&cmd->CMDYA)) {
         // damaged data
         yabsys.vdp1cycles += 70;
         return -1;
       }

  cmd->CMDXA += regs->localX;
  cmd->CMDYA += regs->localY;

  cmd->CMDXB = cmd->CMDXA + MAX(1,cmd->w)-1;
  cmd->CMDYB = cmd->CMDYA;
  cmd->CMDXC = cmd->CMDXA + MAX(1,cmd->w)-1;
  cmd->CMDYC = cmd->CMDYA + MAX(1,cmd->h)-1;
  cmd->CMDXD = cmd->CMDXA;
  cmd->CMDYD = cmd->CMDYA + MAX(1,cmd->h)-1;

  yabsys.vdp1cycles+= getNormalCycles(cmd);

  memset(cmd->G, 0, sizeof(float)*12);
  if ((cmd->CMDPMOD & 4))
  {
    for (int i = 0; i < 4; i++){
      u16 color2 = Vdp1RamReadWord(NULL, ram, (Vdp1RamReadWord(NULL, ram, regs->addr + 0x1C) << 3) + (i << 1));
      cmd->G[(i * 3) + 0] = (float)((color2 & 0x001F)) / (float)(0x1F) - 0.5f;
      cmd->G[(i * 3) + 1] = (float)((color2 & 0x03E0) >> 5) / (float)(0x1F) - 0.5f;
      cmd->G[(i * 3) + 2] = (float)((color2 & 0x7C00) >> 10) / (float)(0x1F) - 0.5f;
    }
  }

  VIDCore->Vdp1NormalSpriteDraw(cmd, ram, regs);
  return ret;
}

static int Vdp1ScaledSpriteDraw(vdp1cmd_struct *cmd, u8 * ram, Vdp1 * regs) {
  Vdp2 *varVdp2Regs = &Vdp2Lines[0];
  s16 rw = 0, rh = 0;
  s16 x, y;
  int ret = 1;

  if (emptyCmd(cmd)) {
    // damaged data
    yabsys.vdp1cycles += 70;
    return -1;
  }

  cmd->w = ((cmd->CMDSIZE >> 8) & 0x3F) * 8;
  cmd->h = cmd->CMDSIZE & 0xFF;
  if ((cmd->w == 0) || (cmd->h == 0)) {
    yabsys.vdp1cycles += 70;
    ret = 0;
  }

  cmd->flip = (cmd->CMDCTRL & 0x30) >> 4;

  switch ((cmd->CMDCTRL & 0xF00) >> 8)
  {
    case 0x0:
      if ( CONVERTCMD(&cmd->CMDXA) ||
           CONVERTCMD(&cmd->CMDYA) ||
           CONVERTCMD(&cmd->CMDXC) ||
           CONVERTCMD(&cmd->CMDYC)) {
             // damaged data
             yabsys.vdp1cycles += 70;
             return -1;
           }
       break;
    default:
      if ( CONVERTCMD(&cmd->CMDXA) ||
           CONVERTCMD(&cmd->CMDYA) ||
           CONVERTCMD(&cmd->CMDXB) ||
           CONVERTCMD(&cmd->CMDYB)) {
             // damaged data
             yabsys.vdp1cycles += 70;
             return -1;
           }
       break;
  }


  x = cmd->CMDXA;
  y = cmd->CMDYA;
  // Setup Zoom Point
  switch ((cmd->CMDCTRL & 0x300) >> 8) {
    //left/right/center/none => Compute X
    case 0: //none
        cmd->CMDXB = cmd->CMDXC;
        cmd->CMDXD = cmd->CMDXA;
    break;
    case 1: //Left
    rw = cmd->CMDXB;
        if (rw < 0) return 0;
        cmd->CMDXB = cmd->CMDXA + rw;
        cmd->CMDXC = cmd->CMDXA + rw;
        cmd->CMDXD = cmd->CMDXA;
    break;
    case 2: //center
    rw = cmd->CMDXB;
        if (rw < 0) return 0;
        cmd->CMDXA = x - rw/2;
        cmd->CMDXB = x + (rw+1)/2;
        cmd->CMDXD = x - rw/2;
        cmd->CMDXC = x + (rw+1)/2;
    break;
    case 3: //right
    rw = cmd->CMDXB;
        if (rw < 0) return 0;
        cmd->CMDXA = x - rw;
        cmd->CMDXB = x;
        cmd->CMDXC = x;
        cmd->CMDXD = x - rw;
    break;
    default:
        break;
    }
  switch ((cmd->CMDCTRL & 0xC00) >> 10) {
    //left/right/center/none => Compute X
    case 0: //none
        cmd->CMDYB = cmd->CMDYA;
        cmd->CMDYD = cmd->CMDYC;
    break;
    case 1: //Top
    rh = cmd->CMDYB;
        if (rh < 0) return 0;
        cmd->CMDYB = cmd->CMDYA;
        cmd->CMDYC = cmd->CMDYA + rh;
        cmd->CMDYD = cmd->CMDYA + rh;
    break;
    case 2: //center
    rh = cmd->CMDYB;
        if (rh < 0) return 0;
        cmd->CMDYA = y - rh/2;
        cmd->CMDYB = y - rh/2;
        cmd->CMDYC = y + (rh+1)/2;
        cmd->CMDYD = y + (rh+1)/2;
    break;
    case 3: //bottom
    rh = cmd->CMDYB;
        if (rh < 0) return 0;
        cmd->CMDYA = y - rh;
        cmd->CMDYB = y - rh;
        cmd->CMDYC = y;
        cmd->CMDYD = y;
    break;
    default:
    break;
  }

  cmd->CMDXA += regs->localX;
  cmd->CMDYA += regs->localY;
  cmd->CMDXB += regs->localX;
  cmd->CMDYB += regs->localY;
  cmd->CMDXC += regs->localX;
  cmd->CMDYC += regs->localY;
  cmd->CMDXD += regs->localX;
  cmd->CMDYD += regs->localY;


  //mission 1 of burning rangers is loading a lot the vdp1.
  yabsys.vdp1cycles+= getScaledCycles(cmd);

  //gouraud
  memset(cmd->G, 0, sizeof(float)*12);
  if ((cmd->CMDPMOD & 4))
  {
    for (int i = 0; i < 4; i++){
      u16 color2 = Vdp1RamReadWord(NULL, Vdp1Ram, (Vdp1RamReadWord(NULL, Vdp1Ram, regs->addr + 0x1C) << 3) + (i << 1));
      cmd->G[(i * 3) + 0] = (float)((color2 & 0x001F)) / (float)(0x1F) - 0.5f;
      cmd->G[(i * 3) + 1] = (float)((color2 & 0x03E0) >> 5) / (float)(0x1F) - 0.5f;
      cmd->G[(i * 3) + 2] = (float)((color2 & 0x7C00) >> 10) / (float)(0x1F) - 0.5f;
    }
  }

  VIDCore->Vdp1ScaledSpriteDraw(cmd, ram, regs);
  return ret;
}

static int Vdp1DistortedSpriteDraw(vdp1cmd_struct *cmd, u8 * ram, Vdp1 * regs) {
  Vdp2 *varVdp2Regs = &Vdp2Lines[0];
  int ret = 1;

  if (emptyCmd(cmd)) {
    // damaged data
    yabsys.vdp1cycles += 70;
    return 0;
  }

  cmd->w = ((cmd->CMDSIZE >> 8) & 0x3F) * 8;
  cmd->h = cmd->CMDSIZE & 0xFF;
  if ((cmd->w == 0) || (cmd->h == 0)) {
    yabsys.vdp1cycles += 70;
    ret = 0;
  }

  cmd->flip = (cmd->CMDCTRL & 0x30) >> 4;

  if ( CONVERTCMD(&cmd->CMDXA) ||
       CONVERTCMD(&cmd->CMDYA) ||
       CONVERTCMD(&cmd->CMDXB) ||
       CONVERTCMD(&cmd->CMDYB) ||
       CONVERTCMD(&cmd->CMDXC) ||
       CONVERTCMD(&cmd->CMDYC) ||
       CONVERTCMD(&cmd->CMDXD) ||
       CONVERTCMD(&cmd->CMDYD)) {
         // damaged data
         yabsys.vdp1cycles += 70;
         return 0;
       }

  cmd->CMDXA += regs->localX;
  cmd->CMDYA += regs->localY;
  cmd->CMDXB += regs->localX;
  cmd->CMDYB += regs->localY;
  cmd->CMDXC += regs->localX;
  cmd->CMDYC += regs->localY;
  cmd->CMDXD += regs->localX;
  cmd->CMDYD += regs->localY;

  //mission 1 of burning rangers is loading a lot the vdp1.
  yabsys.vdp1cycles+= getDistortedCycles(cmd);

  memset(cmd->G, 0, sizeof(float)*12);
  if ((cmd->CMDPMOD & 4))
  {
    for (int i = 0; i < 4; i++){
      u16 color2 = Vdp1RamReadWord(NULL, Vdp1Ram, (Vdp1RamReadWord(NULL, Vdp1Ram, regs->addr + 0x1C) << 3) + (i << 1));
      cmd->G[(i * 3) + 0] = (float)((color2 & 0x001F)) / (float)(0x1F) - 0.5f;
      cmd->G[(i * 3) + 1] = (float)((color2 & 0x03E0) >> 5) / (float)(0x1F) - 0.5f;
      cmd->G[(i * 3) + 2] = (float)((color2 & 0x7C00) >> 10) / (float)(0x1F) - 0.5f;
    }
  }

  VIDCore->Vdp1DistortedSpriteDraw(cmd, ram, regs);
  return ret;
}

static int Vdp1PolygonDraw(vdp1cmd_struct *cmd, u8 * ram, Vdp1 * regs) {
  Vdp2 *varVdp2Regs = &Vdp2Lines[0];

  if ( CONVERTCMD(&cmd->CMDXA) ||
       CONVERTCMD(&cmd->CMDYA) ||
       CONVERTCMD(&cmd->CMDXB) ||
       CONVERTCMD(&cmd->CMDYB) ||
       CONVERTCMD(&cmd->CMDXC) ||
       CONVERTCMD(&cmd->CMDYC) ||
       CONVERTCMD(&cmd->CMDXD) ||
       CONVERTCMD(&cmd->CMDYD)) {
         // damaged data
         yabsys.vdp1cycles += 70;
         return 0;
       }

  cmd->CMDXA += regs->localX;
  cmd->CMDYA += regs->localY;
  cmd->CMDXB += regs->localX;
  cmd->CMDYB += regs->localY;
  cmd->CMDXC += regs->localX;
  cmd->CMDYC += regs->localY;
  cmd->CMDXD += regs->localX;
  cmd->CMDYD += regs->localY;

  yabsys.vdp1cycles += getPolygonCycles(cmd);
  //gouraud
  memset(cmd->G, 0, sizeof(float)*12);
  if ((cmd->CMDPMOD & 4))
  {
    for (int i = 0; i < 4; i++){
      u16 color2 = Vdp1RamReadWord(NULL, Vdp1Ram, (Vdp1RamReadWord(NULL, Vdp1Ram, regs->addr + 0x1C) << 3) + (i << 1));
      cmd->G[(i * 3) + 0] = (float)((color2 & 0x001F)) / (float)(0x1F) - 0.5f;
      cmd->G[(i * 3) + 1] = (float)((color2 & 0x03E0) >> 5) / (float)(0x1F) - 0.5f;
      cmd->G[(i * 3) + 2] = (float)((color2 & 0x7C00) >> 10) / (float)(0x1F) - 0.5f;
    }
  }
  cmd->w = 1;
  cmd->h = 1;
  cmd->flip = 0;

  VIDCore->Vdp1PolygonDraw(cmd, ram, regs);
  return 1;
}

static int Vdp1PolylineDraw(vdp1cmd_struct *cmd, u8 * ram, Vdp1 * regs) {

  Vdp2 *varVdp2Regs = &Vdp2Lines[0];

  cmd->w = 1;
  cmd->h = 1;
  cmd->flip = 0;

  if ( CONVERTCMD(&cmd->CMDXA) ||
       CONVERTCMD(&cmd->CMDYA) ||
       CONVERTCMD(&cmd->CMDXB) ||
       CONVERTCMD(&cmd->CMDYB) ||
       CONVERTCMD(&cmd->CMDXC) ||
       CONVERTCMD(&cmd->CMDYC) ||
       CONVERTCMD(&cmd->CMDXD) ||
       CONVERTCMD(&cmd->CMDYD)) {
         // damaged data
         yabsys.vdp1cycles += 70;
         return 0;
       }


  cmd->CMDXA += regs->localX;
  cmd->CMDYA += regs->localY;
  cmd->CMDXB += regs->localX;
  cmd->CMDYB += regs->localY;
  cmd->CMDXC += regs->localX;
  cmd->CMDYC += regs->localY;
  cmd->CMDXD += regs->localX;
  cmd->CMDYD += regs->localY;

  //gouraud
  memset(cmd->G, 0, sizeof(float)*12);
  if ((cmd->CMDPMOD & 4))
  {
    for (int i = 0; i < 4; i++){
      u16 color2 = Vdp1RamReadWord(NULL, Vdp1Ram, (Vdp1RamReadWord(NULL, Vdp1Ram, regs->addr + 0x1C) << 3) + (i << 1));
      cmd->G[(i * 3) + 0] = (float)((color2 & 0x001F)) / (float)(0x1F) - 0.5f;
      cmd->G[(i * 3) + 1] = (float)((color2 & 0x03E0) >> 5) / (float)(0x1F) - 0.5f;
      cmd->G[(i * 3) + 2] = (float)((color2 & 0x7C00) >> 10) / (float)(0x1F) - 0.5f;
    }
  }
  VIDCore->Vdp1PolylineDraw(cmd, ram, regs);

  return 1;
}

static int Vdp1LineDraw(vdp1cmd_struct *cmd, u8 * ram, Vdp1 * regs) {
  Vdp2 *varVdp2Regs = &Vdp2Lines[0];


  if ( CONVERTCMD(&cmd->CMDXA) ||
       CONVERTCMD(&cmd->CMDYA) ||
       CONVERTCMD(&cmd->CMDXB) ||
       CONVERTCMD(&cmd->CMDYB)) {
         // damaged data
         yabsys.vdp1cycles += 70;
         return 0;
       }


  cmd->CMDXA += regs->localX;
  cmd->CMDYA += regs->localY;
  cmd->CMDXB += regs->localX;
  cmd->CMDYB += regs->localY;
  cmd->CMDXC = cmd->CMDXB;
  cmd->CMDYC = cmd->CMDYB;
  cmd->CMDXD = cmd->CMDXA;
  cmd->CMDYD = cmd->CMDYA;

  //gouraud
  memset(cmd->G, 0, sizeof(float)*12);
  if ((cmd->CMDPMOD & 4))
  {
  for (int i = 0; i < 4; i++){
    u16 color2 = Vdp1RamReadWord(NULL, Vdp1Ram, (Vdp1RamReadWord(NULL, Vdp1Ram, regs->addr + 0x1C) << 3) + (i << 1));
    cmd->G[(i * 3) + 0] = (float)((color2 & 0x001F)) / (float)(0x1F) - 0.5f;
    cmd->G[(i * 3) + 1] = (float)((color2 & 0x03E0) >> 5) / (float)(0x1F) - 0.5f;
    cmd->G[(i * 3) + 2] = (float)((color2 & 0x7C00) >> 10) / (float)(0x1F) - 0.5f;
  }
  }
  cmd->w = 1;
  cmd->h = 1;
  cmd->flip = 0;

  VIDCore->Vdp1LineDraw(cmd, ram, regs);

  return 1;
}

static int rasterValue = 1708;

void Vdp1SetRaster(int is352) {
  if (is352)
    rasterValue = 1820;
  else
    rasterValue = 1708;
}

static int getVdp1CyclesPerLine(void)
{
  return (Vdp1External.blocked!=0)?0:rasterValue;
}

static u32 returnAddr = 0xffffffff;

#ifdef DEBUG_CMD_LIST
void debugCmdList() {
  YuiMsg("Draw %d (%d)\n", yabsys.LineCount, _Ygl->drawframe);
  for (int i=0;;i++)
  {
     char *string;
     u32 addr = Vdp1DebugGetCommandAddr(i);
     if ((string = Vdp1DebugGetCommandNumberName(addr)) == NULL)
        break;

     YuiMsg("\t%s\n", string);
  }
}
#endif
static u32 Vdp1DebugGetCommandNumberAddr(u32 number);

int EvaluateCmdListHash(Vdp1 * regs){
  int hash = 0;
  u32 addr = 0;
  u32 returnAddr = 0xFFFFFFFF;
  u32 commandCounter = 0;
  u16 command;

  command = T1ReadWord(Vdp1Ram, addr);

  while (!(command & 0x8000) && (commandCounter < 2000))
  {
      vdp1cmd_struct cmd;
     // Make sure we're still dealing with a valid command
     if ((command & 0x000C) == 0x000C)
        // Invalid, abort
        return hash;
      Vdp1ReadCommand(&cmd, addr, Vdp1Ram);
      hash ^= (cmd.CMDCTRL << 16) | cmd.CMDLINK;
      hash ^= (cmd.CMDPMOD << 16) | cmd.CMDCOLR;
      hash ^= (cmd.CMDSRCA << 16) | cmd.CMDSIZE;
      hash ^= (cmd.CMDXA << 16) | cmd.CMDYA;
      hash ^= (cmd.CMDXB << 16) | cmd.CMDYB;
      hash ^= (cmd.CMDXC << 16) | cmd.CMDYC;
      hash ^= (cmd.CMDXD << 16) | cmd.CMDYD;
      hash ^= (cmd.CMDGRDA << 16) | _Ygl->drawframe;

     // Determine where to go next
     switch ((command & 0x3000) >> 12)
     {
        case 0: // NEXT, jump to following table
           addr += 0x20;
           break;
        case 1: // ASSIGN, jump to CMDLINK
           addr = T1ReadWord(Vdp1Ram, addr + 2) * 8;
           break;
        case 2: // CALL, call a subroutine
           if (returnAddr == 0xFFFFFFFF)
              returnAddr = addr + 0x20;

           addr = T1ReadWord(Vdp1Ram, addr + 2) * 8;
           break;
        case 3: // RETURN, return from subroutine
           if (returnAddr != 0xFFFFFFFF) {
              addr = returnAddr;
              returnAddr = 0xFFFFFFFF;
           }
           else
              addr += 0x20;
           break;
     }

     if (addr > 0x7FFE0)
        return hash;
     command = T1ReadWord(Vdp1Ram, addr);
     commandCounter++;
  }
  return hash;
}

static int sameCmd(vdp1cmd_struct* a, vdp1cmd_struct* b) {
  if (a == NULL) return 0;
  if (b == NULL) return 0;
  if (emptyCmd(a)) return 0;
  int cmp = memcmp(a, b, 15*sizeof(int));
  if (cmp == 0) {
    return 1;
  }
  return 0;
}

/* Tracé exact (docs/modernisation/VDP1_EXACT.md) : le marcheur suit l'automate de tracé du
   VDP1 de MiSTer (vdp1_exact.c) et rend chaque ligne au rendu, qui la trace sur le GPU. Les
   crochets sont posés par le rendu (vk_vdp1_fil.c) ; g_v1x_actif dit si le tracé exact sert pour
   la liste qui commence (pas en tracé agrandi, ni avec KRONOS_VDP1=ancien). */
void (*g_v1x_cmd_hook)(const V1xCmd*) = NULL;
void (*g_v1x_ligne_hook)(const V1xLigne*) = NULL;
int (*g_v1x_actif)(void) = NULL;
V1xEtat g_v1x_etat;              /* registres de l'automate gardés d'une commande à l'autre */
static int v1x_on = 0, v1x_cmd_envoyee = 0;
static void v1x_ligne_cb(void* ctx, const V1xCmd* c, const V1xLigne* l) {
  (void)ctx;
  if (!v1x_cmd_envoyee) { g_v1x_cmd_hook(c); v1x_cmd_envoyee = 1; }
  g_v1x_ligne_hook(l);
}
/* Exécute une commande (tracé, découpe, coordonnée locale) ; rend sa durée en cycles du VDP1
   (PROVISOIRE : estimation, voir vdp1_exact.c). */
static long v1x_exec(u8* ram, Vdp1* regs) {
  V1xMemoire m;
  long cyc;
  memset(&m, 0, sizeof(m));
  m.vram = ram;
  m.ligne = v1x_ligne_cb;
  g_v1x_etat.tvmr = regs->TVMR;
  g_v1x_etat.fbcr = (u16)((regs->drawFBCR & 0xC) | (regs->FBCR & 0x10));
  v1x_cmd_envoyee = 0;
  cyc = v1x_commande(&g_v1x_etat, &m, regs->addr & 0x7FFE0);
  return cyc < 0 ? 0 : (cyc + 1) / 2;
}
void Vdp1ExactReset(void) { v1x_etat_init(&g_v1x_etat); }

static int lastHash = -1;
void Vdp1DrawCommands(u8 * ram, Vdp1 * regs)
{
  int cylesPerLine  = getVdp1CyclesPerLine();

  if ((Vdp1External.status&VDP1_STATUS_MASK) == VDP1_STATUS_IDLE) {
    FRAMELOG("Start vdp1 Draw %d(%d)\n", yabsys.LineCount, yabsys.DecilineCount);
    #if 0
    int newHash = EvaluateCmdListHash(regs);
    // Breaks megamanX4
    if (newHash == lastHash) {
      #ifdef DEBUG_CMD_LIST
      YuiMsg("Abort same command %x %x (%d) (%d)\n", newHash, lastHash, _Ygl->drawframe, yabsys.LineCount);
      #endif
      return;
    }
    lastHash = newHash;
    YuiMsg("The last list is 0x%x (%d) (%d)\n", newHash, _Ygl->drawframe, yabsys.LineCount);
    #endif
    #ifdef DEBUG_CMD_LIST
    debugCmdList();
    #endif

    returnAddr = 0xffffffff;
    nbCmdToProcess = 0;

     // Vdp1Regs->EDSR >>= 1;
     Vdp1Regs->addr = 0;
     // BEF <- CEF
     // CEF <- 0
     Vdp1Regs->COPR = 0;
     Vdp1Regs->lCOPR = 0;
     Vdp1Regs->drawFBCR = Vdp1Regs->FBCR & 0xC;   // DIE et DIL pris au départ du tracé
     if (VIDCore->startVdp1Render) VIDCore->startVdp1Render();
     v1x_on = g_v1x_actif && g_v1x_cmd_hook && g_v1x_ligne_hook && g_v1x_actif();
  }

   Vdp1External.status &= ~VDP1_STATUS_MASK;
   Vdp1External.status |= VDP1_STATUS_RUNNING;
   if (regs->addr > 0x7FFFF) {
     FRAMELOG("Address Error\n");
      Vdp1External.status &= ~VDP1_STATUS_MASK;
      Vdp1External.status |= VDP1_STATUS_IDLE;
      if (VIDCore->endVdp1Render) VIDCore->endVdp1Render();
      return; // address error
    }

    u16 command = Vdp1RamReadWord(NULL, ram, regs->addr);


   FRAMELOG_CMD("Command is 0x%x @ 0x%x available cycles %d %d(%d)\n", command, regs->addr, vdp1_clock, yabsys.LineCount, yabsys.DecilineCount);

   Vdp1External.checkEDSR = 0;

   vdp1cmd_struct oldCmd = {0};

   yabsys.vdp1cycles = 0;
   //Shall continue is used for prohibited usage of ENd bit. In case a command is valid (like polygon drawing) but with a end bit set, the command is executed then stopped.
   //Not sure it is really stopped in that case, maybe end bit is ignored for other code than 0x8000
   while (!(command & 0x8000) && (nbCmdToProcess < CMD_QUEUE_SIZE) && (CmdListInLoop == 0)) {
     int ret;
     vdp1cmd_struct cmd = {0};
      // First, process the command
      if (!(command & 0x4000)) { // if (!skip)
         int ret;
         if (vdp1_clock <= 0) {
           //No more clock cycle, wait next line
           return;
         }
         /* la commande ne devient la commande en cours (COPR) que lorsque le VDP1 peut la commencer, la
            précédente finie (temps du VDP1) ; avant, COPR passait à la suivante dès que la précédente était
            exécutée d'un coup, en avance sur son temps de tracé (banc matériel, durées du VDP1 : avancée de
            COPR contre le VDP1 de MiSTer ; correctif trouvé par le fil du banc matériel) */
         regs->COPR = (regs->addr & 0x7FFFF) >> 3;
         oldCmd = cmd;
         Vdp1ReadCommand(&cmd, regs->addr, ram);
         if (v1x_on && (command & 0x000F) <= 0xB) {
           /* tracé exact : toutes les commandes passent par l'automate (découpes comprises,
              qui gardent aussi les registres de Kronos à jour) */
           yabsys.vdp1cycles += v1x_exec(ram, regs);
           switch (command & 0x000F) {
             case 8: VIDCore->Vdp1UserClipping(&cmd, ram, regs); break;
             case 9: VIDCore->Vdp1SystemClipping(&cmd, ram, regs); break;
             case 10: VIDCore->Vdp1LocalCoordinate(&cmd, ram, regs); break;
             case 11: break;
             default: nbCmdToProcess++; break;
           }
         } else
         switch (command & 0x000F) {
           case 0: // normal sprite draw
           if (!sameCmd(&cmd, &oldCmd)) {
             ret = Vdp1NormalSpriteDraw(&cmd, ram, regs);
             if (ret == 1) nbCmdToProcess++;
             else {
               FRAMELOG_CMD("Reset vdp1_clock %d %d\n", yabsys.LineCount, __LINE__);
               vdp1_clock = 0; //Incorrect command, wait next line to continue
             }
           }
           break;
           case 1: // scaled sprite draw
           if (!sameCmd(&cmd, &oldCmd)) {
             ret = Vdp1ScaledSpriteDraw(&cmd, ram, regs);
             if (ret == 1) nbCmdToProcess++;
             else {
               FRAMELOG_CMD("Reset vdp1_clock %d %d\n", yabsys.LineCount, __LINE__);
               vdp1_clock = 0; //Incorrect command, wait next line to continue
             }
           }
           break;
           case 2: // distorted sprite draw
           case 3: /* this one should be invalid, but some games
           (Hardcore 4x4 for instance) use it instead of 2 */
           if (!sameCmd(&cmd, &oldCmd)) {
             ret = Vdp1DistortedSpriteDraw(&cmd, ram, regs);
             if (ret == 1) nbCmdToProcess++;
             else {
               FRAMELOG_CMD("Reset vdp1_clock %d %d\n", yabsys.LineCount, __LINE__);
               vdp1_clock = 0; //Incorrect command, wait next line to continue
             }
           }
           break;
           case 4: // polygon draw
           // if (!sameCmd(&cmd, &oldCmd)) {
             nbCmdToProcess += Vdp1PolygonDraw(&cmd, ram, regs);
             // }
             break;
             case 5: // polyline draw
             case 7: // undocumented mirror
             if (!sameCmd(&cmd, &oldCmd)) {
               nbCmdToProcess += Vdp1PolylineDraw(&cmd, ram, regs);
             }
             break;
             case 6: // line draw
             if (!sameCmd(&cmd, &oldCmd)) {
               nbCmdToProcess += Vdp1LineDraw(&cmd, ram, regs);
             }
             break;
             case 8: // user clipping coordinates
             yabsys.vdp1cycles += 16;
             if (!sameCmd(&cmd, &oldCmd)) {
               VIDCore->Vdp1UserClipping(&cmd, ram, regs);
             }
             break;
             case 11: // undocumented command
              //Do nothing as we are skipping it.
             break;
             case 9: // system clipping coordinates
             yabsys.vdp1cycles += 16;
             if (!sameCmd(&cmd, &oldCmd)) {
               VIDCore->Vdp1SystemClipping(&cmd, ram, regs);
             }
             break;
             case 10: // local coordinate
             yabsys.vdp1cycles += 16;
             if (!sameCmd(&cmd, &oldCmd)) {
               VIDCore->Vdp1LocalCoordinate(&cmd, ram, regs);
             }
             break;
             default: // Abort
             FRAMELOG("vdp1\t: Bad command: %x\n", command);
             Vdp1External.status &= ~VDP1_STATUS_MASK;
             Vdp1External.status |= VDP1_STATUS_IDLE;
             if (VIDCore->endVdp1Render) VIDCore->endVdp1Render();
             regs->COPR = (regs->addr & 0x7FFFF) >> 3;
             FRAMELOG("Clear EDSR\n");
             regs->EDSR = 0;
             return;
           }
      } else {
        regs->COPR = (regs->addr & 0x7FFFF) >> 3;
        /* commande sautée (JP bit 2) : lue mais pas exécutée, 50 cycles du VDP1 chez MiSTer simulé, comme
           les commandes sans tracé (vdp1_exact.c : 51 demi-cycles) ; banc matériel, D COMMANDES SAUTEES */
        yabsys.vdp1cycles += 26;
      }
      vdp1_clock -= yabsys.vdp1cycles;
      yabsys.vdp1cycles = 0;

      // Next, determine where to go next
      switch ((command & 0x3000) >> 12) {
      case 0: // NEXT, jump to following table
         regs->addr += 0x20;
         break;
      case 1: // ASSIGN, jump to CMDLINK
        {
          u32 oldAddr = regs->addr;
          regs->addr = T1ReadWord(ram, regs->addr + 2) * 8;
          if (((regs->addr == oldAddr) && (command & 0x4000)) || (regs->addr == 0))   {
            //The next adress is the same as the old adress and the command is skipped => Exit
            //The next adress is the start of the command list. It means the list has an infinte loop => Exit (used by Burning Rangers)
            //another example is Kanzen Chuukei Pro Yakyuu
            Vdp1LoopAddr = regs->addr + 2;
            regs->lCOPR = (regs->addr & 0x7FFFF) >> 3;
            FRAMELOG_CMD("Reset vdp1_clock addr = %x %d %d\n", regs->addr, yabsys.LineCount, __LINE__);
            vdp1_clock = 0;
            CmdListInLoop = 1;
            return;
          }
        }
         break;
      case 2: // CALL, call a subroutine
         if (returnAddr == 0xFFFFFFFF)
            returnAddr = regs->addr + 0x20;

         regs->addr = T1ReadWord(ram, regs->addr + 2) * 8;
         break;
      case 3: // RETURN, return from subroutine
         if (returnAddr != 0xFFFFFFFF) {
            regs->addr = returnAddr;
            returnAddr = 0xFFFFFFFF;
         }
         else
            regs->addr += 0x20;
         break;
      }

      command = Vdp1RamReadWord(NULL,ram, regs->addr);
      FRAMELOG_CMD("Command is 0x%x @ 0x%x\n", command, regs->addr);
      //If we change directly CPR to last value, scorcher will not boot.
      //If we do not change it, Noon will not start
      //So store the value and update COPR with last value at VBlank In
      regs->lCOPR = (regs->addr & 0x7FFFF) >> 3;
   }
   if (command & 0x8000) {
     if (vdp1_clock >= 0) {
       FRAMELOG("VDP1: Command Finished! count = %d @ %08X\n", nbCmdToProcess, regs->addr);
       Vdp1External.status &= ~VDP1_STATUS_MASK;
       Vdp1External.status |= VDP1_STATUS_IDLE;
       if (VIDCore->endVdp1Render) VIDCore->endVdp1Render();
       regs->COPR = (regs->addr & 0x7FFFF) >> 3;
       regs->lCOPR = (regs->addr & 0x7FFFF) >> 3;
       FRAMELOG("Set EDSR\n");
       regs->EDSR |= 2;
       Vdp1LoopAddr = -1;
     } else {
       FRAMELOG("Wait a bit before the stop. Enough for the command to end\n");
     }
   }
   // The CPU copy of the draw frame buffer is read back from the GPU once and then kept.
   // Commands have just been drawn: that copy is stale (hardware test bench, VDP1 section).
   _Ygl->vdp1fb_read_buf[_Ygl->drawframe] = NULL;
}

//ensure that registers are set correctly
void Vdp1FakeDrawCommands(u8 * ram, Vdp1 * regs)
{
   u16 command = T1ReadWord(ram, regs->addr);
   u32 commandCounter = 0;
   u32 returnAddr = 0xffffffff;
   vdp1cmd_struct cmd;
   // Vdp1Regs->EDSR >>= 1;

   while (!(command & 0x8000) && commandCounter < 2000) { // fix me
      // First, process the command
      if (!(command & 0x4000)) { // if (!skip)
         switch (command & 0x000F) {
         case 0: // normal sprite draw
         case 1: // scaled sprite draw
         case 2: // distorted sprite draw
         case 3: /* this one should be invalid, but some games
                 (Hardcore 4x4 for instance) use it instead of 2 */
         case 4: // polygon draw
         case 5: // polyline draw
         case 6: // line draw
         case 7: // undocumented polyline draw mirror
         case 11: // undocumented command - do nnothing
            break;
         case 8: // user clipping coordinates
            Vdp1ReadCommand(&cmd, regs->addr, ram);
            VIDCore->Vdp1UserClipping(&cmd, ram, regs);
            break;
         case 9: // system clipping coordinates
            Vdp1ReadCommand(&cmd, regs->addr, ram);
            VIDCore->Vdp1SystemClipping(&cmd, ram, regs);
            break;
         case 10: // local coordinate
            Vdp1ReadCommand(&cmd, regs->addr, ram);
            VIDCore->Vdp1LocalCoordinate(&cmd, ram, regs);
            break;
         default: // Abort
            FRAMELOG("vdp1\t: Bad command: %x\n", command);
            // regs->EDSR |= 2;
            regs->COPR = regs->addr >> 3;
            return;
         }
      }

      // Next, determine where to go next
      switch ((command & 0x3000) >> 12) {
      case 0: // NEXT, jump to following table
         regs->addr += 0x20;
         break;
      case 1: // ASSIGN, jump to CMDLINK
         regs->addr = T1ReadWord(ram, regs->addr + 2) * 8;
         break;
      case 2: // CALL, call a subroutine
         if (returnAddr == 0xFFFFFFFF)
            returnAddr = regs->addr + 0x20;

         regs->addr = T1ReadWord(ram, regs->addr + 2) * 8;
         break;
      case 3: // RETURN, return from subroutine
         if (returnAddr != 0xFFFFFFFF) {
            regs->addr = returnAddr;
            returnAddr = 0xFFFFFFFF;
         }
         else
            regs->addr += 0x20;
         break;
      }

      command = T1ReadWord(ram, regs->addr);
      commandCounter++;
   }
   if (command & 0x8000) {
     regs->EDSR |= 2;
   }
}

unsigned long long g_tm_vdp1_ns = 0;  /* mesure (KRONOS_TIMING) */
static int Vdp1Draw(void)
{
  FRAMELOG_CMD("Vdp1Draw %d\n", yabsys.LineCount);
  struct timespec t0_, t1_;
  clock_gettime(CLOCK_MONOTONIC, &t0_);
  VIDCore->Vdp1Draw();
  clock_gettime(CLOCK_MONOTONIC, &t1_);
  g_tm_vdp1_ns += (unsigned long long)(t1_.tv_sec - t0_.tv_sec) * 1000000000ull + (t1_.tv_nsec - t0_.tv_nsec);
   if ((Vdp1External.status&VDP1_STATUS_MASK) == VDP1_STATUS_IDLE) {
     FRAMELOG("Vdp1Draw end at line %d \n", yabsys.LineCount);
     ScuSendDrawEnd();
   }
   if ((Vdp1External.status&VDP1_STATUS_MASK) == VDP1_STATUS_IDLE) return 0;
   else return 1;
}

//////////////////////////////////////////////////////////////////////////////

static void Vdp1NoDraw(void) {
   Vdp1Regs->lCOPR = 0;
   Vdp1External.status &= ~VDP1_STATUS_MASK;
   Vdp1External.status |= VDP1_STATUS_IDLE;
   if (VIDCore->endVdp1Render) VIDCore->endVdp1Render();
   Vdp1FakeDrawCommands(Vdp1Ram, Vdp1Regs);
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL Vdp1ReadCommand(vdp1cmd_struct *cmd, u32 addr, u8* ram) {
   cmd->CMDCTRL = T1ReadWord(ram, addr);
   cmd->CMDLINK = T1ReadWord(ram, addr + 0x2);
   cmd->CMDPMOD = T1ReadWord(ram, addr + 0x4);
   cmd->CMDCOLR = T1ReadWord(ram, addr + 0x6);
   cmd->CMDSRCA = T1ReadWord(ram, addr + 0x8);
   cmd->CMDSIZE = T1ReadWord(ram, addr + 0xA);
   cmd->CMDXA = T1ReadWord(ram, addr + 0xC);
   cmd->CMDYA = T1ReadWord(ram, addr + 0xE);
   cmd->CMDXB = T1ReadWord(ram, addr + 0x10);
   cmd->CMDYB = T1ReadWord(ram, addr + 0x12);
   cmd->CMDXC = T1ReadWord(ram, addr + 0x14);
   cmd->CMDYC = T1ReadWord(ram, addr + 0x16);
   cmd->CMDXD = T1ReadWord(ram, addr + 0x18);
   cmd->CMDYD = T1ReadWord(ram, addr + 0x1A);
   cmd->CMDGRDA = T1ReadWord(ram, addr + 0x1C);
}

//////////////////////////////////////////////////////////////////////////////

/* Sauvegarde d'état, section « VDP1 » (docs/SAVESTATE.md) : registres, VRAM, avancement
   du tracé (modèle temporel), drapeaux de changement et d'effacement de tampon, et les deux
   tampons d'image relus du rendu (pixels de 16 bits, 512 x 256). Lire l'état ne change
   rien à la machine : l'ancien code relisait le tampon par Vdp1FrameBuffer16bReadByte, qui
   décompte le temps du VDP1 à chaque octet. */
extern void VIDCSStateVdp1FB(int frame, u16 *pix, int loading);   /* vulkan/vk_backend.c */
extern u8 *VIDCSStateVdp1RawRead(int frame, int kind, unsigned *w, unsigned *h);
extern void VIDCSStateVdp1RawPending(int frame, int kind, u8 *data, unsigned w, unsigned h);

void Vdp1StateSync(StateIO *io)
{
   static u16 pix[0x20000];
   int j;

   ST16(io, Vdp1Regs->TVMR); ST16(io, Vdp1Regs->FBCR); ST16(io, Vdp1Regs->PTMR);
   ST16(io, Vdp1Regs->EWDR); ST16(io, Vdp1Regs->EWLR); ST16(io, Vdp1Regs->EWRR);
   ST16(io, Vdp1Regs->ENDR); ST16(io, Vdp1Regs->EDSR); ST16(io, Vdp1Regs->LOPR);
   ST16(io, Vdp1Regs->COPR); ST16(io, Vdp1Regs->MODR); ST16(io, Vdp1Regs->lCOPR);
   ST32(io, Vdp1Regs->addr);
   STS16(io, Vdp1Regs->localX); STS16(io, Vdp1Regs->localY);
   ST16(io, Vdp1Regs->systemclipX1); ST16(io, Vdp1Regs->systemclipY1);
   ST16(io, Vdp1Regs->systemclipX2); ST16(io, Vdp1Regs->systemclipY2);
   ST16(io, Vdp1Regs->userclipX1); ST16(io, Vdp1Regs->userclipY1);
   ST16(io, Vdp1Regs->userclipX2); ST16(io, Vdp1Regs->userclipY2);

   STBYTES(io, Vdp1Ram, 0x80000);

   STS32(io, Vdp1External.disptoggle);
   STS32(io, Vdp1External.manualerase); STS32(io, Vdp1External.manualchange);
   STS32(io, Vdp1External.onecycleerase); STS32(io, Vdp1External.onelasterase);
   STS32(io, Vdp1External.onecyclechange); STS32(io, Vdp1External.useVBlankErase);
   STS32(io, Vdp1External.current_frame); STS32(io, Vdp1External.updateVdp1Ram);
   STS32(io, Vdp1External.checkEDSR); STS32(io, Vdp1External.status); STS32(io, Vdp1External.blocked);

   STS32(io, vdp1_clock);
   STS32(io, nbCmdToProcess); STS32(io, CmdListInLoop);
   STS32(io, needVdp1draw); STS32(io, oldNeedVdp1draw);
   ST32(io, lastVRamBankCol);
   STS32(io, Vdp1LoopAddr);
   ST8(io, FBCRChangeUpdated); ST8(io, FBCREraseUpdated);
   STS32(io, rasterValue);
   ST32(io, returnAddr);
   STS32(io, lastHash);
   STS32(io, VDP1_MASK);

   // Tampons d'image, puis les drapeaux du rendu qui les concernent (après : la remise en
   // place des pixels passe par ces drapeaux).
   for (j = 0; j < 2; j++) {
      if (!io->loading) VIDCSStateVdp1FB(j, pix, 0);
      STA16(io, pix, 0x20000);
      if (io->loading) VIDCSStateVdp1FB(j, pix, 1);
   }
   STS32(io, _Ygl->drawframe); STS32(io, _Ygl->readframe);
   for (j = 0; j < 2; j++) {
      STS32(io, _Ygl->shallVdp1Erase[j]);
      STS32(io, _Ygl->vdp1IsNotEmpty[j]);
      STS32(io, _Ygl->FBDirty[j]);
   }

   // Version 2 : textures du rendu telles quelles (haute résolution entrelacée : 1024 x 512,
   // les deux trames ; précision étendue du Gouraud). Appliquées après la mise en place de la
   // résolution (VIDCSStateVdp2Loaded) ; sinon le tampon de 16 bits ci-dessus sert seul.
   if (io->version >= 2) {
      int k;
      for (j = 0; j < 2; j++)
         for (k = 0; k < 2; k++) {
            unsigned rw = 0, rh = 0;
            u8 *raw = NULL;
            u32 w, h;
            if (!io->loading) raw = VIDCSStateVdp1RawRead(j, k, &rw, &rh);
            w = rw; h = rh;
            ST32(io, w); ST32(io, h);
            if (w > 4096 || h > 4096) { io->error = 1; return; }
            if (io->loading && w && h) raw = (u8 *)malloc((size_t)w * h * 4);
            if (w && h && raw) STBYTES(io, raw, (size_t)w * h * 4);
            if (io->loading && raw && !io->error) { VIDCSStateVdp1RawPending(j, k, raw, w, h); raw = NULL; }
            free(raw);
         }
   }

   // Version 3 : EDSR déjà décalé par une demande de tracé tombée dans les deux dernières
   // lignes (Vdp1TryDraw).
   if (io->version >= 3) {
      u8 shifted = (u8)(edsrShifted != 0);
      ST8(io, shifted);
      if (io->loading) edsrShifted = shifted;
   } else if (io->loading) {
      edsrShifted = 0;
   }

   // Version 4 : DIE et DIL pris au départ du tracé (double entrelacement du VDP1).
   if (io->version >= 4) {
      ST16(io, Vdp1Regs->drawFBCR);
   } else if (io->loading) {
      Vdp1Regs->drawFBCR = Vdp1Regs->FBCR & 0xC;
   }

   // Version 5 : registres de l'automate du tracé exact gardés d'une commande à l'autre
   // (découpes et coordonnée locale vues par MiSTer, tables lues au début des commandes,
   // mémoire de la file de motifs, HSS_EN et CLIP_H de la dernière ligne).
   if (io->version >= 5) {
      int k;
      STS16(io, g_v1x_etat.ux1); STS16(io, g_v1x_etat.uy1); STS16(io, g_v1x_etat.ux2); STS16(io, g_v1x_etat.uy2);
      STS16(io, g_v1x_etat.sx2); STS16(io, g_v1x_etat.sy2); STS16(io, g_v1x_etat.locx); STS16(io, g_v1x_etat.locy);
      for (k = 0; k < 4; k++) ST16(io, g_v1x_etat.grd[k]);
      for (k = 0; k < 16; k++) ST16(io, g_v1x_etat.clt[k]);
      ST16(io, g_v1x_etat.fifo[0]); ST16(io, g_v1x_etat.fifo[1]);
      STS32(io, g_v1x_etat.hss_en); ST32(io, g_v1x_etat.clip_h);
      // tracé exact actif pour la liste en cours : déduit du rendu en place (pas sauvé)
      if (io->loading) v1x_on = g_v1x_actif && g_v1x_cmd_hook && g_v1x_ligne_hook && g_v1x_actif();
   } else if (io->loading) {
      v1x_on = g_v1x_actif && g_v1x_cmd_hook && g_v1x_ligne_hook && g_v1x_actif();
      v1x_etat_init(&g_v1x_etat);
      g_v1x_etat.ux1 = (s16)(Vdp1Regs->userclipX1 & 0x3FF); g_v1x_etat.uy1 = (s16)(Vdp1Regs->userclipY1 & 0x3FF);
      g_v1x_etat.ux2 = (s16)(Vdp1Regs->userclipX2 & 0x3FF); g_v1x_etat.uy2 = (s16)(Vdp1Regs->userclipY2 & 0x3FF);
      g_v1x_etat.sx2 = (s16)(Vdp1Regs->systemclipX2 & 0x3FF); g_v1x_etat.sy2 = (s16)(Vdp1Regs->systemclipY2 & 0x3FF);
      g_v1x_etat.locx = (s16)(Vdp1Regs->localX & 0xFFF); g_v1x_etat.locy = (s16)(Vdp1Regs->localY & 0xFFF);
   }

   if (io->loading) {
      // État déduit : copie de la VRAM du fil VDP1, textures à refaire, format du tampon
      if (g_vdp1_resync_hook) g_vdp1_resync_hook();
      vdp1Ram_update_start = 0x0;
      vdp1Ram_update_end = 0x80000;
      Vdp1External.updateVdp1Ram = 1;
      if (Vdp1Regs->TVMR & 0x1) switchFB8bit();
      else switchFB16bit();
   }
}

//////////////////////////////////////////////////////////////////////////////

static u32 Vdp1DebugGetCommandNumberAddr(u32 number)
{
   u32 addr = 0;
   u32 returnAddr = 0xFFFFFFFF;
   u32 commandCounter = 0;
   u16 command;

   command = T1ReadWord(Vdp1Ram, addr);

   while (!(command & 0x8000) && (commandCounter != number) && (commandCounter<2000))
   {
      // Determine where to go next
      switch ((command & 0x3000) >> 12)
      {
         case 0: // NEXT, jump to following table
            addr += 0x20;
            break;
         case 1: // ASSIGN, jump to CMDLINK
            addr = T1ReadWord(Vdp1Ram, addr + 2) * 8;
            break;
         case 2: // CALL, call a subroutine
            if (returnAddr == 0xFFFFFFFF)
               returnAddr = addr + 0x20;

            addr = T1ReadWord(Vdp1Ram, addr + 2) * 8;
            break;
         case 3: // RETURN, return from subroutine
            if (returnAddr != 0xFFFFFFFF) {
               addr = returnAddr;
               returnAddr = 0xFFFFFFFF;
            }
            else
               addr += 0x20;
            break;
      }

      if (addr > 0x7FFE0)
         return 0xFFFFFFFF;
      command = T1ReadWord(Vdp1Ram, addr);
      commandCounter++;
   }

   if (commandCounter == number)
      return addr;
   else
      return 0xFFFFFFFF;
}

//////////////////////////////////////////////////////////////////////////////

Vdp1CommandType Vdp1DebugGetCommandType(u32 number)
{
   u32 addr;
   if ((addr = Vdp1DebugGetCommandNumberAddr(number)) != 0xFFFFFFFF)
   {
      const u16 command = T1ReadWord(Vdp1Ram, addr);
      if (command & 0x8000)
        return VDPCT_DRAW_END;
      else if ((command & 0x000F) < VDPCT_INVALID)
        return (Vdp1CommandType) (command & 0x000F);
   }

   return VDPCT_INVALID;
}

u32 Vdp1DebugGetCommandAddr(u32 number) {
  return Vdp1DebugGetCommandNumberAddr(number);
}

char *Vdp1DebugGetCommandRaw(u32 addr)
{
   u16 command;
   char *out;

   if (addr == 0xFFFFFFFF)
      return NULL;

   out = (char*)malloc(128*sizeof(char));
   command = T1ReadWord(Vdp1Ram, addr);

   if (command & 0x8000) {
     snprintf(out, 128, "END");
     return out;
   }

   // Next, determine where to go next
   switch ((command & 0x3000) >> 12) {
   case 0: // NEXT, jump to following table
      snprintf(out, 128, "NEXT 0x%x", addr+0x20);
      break;
   case 1: // ASSIGN, jump to CMDLINK
      snprintf(out, 128, "ASSIGN 0x%x", T1ReadWord(Vdp1Ram, addr + 2) * 8);
      break;
   case 2: // CALL, call a subroutine
      snprintf(out, 128, "CALL 0x%x", T1ReadWord(Vdp1Ram, addr + 2) * 8);
      break;
   case 3: // RETURN, return from subroutine
      snprintf(out, 128, "RETURN");
      break;
   default:
      free(out);
      out = NULL;
   }
   return out;
}

char *Vdp1DebugGetCommandNumberName(u32 addr)
{
   u16 command;

   if (addr != 0xFFFFFFFF)
   {
      command = T1ReadWord(Vdp1Ram, addr);

      if (command & 0x8000)
         return "Draw End";

      // Figure out command name
      switch (command & 0x000F)
      {
         case 0:
            return "Normal Sprite";
         case 1:
            return "Scaled Sprite";
         case 2:
            return "Distorted Sprite";
         case 3:
            return "Distorted Sprite *";
         case 4:
            return "Polygon";
         case 5:
            return "Polyline";
         case 6:
            return "Line";
         case 7:
            return "Polyline *";
         case 8:
            return "User Clipping Coordinates";
         case 9:
            return "System Clipping Coordinates";
         case 10:
            return "Local Coordinates";
         case 11:
            return "Command 0xB undocumented";
         default:
             return "Bad command - Abort";
      }
   }
   else
      return NULL;
}

//////////////////////////////////////////////////////////////////////////////

void Vdp1DebugCommand(u32 number, char *outstring)
{
   u16 command;
   vdp1cmd_struct cmd;
   u32 addr;

   if ((addr = Vdp1DebugGetCommandNumberAddr(number)) == 0xFFFFFFFF)
      return;

   command = T1ReadWord(Vdp1Ram, addr);

   if (command & 0x8000)
   {
      // Draw End
      outstring[0] = 0x00;
      return;
   }

   if (command & 0x4000)
   {
      AddString(outstring, "Command is skipped\r\n");
      return;
   }

   Vdp1ReadCommand(&cmd, addr, Vdp1Ram);

   if ((cmd.CMDCTRL & 0x000F) < 4) {
     cmd.w = ((cmd.CMDSIZE >> 8) & 0x3F) * 8;
     cmd.h = cmd.CMDSIZE & 0xFF;
   }

   int invalid = 0;
   switch (cmd.CMDCTRL & 0x000F)
   {
      case 0:
         AddString(outstring, "Normal Sprite\r\n");
         AddString(outstring, "CMDXA = 0x%04x, CMDYA = 0x%04x\r\n", cmd.CMDXA&0xFFFF, cmd.CMDYA&0xFFFF);
         invalid = CONVERTCMD(&cmd.CMDXA) || CONVERTCMD(&cmd.CMDYA);
         if (invalid) {
           AddString(outstring, "Invalid coordinates - Not drawn\n");
         } else {
           AddString(outstring, "x = %d, y = %d\r\n", (s16)cmd.CMDXA, (s16)cmd.CMDYA);
           int cycles = getNormalCycles(&cmd);
           AddString(outstring, "estimated cycles=%d\n", cycles);
         }

         break;
      case 1:
         AddString(outstring, "Scaled Sprite\r\n");

         AddString(outstring, "Zoom Point: ");

         switch ((cmd.CMDCTRL >> 8) & 0xF)
         {
            case 0x0:
               AddString(outstring, "Only two coordinates\r\n");
               invalid = CONVERTCMD(&cmd.CMDXC) || CONVERTCMD(&cmd.CMDYC);
               break;
            case 0x5:
               AddString(outstring, "Upper-left\r\n");
               invalid = CONVERTCMD(&cmd.CMDXB) || CONVERTCMD(&cmd.CMDYB);
               break;
            case 0x6:
               AddString(outstring, "Upper-center\r\n");
               invalid = CONVERTCMD(&cmd.CMDXB) || CONVERTCMD(&cmd.CMDYB);
               break;
            case 0x7:
               AddString(outstring, "Upper-right\r\n");
               invalid = CONVERTCMD(&cmd.CMDXB) || CONVERTCMD(&cmd.CMDYB);
               break;
            case 0x9:
               AddString(outstring, "Center-left\r\n");
               invalid = CONVERTCMD(&cmd.CMDXB) || CONVERTCMD(&cmd.CMDYB);
               break;
            case 0xA:
               AddString(outstring, "Center-center\r\n");
               invalid = CONVERTCMD(&cmd.CMDXB) || CONVERTCMD(&cmd.CMDYB);
               break;
            case 0xB:
               AddString(outstring, "Center-right\r\n");
               invalid = CONVERTCMD(&cmd.CMDXB) || CONVERTCMD(&cmd.CMDYB);
               break;
            case 0xC:
               AddString(outstring, "Lower-left\r\n");
               invalid = CONVERTCMD(&cmd.CMDXB) || CONVERTCMD(&cmd.CMDYB);
               break;
            case 0xE:
               AddString(outstring, "Lower-center\r\n");
               invalid = CONVERTCMD(&cmd.CMDXB) || CONVERTCMD(&cmd.CMDYB);
               break;
            case 0xF:
               AddString(outstring, "Lower-right\r\n");
               invalid = CONVERTCMD(&cmd.CMDXB) || CONVERTCMD(&cmd.CMDYB);
               break;
            default: break;
         }

         AddString(outstring, "CMDXA = 0x%04x, CMDYA = 0x%04x\r\n", cmd.CMDXA&0xFFFF, cmd.CMDYA&0xFFFF);
         AddString(outstring, "CMDXB = 0x%04x, CMDYB = 0x%04x\r\n", cmd.CMDXB&0xFFFF, cmd.CMDYB&0xFFFF);
         AddString(outstring, "CMDXC = 0x%04x, CMDYC = 0x%04x\r\n", cmd.CMDXC&0xFFFF, cmd.CMDYC&0xFFFF);
         invalid |= CONVERTCMD(&cmd.CMDXA) || CONVERTCMD(&cmd.CMDYA);
         if (invalid) {
           AddString(outstring, "Invalid coordinates - Not drawn\n");
         } else {
           s16 x = cmd.CMDXA;
           s16 y = cmd.CMDYA;
           s16 rh = 0;
           s16 rw = 0;
           // Setup Zoom Point
           switch ((cmd.CMDCTRL & 0xF00) >> 8)
           {
           case 0x0: // Only two coordinates
             rw = cmd.CMDXC - cmd.CMDXA;
             rh = cmd.CMDYC - cmd.CMDYA;
             break;
           case 0x5: // Upper-left
             rw = cmd.CMDXB;
             rh = cmd.CMDYB;
             if ((rw < 0)||(rh <0)) {
               return;
             }
             break;
           case 0x6: // Upper-Center
             rw = cmd.CMDXB;
             rh = cmd.CMDYB;
             x = x - rw / 2;
             if ((rw < 0)||(rh <0)) {
               return;
             }
             break;
           case 0x7: // Upper-Right
             rw = cmd.CMDXB;
             rh = cmd.CMDYB;
             x = x - rw;
             if ((rw < 0)||(rh <0)) {
               return;
             }
             break;
           case 0x9: // Center-left
             rw = cmd.CMDXB;
             rh = cmd.CMDYB;
             y = y - rh / 2;
             if ((rw < 0)||(rh <0)) {
               return;
             }
             break;
           case 0xA: // Center-center
             rw = cmd.CMDXB;
             rh = cmd.CMDYB;
             x = x - rw / 2;
             y = y - rh / 2;
             break;
           case 0xB: // Center-right
             rw = cmd.CMDXB;
             rh = cmd.CMDYB;
             x = x - rw;
             y = y - rh / 2;
             if ((rw < 0)||(rh <0)) {
               return;
             }
             break;
           case 0xD: // Lower-left
             rw = cmd.CMDXB;
             rh = cmd.CMDYB;
             y = y - rh;
             if ((rw < 0)||(rh <0)) {
               return;
             }
             break;
           case 0xE: // Lower-center
             rw = cmd.CMDXB;
             rh = cmd.CMDYB;
             x = x - rw / 2;
             y = y - rh;
             break;
           case 0xF: // Lower-right
             rw = cmd.CMDXB;
             rh = cmd.CMDYB;
             x = x - rw;
             y = y - rh;
             if ((rw < 0)||(rh <0)) {
               return;
             }
             break;
           default: break;
           }
           cmd.CMDXA = x;
           cmd.CMDYA = y;
           cmd.CMDXB = x + rw;
           cmd.CMDYB = y;
           cmd.CMDXC = x + rw;
           cmd.CMDYC = y + rh;
           cmd.CMDXD = x;
           cmd.CMDYD = y + rh;
           AddString(outstring, "x1 = %d, y1 = %d, x2 = %d, y2 = %d\r\n", (s16)cmd.CMDXA, (s16)cmd.CMDYA, (s16)cmd.CMDXB, (s16)cmd.CMDYB);
           AddString(outstring, "x3 = %d, y3 = %d, x4 = %d, y4 = %d\r\n", (s16)cmd.CMDXC, (s16)cmd.CMDYC, (s16)cmd.CMDXD, (s16)cmd.CMDYD);
           int cycles = getScaledCycles(&cmd);
           AddString(outstring, "estimated cycles=%d\n", cycles);
         }
         break;
      case 2:
         AddString(outstring, "Distorted Sprite\r\n");
         AddString(outstring, "CMDXA = 0x%04x, CMDYA = 0x%04x\r\n", cmd.CMDXA&0xFFFF, cmd.CMDYA&0xFFFF);
         AddString(outstring, "CMDXB = 0x%04x, CMDYB = 0x%04x\r\n", cmd.CMDXB&0xFFFF, cmd.CMDYB&0xFFFF);
         AddString(outstring, "CMDXC = 0x%04x, CMDYC = 0x%04x\r\n", cmd.CMDXC&0xFFFF, cmd.CMDYC&0xFFFF);
         AddString(outstring, "CMDXD = 0x%04x, CMDYD = 0x%04x\r\n", cmd.CMDXD&0xFFFF, cmd.CMDYD&0xFFFF);
         invalid = CONVERTCMD(&cmd.CMDXA) || CONVERTCMD(&cmd.CMDYA);
         invalid |= CONVERTCMD(&cmd.CMDXB) || CONVERTCMD(&cmd.CMDYB);
         invalid |= CONVERTCMD(&cmd.CMDXC) || CONVERTCMD(&cmd.CMDYC);
         invalid |= CONVERTCMD(&cmd.CMDXD) || CONVERTCMD(&cmd.CMDYD);
         if (invalid) {
           AddString(outstring, "Invalid coordinates - Not drawn\n");
         } else {
           AddString(outstring, "x1 = %d, y1 = %d, x2 = %d, y2 = %d\r\n", (s16)cmd.CMDXA, (s16)cmd.CMDYA, (s16)cmd.CMDXB, (s16)cmd.CMDYB);
           AddString(outstring, "x3 = %d, y3 = %d, x4 = %d, y4 = %d\r\n", (s16)cmd.CMDXC, (s16)cmd.CMDYC, (s16)cmd.CMDXD, (s16)cmd.CMDYD);
           int cycles = getDistortedCycles(&cmd);
           AddString(outstring, "estimated cycles=%d\n", cycles);
         }
         break;
      case 3:
         AddString(outstring, "Distorted Sprite *\r\n");
         AddString(outstring, "CMDXA = 0x%04x, CMDYA = 0x%04x\r\n", cmd.CMDXA&0xFFFF, cmd.CMDYA&0xFFFF);
         AddString(outstring, "CMDXB = 0x%04x, CMDYB = 0x%04x\r\n", cmd.CMDXB&0xFFFF, cmd.CMDYB&0xFFFF);
         AddString(outstring, "CMDXC = 0x%04x, CMDYC = 0x%04x\r\n", cmd.CMDXC&0xFFFF, cmd.CMDYC&0xFFFF);
         AddString(outstring, "CMDXD = 0x%04x, CMDYD = 0x%04x\r\n", cmd.CMDXD&0xFFFF, cmd.CMDYD&0xFFFF);
         invalid = CONVERTCMD(&cmd.CMDXA) || CONVERTCMD(&cmd.CMDYA);
         invalid |= CONVERTCMD(&cmd.CMDXB) || CONVERTCMD(&cmd.CMDYB);
         invalid |= CONVERTCMD(&cmd.CMDXC) || CONVERTCMD(&cmd.CMDYC);
         invalid |= CONVERTCMD(&cmd.CMDXD) || CONVERTCMD(&cmd.CMDYD);
         if (invalid) {
           AddString(outstring, "Invalid coordinates - Not drawn\n");
         } else {
           AddString(outstring, "x1 = %d, y1 = %d, x2 = %d, y2 = %d\r\n", (s16)cmd.CMDXA, (s16)cmd.CMDYA, (s16)cmd.CMDXB, (s16)cmd.CMDYB);
           AddString(outstring, "x3 = %d, y3 = %d, x4 = %d, y4 = %d\r\n", (s16)cmd.CMDXC, (s16)cmd.CMDYC, (s16)cmd.CMDXD, (s16)cmd.CMDYD);
           int cycles = getDistortedCycles(&cmd);
           AddString(outstring, "estimated cycles=%d\n", cycles);
         }
         break;
      case 4:
         AddString(outstring, "Polygon\r\n");
         AddString(outstring, "CMDXA = 0x%04x, CMDYA = 0x%04x\r\n", cmd.CMDXA&0xFFFF, cmd.CMDYA&0xFFFF);
         AddString(outstring, "CMDXB = 0x%04x, CMDYB = 0x%04x\r\n", cmd.CMDXB&0xFFFF, cmd.CMDYB&0xFFFF);
         AddString(outstring, "CMDXC = 0x%04x, CMDYC = 0x%04x\r\n", cmd.CMDXC&0xFFFF, cmd.CMDYC&0xFFFF);
         AddString(outstring, "CMDXD = 0x%04x, CMDYD = 0x%04x\r\n", cmd.CMDXD&0xFFFF, cmd.CMDYD&0xFFFF);
         invalid = CONVERTCMD(&cmd.CMDXA) || CONVERTCMD(&cmd.CMDYA);
         invalid |= CONVERTCMD(&cmd.CMDXB) || CONVERTCMD(&cmd.CMDYB);
         invalid |= CONVERTCMD(&cmd.CMDXC) || CONVERTCMD(&cmd.CMDYC);
         invalid |= CONVERTCMD(&cmd.CMDXD) || CONVERTCMD(&cmd.CMDYD);
         if (invalid) {
           AddString(outstring, "Invalid coordinates - Not drawn\n");
         } else {
           AddString(outstring, "x1 = %d, y1 = %d, x2 = %d, y2 = %d\r\n", (s16)cmd.CMDXA, (s16)cmd.CMDYA, (s16)cmd.CMDXB, (s16)cmd.CMDYB);
           AddString(outstring, "x3 = %d, y3 = %d, x4 = %d, y4 = %d\r\n", (s16)cmd.CMDXC, (s16)cmd.CMDYC, (s16)cmd.CMDXD, (s16)cmd.CMDYD);
           int cycles = getPolygonCycles(&cmd);
           AddString(outstring, "estimated cycles=%d\n", cycles);
         }
         break;
      case 5:
         AddString(outstring, "Polyline\r\n");
         AddString(outstring, "CMDXA = 0x%04x, CMDYA = 0x%04x\r\n", cmd.CMDXA&0xFFFF, cmd.CMDYA&0xFFFF);
         AddString(outstring, "CMDXB = 0x%04x, CMDYB = 0x%04x\r\n", cmd.CMDXB&0xFFFF, cmd.CMDYB&0xFFFF);
         AddString(outstring, "CMDXC = 0x%04x, CMDYC = 0x%04x\r\n", cmd.CMDXC&0xFFFF, cmd.CMDYC&0xFFFF);
         AddString(outstring, "CMDXD = 0x%04x, CMDYD = 0x%04x\r\n", cmd.CMDXD&0xFFFF, cmd.CMDYD&0xFFFF);
         invalid = CONVERTCMD(&cmd.CMDXA) || CONVERTCMD(&cmd.CMDYA);
         invalid |= CONVERTCMD(&cmd.CMDXB) || CONVERTCMD(&cmd.CMDYB);
         invalid |= CONVERTCMD(&cmd.CMDXC) || CONVERTCMD(&cmd.CMDYC);
         invalid |= CONVERTCMD(&cmd.CMDXD) || CONVERTCMD(&cmd.CMDYD);
         if (invalid) {
           AddString(outstring, "Invalid coordinates - Not drawn\n");
         } else {
           AddString(outstring, "x1 = %d, y1 = %d, x2 = %d, y2 = %d\r\n", (s16)cmd.CMDXA, (s16)cmd.CMDYA, (s16)cmd.CMDXB, (s16)cmd.CMDYB);
           AddString(outstring, "x3 = %d, y3 = %d, x4 = %d, y4 = %d\r\n", (s16)cmd.CMDXC, (s16)cmd.CMDYC, (s16)cmd.CMDXD, (s16)cmd.CMDYD);
         }
         break;
      case 6:
         AddString(outstring, "Line\r\n");
         AddString(outstring, "CMDXA = 0x%04x, CMDYA = 0x%04x\r\n", cmd.CMDXA&0xFFFF, cmd.CMDYA&0xFFFF);
         AddString(outstring, "CMDXB = 0x%04x, CMDYB = 0x%04x\r\n", cmd.CMDXB&0xFFFF, cmd.CMDYB&0xFFFF);
         invalid = CONVERTCMD(&cmd.CMDXA) || CONVERTCMD(&cmd.CMDYA);
         invalid |= CONVERTCMD(&cmd.CMDXB) || CONVERTCMD(&cmd.CMDYB);
         if (invalid) {
           AddString(outstring, "Invalid coordinates - Not drawn\n");
         } else {
           AddString(outstring, "x1 = %d, y1 = %d, x2 = %d, y2 = %d\r\n", (s16)cmd.CMDXA, (s16)cmd.CMDYA, (s16)cmd.CMDXB, (s16)cmd.CMDYB);
         }
         break;
      case 7:
         AddString(outstring, "Polyline *\r\n");
         AddString(outstring, "CMDXA = 0x%04x, CMDYA = 0x%04x\r\n", cmd.CMDXA&0xFFFF, cmd.CMDYA&0xFFFF);
         AddString(outstring, "CMDXB = 0x%04x, CMDYB = 0x%04x\r\n", cmd.CMDXB&0xFFFF, cmd.CMDYB&0xFFFF);
         AddString(outstring, "CMDXC = 0x%04x, CMDYC = 0x%04x\r\n", cmd.CMDXC&0xFFFF, cmd.CMDYC&0xFFFF);
         AddString(outstring, "CMDXD = 0x%04x, CMDYD = 0x%04x\r\n", cmd.CMDXD&0xFFFF, cmd.CMDYD&0xFFFF);
         invalid = CONVERTCMD(&cmd.CMDXA) || CONVERTCMD(&cmd.CMDYA);
         invalid |= CONVERTCMD(&cmd.CMDXB) || CONVERTCMD(&cmd.CMDYB);
         invalid |= CONVERTCMD(&cmd.CMDXC) || CONVERTCMD(&cmd.CMDYC);
         invalid |= CONVERTCMD(&cmd.CMDXD) || CONVERTCMD(&cmd.CMDYD);
         if (invalid) {
           AddString(outstring, "Invalid coordinates - Not drawn\n");
         } else {
           AddString(outstring, "x1 = %d, y1 = %d, x2 = %d, y2 = %d\r\n", (s16)cmd.CMDXA, (s16)cmd.CMDYA, (s16)cmd.CMDXB, (s16)cmd.CMDYB);
           AddString(outstring, "x3 = %d, y3 = %d, x4 = %d, y4 = %d\r\n", (s16)cmd.CMDXC, (s16)cmd.CMDYC, (s16)cmd.CMDXD, (s16)cmd.CMDYD);
         }
         break;
      case 8:
         AddString(outstring, "User Clipping\r\n");
         AddString(outstring, "x1 = %d, y1 = %d, x2 = %d, y2 = %d\r\n", (s16)cmd.CMDXA, (s16)cmd.CMDYA, (s16)cmd.CMDXC, (s16)cmd.CMDYC);
         break;
      case 9:
         AddString(outstring, "System Clipping\r\n");
         AddString(outstring, "x1 = 0, y1 = 0, x2 = %d, y2 = %d\r\n", (s16)cmd.CMDXC, (s16)cmd.CMDYC);
         break;
      case 10:
         AddString(outstring, "Local Coordinates\r\n");
         AddString(outstring, "x = %d, y = %d\r\n", (s16)cmd.CMDXA, (s16)cmd.CMDYA);
         break;
      default:
         AddString(outstring, "Invalid command\r\n");
         return;
   }

   // Only Sprite commands use CMDSRCA, CMDSIZE
   if (!(cmd.CMDCTRL & 0x000C))
   {
      AddString(outstring, "Texture address = %08X\r\n", ((unsigned int)cmd.CMDSRCA) << 3);
      AddString(outstring, "Texture width = %d, height = %d\r\n", MAX(1, (cmd.CMDSIZE & 0x3F00) >> 5), MAX(1,cmd.CMDSIZE & 0xFF));
      if ((((cmd.CMDSIZE & 0x3F00) >> 5)==0) || ((cmd.CMDSIZE & 0xFF)==0)) AddString(outstring, "Texture malformed \r\n");
      AddString(outstring, "Texture read direction: ");

      switch ((cmd.CMDCTRL >> 4) & 0x3)
      {
         case 0:
            AddString(outstring, "Normal\r\n");
            break;
         case 1:
            AddString(outstring, "Reversed horizontal\r\n");
            break;
         case 2:
            AddString(outstring, "Reversed vertical\r\n");
            break;
         case 3:
            AddString(outstring, "Reversed horizontal and vertical\r\n");
            break;
         default: break;
      }
   }

   // Only draw commands use CMDPMOD
   if (!(cmd.CMDCTRL & 0x0008))
   {
      if (cmd.CMDPMOD & 0x8000)
      {
         AddString(outstring, "MSB set\r\n");
      }

      if (cmd.CMDPMOD & 0x1000)
      {
         AddString(outstring, "High Speed Shrink Enabled\r\n");
      }

      if (!(cmd.CMDPMOD & 0x0800))
      {
         AddString(outstring, "Pre-clipping Enabled\r\n");
      }

      if (cmd.CMDPMOD & 0x0400)
      {
         AddString(outstring, "User Clipping Enabled\r\n");
         AddString(outstring, "Clipping Mode = %d\r\n", (cmd.CMDPMOD >> 9) & 0x1);
      }

      if (cmd.CMDPMOD & 0x0100)
      {
         AddString(outstring, "Mesh Enabled\r\n");
      }

      if (!(cmd.CMDPMOD & 0x0080))
      {
         AddString(outstring, "End Code Enabled\r\n");
      }

      if (!(cmd.CMDPMOD & 0x0040))
      {
         AddString(outstring, "Transparent Pixel Enabled\r\n");
      }

      if (cmd.CMDCTRL & 0x0004){
          AddString(outstring, "Non-textured color: %04X\r\n", cmd.CMDCOLR);
      } else {
          AddString(outstring, "Color mode: ");

          switch ((cmd.CMDPMOD >> 3) & 0x7)
          {
             case 0:
                AddString(outstring, "4 BPP(16 color bank)\r\n");
                AddString(outstring, "Color bank: %08X\r\n", (cmd.CMDCOLR));
                break;
             case 1:
                AddString(outstring, "4 BPP(16 color LUT)\r\n");
                AddString(outstring, "Color lookup table: %08X\r\n", (cmd.CMDCOLR));
                break;
             case 2:
                AddString(outstring, "8 BPP(64 color bank)\r\n");
                AddString(outstring, "Color bank: %08X\r\n", (cmd.CMDCOLR));
                break;
             case 3:
                AddString(outstring, "8 BPP(128 color bank)\r\n");
                AddString(outstring, "Color bank: %08X\r\n", (cmd.CMDCOLR));
                break;
             case 4:
                AddString(outstring, "8 BPP(256 color bank)\r\n");
                AddString(outstring, "Color bank: %08X\r\n", (cmd.CMDCOLR));
                break;
             case 5:
                AddString(outstring, "15 BPP(RGB)\r\n");
                break;
             default: break;
          }
        }

      AddString(outstring, "Color Calc. mode: ");

      switch (cmd.CMDPMOD & 0x7)
      {
         case 0:
            AddString(outstring, "Replace\r\n");
            break;
         case 1:
            AddString(outstring, "Cannot overwrite/Shadow\r\n");
            break;
         case 2:
            AddString(outstring, "Half-luminance\r\n");
            break;
         case 3:
            AddString(outstring, "Replace/Half-transparent\r\n");
            break;
         case 4:
            AddString(outstring, "Gouraud Shading\r\n");
            AddString(outstring, "Gouraud Shading Table = %08X\r\n", ((unsigned int)cmd.CMDGRDA) << 3);
            break;
         case 6:
            AddString(outstring, "Gouraud Shading + Half-luminance\r\n");
            AddString(outstring, "Gouraud Shading Table = %08X\r\n", ((unsigned int)cmd.CMDGRDA) << 3);
            break;
         case 7:
            AddString(outstring, "Gouraud Shading/Gouraud Shading + Half-transparent\r\n");
            AddString(outstring, "Gouraud Shading Table = %08X\r\n", ((unsigned int)cmd.CMDGRDA) << 3);
            break;
         default: break;
      }
   }
}

//////////////////////////////////////////////////////////////////////////////

static u32 ColorRamGetColor(u32 colorindex)
{
   switch(Vdp2Internal.ColorMode)
   {
      case 0:
      case 1:
      {
         u32 tmp;
         colorindex <<= 1;
         tmp = T2ReadWord(Vdp2ColorRam, colorindex & 0xFFF);
         return SAT2YAB1(0xFF, tmp);
      }
      case 2:
      {
         u32 tmp1, tmp2;
         colorindex <<= 2;
         colorindex &= 0xFFF;
         tmp1 = T2ReadWord(Vdp2ColorRam, colorindex);
         tmp2 = T2ReadWord(Vdp2ColorRam, colorindex+2);
         return SAT2YAB2(0xFF, tmp1, tmp2);
      }
      default: break;
   }

   return 0;
}

//////////////////////////////////////////////////////////////////////////////

static INLINE int CheckEndcode(int dot, int endcode, int *code)
{
   if (dot == endcode)
   {
      code[0]++;
      if (code[0] == 2)
      {
         code[0] = 0;
         return 2;
      }
      return 1;
   }

   return 0;
}

//////////////////////////////////////////////////////////////////////////////

static INLINE int DoEndcode(int count, u32 *charAddr, u32 **textdata, int width, int xoff, int oddpixel, int pixelsize)
{
   if (count > 1)
   {
      float divisor = (float)(8 / pixelsize);

      if(divisor != 0)
         charAddr[0] += (int)((float)(width - xoff + oddpixel) / divisor);
      memset(textdata[0], 0, sizeof(u32) * (width - xoff));
      textdata[0] += (width - xoff);
      return 1;
   }
   else
      *textdata[0]++ = 0;

   return 0;
}

//////////////////////////////////////////////////////////////////////////////

u32 *Vdp1DebugTexture(u32 number, int *w, int *h)
{
   u16 command;
   vdp1cmd_struct cmd;
   u32 addr;
   u32 *texture;
   u32 charAddr;
   u32 dot;
   u8 SPD;
   u32 alpha;
   u32 *textdata;
   int isendcode=0;
   int code=0;
   int ret;

   if ((addr = Vdp1DebugGetCommandNumberAddr(number)) == 0xFFFFFFFF)
      return NULL;

   command = T1ReadWord(Vdp1Ram, addr);

   if (command & 0x8000)
      // Draw End
      return NULL;

   if (command & 0x4000)
      // Command Skipped
      return NULL;

   Vdp1ReadCommand(&cmd, addr, Vdp1Ram);

   switch (cmd.CMDCTRL & 0x000F)
   {
      case 0: // Normal Sprite
      case 1: // Scaled Sprite
      case 2: // Distorted Sprite
      case 3: // Distorted Sprite *
         w[0] = MAX(1, (cmd.CMDSIZE & 0x3F00) >> 5);
         h[0] = MAX(1, cmd.CMDSIZE & 0xFF);

         if ((texture = (u32 *)malloc(sizeof(u32) * w[0] * h[0])) == NULL)
            return NULL;

         if (!(cmd.CMDPMOD & 0x80))
         {
            isendcode = 1;
            code = 0;
         }
         else
            isendcode = 0;
         break;
      case 4: // Polygon
      case 5: // Polyline
      case 6: // Line
      case 7: // Polyline *
         // Do 1x1 pixel
         w[0] = 1;
         h[0] = 1;
         if ((texture = (u32 *)malloc(sizeof(u32))) == NULL)
            return NULL;

         if (cmd.CMDCOLR & 0x8000)
            texture[0] = SAT2YAB1(0xFF, cmd.CMDCOLR);
         else
            texture[0] = ColorRamGetColor(cmd.CMDCOLR);

         return texture;
      case 8: // User Clipping
      case 9: // System Clipping
      case 10: // Local Coordinates
      case 11: // undocumented
         return NULL;
      default: // Invalid command
         return NULL;
   }

   charAddr = cmd.CMDSRCA * 8;
   SPD = ((cmd.CMDPMOD & 0x40) != 0);
   alpha = 0xFF;
   textdata = texture;

   switch((cmd.CMDPMOD >> 3) & 0x7)
   {
      case 0:
      {
         // 4 bpp Bank mode
         u32 colorBank = cmd.CMDCOLR;
         u32 colorOffset = (Vdp2Regs->CRAOFB & 0x70) << 4;
         u16 i;

         for(i = 0;i < h[0];i++)
         {
            u16 j;
            j = 0;
            while(j < w[0])
            {
               dot = T1ReadByte(Vdp1Ram, charAddr & 0x7FFFF);

               // Pixel 1
               if (isendcode && (ret = CheckEndcode(dot >> 4, 0xF, &code)) > 0)
               {
                  if (DoEndcode(ret, &charAddr, &textdata, w[0], j, 0, 4))
                     break;
               }
               else
               {
                  if (((dot >> 4) == 0) && !SPD) *textdata++ = 0;
                  else *textdata++ = ColorRamGetColor(((dot >> 4) | colorBank) + colorOffset);
               }

               j += 1;

               // Pixel 2
               if (isendcode && (ret = CheckEndcode(dot & 0xF, 0xF, &code)) > 0)
               {
                  if (DoEndcode(ret, &charAddr, &textdata, w[0], j, 1, 4))
                     break;
               }
               else
               {
                  if (((dot & 0xF) == 0) && !SPD) *textdata++ = 0;
                  else *textdata++ = ColorRamGetColor(((dot & 0xF) | colorBank) + colorOffset);
               }

               j += 1;
               charAddr += 1;
            }
         }
         break;
      }
      case 1:
      {
         // 4 bpp LUT mode
         u32 temp;
         u32 colorLut = cmd.CMDCOLR * 8;
         u16 i;

         for(i = 0;i < h[0];i++)
         {
            u16 j;
            j = 0;
            while(j < w[0])
            {
               dot = T1ReadByte(Vdp1Ram, charAddr & 0x7FFFF);

               if (isendcode && (ret = CheckEndcode(dot >> 4, 0xF, &code)) > 0)
               {
                  if (DoEndcode(ret, &charAddr, &textdata, w[0], j, 0, 4))
                     break;
               }
               else
               {
                  if (((dot >> 4) == 0) && !SPD)
                     *textdata++ = 0;
                  else
                  {
                     temp = T1ReadWord(Vdp1Ram, ((dot >> 4) * 2 + colorLut) & 0x7FFFF);
                     if (temp & 0x8000)
                        *textdata++ = SAT2YAB1(0xFF, temp);
                     else
                        *textdata++ = ColorRamGetColor(temp);
                  }
               }

               j += 1;

               if (isendcode && (ret = CheckEndcode(dot & 0xF, 0xF, &code)) > 0)
               {
                  if (DoEndcode(ret, &charAddr, &textdata, w[0], j, 1, 4))
                     break;
               }
               else
               {
                  if (((dot & 0xF) == 0) && !SPD)
                     *textdata++ = 0;
                  else
                  {
                     temp = T1ReadWord(Vdp1Ram, ((dot & 0xF) * 2 + colorLut) & 0x7FFFF);
                     if (temp & 0x8000)
                        *textdata++ = SAT2YAB1(0xFF, temp);
                     else
                        *textdata++ = ColorRamGetColor(temp);
                  }
               }

               j += 1;

               charAddr += 1;
            }
         }
         break;
      }
      case 2:
      {
         // 8 bpp(64 color) Bank mode
         u32 colorBank = cmd.CMDCOLR;
         u32 colorOffset = (Vdp2Regs->CRAOFB & 0x70) << 4;

         u16 i, j;

         for(i = 0;i < h[0];i++)
         {
            for(j = 0;j < w[0];j++)
            {
               dot = T1ReadByte(Vdp1Ram, charAddr & 0x7FFFF) & 0x3F;
               charAddr++;

               if ((dot == 0) && !SPD) *textdata++ = 0;
               else *textdata++ = ColorRamGetColor((dot | colorBank) + colorOffset);
            }
         }
         break;
      }
      case 3:
      {
         // 8 bpp(128 color) Bank mode
         u32 colorBank = cmd.CMDCOLR;
         u32 colorOffset = (Vdp2Regs->CRAOFB & 0x70) << 4;
         u16 i, j;

         for(i = 0;i < h[0];i++)
         {
            for(j = 0;j < w[0];j++)
            {
               dot = T1ReadByte(Vdp1Ram, charAddr & 0x7FFFF) & 0x7F;
               charAddr++;

               if ((dot == 0) && !SPD) *textdata++ = 0;
               else *textdata++ = ColorRamGetColor((dot | colorBank) + colorOffset);
            }
         }
         break;
      }
      case 4:
      {
         // 8 bpp(256 color) Bank mode
         u32 colorBank = cmd.CMDCOLR;
         u32 colorOffset = (Vdp2Regs->CRAOFB & 0x70) << 4;
         u16 i, j;

         for(i = 0;i < h[0];i++)
         {
            for(j = 0;j < w[0];j++)
            {
               dot = T1ReadByte(Vdp1Ram, charAddr & 0x7FFFF);
               charAddr++;

               if ((dot == 0) && !SPD) *textdata++ = 0;
               else *textdata++ = ColorRamGetColor((dot | colorBank) + colorOffset);
            }
         }
         break;
      }
      case 5:
      {
         // 16 bpp Bank mode
         u16 i, j;

         for(i = 0;i < h[0];i++)
         {
            for(j = 0;j < w[0];j++)
            {
               dot = T1ReadWord(Vdp1Ram, charAddr & 0x7FFFF);

               if (isendcode && (ret = CheckEndcode(dot, 0x7FFF, &code)) > 0)
               {
                  if (DoEndcode(ret, &charAddr, &textdata, w[0], j, 0, 16))
                     break;
               }
               else
               {
                  //if (!(dot & 0x8000) && (Vdp2Regs->SPCTL & 0x20)) printf("mixed mode\n");
                  if (!(dot & 0x8000) && !SPD) *textdata++ = 0;
                  else *textdata++ = SAT2YAB1(0xFF, dot);
               }

               charAddr += 2;
            }
         }
         break;
      }
      default:
         break;
   }

   return texture;
}

u8 *Vdp1DebugRawTexture(u32 cmdNumber, int *width, int *height, int *numBytes)
{
   u16 cmdRaw;
   vdp1cmd_struct cmd;
   u32 cmdAddress;
   u8 *texture = NULL;

   // Initial number of bytes written to texture
   *numBytes = 0;

   if ((cmdAddress = Vdp1DebugGetCommandNumberAddr(cmdNumber)) == 0xFFFFFFFF)
      return NULL;

   cmdRaw = T1ReadWord(Vdp1Ram, cmdAddress);

   if (cmdRaw & 0x8000)
      // Draw End
      return NULL;

   if (cmdRaw & 0x4000)
      // Command Skipped
      return NULL;

   Vdp1ReadCommand(&cmd, cmdAddress, Vdp1Ram);

   const int spriteCmdType = ((cmd.CMDPMOD >> 3) & 0x7);
   switch (cmd.CMDCTRL & 0x000F)
   {
      case 0: // Normal Sprite
      case 1: // Scaled Sprite
      case 2: // Distorted Sprite
      case 3: // Distorted Sprite *
         width[0] = (cmd.CMDSIZE & 0x3F00) >> 5;
         height[0] = cmd.CMDSIZE & 0xFF;

         switch (spriteCmdType) {
            // 0: 4 bpp Bank mode
            // 1: 4 bpp LUT mode
            case 0:
            case 1:
               numBytes[0] = 0.5 * width[0] * height[0];
               texture = (u8*) malloc(numBytes[0]);
               break;
            // 2: 8 bpp(64 color) Bank mode
            // 3: 8 bpp(128 color) Bank mode
            // 4: 8 bpp(256 color) Bank mode
            case 2:
            case 3:
            case 4:
               numBytes[0] = width[0] * height[0];
               texture = (u8*) malloc(numBytes[0]);
               break;
            // 5: 16 bpp Bank mode
            case 5:
               numBytes[0] = 2 * width[0] * height[0];
               texture = (u8*) malloc(numBytes[0]);
               break;
            default:
               texture = NULL;
               break;
         }

         if (texture == NULL)
            return NULL;

         break;
      case 4: // Polygon
      case 5: // Polyline
      case 6: // Line
      case 7: // Polyline *
         // Do 1x1 pixel
         width[0] = 1;
         height[0] = 1;
         texture = (u8*) malloc(sizeof(u16));

         if (texture == NULL)
            return NULL;

         *numBytes = 2;
         memcpy(texture, &cmd.CMDCOLR, sizeof(u16));
         return texture;
      case 8:  // User Clipping
      case 9:  // System Clipping
      case 10: // Local Coordinates
      case 11: // Undocumented
         return NULL;
      default: // Invalid command
         return NULL;
   }

   // Read texture data directly from VRAM.
   for (u32 i = 0; i < *numBytes; ++i)
   {
     texture[ i ] = T1ReadByte(Vdp1Ram, ((cmd.CMDSRCA * 8) + i) & 0x7FFFF);
   }

   return texture;
}

//////////////////////////////////////////////////////////////////////////////

void ToggleVDP1(void)
{
   Vdp1External.disptoggle ^= 1;
}
//////////////////////////////////////////////////////////////////////////////

/* Zone d'effacement (manuel VDP1 corrigé, 4.4) : X1 = réglage x 8 (x 16 en 8 bits/point),
   X3 = réglage x 8 - 1 (x 16 - 1), Y en lignes. Si X1 >= X3 ou Y1 > Y3, l'effacement porte sur
   1 point en (X1, Y1) (8 points en rotation 8 bits) : la zone devient (X1, Y1)-(X1 + 1, Y1).
   limits = {X1, Y1, X3, Y3} bornes comprises. Rend 0 si la zone est réduite à ce point. */
int Vdp1EraseLimits(int *limits) {
  int shift = ((Vdp1Regs->TVMR & 0x1) == 1)?4:3;
  limits[0] = ((Vdp1Regs->EWLR>>9)&0x3F)<<shift;
  limits[1] = ((Vdp1Regs->EWLR)&0x1FF); //TODO: manage double interlace
  limits[2] = (((Vdp1Regs->EWRR>>9)&0x7F)<<shift) - 1;
  limits[3] = ((Vdp1Regs->EWRR)&0x1FF); //TODO: manage double interlace
  if ((limits[0] >= limits[2]) || (limits[1] > limits[3])) {
    limits[2] = limits[0] + (((Vdp1Regs->TVMR & 0x1) == 1) ? 8 : 1) - 1;
    limits[3] = limits[1];
    return 0;
  }
  return 1;
}

static int getVdp1ErasePixelLine() {
  int limits[4];
  if (!Vdp1EraseLimits(limits)) return 0;  /* un point : rien à compter */
  int nbPix = ((limits[2]-limits[0])*(limits[3]-limits[1]))>>(Vdp1Regs->TVMR & 0x1);
  if (yabsys.CurSH2FreqType == CLKTYPE_28MHZ) {   // durée de la ligne selon l'horloge (yabause.c, cycles)
    return nbPix/(1820 - 200);
  } else {
    return nbPix/(1708 - 200);
  }
}

/* Budget de points d'un effacement (0 : sans limite, effacement pendant l'affichage), lu par le rendu
   (vk_backend.c, VIDCSEraseWriteVdp1) : lignes entières depuis le coin haut gauche, puis le début de la
   suivante. */
int g_vdp1_erase_budget[2] = {0, 0};
static void Vdp1EraseWrite(int id, int budget){
  lastHash = -1;
  _Ygl->shallVdp1Erase[id] = 1;
  g_vdp1_erase_budget[id & 1] = budget;
}

//////////////////////////////////////////////////////////////////////////////

/* Changement de tampon : au début de la ligne 0 du VDP2, juste après la fin de VBLANK (VDP2.sv de
   MiSTer : VTIM retombe au point HTIM_START, 3DFH, de la ligne VCT = 0, et VDP1.sv fait FRAME_CHANGE
   11 points plus tard), soit 59 points (236 cycles) après le changement de ligne du VDP2 : déciligne
   VDP1_FRAME_CHANGE_STEP de la ligne 0 de Kronos (yabause.c). Le manuel (VDP1 corrigé, 4.2) ne date
   l'échange qu'à une ligne près (FBCR interdit du premier HBLANK-IN après VBLANK-OUT jusqu'au
   HBLANK-IN suivant). Avant : HBLANK-IN de la ligne 0 de Kronos, fin de la ligne 262 du VDP2
   (Mednafen), 236 cycles plus tôt. Alone in the Dark 2 lit EDSR et COPR dans ce créneau, depuis son
   traitement de VBLANK-OUT : lu après l'échange, il croyait le tracé inachevé et effaçait son menu. */
void Vdp1FrameChange(void)
{
    v1_rejeu_vram_diff();
    /* KRONOS_V1_REJEU_IMAGE=<n> : les deux tampons rangés dans <rejeu>.tampon au changement de tampon de
       l'image n (avant l'échange), 2 x 512 x 256 mots de 16 bits gros-boutistes */
    if (v1_rejeu && getenv("KRONOS_V1_REJEU_IMAGE") && v1_rejeu_image == atoi(getenv("KRONOS_V1_REJEU_IMAGE"))) {
      char nom[1024];
      FILE *f;
      snprintf(nom, sizeof nom, "%s.tampon", getenv("KRONOS_V1_REJEU"));
      if ((f = fopen(nom, "wb")) != NULL) {
        extern u32* vk_vdp1_tampon(int frame);
        int t;
        for (t = 0; t < 2; t++) {   // tampon 0 puis 1 ; _Ygl->drawframe dit lequel est tracé
          u32 *b = vk_vdp1_tampon(t), i;
          for (i = 0; i < 512 * 256; i++) { const u16 w = (u16)(T1ReadLong((u8*)b, i * 4) & 0xFFFF); u8 o[2] = {(u8)(w >> 8), (u8)w}; fwrite(o, 1, 2, f); }
        }
        fclose(f);
      }
    }


    FRAMELOG("### Update FBCR for next field %d %d\n", yabsys.LineCount, yabsys.DecilineCount);
    updateFBCRErase();
    updateFBCRChange();
    int swap_frame_buffer = (Vdp1External.manualchange == 1);
    swap_frame_buffer |= (Vdp1External.onecyclechange == 1);
    // Frame Change
    if (swap_frame_buffer == 1)
    {
      addVdp1Framecount();
      FRAMELOG("####Swap Line %d (v=%d,m=%d)\n", yabsys.LineCount , yabsys.VBlankLineCount, yabsys.MaxLineCount);
      lastHash = -1;
      Vdp1SwitchFrame();
    }
    Vdp1External.manualchange = 0;

    int eraseId = 0;
    if (_Ygl != NULL) eraseId = _Ygl->readframe;
    //Vblank time - VBE of, erase read frame if erase mode or oncyclemode
    if ((Vdp1External.manualerase == 1) || (Vdp1External.onecycleerase == 1))
    {
      FRAMELOG("########frame %d was erased in this field\n", eraseId);
      Vdp1EraseWrite(eraseId, 0);
    }
    Vdp1External.manualerase = 0;
    Vdp1TryDraw();   // tracé demandé par le changement de tampon (PTMR = 2) : il part tout de suite
}

void Vdp1HBlankIN(void)
{
  int changeDelay = 0;
  if (v1_rejeu || !v1_rejeu_init) v1_rejeu_ouvert();   // compte des images du rejeu (KRONOS_V1_REJEU)
  /* premier HBLANK-IN après VBLANK-IN, qui tombe maintenant à la déciligne VLINE_STEP de la ligne
     VBlankLineCount - 1 (yabause.c) : celui de la ligne VBlankLineCount */
  if (yabsys.LineCount == yabsys.VBlankLineCount) {
    //First HBlankIn after VBlankIn // Evaluate erase
    updateFBCRVBE();
    int eraseId = 0;
    if (_Ygl != NULL) eraseId = _Ygl->readframe;
    if (Vdp1External.useVBlankErase != 0) {
      //Vblank time - VBE on, erase read frame
      FRAMELOG("##### VBlank on %d (%d %d)\n", eraseId, yabsys.LineCount, yabsys.DecilineCount);
      {
        /* budget de l'effacement pendant le retour vertical : formule du manuel (VDP1 4.3, tables 4.4 et 4.5),
           (points par ligne - 200) x (lignes de l'image - lignes affichées), mais 140 points retirés par ligne
           au lieu de 200 : la table (58 812 points en NTSC 320) laisse une ligne noire sur l'écran titre de
           Guardian Heroes, que la console efface (capture de Francois, 7 décembre) ; 140 est le plus grand
           retrait qui l'efface (lignes 0 à 190 : 61 120 points, 1568 x 39 = 61 152), écart réparti sur chaque
           ligne (décision de Francois). PROVISOIRE : calé sur ce seul cas, à mesurer sur console. */
        static const int aff[4] = {224, 240, 256, 256};
        const int affichees = Vdp2Regs ? aff[(Vdp2Regs->TVMD >> 4) & 3] : 224;
        Vdp1EraseWrite(eraseId, ((yabsys.CurSH2FreqType == CLKTYPE_28MHZ ? 1820 : 1708) - 140)
                                * (yabsys.MaxLineCount - affichees));
      }
      changeDelay = getVdp1ErasePixelLine();
      if ((yabsys.VBlankLineCount + changeDelay) > (yabsys.MaxLineCount - 1)) {
        changeDelay = yabsys.MaxLineCount - 1 - yabsys.VBlankLineCount;
      }
      updateFBCRChange();
    }
  }
  int needToCompose = 0;

  int cyclesPerLine  = getVdp1CyclesPerLine();
  if (vdp1_clock > 0) vdp1_clock = 0;
  vdp1_clock += cyclesPerLine;
  Vdp1TryDraw();
}
//////////////////////////////////////////////////////////////////////////////

void Vdp1StartVisibleLine(void)
{
}

//////////////////////////////////////////////////////////////////////////////
void Vdp1VBlankIN(void)
{
}
void Vdp1VBlankOUT(void) {
  //at field change, frame is changing in case of VblankErase - one cyclemode or manualchange
  // if (yabsys.LineCount == (yabsys.MaxLineCount - 1)) {
    //First blankin after VBlankOut
    //Evaluate FBCR
  // }
}

void Vdp1VBlankIN_It(void)
{
  FRAMELOG("VBLANKIn line %d (%d)\n", yabsys.LineCount, yabsys.DecilineCount);
  checkFBSync();
}

void Vdp1SwitchFrame(void)
{
  FRAMELOG("Change frames before draw %d, read %d (%d)\n", _Ygl->drawframe, _Ygl->readframe, yabsys.LineCount);
  checkFBSync();
  FRAMELOG("Switch Frame change VDP1 %d(%d)\n", yabsys.LineCount, yabsys.DecilineCount);
  VIDCore->Vdp1FrameChange();
  FRAMELOG("Change frames now draw %d, read %d (%d)\n", _Ygl->drawframe, _Ygl->readframe, yabsys.LineCount);
  Vdp1External.current_frame = !Vdp1External.current_frame;
  Vdp1Regs->LOPR = Vdp1Regs->COPR;
  /* COPR n'est pas remis à zéro par le changement de tampon : il garde l'adresse de la dernière
     commande lue jusqu'au départ d'un tracé (manuel VDP1 corrigé, 4.8 : « retained as is until
     drawing is started by a frame change or plot trigger » ; VDP1.sv de MiSTer : FRAME_CHANGE ne
     touche que LOPR, COPR suit CMD_ADDR, remis à 0 au départ du tracé). Alone in the Dark relit COPR
     après le changement de tampon pour reprendre une liste inachevée (commande de saut vers COPR) :
     avec COPR = 0 il bouclait sur sa propre commande de saut et restait figé sur le menu. Le départ
     d'un tracé (Vdp1DrawCommands, et PTMR = 2 ci-dessous) remet toujours COPR à 0. */

  if (Vdp1Regs->PTMR == 0x2) {
    FRAMELOG("[VDP1] PTMR == 0x2 start drawing immidiatly %d %d EDSR %x PTMR %x\n", yabsys.LineCount, yabsys.DecilineCount, Vdp1Regs->EDSR,  Vdp1Regs->PTMR);
    int cylesPerLine = getVdp1CyclesPerLine();
    checkFBSync();
    abortVdp1();
    vdp1_clock = (vdp1_clock + cylesPerLine)%(cylesPerLine+1);
    RequestVdp1ToDraw();
    // Vdp1TryDraw();
  } else {
    Vdp1Regs->EDSR >>= 1;
  }
}
