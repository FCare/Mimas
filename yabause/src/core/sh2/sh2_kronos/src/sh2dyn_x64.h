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

/* SH-2 dynarec: x86-64 code emitter (System V ABI). Included by sh2dyn.c only.

   Registers: rbx = SH2_struct, r13 = Dyn (per processor dynarec state), r12d = cycles,
   r14d = SR (stored back to the context before every call into C and at the exit),
   r15 = &SH2DynMem.
   Temporaries: T0 = eax (function result), T1 = esi (2nd argument), T2 = edx (3rd argument),
   T3 = ecx. A call destroys the four temporaries. */

static const u8 x64r[4] = { 0 /*eax*/, 6 /*esi*/, 2 /*edx*/, 1 /*ecx*/ };

#define EB(b) (*E++ = (u8)(b))
static INLINE void EW(u32 v) { u16 w = (u16)v; memcpy(E, &w, 2); E += 2; }
static INLINE void ED(u32 v) { memcpy(E, &v, 4); E += 4; }
static INLINE void EQW(u64 v) { memcpy(E, &v, 8); E += 8; }
/* ModRM for [rbx + disp32] */
static INLINE void x64_ctx(int reg, u32 off) { EB(0x80 | ((reg & 7) << 3) | 3); ED(off); }
static INLINE void x64_rr(int reg, int rm) { EB(0xC0 | ((reg & 7) << 3) | (rm & 7)); }

static void be_ld(int t, u32 off) { EB(0x8B); x64_ctx(x64r[t], off); }
static void be_st(u32 off, int t) { EB(0x89); x64_ctx(x64r[t], off); }
static void be_sti(u32 off, u32 imm) { EB(0xC7); x64_ctx(0, off); ED(imm); }
static void be_st16i(u32 off, u32 imm) { EB(0x66); EB(0xC7); x64_ctx(0, off); EW(imm); }
static void be_st8i(u32 off, u32 imm) { EB(0xC6); x64_ctx(0, off); EB(imm); }
static void be_inc16(u32 off) { EB(0x66); EB(0xFF); x64_ctx(0, off); }
static void be_movi(int t, u32 imm) { EB(0xB8 + x64r[t]); ED(imm); }
static void be_mov(int d, int s) { if (d != s) { EB(0x89); x64_rr(x64r[s], x64r[d]); } }
static void be_add(int d, int s) { EB(0x01); x64_rr(x64r[s], x64r[d]); }
static void be_sub(int d, int s) { EB(0x29); x64_rr(x64r[s], x64r[d]); }
static void be_and(int d, int s) { EB(0x21); x64_rr(x64r[s], x64r[d]); }
static void be_or(int d, int s) { EB(0x09); x64_rr(x64r[s], x64r[d]); }
static void be_xor(int d, int s) { EB(0x31); x64_rr(x64r[s], x64r[d]); }
/* operations on a field of the context: t = t op [off], [off] = [off] op t, [off] = [off] op imm */
enum { OP_ADD, OP_OR, OP_AND, OP_SUB, OP_XOR };
static const u8 x64op[5] = { 0x00, 0x08, 0x20, 0x28, 0x30 };
static const u8 x64ext[5] = { 0, 1, 4, 5, 6 };
static void be_ldop(int op, int t, u32 off) { EB(x64op[op] + 3); x64_ctx(x64r[t], off); }
static void be_stop(int op, u32 off, int t) { EB(x64op[op] + 1); x64_ctx(x64r[t], off); }
static void be_stopi(int op, u32 off, u32 imm) {
  if ((s32)imm >= -128 && (s32)imm <= 127) { EB(0x83); x64_ctx(x64ext[op], off); EB(imm); }
  else { EB(0x81); x64_ctx(x64ext[op], off); ED(imm); }
}
static void x64_alui(int ext, int t, u32 imm) { EB(0x81); x64_rr(ext, x64r[t]); ED(imm); }
static void be_addi(int t, u32 imm) { if (imm) x64_alui(0, t, imm); }
static void be_ori(int t, u32 imm) { x64_alui(1, t, imm); }
static void be_andi(int t, u32 imm) { x64_alui(4, t, imm); }
static void be_xori(int t, u32 imm) { x64_alui(6, t, imm); }
static void be_neg(int t) { EB(0xF7); x64_rr(3, x64r[t]); }
static void be_not(int t) { EB(0xF7); x64_rr(2, x64r[t]); }
static void x64_shift(int ext, int t, int n) { if (n & 31) { EB(0xC1); x64_rr(ext, x64r[t]); EB(n & 31); } }
static void be_shli(int t, int n) { x64_shift(4, t, n); }
static void be_shri(int t, int n) { x64_shift(5, t, n); }
static void be_sari(int t, int n) { x64_shift(7, t, n); }
static void be_rori(int t, int n) { x64_shift(1, t, n); }
/* A byte register above ebx (sil here) needs a REX prefix. */
static void be_sext8(int d, int s) { if (x64r[s] >= 4) EB(0x40); EB(0x0F); EB(0xBE); x64_rr(x64r[d], x64r[s]); }
static void be_zext8(int d, int s) { if (x64r[s] >= 4) EB(0x40); EB(0x0F); EB(0xB6); x64_rr(x64r[d], x64r[s]); }
static void be_sext16(int d, int s) { EB(0x0F); EB(0xBF); x64_rr(x64r[d], x64r[s]); }
static void be_zext16(int d, int s) { EB(0x0F); EB(0xB7); x64_rr(x64r[d], x64r[s]); }

enum { CC_EQ, CC_NE, CC_HI, CC_HS, CC_LO, CC_GE, CC_GT };
static const u8 x64cc[7] = { 0x4, 0x5, 0x7, 0x3, 0x2, 0xD, 0xF };
static void x64_set(int d, int cc) {
  if (x64r[d] >= 4) EB(0x40);
  EB(0x0F); EB(0x90 + x64cc[cc]); x64_rr(0, x64r[d]);
  be_zext8(d, d);
}
/* d = (a cc b) ? 1 : 0 */
static void be_setcc(int d, int a, int b, int cc) { EB(0x39); x64_rr(x64r[b], x64r[a]); x64_set(d, cc); }
static void be_setcci(int d, int a, u32 imm, int cc) { x64_alui(7, a, imm); x64_set(d, cc); }
/* d = (a cc [off]) ? 1 : 0 */
static void be_setccm(int d, int a, u32 off, int cc) { EB(0x3B); x64_ctx(x64r[a], off); x64_set(d, cc); }
/* [off] -= 1; d = ([off] == 0) */
static void be_dt(u32 off, int d) { EB(0x83); x64_ctx(5, off); EB(1); x64_set(d, CC_EQ); }
/* SR lives in r14d */
static void be_sr_get(int t) { EB(0x44); EB(0x89); x64_rr(6, x64r[t]); }
static void be_sr_put(int t) { EB(0x41); EB(0x89); x64_rr(x64r[t], 6); }
static void be_sr_andi(u32 imm) { EB(0x41); EB(0x81); EB(0xE6); ED(imm); }
static void be_sr_ori(u32 imm) { EB(0x41); EB(0x81); EB(0xCE); ED(imm); }
static void be_setT(int t) { EB(0x41); EB(0x83); EB(0xE6); EB(0xFE); EB(0x41); EB(0x09); x64_rr(x64r[t], 6); }
static void be_sr_store(void) { EB(0x44); EB(0x89); x64_ctx(6, OFF_SR); }
static void be_sr_load(void) { EB(0x44); EB(0x8B); x64_ctx(6, OFF_SR); }
static void be_mul(int d, int s) { EB(0x0F); EB(0xAF); x64_rr(x64r[d], x64r[s]); }
/* 64-bit product of a and b: a = low half, b = high half. */
static void be_mul64(int a, int b, int sign) {
  const int ra = x64r[a], rb = x64r[b];
  if (sign) {
    EB(0x48); EB(0x63); x64_rr(ra, ra);
    EB(0x48); EB(0x63); x64_rr(rb, rb);
  } else {
    EB(0x89); x64_rr(ra, ra);
    EB(0x89); x64_rr(rb, rb);
  }
  EB(0x48); EB(0x0F); EB(0xAF); x64_rr(ra, rb);
  EB(0x48); EB(0x89); x64_rr(ra, rb);
  EB(0x48); EB(0xC1); x64_rr(5, rb); EB(32);
}
/* fn(ctx, T1, T2) -> T0 */
static void be_call(void *fn) {
  EB(0x48); EB(0x89); EB(0xDF);              /* mov rdi, rbx */
  EB(0x48); EB(0xB8); EQW((u64)(uintptr_t)fn); /* mov rax, fn */
  EB(0xFF); EB(0xD0);                        /* call rax */
}

/* Jumps: each returns the place to patch, bound later by be_bind. */
typedef u8 *patch_t;
static void be_bind(patch_t p, u8 *target) { s32 rel = (s32)(target - (p + 4)); memcpy(p, &rel, 4); }
static patch_t be_jz(int t) { EB(0x85); x64_rr(x64r[t], x64r[t]); EB(0x0F); EB(0x84); ED(0); return E - 4; }
static patch_t be_jnz(int t) { EB(0x85); x64_rr(x64r[t], x64r[t]); EB(0x0F); EB(0x85); ED(0); return E - 4; }
static patch_t be_jmp(void) { EB(0xE9); ED(0); return E - 4; }
static void be_jmp_to(u8 *target) { patch_t p = be_jmp(); be_bind(p, target); }

/* jump when T is clear / set */
static patch_t be_jT0(void) { EB(0x41); EB(0xF6); EB(0xC6); EB(1); EB(0x0F); EB(0x84); ED(0); return E - 4; }
static patch_t be_jT1(void) { EB(0x41); EB(0xF6); EB(0xC6); EB(1); EB(0x0F); EB(0x85); ED(0); return E - 4; }
static void be_cyc_get(int t) { EB(0x44); EB(0x89); x64_rr(4, x64r[t]); }
static void be_cyc_addr(int t) { EB(0x41); EB(0x01); x64_rr(x64r[t], 4); }
static void be_cyc_add(int n) { if (n) { EB(0x41); EB(0x83); EB(0xC4); EB(n); } }
static void be_cyc_store(void) { EB(0x44); EB(0x89); x64_ctx(4, OFF_CYC); }
static void be_cyc_load(void) { EB(0x44); EB(0x8B); x64_ctx(4, OFF_CYC); }
/* leaves when cycles >= target_cycles */
static void be_st_cyc(u32 off) { EB(0x44); EB(0x89); x64_ctx(4, off); }   /* mov [ctx + off], r12d */
static patch_t be_cyc_check(void) { EB(0x44); EB(0x3B); x64_ctx(4, OFF_TGT); EB(0x0F); EB(0x83); ED(0); return E - 4; }
/* leaves when the exit flag of the processor is set */
static patch_t be_flag_check(void) { EB(0x41); EB(0x80); EB(0x7D); EB(DYN_EXITFLAG); EB(0); EB(0x0F); EB(0x85); ED(0); return E - 4; }
/* block header: leaves when the mismatch word of the block is not zero */
static patch_t be_header(u32 *word) {
  EB(0x83); EB(0x3D); ED((u32)((u8 *)word - (E + 5))); EB(0);
  EB(0x0F); EB(0x85); ED(0); return E - 4;
}

/* Direct read of the high work RAM: address in T1. be_ram_check leaves by one of three
   jumps when the read must go through the memory function; be_ram_load reads into T0. */
static void be_ram_check(patch_t p[3]) {
  EB(0x89); EB(0xF0); EB(0xC1); EB(0xE8); EB(25);      /* mov eax, esi ; shr eax, 25 */
  EB(0x41); EB(0x3B); EB(0x07);                        /* cmp eax, [r15] (hwKey : 3 = 0x06000000-0x07FFFFFF) */
  EB(0x0F); EB(0x85); ED(0); p[0] = E - 4;
  EB(0x80); x64_ctx(7, OFF_ABUS); EB(1);               /* cmp byte [isAccessingCPUBUS], 1 */
  EB(0x0F); EB(0x85); ED(0); p[1] = E - 4;
  EB(0x80); x64_ctx(7, OFF_CACHEON); EB(0);            /* cmp byte [cacheOn], 0 */
  EB(0x0F); EB(0x85); ED(0); p[2] = E - 4;
}
/* Same for a read; an unaligned word or longword also leaves (address error, by the memory function). */
static int be_ram_rcheck(int size, patch_t p[4]) {
  be_ram_check(p);
  if (size == 1) return 3;
  EB(0xF7); EB(0xC6); ED((u32)size - 1); EB(0x0F); EB(0x85); ED(0); p[3] = E - 4;   /* test esi, size - 1 */
  return 4;
}
static void be_ram_load(int size) {
  /* coût d'un succès de cache (SH2BusHit) : busQ += 2, la retenue va aux cycles */
  EB(0x0F); EB(0xB6); x64_ctx(0, OFF_BUSQ);            /* movzx eax, byte [busQ] */
  EB(0x83); EB(0xC0); EB(2);                           /* add eax, 2 */
  EB(0x89); EB(0xC1); EB(0xC1); EB(0xE9); EB(2);       /* mov ecx, eax ; shr ecx, 2 */
  EB(0x41); EB(0x01); EB(0xCC);                        /* add r12d, ecx */
  EB(0x83); EB(0xE0); EB(3);                           /* and eax, 3 */
  EB(0x88); x64_ctx(0, OFF_BUSQ);                      /* mov [busQ], al */
  EB(0x89); EB(0xF0);                                  /* mov eax, esi */
  EB(0x25); ED(size == 4 ? 0xFFFFCu : size == 2 ? 0xFFFFEu : 0xFFFFFu);
  if (size == 1) { EB(0x83); EB(0xF0); EB(1); }        /* xor eax, 1 (bytes are swapped in a word) */
  EB(0x49); EB(0x03); EB(0x47); EB(8);                 /* add rax, [r15 + 8] (hwBase) */
  if (size == 4) { EB(0x8B); EB(0x00); EB(0xC1); EB(0xC0); EB(16); }  /* mov eax, [rax] ; rol eax, 16 */
  else if (size == 2) { EB(0x0F); EB(0xB7); EB(0x00); }
  else { EB(0x0F); EB(0xB6); EB(0x00); }
}

/* Direct write to the high work RAM: address in T1, value in T2. */
static int be_ram_wcheck(int size, patch_t p[5]) {
  int n = 3;
  be_ram_check(p);
  if (size > 1) { EB(0xF7); EB(0xC6); ED((u32)size - 1); EB(0x0F); EB(0x85); ED(0); p[n++] = E - 4; }  /* test esi, size - 1 */
  EB(0x89); EB(0xF0); EB(0xC1); EB(0xE8); EB(12); EB(0x0F); EB(0xB6); EB(0xC0);  /* mov eax, esi ; shr eax, 12 ; movzx eax, al */
  EB(0x41); EB(0x80); EB(0x7C); EB(0x07); EB((int)offsetof(SH2DynMemFast, hwCode)); EB(0);  /* cmp byte [r15 + rax + hwCode], 0 */
  EB(0x0F); EB(0x85); ED(0); p[n++] = E - 4;
  return n;
}
static void be_ram_store(int size) {
  /* écriture cache allumé (SH2BusWrite) : attend la fin de la précédente, occupe le bus 4 cycles */
  EB(0x8B); x64_ctx(0, OFF_BUSUNTIL);                  /* mov eax, [busUntil] */
  EB(0x44); EB(0x29); EB(0xE0);                        /* sub eax, r12d */
  EB(0x7E); EB(3);                                     /* jle +3 */
  EB(0x41); EB(0x01); EB(0xC4);                        /* add r12d, eax */
  EB(0x41); EB(0x8D); EB(0x44); EB(0x24); EB(4);       /* lea eax, [r12 + 4] */
  EB(0x89); x64_ctx(0, OFF_BUSUNTIL);                  /* mov [busUntil], eax */
  EB(0x89); EB(0xF0);                                  /* mov eax, esi */
  EB(0x25); ED(0xFFFFFu);
  if (size == 1) { EB(0x83); EB(0xF0); EB(1); }        /* xor eax, 1 */
  EB(0x49); EB(0x03); EB(0x47); EB(8);                 /* add rax, [r15 + 8] */
  if (size == 4) { EB(0x89); EB(0xD1); EB(0xC1); EB(0xC1); EB(16); EB(0x89); EB(0x08); }  /* mov ecx, edx ; rol ecx, 16 ; mov [rax], ecx */
  else if (size == 2) { EB(0x66); EB(0x89); EB(0x10); }
  else { EB(0x88); EB(0x10); }
}

static void be_dyn_inc(int off) { EB(0x41); EB(0xFF); EB(0x45); EB(off); }  /* inc dword [r13 + off] */

/* jump when the emulated cache is off (cacheOn == 0) */
static patch_t be_jz_cacheoff(void) { EB(0x80); x64_ctx(7, OFF_CACHEON); EB(0); EB(0x0F); EB(0x84); ED(0); return E - 4; }

/* Exit stubs. */
static void x64_dyn_sti(int off, u32 imm) { EB(0x41); EB(0xC7); EB(0x45); EB(off); ED(imm); }
static void x64_dyn_st_rax(int off) { EB(0x49); EB(0x89); EB(0x45); EB(off); }
static void be_stub_resume(u32 pc, u32 idx, int dni, u8 *blockTail) {
  if (dni) be_st8i(OFF_DNI, 1);
  be_sti(OFF_PC, pc);
  x64_dyn_sti(DYN_RESIDX, idx);
  be_jmp_to(blockTail);
}
static void be_stub_tail(void *block) {
  EB(0x48); EB(0xB8); EQW((u64)(uintptr_t)block);
  x64_dyn_st_rax(DYN_RESBLK);
  be_jmp_to(dynExit);
}
static void be_stub_leave(u32 pc, int dni) {
  if (dni) be_st8i(OFF_DNI, 1);
  be_sti(OFF_PC, pc);
  be_jmp_to(dynExit);
}
static void be_stub_link(u32 pc, patch_t slot) {
  be_sti(OFF_PC, pc);
  EB(0x48); EB(0xB8); EQW((u64)(uintptr_t)slot);
  x64_dyn_st_rax(DYN_LINK);
  be_jmp_to(dynExit);
}
static void be_patch_link(patch_t slot, u8 *target) { be_bind(slot, target); }
static void be_flush_icache(u8 *from, u8 *to) { (void)from; (void)to; }

/* void enter(SH2_struct *ctx, Dyn *d, u8 *code), then the common exit. */
static void be_gen_trampolines(void) {
  dynEnter = (void (*)(SH2_struct *, void *, u8 *))E;
  EB(0x53); EB(0x41); EB(0x54); EB(0x41); EB(0x55); /* push rbx, r12, r13 */
  EB(0x41); EB(0x56); EB(0x41); EB(0x57);           /* push r14, r15 (keeps the stack aligned) */
  EB(0x48); EB(0x89); EB(0xFB);                     /* mov rbx, rdi */
  EB(0x49); EB(0x89); EB(0xF5);                     /* mov r13, rsi */
  be_cyc_load();
  be_sr_load();
  EB(0x49); EB(0xBF); EQW((u64)(uintptr_t)&SH2DynMem); /* mov r15, &SH2DynMem */
  EB(0xFF); EB(0xE2);                               /* jmp rdx */
  dynExit = E;
  be_cyc_store();
  be_sr_store();
  EB(0x41); EB(0x5F); EB(0x41); EB(0x5E);           /* pop r15, r14 */
  EB(0x41); EB(0x5D); EB(0x41); EB(0x5C); EB(0x5B); /* pop r13, r12, rbx */
  EB(0xC3);
}
