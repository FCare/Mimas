/*  Copyright 2003-2006 Guillaume Duhamel
    Copyright 2004-2007 Theo Berkau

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

/*! \file vidshared.c
    \brief Functions shared between opengl and software video renderers.
*/

#include "ygl.h"
#include "vidshared.h"
#include "vdp2.h"
#include "vdp1.h"
#include "debug.h"
#include "cs2.h"

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////
int Vdp2GetBank(Vdp2* regs, u32 addr){
	// 4Mbit mode
	if ( (regs->VRSIZE&0x8000) == 0){

		if (addr >= 0 && addr < 0x20000){
			return VDP2_VRAM_A0;
		}
		else if (addr >= 0x20000 && addr < 0x40000){
			if (regs->RAMCTL & 0x100){
				return VDP2_VRAM_A1;
			}
			else{
				return VDP2_VRAM_A0;
			}

		}
		else if (addr >= 0x40000 && addr < 0x60000){
			return VDP2_VRAM_B0;
		}
		else if (addr >= 0x60000 && addr < 0x80000){
			if (regs->RAMCTL & 0x200){
				return VDP2_VRAM_B1;
			}
			else{
				return VDP2_VRAM_B0;
			}
		}

	}
	// 8mbit mode
	else{
		if (addr >= 0 && addr < 0x40000){
			return VDP2_VRAM_A0;
		}
		else if (addr >= 0x40000 && addr < 0x80000){
			if (regs->RAMCTL & 0x100){
				return VDP2_VRAM_A1;
			}
			else{
				return VDP2_VRAM_A0;
			}
		}
		else if (addr >= 0x80000 && addr < 0xc0000){
			return VDP2_VRAM_B0;
		}
		else if (addr >= 0xc0000 && addr < 0x100000){
			if (regs->RAMCTL & 0x200){
				return VDP2_VRAM_B1;
			}
			else{
				return VDP2_VRAM_B0;
			}
		}
	}

	return 0;
}
//////////////////////////////////////////////////////////////////////////////

void setupPerdot(vdp2rotationparameter_struct *parameter, u32 addr, Vdp2* regs, u8* ram) {
  // hard/vdp2/hon/p06_20.htm#no6_21
  int perdot = 0;

  //Use the effective adress of the coeficien table to determine if it is per dot.
  int bank = Vdp2GetBank(regs, parameter->coeftbladdr);
  switch (bank)
  {
  case VDP2_VRAM_A0:
    perdot = (regs->RAMCTL & 0x03);
    break;
  case VDP2_VRAM_A1:
    perdot = ((regs->RAMCTL >> 2) & 0x03);
    break;
  case VDP2_VRAM_B0:
    perdot = ((regs->RAMCTL >> 4) & 0x03);
    break;
  case VDP2_VRAM_B1:
    perdot = ((regs->RAMCTL >> 6) & 0x03);
    break;
  }
  if (perdot == 1){
    // Use perdot if RAMCTL is 1 or if RAMCTL is 3 and RPMD is 2.
    int i = Vdp2RamReadLong(NULL, ram, addr);
    float ftmp = (float)(signed)((i & 0x03FFFFC0) | (i & 0x02000000 ? 0xFE000000 : 0x00000000)) / 65536;
    parameter->deltaKAx = ftmp;
  } else {
    parameter->deltaKAx = 0.0f;
  }
}

void Vdp2ReadRotationTable(int which, vdp2rotationparameter_struct *parameter, Vdp2* regs, u8* ram)
{
   s32 i;
   u32 addr;

   addr = regs->RPTA.all << 1;

   if (which == 0)
   {
      // Rotation Parameter A
      addr &= 0x000FFF7C;

      parameter->linecoefenab = regs->KTCTL & 0x10;
      parameter->coefenab = regs->KTCTL & 0x1;
      parameter->screenover = (regs->PLSZ >> 10) & 0x3;
   }
   else
   {
      // Rotation Parameter B
      addr = (addr & 0x000FFFFC) | 0x00000080;

      parameter->coefenab = regs->KTCTL & 0x100;
      parameter->linecoefenab = regs->KTCTL & 0x1000;
      parameter->screenover = (regs->PLSZ >> 14) & 0x3;
   }


   i = Vdp2RamReadLong(NULL, ram, addr);
   parameter->Xst = (float) (signed) ((i & 0x1FFFFFC0) | (i & 0x10000000 ? 0xF0000000 : 0x00000000)) / 65536;
   addr += 4;

   i = Vdp2RamReadLong(NULL, ram, addr);
   parameter->Yst = (float) (signed) ((i & 0x1FFFFFC0) | (i & 0x10000000 ? 0xF0000000 : 0x00000000)) / 65536;
   addr += 4;

   i = Vdp2RamReadLong(NULL, ram, addr);
   parameter->Zst = (float) (signed) ((i & 0x1FFFFFC0) | (i & 0x10000000 ? 0xF0000000 : 0x00000000)) / 65536;
   addr += 4;

   i = Vdp2RamReadLong(NULL, ram, addr);
   parameter->deltaXst = (float) (signed) ((i & 0x0007FFC0) | (i & 0x00040000 ? 0xFFFC0000 : 0x00000000)) / 65536;
   addr += 4;

   i = Vdp2RamReadLong(NULL, ram, addr);
   parameter->deltaYst = (float) (signed) ((i & 0x0007FFC0) | (i & 0x00040000 ? 0xFFFC0000 : 0x00000000)) / 65536;
   addr += 4;

   i = Vdp2RamReadLong(NULL, ram, addr);
   parameter->deltaX = (float) (signed) ((i & 0x0007FFC0) | (i & 0x00040000 ? 0xFFFC0000 : 0x00000000)) / 65536;
   addr += 4;

   i = Vdp2RamReadLong(NULL, ram, addr);
   parameter->deltaY = (float) (signed) ((i & 0x0007FFC0) | (i & 0x00040000 ? 0xFFFC0000 : 0x00000000)) / 65536;
   addr += 4;

   i = Vdp2RamReadLong(NULL, ram, addr);
   parameter->A = (float) (signed) ((i & 0x000FFFC0) | (i & 0x00080000 ? 0xFFF80000 : 0x00000000)) / 65536;
   addr += 4;

   i = Vdp2RamReadLong(NULL, ram, addr);
   parameter->B = (float) (signed) ((i & 0x000FFFC0) | ((i & 0x00080000) ? 0xFFF80000 : 0x00000000)) / 65536;
   addr += 4;

   i = Vdp2RamReadLong(NULL, ram, addr);
   parameter->C = (float) (signed) ((i & 0x000FFFC0) | (i & 0x00080000 ? 0xFFF80000 : 0x00000000)) / 65536;
   addr += 4;

   i = Vdp2RamReadLong(NULL, ram, addr);
   parameter->D = (float) (signed) ((i & 0x000FFFC0) | (i & 0x00080000 ? 0xFFF80000 : 0x00000000)) / 65536;
   addr += 4;

   i = Vdp2RamReadLong(NULL, ram, addr);
   parameter->E = (float) (signed) ((i & 0x000FFFC0) | (i & 0x00080000 ? 0xFFF80000 : 0x00000000)) / 65536;
   addr += 4;

   i = Vdp2RamReadLong(NULL, ram, addr);
   parameter->F = (float) (signed) ((i & 0x000FFFC0) | (i & 0x00080000 ? 0xFFF80000 : 0x00000000)) / 65536;
   addr += 4;

   i = T1ReadWord(ram, addr);
   parameter->Px = (float) (signed) ((i & 0x3FFF) | (i & 0x2000 ? 0xFFFFC000 : 0x00000000));
   addr += 2;

   i = T1ReadWord(ram, addr);
   parameter->Py = (float) (signed) ((i & 0x3FFF) | (i & 0x2000 ? 0xFFFFC000 : 0x00000000));
   addr += 2;

   i = T1ReadWord(ram, addr);
   parameter->Pz = (float) (signed) ((i & 0x3FFF) | (i & 0x2000 ? 0xFFFFC000 : 0x00000000));
   addr += 4;

   i = T1ReadWord(ram, addr);
   parameter->Cx = (float) (signed) ((i & 0x3FFF) | (i & 0x2000 ? 0xFFFFC000 : 0x00000000));
   addr += 2;

   i = T1ReadWord(ram, addr);
   parameter->Cy = (float) (signed) ((i & 0x3FFF) | (i & 0x2000 ? 0xFFFFC000 : 0x00000000));
   addr += 2;

   i = T1ReadWord(ram, addr);
   parameter->Cz = (float) (signed) ((i & 0x3FFF) | (i & 0x2000 ? 0xFFFFC000 : 0x00000000));
   addr += 4;

   i = Vdp2RamReadLong(NULL, ram, addr);
   parameter->Mx = (float) (signed) ((i & 0x3FFFFFC0) | (i & 0x20000000 ? 0xE0000000 : 0x00000000)) / 65536;
   addr += 4;

   i = Vdp2RamReadLong(NULL, ram, addr);
   parameter->My = (float) (signed) ((i & 0x3FFFFFC0) | (i & 0x20000000 ? 0xE0000000 : 0x00000000)) / 65536;
   addr += 4;

   i = Vdp2RamReadLong(NULL, ram, addr);
   parameter->kx = (float) (signed) ((i & 0x00FFFFFF) | (i & 0x00800000 ? 0xFF800000 : 0x00000000)) / 65536;
   addr += 4;

   i = Vdp2RamReadLong(NULL, ram, addr);
   parameter->ky = (float) (signed) ((i & 0x00FFFFFF) | (i & 0x00800000 ? 0xFF800000 : 0x00000000)) / 65536;
   addr += 4;

   if (parameter->coefenab)
   {
      float ftmp;
      u32 tmp;


      // Read in coefficient values
      i = Vdp2RamReadLong(NULL, ram, addr);
      ftmp = (float)(unsigned)(i & 0xFFFFFFC0) / 65536;
      parameter->KAst = ftmp;
      addr += 4;

      i = Vdp2RamReadLong(NULL, ram, addr);
      ftmp = (float)(signed)((i & 0x03FFFFC0) | (i & 0x02000000 ? 0xFE000000 : 0x00000000)) / 65536;
      parameter->deltaKAst = ftmp;
      addr += 4;

      if (regs->RAMCTL & 0x8000){
        parameter->k_mem_type = 1; // use cram
        i = Vdp2RamReadLong(NULL, ram, addr);
        ftmp = (float)(signed)((i & 0x03FFFFC0) | (i & 0x02000000 ? 0xFE000000 : 0x00000000)) / 65536;
        parameter->deltaKAx = ftmp;
      }
      else{
        parameter->k_mem_type = 0; // use vram
      }

	  addr += 4;

    if (which == 0) {
      tmp = (regs->KTCTL & 0x2 ? 2 : 4);
      parameter->coefdatasize = tmp;

      tmp = ((regs->KTAOF & 0x7) * 0x10000 + (int)(parameter->KAst)) * parameter->coefdatasize;
      parameter->coeftbladdr = tmp;

      tmp = (regs->KTCTL >> 2) & 0x3;
      parameter->coefmode = tmp;

      tmp = (regs->KTCTL >> 4) & 0x01;
      parameter->use_coef_for_linecolor = tmp;

      if (parameter->k_mem_type == 0) {
        setupPerdot(parameter, addr-4, regs, ram);
      }

    }else{
      tmp = (regs->KTCTL & 0x200 ? 2 : 4);
      parameter->coefdatasize = tmp;

      tmp = (((regs->KTAOF >> 8) & 0x7) * 0x10000 + (int)(parameter->KAst)) * parameter->coefdatasize;
      parameter->coeftbladdr = tmp;

      tmp = (regs->KTCTL >> 10) & 0x3;
      parameter->coefmode = tmp;

      tmp = (regs->KTCTL >> 12) & 0x01;
      parameter->use_coef_for_linecolor = tmp;

      if (regs->RPMD == 0x02){
        parameter->deltaKAx = 0.0f; // hard/vdp2/hon/p06_35.htm#RPMD_
      } else if (parameter->k_mem_type == 0) {
          setupPerdot(parameter, addr-4, regs, ram);
      }
    }
  }
  else{
    parameter->use_coef_for_linecolor = 0;
  }

  VDP2LOG("Xst: %f, Yst: %f, Zst: %f, deltaXst: %f deltaYst: %f deltaX: %f\n", parameter->Xst, parameter->Yst, parameter->Zst, parameter->deltaXst,
    parameter->deltaYst, parameter->deltaX);
  VDP2LOG("deltaY: %f A: %f B: %f C: %f D: %f E: %f F: %f Px: %f Py: %f Pz: %f\n", parameter->deltaY,
    parameter->A, parameter->B, parameter->C, parameter->D, parameter->E,
    parameter->F, parameter->Px, parameter->Py, parameter->Pz);
  VDP2LOG("Cx: %f Cy: %f Cz: %f Mx: %f My: %f kx: %f ky: %f KAst: %f\n", parameter->Cx, parameter->Cy, parameter->Cz, parameter->Mx,
    parameter->My, parameter->kx, parameter->ky, parameter->KAst);
  VDP2LOG("deltaKAst: %f deltaKAx: %f kadr %08X\n",parameter->deltaKAst, parameter->deltaKAx,parameter->coeftbladdr);
}

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

