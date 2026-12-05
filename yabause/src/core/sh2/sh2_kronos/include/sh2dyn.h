/*  Copyright 2026 Francois Caron

    This file is part of Kronos.

    Kronos is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    Kronos is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with Kronos; if not, write to the Free Software
    Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301  USA
*/
#ifndef SH2DYN_H
#define SH2DYN_H

/* SH-2 dynamic recompiler built on top of the Kronos interpreter (see
   docs/modernisation/SH2_DYNAREC.md). */

#include "sh2core.h"
#include "sh2int_kronos.h"

#define SH2CORE_KRONOS_DYNAREC 10

/* 1 when the host has a code generator (x86-64, ARM64). */
#if (defined(__x86_64__) || defined(__aarch64__)) && !defined(_WIN32) && !defined(SH2DYN_DISABLE)
#define SH2DYN_AVAILABLE 1
#else
#define SH2DYN_AVAILABLE 0
#endif

extern SH2Interface_struct SH2KronosDynarec;

/* One page of the decoded code table = 64 entries (128 bytes of SH-2 code). */
#define SH2DYN_PAGE_SHIFT 6

/* From sh2int.c. */
extern opcode_func *cacheCode[2][9];
extern u8 cacheId[0x1000];
extern const int cacheMask[9];
extern const int cacheSize[9];
extern u16 *sh2dynPageUse[2][9];
void decode(SH2_struct *context);
void SH2undecoded(SH2_struct *sh);
void SH2InfiniteLoop(SH2_struct *sh);
void SH2HandleInterrupts(SH2_struct *context);
int SH2KronosIsHook(opcode_func f);
void SH2KronosCacheSet(int cpu, int zone, u32 idx, opcode_func f);
int SH2KronosInterpreterInit(void);
void SH2KronosInterpreterDeInit(void);
/* From sh2_opcodes.c. */
void SH2KronosDelaySlotExec(SH2_struct *sh, u32 addr, u32 op);
void SH2KronosDelaySlotExecNoFetch(SH2_struct *sh, u32 addr, u32 op);

/* From sh2dyn.c. Called by sh2int.c when an entry covered by a compiled block changes. */
void SH2DynCacheWrite(int cpu, int zone, u32 idx, opcode_func old, opcode_func nw);

/* Read by the generated code: direct accesses to the high work RAM. hwKey (kept by memory.c,
   see HW_BANK_SET there) = address >> 10 of the row a direct access is allowed in,
   0xFFFFFFFF when none. hwCode[page of 4 KB] (kept by sh2int.c) != 0 when a processor has
   decoded code in the page: a write there must go through the memory function. */
typedef struct { u32 hwKey; u32 pad; u8 *hwBase; u8 hwCode[256]; } SH2DynMemFast;
extern SH2DynMemFast SH2DynMem;
void SH2DynMemRefresh(void);

/* Test bench only. Reads an instruction code without side effect; NULL = Saturn memory. */
extern int (*SH2DynPeekHook)(u32 addr, u16 *op);
/* Number of visits of a block head before it is compiled. 0 with SH2DynForce: compile at
   once and decode ahead (test bench only: skips the first fetch of each instruction). */
extern int SH2DynThreshold;
extern int SH2DynForce;
/* Counters (KRONOS_SH2DYN_STATS=1 prints them at exit). */
typedef struct {
  u64 compiled, killed, flushes, enters, interpreted, lookups, links, mismatchEvents, waitTurns;
} SH2DynStats;
extern SH2DynStats SH2DynStat;

#endif
