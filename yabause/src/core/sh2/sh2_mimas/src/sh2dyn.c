/*  Copyright 2026 Francois Caron

    This file is part of Mimas.

    Mimas is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    Mimas is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with Mimas; if not, write to the Free Software
    Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301  USA
*/

/*! \file sh2dyn.c
    \brief SH-2 dynamic recompiler on top of the Mimas interpreter.

    The interpreter stays the reference: the dynarec only runs, as native code, runs of
    instructions that the interpreter has already decoded, and it must leave the machine in
    exactly the state the interpreter would (registers, cycles, order and arguments of the
    memory accesses, hooks of the decoded code table). See docs/modernisation/SH2_DYNAREC.md.

    Rules that keep it exact:
    - a block covers consecutive entries of the decoded code table (cacheCode) that all hold
      the handler of the instruction found in memory; any later change of one of these
      entries (write to the code, interrupt hook, BUP hook) is reported by cacheSet and
      disables or kills the block, and the interpreter takes over;
    - memory accesses call the same functions as the handlers, with regs.PC and cycles
      holding the values the handler would have at that point;
    - the slice ends at the first instruction where cycles >= target_cycles, as in the
      interpreter loop: the test is done after every instruction;
    - the delay slot instruction is fetched through the memory path at every execution,
      like SH2delay does, and compared with the one that was compiled;
    - anything not translated (RTE, TRAPA, SLEEP, LDC SR, MAC, TAS, illegal codes...) calls
      the interpreter handler. */

#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include "sh2core.h"
#include "memory.h"
#include "sh2int_mimas.h"
#include "sh2dyn.h"

int (*SH2DynPeekHook)(u32 addr, u16 *op) = NULL;
int SH2DynThreshold = 4;
int SH2DynForce = 0;
SH2DynStats SH2DynStat;
SH2DynMemFast SH2DynMem = { 0xFFFFFFFFu, 0, NULL, { 0 } };

#if SH2DYN_AVAILABLE

#include <sys/mman.h>

extern void FASTCALL SH2MimasInterpreterExec(SH2_struct *context, u32 cycles);

/* ------------------------------------------------------------------ state ------ */

#define MAX_INSTR 64          /* instructions per block (a block spans at most two pages) */
#define HASH_BITS 16
#define HASH_SIZE (1 << HASH_BITS)
#define ARENA_SIZE (48u << 20)
#define ARENA_MARGIN (64u << 10) /* room kept for one block */
#define POOL_SIZE (32u << 20)

typedef struct Block {
  u32 pc;               /* address of the first instruction */
  u32 lo;               /* index of its entry in cacheCode[cpu][zone] */
  u16 n;                /* number of entries covered */
  u8 cpu, zone;
  u8 nc;                /* compiled for code read on the bus at every instruction (see dynNoCache) */
  u32 *mm;              /* mismatch word, in the code arena: 0 = the block may run */
  u8 *code;             /* header (entry for linked jumps) */
  struct Block *hnext;  /* hash chain */
  struct Block *pnext[2]; /* chains of the (one or two) pages it covers */
  u32 page[2];
  u32 off[MAX_INSTR];   /* native offset of each instruction, from code */
  u16 ops[MAX_INSTR];
} Block;

/* Per processor. The first fields are read by the generated code. */
typedef struct {
  u8 exitFlag;          /* a table entry covered by a block of this processor changed */
  u32 resIdx;           /* where the last block stopped: instruction index... */
  Block *resBlk;        /* ...in this block (NULL: left the block) */
  u8 *link;             /* jump to patch once the destination block is known */
  u32 slowReads;        /* reads through the memory functions that may have an effect (devices) */
  u32 frtReads;         /* reads of the FRT status register (FTCSR) through the memory functions */
  u32 seqPC;            /* address following the last interpreted instruction */
  int fromNative;
  u8 runNc;             /* kind (nc) of the last native code entered: only blocks of one kind are linked */
  /* waiting loop being watched (see SH2DynWait) */
  u64 waitKey; u32 waitRegs[22]; u32 waitSlow, waitSpan, waitFrt, waitMiss, waitN;
  u32 waitHistCyc[16], waitHistBus[16]; u8 waitHistFrt[16];
  u32 spanId;           /* counts the calls to Exec */
  Block *hash[HASH_SIZE];
  u8 heat[HASH_SIZE];
} Dyn;

#define DYN_EXITFLAG ((int)offsetof(Dyn, exitFlag))
#define DYN_RESIDX ((int)offsetof(Dyn, resIdx))
#define DYN_RESBLK ((int)offsetof(Dyn, resBlk))
#define DYN_LINK ((int)offsetof(Dyn, link))
#define DYN_SLOWREADS ((int)offsetof(Dyn, slowReads))
#define WAIT_HIST 16

#define OFF_R(n) ((u32)(offsetof(SH2_struct, regs.R) + 4 * (n)))
#define OFF_SR ((u32)offsetof(SH2_struct, regs.SR))
#define OFF_GBR ((u32)offsetof(SH2_struct, regs.GBR))
#define OFF_VBR ((u32)offsetof(SH2_struct, regs.VBR))
#define OFF_MACH ((u32)offsetof(SH2_struct, regs.MACH))
#define OFF_MACL ((u32)offsetof(SH2_struct, regs.MACL))
#define OFF_PR ((u32)offsetof(SH2_struct, regs.PR))
#define OFF_PC ((u32)offsetof(SH2_struct, regs.PC))
#define OFF_UNITSTART ((u32)offsetof(SH2_struct, unitStart))
#define OFF_CYC ((u32)offsetof(SH2_struct, cycles))
#define OFF_TGT ((u32)offsetof(SH2_struct, target_cycles))
#define OFF_DNI ((u32)offsetof(SH2_struct, doNotInterrupt))
#define OFF_INSTR ((u32)offsetof(SH2_struct, instruction))
#define OFF_IRA ((u32)offsetof(SH2_struct, interruptReturnAddress))
#define OFF_BD ((u32)offsetof(SH2_struct, branchDepth))
#define OFF_ABUS ((u32)offsetof(SH2_struct, isAccessingCPUBUS))
#define OFF_CACHEON ((u32)offsetof(SH2_struct, cacheOn))
#define OFF_BUSQ ((u32)offsetof(SH2_struct, busQ))
#define OFF_FETCHNEXT ((u32)offsetof(SH2_struct, fetchNext))
#define OFF_BUSUNTIL ((u32)offsetof(SH2_struct, busUntil))

static Dyn *dyn[2];
static u8 *arena, *arenaStart; /* arenaStart: after the trampolines */
static u8 *E;                  /* emission pointer */
static u8 *pool; static size_t poolUsed;
static Block **pageHead[2][9];
static void (*dynEnter)(SH2_struct *, void *, u8 *);
static u8 *dynExit;
static int statsAtExit;

#ifdef SH2DYN_PROFILE
#include <x86intrin.h>
static u64 profNative, profExec, profMem, profMemCalls, profExecCalls, profNull = 0;
#define PROF_T0() const u64 prof_t0 = __rdtsc()
#define PROF_ADD(v) (v) += __rdtsc() - prof_t0
#else
#define PROF_T0()
#define PROF_ADD(v)
#endif

enum { T0, T1, T2, T3 };

#if defined(__x86_64__)
#include "sh2dyn_x64.h"
#elif defined(__aarch64__)
#include "sh2dyn_a64.h"
#endif

/* ----------------------------------------------------------- block tables ------ */

static INLINE u32 hashPC(u32 pc) { return ((pc >> 1) ^ (pc >> 13)) & (HASH_SIZE - 1); }

static Block *lookup(Dyn *d, u32 pc, u8 nc) {
  Block *b = d->hash[hashPC(pc)];
  while (b != NULL && (b->pc != pc || b->nc != nc)) b = b->hnext;
  return b;
}

static void pageUnlink(Block *b, int k) {
  Block **pp = &pageHead[b->cpu][b->zone][b->page[k]];
  while (*pp != b) { Block *o = *pp; pp = &o->pnext[o->page[0] == b->page[k] ? 0 : 1]; }
  *pp = b->pnext[k];
  sh2dynPageUse[b->cpu][b->zone][b->page[k]]--;
}

/* The code of the block changed for good: it will never run again. Its native code stays
   in place until the next flush (it may be the block that is running). */
static void killBlock(Block *b) {
  Dyn *d = dyn[b->cpu];
  Block **pp = &d->hash[hashPC(b->pc)];
  while (*pp != b) pp = &(*pp)->hnext;
  *pp = b->hnext;
  pageUnlink(b, 0);
  if (b->page[1] != b->page[0]) pageUnlink(b, 1);
  *b->mm |= 0x80000000u;
  SH2DynStat.killed++;
}

void SH2DynCacheWrite(int cpu, int zone, u32 idx, opcode_func old, opcode_func nw) {
  const u32 page = idx >> SH2DYN_PAGE_SHIFT;
  Block *b = pageHead[cpu][zone][page];
  while (b != NULL) {
    Block *next = b->pnext[b->page[0] == page ? 0 : 1];
    if (idx - b->lo < b->n) {
      const opcode_func expected = opcodeTable[b->ops[idx - b->lo]];
      const int wasOk = (old == expected), isOk = (nw == expected);
      if (isOk) { if (!wasOk) (*b->mm)--; }
      else if ((nw != decode) && !SH2MimasIsHook(nw)) killBlock(b); /* other instruction */
      else if (wasOk) (*b->mm)++;                                   /* hook or not decoded: interpreter */
      dyn[cpu]->exitFlag = 1;
      SH2DynStat.mismatchEvents++;
    }
    b = next;
  }
}

static void flushAll(void) {
  int c, z;
  for (c = 0; c < 2; c++) {
    Dyn *d = dyn[c];
    memset(d->hash, 0, sizeof(d->hash));
    memset(d->heat, 0, sizeof(d->heat));
    d->resBlk = NULL; d->link = NULL; d->exitFlag = 1;
    for (z = 0; z < 9; z++) if (pageHead[c][z] != NULL) {
      const size_t pages = ((size_t)cacheSize[z] >> SH2DYN_PAGE_SHIFT) + 1;
      memset(pageHead[c][z], 0, pages * sizeof(Block *));
      memset(sh2dynPageUse[c][z], 0, pages * sizeof(u16));
    }
  }
  E = arenaStart;
  poolUsed = 0;
  SH2DynStat.flushes++;
}

/* Instruction code at addr, read without any side effect. 0 if the zone cannot be compiled. */
static int peek(u32 addr, u16 *op) {
  if (SH2DynPeekHook != NULL) return SH2DynPeekHook(addr, op);
  switch (cacheId[(addr >> 20) & 0xFFF]) {
    case 0: *op = T2ReadWord(BiosRom, addr & 0x7FFFF); return 1;
    case 1: *op = T2ReadWord(LowWram, addr & 0xFFFFF); return 1;
    case 6: *op = T2ReadWord(HighWram, addr & 0xFFFFF); return 1;
    default: return 0;
  }
}

/* ------------------------------------------------------------ translation ------ */

/* Jumps out of the instruction flow, resolved once the body of the block is emitted. */
enum { FX_RESUME, FX_LEAVE, FX_LINK, FX_DYN, FX_INTRA };
typedef struct { patch_t at; u8 kind, dni; u32 arg; } Fixup;
static Fixup fix[MAX_INSTR * 8];
static u8 *fixTarget[MAX_INSTR * 8];
static int nfix;

static struct {
  Block *b;
  int i;        /* index of the instruction being translated */
  u32 pc;       /* its address */
  int delay;    /* translating a delay slot instruction: regs.PC already holds destination - 2 */
  int nc;       /* block for code read on the bus (Block.nc) */
  int hadCall;  /* the instruction called C code: the exit flag must be tested */
  int didWrite; /* the instruction writes to memory (set by wr) */
  u32 waitExit; /* waitLoop's branch leads to « BRA start ; NOP » at this address (1 : none) */
  int waitLoop; /* index of the branch closing a read-only loop on the first instruction (its taken
                   edge calls SH2DynWait), -1 if none */
} tr;

static void addFix(patch_t at, int kind, u32 arg, int dni) {
  fix[nfix].at = at; fix[nfix].kind = (u8)kind; fix[nfix].arg = arg; fix[nfix].dni = (u8)dni; nfix++;
}

#define setT(t) be_setT(t)

/* Call into C: regs.PC and cycles must hold what the handler would have. */
/* Any call: cycles and SR go back to the context first. reloadSR: the callee may change SR
   (instruction handlers; the memory functions never touch the registers of the processor). */
static void ccall(void *fn, int reloadSR) {
  be_cyc_store(); be_sr_store();
  be_call(fn);
  be_cyc_load();
  if (reloadSR) be_sr_load();
  tr.hadCall = 1;
}
static void callC(void *fn) {
  if (!tr.delay) be_sti(OFF_PC, tr.pc);
  ccall(fn, 0);
}
#ifdef SH2DYN_PROFILE
static u8 FASTCALL pRB(SH2_struct *c, u32 a) { u8 r; PROF_T0(); r = SH2MappedMemoryReadByte(c, a); PROF_ADD(profMem); profMemCalls++; return r; }
static u16 FASTCALL pRW(SH2_struct *c, u32 a) { u16 r; PROF_T0(); r = SH2MappedMemoryReadWord(c, a); PROF_ADD(profMem); profMemCalls++; return r; }
static u32 FASTCALL pRL(SH2_struct *c, u32 a) { u32 r; PROF_T0(); r = SH2MappedMemoryReadLong(c, a); PROF_ADD(profMem); profMemCalls++; return r; }
static void FASTCALL pWB(SH2_struct *c, u32 a, u8 v) { PROF_T0(); SH2MappedMemoryWriteByte(c, a, v); PROF_ADD(profMem); profMemCalls++; }
static void FASTCALL pWW(SH2_struct *c, u32 a, u16 v) { PROF_T0(); SH2MappedMemoryWriteWord(c, a, v); PROF_ADD(profMem); profMemCalls++; }
static void FASTCALL pWL(SH2_struct *c, u32 a, u32 v) { PROF_T0(); SH2MappedMemoryWriteLong(c, a, v); PROF_ADD(profMem); profMemCalls++; }
#define SH2MappedMemoryReadByte pRB
#define SH2MappedMemoryReadWord pRW
#define SH2MappedMemoryReadLong pRL
#define SH2MappedMemoryWriteByte pWB
#define SH2MappedMemoryWriteWord pWW
#define SH2MappedMemoryWriteLong pWL
#endif
static void rdCall(int size);
static void wrCall(int size);
/* address in T1 -> value in T0 (not extended) */
static void rd(int size) {
  /* high work RAM, same row as the last access, bus state unchanged: the memory function
     would do nothing but read; otherwise call it */
  /* an unaligned word or longword goes to the memory function, which raises the address error */
  patch_t p[4], done;
  int i;
  if (tr.nc) { rdCall(size); return; }   /* cache off: the read costs a bus access, counted by the memory function */
  const int np = be_ram_rcheck(size, p);
  be_ram_load(size);
  done = be_jmp();
  for (i = 0; i < np; i++) be_bind(p[i], E);
  rdCall(size);
  be_bind(done, E);
}
/* Reads that do not go straight to the high work RAM pass here, so that the waiting loop
   shortcut (SH2DynWait) knows what they were: RAM and BIOS (no effect but the row penalty,
   which shows in the cycles), the FRT status register (advances the timer with the time,
   see SH2DynWait), or anything else (a device: the loop is never skipped). */
static INLINE void dynReadKind(SH2_struct *sh, u32 addr) {
  const int zone = cacheId[(addr >> 20) & 0xFFF];
  if (zone == 0 || zone == 1 || zone == 6) return;
  if (addr == 0xFFFFFE11u) dyn[sh->isslave]->frtReads++;
  else dyn[sh->isslave]->slowReads++;
}
/* Cache émulé allumé : un succès est servi par SH2CacheReadFast (même effet que le chemin ordinaire,
   sans son aiguillage) ; MIMAS_SH2DYN_NOFAST=1 garde le chemin ordinaire (mesure). */
static int dynFast = -1;
#define DYN_FAST_READ(sh, addr, size) do { u32 v_; \
    if (dynFast < 0) dynFast = getenv("MIMAS_SH2DYN_NOFAST") == NULL; \
    if (dynFast && !((addr) & ((size) - 1)) && (sh)->cacheOn && ((addr) >> 29) == 0 && !SH2_BUS_STALLED(sh) && SH2CacheReadFast((sh), (addr), (size), &v_)) return v_; } while (0)
static u8 FASTCALL dynReadByte(SH2_struct *sh, u32 addr) { dynReadKind(sh, addr); DYN_FAST_READ(sh, addr, 1); return SH2MappedMemoryReadByte(sh, addr); }
static u16 FASTCALL dynReadWord(SH2_struct *sh, u32 addr) { dynReadKind(sh, addr); DYN_FAST_READ(sh, addr, 2); return SH2MappedMemoryReadWord(sh, addr); }
static u32 FASTCALL dynReadLong(SH2_struct *sh, u32 addr) { dynReadKind(sh, addr); DYN_FAST_READ(sh, addr, 4); return SH2MappedMemoryReadLong(sh, addr); }
static void rdCall(int size) {
  callC(size == 1 ? (void *)dynReadByte : size == 2 ? (void *)dynReadWord : (void *)dynReadLong);
}
/* address in T1, value in T2 */
static void wr(int size) {
  tr.didWrite = 1;
  /* high work RAM, same row as the last access, bus state unchanged, aligned, no decoded
     code in the page: the memory function would do nothing but write; otherwise call it */
  patch_t p[5], done;
  int i;
  if (tr.nc) { wrCall(size); return; }
  const int np = be_ram_wcheck(size, p);
  be_ram_store(size);
  done = be_jmp();
  for (i = 0; i < np; i++) be_bind(p[i], E);
  wrCall(size);
  be_bind(done, E);
}
static void wrCall(int size) {
  if (size == 1) be_zext8(T2, T2); else if (size == 2) be_zext16(T2, T2);
  callC(size == 1 ? (void *)SH2MappedMemoryWriteByte : size == 2 ? (void *)SH2MappedMemoryWriteWord : (void *)SH2MappedMemoryWriteLong);
}
static void sext(int size) { if (size == 1) be_sext8(T0, T0); else if (size == 2) be_sext16(T0, T0); }

/* Attente d'une lecture mémoire (sh2int_mimas.h) : comptée par la lecture, comme dans
   l'interpréteur. L'instruction suivante est connue à la compilation quand elle est dans le
   bloc (hors case de retard) ; sinon (dernière instruction du bloc, case de retard) elle est
   lue à l'exécution, à l'adresse où ira le processeur. */
static void FASTCALL dynLoadUse(SH2_struct *sh, u32 pc, u32 dst) { SH2LoadUseAt(sh, pc, dst); }
static void loadUse(int *cyc, u32 dst) {
  const Block *b = tr.b;
  if (!tr.delay && b != NULL && tr.pc >= b->pc && ((tr.pc - b->pc) >> 1) + 1 < b->n) {
    if ((sh2LoadUse[b->ops[((tr.pc - b->pc) >> 1) + 1]] >> dst) & 1) (*cyc)++;
    return;
  }
  if (tr.delay) { be_ld(T1, OFF_PC); be_addi(T1, 2); } else be_movi(T1, tr.pc + 2);
  be_movi(T2, dst);
  ccall((void *)dynLoadUse, 0);
}

/* Multiplieur occupé (SH2MultUse, sh2core.h) : appelé avant l'instruction, cycles à jour ; c et mm
   comme dans l'interpréteur. */
static void FASTCALL dynMultUse(SH2_struct *sh, u32 c, u32 mm) { SH2MultUse(sh, c, mm); }
static void multUse(u32 c, u32 mm) { be_movi(T1, c); be_movi(T2, mm); ccall((void *)dynMultUse, 0); }

static void iraCheck(void) { /* if (sh->interruptReturnAddress != 0) sh->branchDepth++; */
  patch_t p;
  be_ld(T0, OFF_IRA); p = be_jz(T0); be_inc16(OFF_BD); be_bind(p, E);
}

/* Emits the instruction itself (no PC, no cycle bookkeeping), following the handler of
   sh2_opcodes.c statement by statement. Returns 0, having emitted nothing, when the
   instruction is left to its handler. *cyc: cycles the handler adds at its end.
   *dni: the handler ends with SH2next (no interrupt before the next instruction). */
static int body(u16 op, int *cyc, int *dni) {
  const int n = (op >> 8) & 15, m = (op >> 4) & 15;
  const u32 RN = OFF_R(n), RM = OFF_R(m);
  const u32 pc = tr.pc;
  int size, k;
  *cyc = 1; *dni = 0;
  if (opcodeTable[op] == SH2undecoded) return 0;
  switch (op >> 12) {
    case 0x0:
      switch (op & 0xF) {
        case 0x2: { /* STC SR/GBR/VBR,Rn */
          if (m > 2) return 0;
          if (m == 0) { be_sr_get(T0); be_andi(T0, 0x3F3); } else be_ld(T0, m == 1 ? OFF_GBR : OFF_VBR);
          be_st(RN, T0); *dni = 1; return 1;
        }
        case 0x4: case 0x5: case 0x6: /* MOV Rm,@(R0,Rn) */
          size = 1 << ((op & 0xF) - 4);
          be_ld(T1, RN); be_ld(T0, OFF_R(0)); be_add(T1, T0); be_ld(T2, RM); wr(size); return 1;
        case 0x7: /* MUL.L */
          multUse(2, 4); be_ld(T0, RN); be_ld(T1, RM); be_mul(T0, T1); be_st(OFF_MACL, T0); *cyc = 2; return 1;
        case 0x8:
          if (op == 0x0008) { be_sr_andi(~1u); return 1; }      /* CLRT */
          if (op == 0x0018) { be_sr_ori(1); return 1; }          /* SETT */
          if (op == 0x0028) { multUse(1, 0); be_sti(OFF_MACH, 0); be_sti(OFF_MACL, 0); return 1; }                     /* CLRMAC */
          return 0;
        case 0x9:
          if (op == 0x0009) return 1;                                                                    /* NOP */
          if (op == 0x0019) { be_sr_andi(~0x301u); return 1; }   /* DIV0U */
          if ((op & 0xF0FF) == 0x0029) { be_sr_get(T0); be_andi(T0, 1); be_st(RN, T0); return 1; }  /* MOVT */
          return 0;
        case 0xA: /* STS MACH/MACL/PR,Rn */
          if (m > 2) return 0;
          if (m != 2) multUse(1, 0);
          be_ld(T0, m == 0 ? OFF_MACH : m == 1 ? OFF_MACL : OFF_PR); be_st(RN, T0); *dni = 1;
          if (m != 2) loadUse(cyc, n);   /* STS MACH/MACL,Rn (manuel, table 7.2) */
          return 1;
        case 0xC: case 0xD: case 0xE: /* MOV @(R0,Rm),Rn */
          size = 1 << ((op & 0xF) - 0xC);
          be_ld(T1, RM); be_ld(T0, OFF_R(0)); be_add(T1, T0); rd(size); sext(size); be_st(RN, T0); loadUse(cyc, n); return 1;
        default: return 0;
      }
    case 0x1: /* MOV.L Rm,@(disp,Rn) */
      be_ld(T1, RN); be_addi(T1, (op & 0xF) << 2); be_ld(T2, RM); wr(4); return 1;
    case 0x2:
      switch (op & 0xF) {
        case 0x0: case 0x1: case 0x2: /* MOV Rm,@Rn */
          size = 1 << (op & 0xF);
          be_ld(T1, RN); be_ld(T2, RM); wr(size); return 1;
        case 0x4: case 0x5: case 0x6: /* MOV Rm,@-Rn */
          size = 1 << ((op & 0xF) - 4);
          be_ld(T1, RN); be_addi(T1, (u32)-size); be_ld(T2, RM); wr(size);
          be_stopi(OP_ADD, RN, (u32)-size); return 1;
        case 0x7: /* DIV0S */
          be_ld(T0, RN); be_shri(T0, 31); be_ld(T1, RM); be_shri(T1, 31);
          be_sr_get(T3); be_andi(T3, ~0x301u);
          be_mov(T2, T0); be_xor(T2, T1); be_or(T3, T2);
          be_shli(T0, 8); be_or(T3, T0); be_shli(T1, 9); be_or(T3, T1);
          be_sr_put(T3); return 1;
        case 0x8: /* TST */
          be_ld(T0, RN); be_ldop(OP_AND, T0, RM); be_setcci(T0, T0, 0, CC_EQ); setT(T0); return 1;
        case 0x9: be_ld(T0, RM); be_stop(OP_AND, RN, T0); return 1;
        case 0xA: be_ld(T0, RM); be_stop(OP_XOR, RN, T0); return 1;
        case 0xB: be_ld(T0, RM); be_stop(OP_OR, RN, T0); return 1;
        case 0xC: /* CMP/STR: T = 1 if any byte of Rn ^ Rm is zero */
          be_ld(T0, RN); be_ld(T1, RM); be_xor(T0, T1);
          be_mov(T1, T0); be_addi(T1, (u32)-0x01010101); be_not(T0); be_and(T0, T1); be_andi(T0, 0x80808080u);
          be_setcci(T0, T0, 0, CC_NE); setT(T0); return 1;
        case 0xD: /* XTRCT */
          be_ld(T0, RM); be_shli(T0, 16); be_ld(T1, RN); be_shri(T1, 16); be_or(T0, T1); be_st(RN, T0); return 1;
        case 0xE: /* MULU */
          multUse(1, 1); be_ld(T0, RN); be_zext16(T0, T0); be_ld(T1, RM); be_zext16(T1, T1); be_mul(T0, T1); be_st(OFF_MACL, T0); return 1;
        case 0xF: /* MULS */
          multUse(1, 1); be_ld(T0, RN); be_sext16(T0, T0); be_ld(T1, RM); be_sext16(T1, T1); be_mul(T0, T1); be_st(OFF_MACL, T0); return 1;
        default: return 0;
      }
    case 0x3:
      switch (op & 0xF) {
        case 0x0: k = CC_EQ; goto compare;
        case 0x2: k = CC_HS; goto compare;
        case 0x3: k = CC_GE; goto compare;
        case 0x6: k = CC_HI; goto compare;
        case 0x7: k = CC_GT;
        compare:
          be_ld(T0, RN); be_setccm(T0, T0, RM, k); setT(T0); return 1;
        case 0x5: /* DMULU */
          multUse(2, 4); be_ld(T0, RN); be_ld(T1, RM); be_mul64(T0, T1, 0); be_st(OFF_MACL, T0); be_st(OFF_MACH, T1); *cyc = 2; return 1;
        case 0xD: /* DMULS */
          multUse(2, 4); be_ld(T0, RN); be_ld(T1, RM); be_mul64(T0, T1, 1); be_st(OFF_MACL, T0); be_st(OFF_MACH, T1); *cyc = 2; return 1;
        case 0x8: be_ld(T0, RM); be_stop(OP_SUB, RN, T0); return 1;
        case 0xC: be_ld(T0, RM); be_stop(OP_ADD, RN, T0); return 1;
        case 0xE: /* ADDC: tmp1 = Rn + Rm; Rn = tmp1 + T; T = (tmp0 > tmp1) | (tmp1 > Rn) */
          be_ld(T0, RN); be_ld(T1, RM); be_add(T1, T0);
          be_sr_get(T2); be_andi(T2, 1); be_add(T2, T1); be_st(RN, T2);
          be_setcc(T0, T0, T1, CC_HI); be_setcc(T1, T1, T2, CC_HI); be_or(T0, T1);
          setT(T0); return 1;
        case 0xA: /* SUBC: tmp1 = Rn - Rm; Rn = tmp1 - T; T = (tmp0 < tmp1) | (tmp1 < Rn) */
          be_ld(T0, RN); be_ld(T2, RM); be_mov(T1, T0); be_sub(T1, T2);
          be_sr_get(T2); be_andi(T2, 1); be_neg(T2); be_add(T2, T1); be_st(RN, T2);
          be_setcc(T0, T0, T1, CC_LO); be_setcc(T1, T1, T2, CC_LO); be_or(T0, T1);
          setT(T0); return 1;
        case 0xF: /* ADDV: T = signed overflow */
          be_ld(T0, RN); be_ld(T1, RM); be_mov(T2, T0); be_add(T2, T1); be_st(RN, T2);
          be_xor(T1, T0); be_not(T1); be_xor(T0, T2); be_and(T0, T1); be_shri(T0, 31); setT(T0); return 1;
        case 0xB: /* SUBV */
          be_ld(T0, RN); be_ld(T1, RM); be_mov(T2, T0); be_sub(T2, T1); be_st(RN, T2);
          be_xor(T1, T0); be_xor(T0, T2); be_and(T0, T1); be_shri(T0, 31); setT(T0); return 1;
        default: return 0; /* DIV1: handler */
      }
    case 0x4: {
      const u32 R = RN;
      switch (op & 0xFF) {
        case 0x00: case 0x20: /* SHLL, SHAL */
          be_ld(T0, R); be_mov(T1, T0); be_shri(T1, 31); be_shli(T0, 1); be_st(R, T0); setT(T1); return 1;
        case 0x01: /* SHLR */
          be_ld(T0, R); be_mov(T1, T0); be_andi(T1, 1); be_shri(T0, 1); be_st(R, T0); setT(T1); return 1;
        case 0x21: /* SHAR */
          be_ld(T0, R); be_mov(T1, T0); be_andi(T1, 1); be_sari(T0, 1); be_st(R, T0); setT(T1); return 1;
        case 0x04: /* ROTL */
          be_ld(T0, R); be_mov(T1, T0); be_shri(T1, 31); be_rori(T0, 31); be_st(R, T0); setT(T1); return 1;
        case 0x05: /* ROTR */
          be_ld(T0, R); be_mov(T1, T0); be_andi(T1, 1); be_rori(T0, 1); be_st(R, T0); setT(T1); return 1;
        case 0x24: /* ROTCL */
          be_ld(T0, R); be_mov(T1, T0); be_shri(T1, 31); be_shli(T0, 1);
          be_sr_get(T2); be_andi(T2, 1); be_or(T0, T2); be_st(R, T0);
          setT(T1); return 1;
        case 0x25: /* ROTCR */
          be_ld(T0, R); be_mov(T1, T0); be_andi(T1, 1); be_shri(T0, 1);
          be_sr_get(T2); be_shli(T2, 31); be_or(T0, T2); be_st(R, T0);
          setT(T1); return 1;
        case 0x08: be_ld(T0, R); be_shli(T0, 2); be_st(R, T0); return 1;
        case 0x18: be_ld(T0, R); be_shli(T0, 8); be_st(R, T0); return 1;
        case 0x28: be_ld(T0, R); be_shli(T0, 16); be_st(R, T0); return 1;
        case 0x09: be_ld(T0, R); be_shri(T0, 2); be_st(R, T0); return 1;
        case 0x19: be_ld(T0, R); be_shri(T0, 8); be_st(R, T0); return 1;
        case 0x29: be_ld(T0, R); be_shri(T0, 16); be_st(R, T0); return 1;
        case 0x10: /* DT */
          be_dt(R, T0); setT(T0); return 1;
        case 0x11: /* CMP/PZ */
          be_ld(T0, R); be_setcci(T0, T0, 0, CC_GE); setT(T0); return 1;
        case 0x15: /* CMP/PL */
          be_ld(T0, R); be_setcci(T0, T0, 0, CC_GT); setT(T0); return 1;
        case 0x0A: multUse(1, 0); be_ld(T0, R); be_st(OFF_MACH, T0); *dni = 1; return 1;                 /* LDS Rm,MACH */
        case 0x1A: multUse(1, 0); be_ld(T0, R); be_st(OFF_MACL, T0); *dni = 1; return 1;                 /* LDS Rm,MACL */
        case 0x2A: iraCheck(); be_ld(T0, R); be_st(OFF_PR, T0); *dni = 1; return 1;       /* LDS Rm,PR */
        case 0x1E: be_ld(T0, R); be_st(OFF_GBR, T0); *dni = 1; return 1;                  /* LDC Rm,GBR */
        case 0x2E: be_ld(T0, R); be_st(OFF_VBR, T0); *dni = 1; return 1;                  /* LDC Rm,VBR */
        case 0x02: case 0x12: case 0x22: case 0x03: case 0x13: case 0x23: { /* STS.L / STC.L xx,@-Rn */
          const u32 src = (op & 0xFF) == 0x02 ? OFF_MACH : (op & 0xFF) == 0x12 ? OFF_MACL : (op & 0xFF) == 0x22 ? OFF_PR
                        : (op & 0xFF) == 0x03 ? OFF_SR : (op & 0xFF) == 0x13 ? OFF_GBR : OFF_VBR;
          if (src == OFF_MACH || src == OFF_MACL) multUse(1, 0);
          be_ld(T1, R); be_addi(T1, (u32)-4); be_st(R, T1); if (src == OFF_SR) be_sr_get(T2); else be_ld(T2, src); wr(4);
          *cyc = ((op & 0xF) == 3) ? 2 : 1; *dni = 1; return 1;
        }
        case 0x06: case 0x16: case 0x26: case 0x17: case 0x27: { /* LDS.L / LDC.L @Rm+,xx */
          const u32 dst = (op & 0xFF) == 0x06 ? OFF_MACH : (op & 0xFF) == 0x16 ? OFF_MACL : (op & 0xFF) == 0x26 ? OFF_PR
                        : (op & 0xFF) == 0x17 ? OFF_GBR : OFF_VBR;
          if ((op & 0xFF) == 0x26) iraCheck();
          if (dst == OFF_MACH || dst == OFF_MACL) multUse(1, 0);
          be_ld(T1, R); rd(4); be_st(dst, T0);
          be_stopi(OP_ADD, R, 4);
          *cyc = ((op & 0xF) == 7) ? 3 : 1; *dni = 1;
          if ((op & 0xFF) == 0x26) loadUse(cyc, SH2LU_PR);
          else if ((op & 0xFF) == 0x17) loadUse(cyc, SH2LU_GBR);
          else if ((op & 0xFF) == 0x27) loadUse(cyc, SH2LU_VBR);
          return 1;
        }
        default: return 0; /* JSR, JMP: branches; LDC SR, LDC.L SR, TAS, MAC.W: handler */
      }
    }
    case 0x5: /* MOV.L @(disp,Rm),Rn */
      be_ld(T1, RM); be_addi(T1, (op & 0xF) << 2); rd(4); be_st(RN, T0); loadUse(cyc, n); return 1;
    case 0x6:
      switch (op & 0xF) {
        case 0x0: case 0x1: case 0x2: /* MOV @Rm,Rn */
          size = 1 << (op & 0xF);
          be_ld(T1, RM); rd(size); sext(size); be_st(RN, T0); loadUse(cyc, n); return 1;
        case 0x4: case 0x5: case 0x6: /* MOV @Rm+,Rn */
          size = 1 << ((op & 0xF) - 4);
          be_ld(T1, RM); rd(size); sext(size); be_st(RN, T0);
          if (n != m) be_stopi(OP_ADD, RM, size);
          loadUse(cyc, n);
          return 1;
        case 0x3: be_ld(T0, RM); be_st(RN, T0); return 1;
        case 0x7: be_ld(T0, RM); be_not(T0); be_st(RN, T0); return 1;
        case 0x8: /* SWAP.B */
          be_ld(T0, RM); be_mov(T1, T0); be_andi(T1, 0xFFFF0000u); be_mov(T2, T0); be_andi(T2, 0xFF); be_shli(T2, 8);
          be_shri(T0, 8); be_andi(T0, 0xFF); be_or(T0, T1); be_or(T0, T2); be_st(RN, T0); return 1;
        case 0x9: be_ld(T0, RM); be_rori(T0, 16); be_st(RN, T0); return 1;
        case 0xA: /* NEGC: temp = 0 - Rm; Rn = temp - T; T = (0 < temp) | (temp < Rn) */
          be_ld(T0, RM); be_neg(T0); be_sr_get(T2); be_andi(T2, 1);
          be_mov(T1, T0); be_sub(T1, T2); be_st(RN, T1);
          be_setcci(T2, T0, 0, CC_NE); be_setcc(T0, T0, T1, CC_LO); be_or(T0, T2);
          setT(T0); return 1;
        case 0xB: be_ld(T0, RM); be_neg(T0); be_st(RN, T0); return 1;
        case 0xC: be_ld(T0, RM); be_zext8(T0, T0); be_st(RN, T0); return 1;
        case 0xD: be_ld(T0, RM); be_zext16(T0, T0); be_st(RN, T0); return 1;
        case 0xE: be_ld(T0, RM); be_sext8(T0, T0); be_st(RN, T0); return 1;
        case 0xF: be_ld(T0, RM); be_sext16(T0, T0); be_st(RN, T0); return 1;
        default: return 0;
      }
    case 0x7: /* ADD #imm,Rn */
      be_stopi(OP_ADD, RN, (u32)(s32)(s8)op); return 1;
    case 0x8:
      switch (n) {
        case 0x0: be_ld(T1, RM); be_addi(T1, op & 0xF); be_ld(T2, OFF_R(0)); wr(1); return 1;          /* MOV.B R0,@(disp,Rn) */
        case 0x1: be_ld(T1, RM); be_addi(T1, (op & 0xF) << 1); be_ld(T2, OFF_R(0)); wr(2); return 1;   /* MOV.W R0,@(disp,Rn) */
        case 0x4: be_ld(T1, RM); be_addi(T1, op & 0xF); rd(1); sext(1); be_st(OFF_R(0), T0); loadUse(cyc, 0); return 1;
        case 0x5: be_ld(T1, RM); be_addi(T1, (op & 0xF) << 1); rd(2); sext(2); be_st(OFF_R(0), T0); loadUse(cyc, 0); return 1;
        case 0x8: /* CMP/EQ #imm,R0 */
          be_ld(T0, OFF_R(0)); be_setcci(T0, T0, (u32)(s32)(s8)op, CC_EQ); setT(T0); return 1;
        default: return 0; /* BT, BF, BT/S, BF/S: branches */
      }
    case 0x9: /* MOV.W @(disp,PC),Rn */
      if (tr.delay) return 0;
      be_movi(T1, pc + ((op & 0xFF) << 1) + 4); rd(2); sext(2); be_st(RN, T0); loadUse(cyc, n); return 1;
    case 0xC:
      switch (n) {
        case 0x0: case 0x1: case 0x2: /* MOV R0,@(disp,GBR) */
          be_ld(T1, OFF_GBR); be_addi(T1, (op & 0xFF) << n); be_ld(T2, OFF_R(0)); wr(1 << n); return 1;
        case 0x4: case 0x5: case 0x6: /* MOV @(disp,GBR),R0 */
          size = 1 << (n - 4);
          be_ld(T1, OFF_GBR); be_addi(T1, (op & 0xFF) << (n - 4)); rd(size); sext(size); be_st(OFF_R(0), T0); loadUse(cyc, 0); return 1;
        case 0x7: /* MOVA */
          if (tr.delay) return 0;
          be_sti(OFF_R(0), ((pc + 4) & 0xFFFFFFFCu) + ((op & 0xFF) << 2)); return 1;
        case 0x8: be_ld(T0, OFF_R(0)); be_andi(T0, op & 0xFF); be_setcci(T0, T0, 0, CC_EQ); setT(T0); return 1; /* TST # */
        case 0x9: be_stopi(OP_AND, OFF_R(0), op & 0xFF); return 1;
        case 0xA: be_stopi(OP_XOR, OFF_R(0), op & 0xFF); return 1;
        case 0xB: be_stopi(OP_OR, OFF_R(0), op & 0xFF); return 1;
        default: return 0; /* TRAPA, TST.B, AND.B, XOR.B, OR.B: handler */
      }
    case 0xD: /* MOV.L @(disp,PC),Rn */
      if (tr.delay) return 0;
      be_movi(T1, ((pc + 4) & 0xFFFFFFFCu) + ((op & 0xFF) << 2)); rd(4); be_st(RN, T0); loadUse(cyc, n); return 1;
    case 0xE: /* MOV #imm,Rn */
      be_sti(RN, (u32)(s32)(s8)op); return 1;
    default: return 0;
  }
}

/* Kinds of instruction, for the structure of the block. */
enum {
  K_BODY,     /* translated by body() */
  K_SEQ,      /* handler called, execution goes on in the block */
  K_END,      /* handler called, then back to the dispatcher (anything may have happened) */
  K_BT, K_BF, K_BTS, K_BFS, K_BRA, K_BSR, K_BRAF, K_BSRF, K_JMP, K_JSR, K_RTS,
  K_SLEEP     /* SLEEP: 3 cycles a turn on the same PC until the slice ends, done at once */
};

static u8 scratch[512];
static u8 isTarget[MAX_INSTR];

static int kindOf(u16 op) {
  int cyc, dni, ok;
  u8 *save;
  if (opcodeTable[op] == SH2undecoded) return K_END;
  if (op == 0xAFFE && opcodeTable[op] == SH2InfiniteLoop) return K_END;
  if ((op & 0xFF00) == 0x8900) return K_BT;
  if ((op & 0xFF00) == 0x8B00) return K_BF;
  if ((op & 0xFF00) == 0x8D00) return K_BTS;
  if ((op & 0xFF00) == 0x8F00) return K_BFS;
  if ((op & 0xF000) == 0xA000) return K_BRA;
  if ((op & 0xF000) == 0xB000) return K_BSR;
  if ((op & 0xF0FF) == 0x0023) return K_BRAF;
  if ((op & 0xF0FF) == 0x0003) return K_BSRF;
  if ((op & 0xF0FF) == 0x402B) return K_JMP;
  if ((op & 0xF0FF) == 0x400B) return K_JSR;
  if (op == 0x000B) return K_RTS;
  if (op == 0x001B) return K_SLEEP;
  if ((op & 0xF00F) == 0x3004) return K_SEQ;                                   /* DIV1 */
  if ((op & 0xF00F) == 0x000F || (op & 0xF00F) == 0x400F) return K_SEQ;        /* MAC.L, MAC.W */
  if ((op & 0xF0FF) == 0x401B) return K_SEQ;                                   /* TAS.B */
  if ((op & 0xFC00) == 0xCC00) return K_SEQ;                                   /* TST.B, AND.B, XOR.B, OR.B */
  save = E; E = scratch; tr.delay = 0; tr.pc = 0;
  ok = body(op, &cyc, &dni);
  E = save;
  return ok ? K_BODY : K_END;
}

static int isUncond(int k) { return k == K_END || k == K_SLEEP || (k >= K_BRA && k <= K_RTS); }
static int hasDelay(int k) { return k >= K_BTS && k <= K_RTS; }

static void SH2DynRtsTail(SH2_struct *sh) {
  sh->branchDepth--;
  if ((sh->branchDepth < 0) && (SH2Core->updateInterruptReturnHandling != NULL))
    SH2Core->updateInterruptReturnHandling(sh);
}

/* Waiting loops. Called on the back edge of a block that loops on itself and only reads
   memory (a processor polling a semaphore the other one will clear). When the loop came
   back three times in a row within the same call to Exec with the same registers, the same
   cycles per turn, and every read served directly from the high work RAM (no device, no
   row change), the next turns
   are all identical until something outside changes, and nothing outside can change before
   the end of the slice: the turns that fit before target_cycles are skipped at once
   (in whole periods, see below). The last, partial turn is executed
   normally, so the slice ends on the same instruction at the same cycle.
   The bus state (quarter cycles left over, pending write) and the cache must also come back
   the same: a turn without cache miss leaves the cache in the same state (LRU updates are
   idempotent for the same sequence of hits).
   "Within the same call to Exec" matters: between two calls the other processor runs and
   may leave the RAM on another row, so the first read of the new slice costs 2 cycles more
   even though the turn in progress when the slice started looked the same. */
static void SH2DynWait(SH2_struct *sh, u32 keyLo, u32 keyHi) {
  Dyn *d = dyn[sh->isslave];
  const u64 key = ((u64)keyHi << 32) | keyLo;
  const u32 now = sh->cycles;
  const int frtTurn = (d->frtReads != d->waitFrt);  /* the turn that just ended read FTCSR */
  /* état du bus : quart de cycle en cours, reste de l'écriture en cours sur le bus du SH-2 et
     dans le tampon du SCU (relatifs à maintenant) */
  const u32 bus = (u32)sh->busQ | ((((s32)(sh->busUntil - now) > 0) ? sh->busUntil - now : 0) << 8)
                | ((((s32)(sh->scuUntil - now) > 0) ? sh->scuUntil - now : 0) << 20);
  int n, p;
  d->waitFrt = d->frtReads;
  if (!((d->waitKey == key) && (d->waitSpan == d->spanId) && (d->waitSlow == d->slowReads) && (d->waitMiss == sh->cacheMisses)
        && (memcmp(d->waitRegs, &sh->regs, sizeof(d->waitRegs)) == 0))) {
    d->waitKey = key;
    d->waitSpan = d->spanId;
    d->waitMiss = sh->cacheMisses;
    d->waitSlow = d->slowReads;
    memcpy(d->waitRegs, &sh->regs, sizeof(d->waitRegs));
    d->waitN = 0;
  }
  /* history of the turn starts (cycles, bus state, FTCSR read in the turn before) */
  n = d->waitN & (WAIT_HIST - 1);
  d->waitHistCyc[n] = now; d->waitHistBus[n] = bus; d->waitHistFrt[n] = (u8)frtTurn;
  d->waitN++;
  if (now >= sh->target_cycles) return;
  /* Smallest period p (in turns) such that the last two periods brought the bus state back
     and took the same number of cycles: the bus state cycles with period p when cached reads
     cost a fraction of a cycle (quarter-cycle remainder). */
  for (p = 1; p <= WAIT_HIST / 2 - 1 && 2 * p < (int)d->waitN; p++) {
    const u32 i0 = (d->waitN - 1) & (WAIT_HIST - 1), i1 = (d->waitN - 1 - p) & (WAIT_HIST - 1), i2 = (d->waitN - 1 - 2 * p) & (WAIT_HIST - 1);
    const u32 D = d->waitHistCyc[i0] - d->waitHistCyc[i1];
    int k, frt = 0;
    u32 m;
    static int nowait = -1;   /* MIMAS_SH2DYN_NOWAIT=1 : ne rien sauter (pour mesurer et comparer) */
    if (D == 0 || d->waitHistBus[i0] != d->waitHistBus[i1] || d->waitHistBus[i1] != d->waitHistBus[i2]
        || d->waitHistCyc[i1] - d->waitHistCyc[i2] != D) continue;
    m = (sh->target_cycles - 1 - now) / D;
    for (k = 0; k < 2 * p; k++) frt |= d->waitHistFrt[(d->waitN - 1 - k) & (WAIT_HIST - 1)];
    if (frt) {
      /* The loop reads FTCSR: each read advances the FRT up to the current cycle, which is
         additive until the next event of the timer (compare match, overflow), frtWake
         cycles after its last update. Skip only periods that end before that event: the
         first turn executed afterwards does the update for all of them at once. */
      const u32 event = sh->frtcycles + sh->frtWake;
      if ((sh->frtWake == 0) || ((s32)(event - now) <= 1)) m = 0;
      else { const u32 mf = (event - 1 - now) / D; if (mf < m) m = mf; }
    }
    if (nowait < 0) nowait = getenv("MIMAS_SH2DYN_NOWAIT") != NULL;
    if (nowait) m = 0;
    if (m) {
      sh->cycles = now + m * D;
      SH2DynStat.waitTurns += (u64)m * (u64)p;
      d->waitN = 0;   /* the history no longer matches the cycle count */
    }
    return;
  }
}

/* Leaves the instruction flow towards address dest (known when compiling). */
static void leave(u32 dest, int dni) {
  const Block *b = tr.b;
  const u32 j = (dest - b->pc) >> 1;
  if (dni) { addFix(be_jmp(), FX_LEAVE, dest, 1); return; }
  if (dest >= b->pc && j < b->n && !(dest & 1)) {
    patch_t p;
    if (tr.waitLoop == tr.i && j == 0) {
      be_movi(T1, (u32)(uintptr_t)b); be_movi(T2, (u32)((u64)(uintptr_t)b >> 32));
      ccall((void *)SH2DynWait, 0);
    }
    addFix(be_cyc_check(), FX_RESUME, j, 0);
    if (tr.hadCall) addFix(be_flag_check(), FX_RESUME, j, 0);
    p = be_jmp();
    if ((int)j <= tr.i) be_bind(p, b->code + b->off[j]); else addFix(p, FX_INTRA, j, 0);
  } else {
    if (tr.waitLoop == tr.i && dest == tr.waitExit) {   // boucle fermée par « BRA début ; NOP »
      be_movi(T1, (u32)(uintptr_t)b); be_movi(T2, (u32)((u64)(uintptr_t)b >> 32));
      ccall((void *)SH2DynWait, 0);
    }
    addFix(be_cyc_check(), FX_LEAVE, dest, 0);
    /* exit flag raised by C code (address error, cache state, SCU DMA): back to the dispatcher
       rather than through the link to the next block */
    if (tr.hadCall) addFix(be_flag_check(), FX_LEAVE, dest, 0);
    addFix(be_jmp(), FX_LINK, dest, 0);
  }
}

/* After an instruction that goes on to the next one. */
static void postSeq(int cyc, int dni) {
  const Block *b = tr.b;
  be_cyc_add(cyc);
  if (tr.i == b->n - 1) { leave(tr.pc + 2, dni); return; }
  if (dni) {
    if (tr.hadCall) addFix(be_flag_check(), FX_RESUME, tr.i + 1, 1);
    return;
  }
  addFix(be_cyc_check(), FX_RESUME, tr.i + 1, 0);
  if (tr.hadCall) addFix(be_flag_check(), FX_RESUME, tr.i + 1, 0);
}

enum { TAIL_NONE, TAIL_RTS };
static void emitTail(int tail) {
  if (tail == TAIL_RTS) {
    patch_t p;
    be_ld(T0, OFF_IRA); p = be_jz(T0);
    ccall((void *)SH2DynRtsTail, 0);
    be_bind(p, E);
  }
}

/* Delay slot of a taken branch, when the slot instruction is translated. regs.PC already
   holds destination - 2 and the cycles of the branch are counted. Like SH2delay, the slot
   is fetched through the memory path; if it is no longer the instruction that was compiled,
   C code runs it and the block is left through the dispatcher. */
/* Cache émulé allumé : lecture d'instruction par le cache (SH2CacheFetch, même règle que
   l'interpréteur : un accès par mot long ou après un saut, d'après fetchNext). Émis devant
   chaque instruction de mot pair, devant le créneau de retard et devant les instructions qui
   peuvent être atteintes par un saut (début de bloc, cible d'un saut interne) ; pour une
   instruction de mot impair atteinte en séquence, l'interpréteur ne ferait rien. */
/* Code read on the bus (cache off, or address outside the cached area): what the interpreter does
   before each instruction (SH2FetchCost). The read may end a DMA of the SCU and raise an interrupt:
   the exit flag is then tested after every instruction (tr.hadCall, see translate). */
static void FASTCALL dynFetchBus(SH2_struct *sh, u32 pc) { SH2FetchCost(sh, pc); }
static void emitFetch(u32 pc) {
  if (tr.nc) { be_movi(T1, pc); ccall((void *)dynFetchBus, 0); return; }
  patch_t p = be_jz_cacheoff();
  be_movi(T1, pc);
  ccall((void *)SH2CacheFetch, 0);
  be_bind(p, E);
}

static void emitDelay(u32 slotpc, u16 slotop, int dynDest, int tail, int *dni) {
  const u32 pc = tr.pc;
  int cyc;
  patch_t pok;
  emitFetch(slotpc);
  be_movi(T1, slotpc);
  be_cyc_store(); be_sr_store(); be_call((void *)krfetchlist[(slotpc >> 20) & 0xFFF]); tr.hadCall = 1;
  be_zext16(T0, T0);
  be_setcci(T3, T0, slotop, CC_EQ);
  pok = be_jnz(T3);
  be_mov(T2, T0); be_movi(T1, slotpc);
  be_call((void *)SH2MimasDelaySlotExecNoFetch); be_cyc_load(); be_sr_load();
  emitTail(tail);
  addFix(be_jmp(), FX_DYN, 0, 0);
  be_bind(pok, E);
  be_cyc_load();
  be_st16i(OFF_INSTR, slotop);
  tr.delay = 1; tr.pc = slotpc;
  body(slotop, &cyc, dni);
  tr.pc = pc; tr.delay = 0;
  be_cyc_add(cyc);
  if (dynDest) { be_ld(T0, OFF_PC); be_addi(T0, 2); be_st(OFF_PC, T0); }
  emitTail(tail);
}

/* Delay slot always run by C code (instruction not translated, or illegal in a slot). */
static void emitDelayC(u32 slotpc, int tail) {
  emitFetch(slotpc);
  be_movi(T1, slotpc);
  be_cyc_store(); be_sr_store(); be_call((void *)krfetchlist[(slotpc >> 20) & 0xFFF]); tr.hadCall = 1;
  be_zext16(T2, T0); be_movi(T1, slotpc);
  be_call((void *)SH2MimasDelaySlotExecNoFetch); be_cyc_load(); be_sr_load();
  emitTail(tail);
}

/* Branch with a delay slot, once regs.PC = destination - 2 and the cycles are set.
   dest: destination when known at compile time (dynDest = 0). */
static void emitDelayedExit(u32 slotpc, u16 slotop, int dynDest, u32 dest, int tail) {
  int dni, cyc, d2, native;
  u8 *save = E;
  const u32 pc = tr.pc;
  /* is the slot instruction translated? (probe in the scratch buffer) */
  E = scratch; tr.delay = 1; tr.pc = slotpc;
  native = body(slotop, &cyc, &d2);
  tr.pc = pc; tr.delay = 0; E = save;
  if (!native) {
    emitDelayC(slotpc, tail);
    addFix(be_jmp(), FX_DYN, 0, 0);
    return;
  }
  emitDelay(slotpc, slotop, dynDest, tail, &dni);
  if (dynDest) {
    if (dni) be_st8i(OFF_DNI, 1);
    addFix(be_jmp(), FX_DYN, 0, 0);
  } else leave(dest, dni);
}

static void emitHandler(u16 op) { be_sti(OFF_PC, tr.pc); ccall((void *)opcodeTable[op], 1); }

static void translate(u16 op, int kind) {
  const u32 pc = tr.pc;
  const int n = (op >> 8) & 15;
  int cyc, dni;
  u16 slotop = 0;
  patch_t p;
  tr.hadCall = tr.nc; tr.delay = 0;   /* nc: emitFetch has just called C code */
  if (hasDelay(kind)) peek(pc + 2, &slotop);
  switch (kind) {
    case K_BODY: body(op, &cyc, &dni); postSeq(cyc, dni); break;
    case K_SEQ: emitHandler(op); postSeq(0, 0); break;
    case K_END: emitHandler(op); addFix(be_jmp(), FX_DYN, 0, 0); break;
    case K_SLEEP: {
      /* The handler adds 3 cycles and leaves the PC on the SLEEP; the interpreter loop calls
         it again until cycles >= target_cycles. Same total at once:
         cycles += 3 * ceil((target - cycles) / 3), or 3 when the slice is already over
         (instruction forced by doNotInterrupt). Nothing else changes, no C code is called. */
      patch_t p1, p2;
      if (tr.nc) { emitHandler(op); addFix(be_jmp(), FX_DYN, 0, 0); break; }   /* each turn reads the instruction on the bus */
      be_sti(OFF_PC, pc);
      be_cyc_get(T0); be_ld(T1, OFF_TGT);
      be_setcc(T3, T0, T1, CC_LO); p1 = be_jz(T3);
      be_sub(T1, T0); be_addi(T1, 2);
      be_movi(T0, 0xAAAAAAABu); be_mul64(T0, T1, 0); be_shri(T1, 1);   /* T1 = (target - cycles + 2) / 3 */
      be_mov(T0, T1); be_shli(T0, 1); be_add(T0, T1); be_cyc_addr(T0);
      p2 = be_jmp();
      be_bind(p1, E);
      be_cyc_add(3);
      be_bind(p2, E);
      addFix(be_jmp(), FX_DYN, 0, 0);
      break;
    }
    case K_BT: case K_BF: {
      const u32 dest = pc + 4 + ((u32)(s32)(s8)op << 1);
      p = (kind == K_BT) ? be_jT0() : be_jT1();
      be_cyc_add(3); leave(dest, 0);
      be_bind(p, E);
      postSeq(1, 0);
      break;
    }
    case K_BTS: case K_BFS: {
      const u32 dest = pc + 4 + ((u32)(s32)(s8)op << 1);
      p = (kind == K_BTS) ? be_jT0() : be_jT1();
      be_sti(OFF_PC, dest - 2); be_cyc_add(2);
      emitDelayedExit(pc + 2, slotop, 0, dest, TAIL_NONE);
      be_bind(p, E);
      tr.hadCall = tr.nc;
      postSeq(1, 0);
      break;
    }
    case K_BRA: case K_BSR: {
      u32 disp = op & 0xFFF, dest;
      if (disp & 0x800) disp |= 0xFFFFF000u;
      dest = pc + 4 + (disp << 1);
      if (kind == K_BSR) { iraCheck(); be_sti(OFF_PR, pc + 4); }
      be_sti(OFF_PC, dest - 2); be_cyc_add(2);
      emitDelayedExit(pc + 2, slotop, 0, dest, TAIL_NONE);
      break;
    }
    case K_BRAF: case K_BSRF:
      if (kind == K_BSRF) { iraCheck(); be_sti(OFF_PR, pc + 4); }
      be_ld(T0, OFF_R(n)); be_addi(T0, pc + 2); be_st(OFF_PC, T0); be_cyc_add(2);
      emitDelayedExit(pc + 2, slotop, 1, 0, TAIL_NONE);
      break;
    case K_JMP: case K_JSR:
      if (kind == K_JSR) { iraCheck(); be_sti(OFF_PR, pc + 4); }
      be_ld(T0, OFF_R(n)); be_addi(T0, (u32)-2); be_st(OFF_PC, T0); be_cyc_add(2);
      emitDelayedExit(pc + 2, slotop, 1, 0, TAIL_NONE);
      break;
    case K_RTS:
      be_ld(T0, OFF_PR); be_addi(T0, (u32)-2); be_st(OFF_PC, T0); be_cyc_add(2);
      emitDelayedExit(pc + 2, slotop, 1, 0, TAIL_RTS);
      break;
  }
}

/* "DT Rn ; BF" looping on itself: a count-down, 4 cycles a turn, with no effect but Rn,
   T and the cycles. Before the DT, skips at once the m turns that the slice and Rn allow:
   m = min((target - 1 - cycles) / 4, Rn - 1). After them the state is exactly the one
   the loop would have reached turn by turn (T = 0, back on the DT, cycles < target);
   the remaining turns are executed normally. Not applied when the slice is already over
   (instruction forced by doNotInterrupt). */
static void emitCountdown(u32 RN) {
  patch_t p0, p1, p2;
  be_cyc_get(T0); be_ld(T1, OFF_TGT);
  be_setcc(T3, T0, T1, CC_LO); p0 = be_jz(T3);
  be_sub(T1, T0); be_addi(T1, (u32)-1); be_shri(T1, 2);
  be_ld(T0, RN); be_addi(T0, (u32)-1);
  be_setcc(T3, T1, T0, CC_HI); p1 = be_jz(T3); be_mov(T1, T0); be_bind(p1, E);
  p2 = be_jz(T1);
  be_stop(OP_SUB, RN, T1);
  be_shli(T1, 2); be_cyc_addr(T1);
  be_sr_andi(~1u);
  be_bind(p2, E); be_bind(p0, E);
}

/* Compiles the block starting at pc. NULL when the first instruction cannot be compiled
   now (not decoded yet, hook, zone without direct access). */
static Block *compileBlock(SH2_struct *ctx, u32 pc, u8 nc) {
  const int cpu = ctx->isslave;
  const int zone = cacheId[(pc >> 20) & 0xFFF];
  const u32 lo = (pc >> 1) & cacheMask[zone];
  u16 ops[MAX_INSTR]; u8 kinds[MAX_INSTR];
  int n = 0, i, k;
  Block *b;
  patch_t hdr;
  u8 *tail, *hdrFail;

  if (pageHead[cpu][zone] == NULL || (pc & 1)) return NULL;
  while (n < MAX_INSTR) {
    const u32 a = pc + 2u * (u32)n;
    u16 op, slot;
    opcode_func entry;
    if ((a >> 20) != (pc >> 20)) break;
    if (!peek(a, &op)) break;
    entry = cacheCode[cpu][zone][lo + n];
    if (entry == decode && SH2DynForce) { SH2MimasCacheSet(cpu, zone, lo + n, opcodeTable[op]); entry = opcodeTable[op]; }
    if (entry != opcodeTable[op]) break;
    k = kindOf(op);
    if (hasDelay(k) && ((((a + 2) >> 20) != (pc >> 20)) || !peek(a + 2, &slot))) break;
    ops[n] = op; kinds[n] = (u8)k; n++;
    if (isUncond(k)) break;
  }
  if (n == 0) return NULL;

  if ((size_t)(arena + ARENA_SIZE - E) < ARENA_MARGIN || poolUsed + sizeof(Block) > POOL_SIZE) flushAll();
  b = (Block *)(pool + poolUsed); poolUsed += (sizeof(Block) + 15) & ~(size_t)15;
  memset(b, 0, sizeof(*b));
  b->pc = pc; b->lo = lo; b->n = (u16)n; b->cpu = (u8)cpu; b->zone = (u8)zone; b->nc = nc;
  memcpy(b->ops, ops, sizeof(u16) * (size_t)n);

  E = (u8 *)(((uintptr_t)E + 15) & ~(uintptr_t)15);
  b->mm = (u32 *)E; *b->mm = 0; E += 16;
  b->code = E;
  hdr = be_header(b->mm);
  nfix = 0;
  tr.b = b; tr.nc = nc;
  /* read-only loop on the first instruction: translated instructions that write nothing,
     closed by a BT or BF back to it (the count-down DT ; BF has its own shortcut) */
  tr.waitLoop = -1; tr.waitExit = 1;
  if (!nc && (ops[0] & 0xF0FF) != 0x4010) {
    int e;
    for (e = 1; e < n && e <= 12; e++) {
      if (kinds[e] == K_BT || kinds[e] == K_BF) {
        const u32 dest = pc + 2u * (u32)e + 4 + ((u32)(s32)(s8)ops[e] << 1);
        u16 o1, o2;
        if (dest == pc) tr.waitLoop = e;
        /* boucle fermée hors du bloc : le branchement mène à « BRA début ; NOP » (esclave d'Astal,
           0x060B7B40 : MOV.L @R13,R2 ; MOV.L @R2,R0 ; TST R0,R0 ; BT 7B7A, et en 7B7A BRA 7B40 ;
           NOP). Le retour passe par ce second bloc, dont le coût entre dans la période mesurée
           par SH2DynWait comme celui du branchement. */
        else if (peek(dest, &o1) && peek(dest + 2, &o2) && (o1 & 0xF000) == 0xA000 && o2 == 0x0009
                 && dest + 4 + ((u32)((s32)((o1 & 0xFFF) << 20) >> 19)) == pc) { tr.waitLoop = e; tr.waitExit = dest; }
        break;
      }
      if (kinds[e] != K_BODY) break;
    }
    if (tr.waitLoop >= 0) {
      u8 *save = E;
      int cy, dn, readsMem = 0;
      for (i = 0; i < tr.waitLoop; i++) {
        if (kinds[i] != K_BODY) { readsMem = 0; break; }
        E = scratch; tr.delay = 0; tr.pc = pc + 2u * (u32)i; tr.didWrite = 0; tr.hadCall = 0;
        body(ops[i], &cy, &dn);
        if (tr.didWrite || dn) { readsMem = 0; break; }
        if (tr.hadCall) readsMem = 1;
      }
      E = save;
      if (!readsMem) tr.waitLoop = -1;   /* writes, or registers only: not a wait on memory */
    }
  }
  /* instructions atteintes par un saut : début du bloc, cibles des branchements internes */
  memset(isTarget, 0, sizeof(isTarget));
  isTarget[0] = 1;
  for (i = 0; i < n; i++) {
    u32 dest = 0;
    int k = kinds[i];
    if (k == K_BT || k == K_BF || k == K_BTS || k == K_BFS) dest = pc + 2u * (u32)i + 4 + ((u32)(s32)(s8)ops[i] << 1);
    else if (k == K_BRA || k == K_BSR) { u32 d = ops[i] & 0xFFF; if (d & 0x800) d |= 0xFFFFF000u; dest = pc + 2u * (u32)i + 4 + (d << 1); }
    else continue;
    if (dest >= pc && ((dest - pc) >> 1) < (u32)n && !(dest & 1)) isTarget[(dest - pc) >> 1] = 1;
  }
  for (i = 0; i < n; i++) {
    b->off[i] = (u32)(E - b->code);
    tr.i = i; tr.pc = pc + 2u * (u32)i;
    if (g_exact_mode) be_st_cyc(OFF_UNITSTART);   /* mode exact : début de l'instruction (aheadHook, yabause.c) */
    if (nc || ((tr.pc & 2) == 0) || isTarget[i]) emitFetch(tr.pc);
    else be_sti(OFF_FETCHNEXT, tr.pc + 2);   /* ce que ferait SH2CacheFetch : aucun accès, fetchNext suit */
    if (!nc && (ops[i] & 0xF0FF) == 0x4010 && i + 1 < n && kinds[i + 1] == K_BF && (ops[i + 1] & 0xFF) == 0xFD)
      emitCountdown(OFF_R((ops[i] >> 8) & 15));
    translate(ops[i], kinds[i]);
  }
  /* out of line: exits */
  hdrFail = E; be_stub_leave(pc, 0);
  be_bind(hdr, hdrFail);
  tail = E; be_stub_tail(b);
  for (i = 0; i < nfix; i++) {
    const Fixup *f = &fix[i];
    int j;
    switch (f->kind) {
      case FX_DYN: be_bind(f->at, dynExit); break;
      case FX_INTRA: be_bind(f->at, b->code + b->off[f->arg]); break;
      case FX_LINK: be_bind(f->at, E); be_stub_link(f->arg, f->at); break;
      default: /* FX_RESUME, FX_LEAVE: one stub per distinct exit */
        for (j = 0; j < i; j++)
          if (fix[j].kind == f->kind && fix[j].arg == f->arg && fix[j].dni == f->dni) break;
        if (j < i) { be_bind(f->at, fixTarget[j]); fixTarget[i] = fixTarget[j]; break; }
        fixTarget[i] = E;
        be_bind(f->at, E);
        if (f->kind == FX_RESUME) be_stub_resume(pc + 2u * f->arg, f->arg, f->dni, tail);
        else be_stub_leave(f->arg, f->dni);
        break;
    }
  }
  be_flush_icache(b->code, E);

  /* registration */
  {
    Dyn *d = dyn[cpu];
    const u32 h = hashPC(pc);
    b->hnext = d->hash[h]; d->hash[h] = b;
    b->page[0] = lo >> SH2DYN_PAGE_SHIFT; b->page[1] = (lo + (u32)n - 1) >> SH2DYN_PAGE_SHIFT;
    b->pnext[0] = pageHead[cpu][zone][b->page[0]]; pageHead[cpu][zone][b->page[0]] = b;
    sh2dynPageUse[cpu][zone][b->page[0]]++;
    if (b->page[1] != b->page[0]) {
      b->pnext[1] = pageHead[cpu][zone][b->page[1]]; pageHead[cpu][zone][b->page[1]] = b;
      sh2dynPageUse[cpu][zone][b->page[1]]++;
    }
  }
  SH2DynStat.compiled++;
  return b;
}

/* ------------------------------------------------------------- execution ------ */

static FASTCALL void dynExecInner(SH2_struct *context, u32 cycles);
FASTCALL void SH2MimasDynarecExec(SH2_struct *context, u32 cycles) {
#ifdef SH2DYN_PROFILE
  static int nul = -1;
  if (nul < 0) nul = getenv("MIMAS_SH2DYN_NUL") != NULL;
  profExecCalls++;
  if (nul) { context->cycles += cycles; return; } /* mesure du coût hors SH-2 : rien n'est exécuté */
#endif
  PROF_T0();
  /* mode exact (yabause.c) : MIMAS_SCHED_INTERP=1 garde l'interpréteur ; sinon le recompilateur, qui
     s'arrête comme lui sur g_exact_break (SH2ExactBreak lève exitFlag) */
  { static int interp = -1; if (interp < 0) interp = getenv("MIMAS_SCHED_INTERP") != NULL;
    if (g_exact_mode && interp) { SH2MimasInterpreterExec(context, cycles); PROF_ADD(profExec); return; } }
  dynExecInner(context, cycles);
  PROF_ADD(profExec);
}
static FASTCALL void dynExecInner(SH2_struct *context, u32 cycles) {
  Dyn *d = dyn[context->isslave];
  if (arena == NULL) { SH2MimasInterpreterExec(context, cycles); return; } /* no executable memory */
  static int noNc = -1;   /* MIMAS_SH2DYN_NONC=1 : code lu sur le bus laissé à l'interpréteur (pour mesurer et comparer) */
  if (noNc < 0) noNc = getenv("MIMAS_SH2DYN_NONC") != NULL;
  d->spanId++;
  context->target_cycles = context->cycles + cycles;
  if (context->intPriority != 0) SH2HandleInterrupts(context); /* it does nothing otherwise */
  while ((context->cycles < context->target_cycles) || (context->doNotInterrupt != 0)) {
    /* interruption devenue présente pendant la tranche (voir SH2_INTERRUPTION_EN_COURS, sh2int.c) :
       le code natif est sorti après l'instruction (SH2EvaluateInterrupt lève exitFlag). Le PC change :
       pas de reprise dans le bloc quitté, et surtout pas de lien de ce bloc vers le gestionnaire. */
    if (UNLIKELY(context->intPriority != 0) && !context->doNotInterrupt) {
      SH2HandleInterrupts(context);
      d->resBlk = NULL; d->link = NULL; d->fromNative = 0; d->seqPC = 0xFFFFFFFFu;
    }
    const u32 pc = context->regs.PC;
    u8 *entry = NULL;
    u32 id;
    context->doNotInterrupt = 0;
    if (UNLIKELY(context->aeVec != 0)) { SH2AddressErrorTake(context); continue; }   // erreur d'adresse en attente (le code natif est sorti après l'instruction fautive)
    /* Cache éteint (ou PC hors de la zone cachée), chaque instruction coûte sa lecture sur le bus
       (SH2FetchCost). Des blocs à part (nc) la comptent avant chaque instruction, comme
       l'interpréteur, et passent par les fonctions de mémoire pour toutes les données ; un bloc nc
       n'est lié qu'à des blocs nc. Cache allumé, le code natif lit ses instructions par le cache
       (emitFetch). Le code natif sort dès que l'état du cache change (SH2CacheStateHook). Les blocs
       ne sont compilés que dans des zones de même coût de lecture (BIOS, RAM basse, RAM haute).
       Mode exact : ces instructions restent à l'interpréteur (avance privée d'un processeur). */
    const u8 nc = (!context->cacheCE || (pc >> 29) != 0) && sh2FetchQ[(pc >> 16) & 0xFFF] != 0;
    if (nc && (g_exact_mode || noNc)) {
      d->resBlk = NULL;
      d->link = NULL;
      d->fromNative = 0;
      d->seqPC = pc + 2;
      SH2DynStat.interpreted++;
      context->unitStart = context->cycles;
      SH2InstrFetch(context, pc);
      id = cacheId[(pc >> 20) & 0xFFF];
      cacheCode[context->isslave][id][(pc >> 1) & cacheMask[id]](context);
      if (context->blockingMask & A_BUS_ACCESS) { SH2MimasInterpreterExecSaveRest(context); break; }   // un DMA du SCU vient de démarrer
      if (g_exact_break && g_exact_mode && !context->doNotInterrupt) break;   // mode exact : fin de fenêtre
      continue;
    }
    if (d->resBlk != NULL) {
      /* resume inside the block left at the end of the previous slice */
      Block *b = d->resBlk;
      d->resBlk = NULL;
      if ((*b->mm == 0) && (b->nc == nc) && (pc == b->pc + 2u * d->resIdx)) entry = b->code + b->off[d->resIdx];
    }
    if ((entry == NULL) && (d->fromNative || (pc != d->seqPC))) {
      Block *b = lookup(d, pc, nc);
      SH2DynStat.lookups++;
      if (b == NULL) {
        const u32 h = hashPC(pc);
        if (SH2DynForce || (++d->heat[h] >= SH2DynThreshold)) {
          d->heat[h] = 0;
          b = compileBlock(context, pc, nc); /* may flush everything, d->link included */
        }
      }
      if (b != NULL) {
        if (d->link != NULL && d->runNc == nc) { be_patch_link(d->link, b->code); SH2DynStat.links++; }
        if (*b->mm == 0) entry = b->code + b->off[0];
      }
    }
    d->link = NULL;
    if (entry != NULL) {
      d->exitFlag = 0;
      d->fromNative = 1;
      d->runNc = nc;
      SH2DynStat.enters++;
      { PROF_T0(); dynEnter(context, d, entry); PROF_ADD(profNative); }
      if (context->blockingMask & A_BUS_ACCESS) { d->resBlk = NULL; SH2MimasInterpreterExecSaveRest(context); break; }   // un DMA du SCU vient de démarrer
      if (g_exact_break && g_exact_mode && !context->doNotInterrupt) break;   // mode exact : fin de fenêtre
      continue;
    }
    d->fromNative = 0;
    d->seqPC = pc + 2;
    SH2DynStat.interpreted++;
    context->unitStart = context->cycles;
    SH2InstrFetch(context, pc);   /* comme la boucle de l'interpréteur */
    id = cacheId[(pc >> 20) & 0xFFF];
    cacheCode[context->isslave][id][(pc >> 1) & cacheMask[id]](context);
    if (context->blockingMask & A_BUS_ACCESS) { SH2MimasInterpreterExecSaveRest(context); break; }   // un DMA du SCU vient de démarrer
    if (g_exact_break && g_exact_mode && !context->doNotInterrupt) break;   // mode exact : fin de fenêtre
  }
  d->link = NULL;
  context->target_cycles = 0;
}

static void printStats(void) {
#ifdef SH2DYN_PROFILE
  fprintf(stderr, "SH2 dynarec profil (Gcycles TSC): Exec %.2f, dont natif %.2f, dont appels mémoire %.2f (%llu appels), %llu appels à Exec\n", profExec / 1e9, profNative / 1e9, profMem / 1e9, (unsigned long long)profMemCalls, (unsigned long long)profExecCalls);
#endif
  fprintf(stderr, "SH2 dynarec: %llu blocs compilés, %llu tués, %llu purges, %llu entrées en code natif, %llu instructions interprétées, %llu recherches, %llu liens, %llu changements de table, %llu tours de boucle d'attente sautés\n",
          (unsigned long long)SH2DynStat.compiled, (unsigned long long)SH2DynStat.killed, (unsigned long long)SH2DynStat.flushes,
          (unsigned long long)SH2DynStat.enters, (unsigned long long)SH2DynStat.interpreted, (unsigned long long)SH2DynStat.lookups,
          (unsigned long long)SH2DynStat.links, (unsigned long long)SH2DynStat.mismatchEvents, (unsigned long long)SH2DynStat.waitTurns);
}

extern void (*SH2CacheStateHook)(SH2_struct *context);
static void dynCacheState(SH2_struct *context) { if (dyn[context->isslave]) dyn[context->isslave]->exitFlag = 1; }

int SH2MimasDynarecInit(void) {
  static const int zones[3] = { 0, 1, 6 };
  int c, z;
  const char *e;
  if (SH2MimasInterpreterInit() != 0) return -1;
  SH2CacheStateHook = dynCacheState;
  if ((e = getenv("MIMAS_SH2DYN_THRESHOLD")) != NULL) SH2DynThreshold = atoi(e);
  if (SH2DynThreshold < 1) SH2DynThreshold = 1;
  if (SH2DynThreshold > 255) SH2DynThreshold = 255;
  if (arena == NULL) {
    arena = mmap(NULL, ARENA_SIZE, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (arena == MAP_FAILED) {
      /* the system refuses writable and executable memory: the core runs as the interpreter */
      arena = NULL;
      fprintf(stderr, "SH2 dynarec: pas de mémoire exécutable, interpréteur utilisé\n");
      return 0;
    }
    pool = malloc(POOL_SIZE);
    E = arena;
    be_gen_trampolines();
    be_flush_icache(arena, E);
    arenaStart = E;
    for (c = 0; c < 2; c++) {
      dyn[c] = calloc(1, sizeof(Dyn));
      for (z = 0; z < 3; z++) {
        const size_t pages = ((size_t)cacheSize[zones[z]] >> SH2DYN_PAGE_SHIFT) + 1;
        pageHead[c][zones[z]] = calloc(pages, sizeof(Block *));
        sh2dynPageUse[c][zones[z]] = calloc(pages, sizeof(u16));
      }
    }
    if (getenv("MIMAS_SH2DYN_STATS") != NULL && !statsAtExit) { statsAtExit = 1; atexit(printStats); }
  }
  SH2DynMemRefresh();
  flushAll();
  dyn[0]->fromNative = dyn[1]->fromNative = 0;
  dyn[0]->seqPC = dyn[1]->seqPC = 1;
  return 0;
}

void SH2MimasDynarecDeInit(void) {
  int c, z;
  SH2MimasInterpreterDeInit();
  if (arena == NULL) return;
  for (c = 0; c < 2; c++) {
    for (z = 0; z < 9; z++) {
      free(pageHead[c][z]); pageHead[c][z] = NULL;
      free(sh2dynPageUse[c][z]); sh2dynPageUse[c][z] = NULL;
    }
    free(dyn[c]); dyn[c] = NULL;
  }
  munmap(arena, ARENA_SIZE); arena = NULL;
  free(pool); pool = NULL;
}

#else /* no code generator for this host: the dynarec core is the interpreter */

extern void FASTCALL SH2MimasInterpreterExec(SH2_struct *context, u32 cycles);
void SH2DynCacheWrite(int cpu, int zone, u32 idx, opcode_func old, opcode_func nw) { (void)cpu; (void)zone; (void)idx; (void)old; (void)nw; }
FASTCALL void SH2MimasDynarecExec(SH2_struct *context, u32 cycles) { SH2MimasInterpreterExec(context, cycles); }

int SH2MimasDynarecInit(void) { return SH2MimasInterpreterInit(); }
void SH2MimasDynarecDeInit(void) { SH2MimasInterpreterDeInit(); }

#endif
