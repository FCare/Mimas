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

/* SH-2 dynarec: ARM64 code emitter (AAPCS64: Linux, Android). Included by sh2dyn.c only.
   Same interface as sh2dyn_x64.h.

   Registers: x19 = SH2_struct, x20 = Dyn, w21 = cycles, w22 = SR, x23 = &SH2DynMem.
   Temporaries: T0 = w0 (function result), T1 = w1 (2nd argument), T2 = w2 (3rd argument),
   T3 = w3. A call destroys the four temporaries (x0 also receives the context).
   Scratch of the emitter itself: w9, w10, x16. */

#define A_CTX 19
#define A_DYN 20
#define A_CYC 21
#define A_SR 22
#define A_S0 9
#define A_S1 10
#define A_IP 16

static INLINE void EI(u32 insn) { memcpy(E, &insn, 4); E += 4; }

static void a64_movi(int r, u32 imm) {
  if ((imm & 0xFFFF0000u) == 0) EI(0x52800000u | (imm << 5) | r);                      /* movz */
  else if ((imm & 0xFFFFu) == 0) EI(0x52A00000u | ((imm >> 16) << 5) | r);             /* movz, lsl 16 */
  else if ((~imm & 0xFFFF0000u) == 0) EI(0x12800000u | ((~imm & 0xFFFF) << 5) | r);    /* movn */
  else { EI(0x52800000u | ((imm & 0xFFFF) << 5) | r); EI(0x72A00000u | ((imm >> 16) << 5) | r); }
}
static void a64_movi64(int r, u64 imm) {
  EI(0xD2800000u | ((u32)(imm & 0xFFFF) << 5) | r);
  EI(0xF2A00000u | ((u32)((imm >> 16) & 0xFFFF) << 5) | r);
  EI(0xF2C00000u | ((u32)((imm >> 32) & 0xFFFF) << 5) | r);
  EI(0xF2E00000u | ((u32)((imm >> 48) & 0xFFFF) << 5) | r);
}
/* Load or store of a field: base op is the "unsigned offset" form, lg = log2 of the size.
   Far fields (beyond the scaled 12-bit offset) go through x16. */
static void a64_mem(u32 op, int lg, int rt, int base, u32 off) {
  if (((off & ((1u << lg) - 1)) == 0) && ((off >> lg) < 4096)) { EI(op | ((off >> lg) << 10) | (base << 5) | rt); return; }
  a64_movi(A_IP, off);
  EI(0x8B000000u | (A_IP << 16) | (base << 5) | A_IP);  /* add x16, base, x16 */
  EI(op | (A_IP << 5) | rt);
}
#define A_LDR 0xB9400000u
#define A_STR 0xB9000000u
#define A_LDRB 0x39400000u
#define A_STRB 0x39000000u
#define A_LDRH 0x79400000u
#define A_STRH 0x79000000u
#define A_STRX 0xF9000000u

static void a64_rrr(u32 op, int d, int n, int m) { EI(op | (m << 16) | (n << 5) | d); }
#define A_ADD 0x0B000000u
#define A_SUB 0x4B000000u
#define A_AND 0x0A000000u
#define A_ORR 0x2A000000u
#define A_EOR 0x4A000000u
static void a64_cmp(int n, int m) { EI(0x6B00001Fu | (m << 16) | (n << 5)); }
static void a64_addi(int d, int n, u32 imm) { /* d = n + imm */
  if (imm < 4096) EI(0x11000000u | (imm << 10) | (n << 5) | d);
  else if ((0u - imm) < 4096) EI(0x51000000u | ((0u - imm) << 10) | (n << 5) | d);
  else { a64_movi(A_S1, imm); a64_rrr(A_ADD, d, n, A_S1); }
}

static void be_ld(int t, u32 off) { a64_mem(A_LDR, 2, t, A_CTX, off); }
static void be_st(u32 off, int t) { a64_mem(A_STR, 2, t, A_CTX, off); }
static void be_sti(u32 off, u32 imm) { a64_movi(A_S0, imm); a64_mem(A_STR, 2, A_S0, A_CTX, off); }
static void be_st16i(u32 off, u32 imm) { a64_movi(A_S0, imm & 0xFFFF); a64_mem(A_STRH, 1, A_S0, A_CTX, off); }
static void be_st8i(u32 off, u32 imm) { a64_movi(A_S0, imm & 0xFF); a64_mem(A_STRB, 0, A_S0, A_CTX, off); }
static void be_inc16(u32 off) {
  a64_mem(A_LDRH, 1, A_S0, A_CTX, off); a64_addi(A_S0, A_S0, 1); a64_mem(A_STRH, 1, A_S0, A_CTX, off);
}
static void be_movi(int t, u32 imm) { a64_movi(t, imm); }
static void be_mov(int d, int s) { if (d != s) EI(0x2A0003E0u | (s << 16) | d); }
static void be_add(int d, int s) { a64_rrr(A_ADD, d, d, s); }
static void be_sub(int d, int s) { a64_rrr(A_SUB, d, d, s); }
static void be_and(int d, int s) { a64_rrr(A_AND, d, d, s); }
static void be_or(int d, int s) { a64_rrr(A_ORR, d, d, s); }
static void be_xor(int d, int s) { a64_rrr(A_EOR, d, d, s); }

enum { OP_ADD, OP_OR, OP_AND, OP_SUB, OP_XOR };
static const u32 a64op[5] = { A_ADD, A_ORR, A_AND, A_SUB, A_EOR };
static void be_ldop(int op, int t, u32 off) { a64_mem(A_LDR, 2, A_S0, A_CTX, off); a64_rrr(a64op[op], t, t, A_S0); }
static void be_stop(int op, u32 off, int t) {
  a64_mem(A_LDR, 2, A_S0, A_CTX, off); a64_rrr(a64op[op], A_S0, A_S0, t); a64_mem(A_STR, 2, A_S0, A_CTX, off);
}
static void be_stopi(int op, u32 off, u32 imm) {
  a64_mem(A_LDR, 2, A_S0, A_CTX, off);
  if (op == OP_ADD) a64_addi(A_S0, A_S0, imm);
  else if (op == OP_SUB) a64_addi(A_S0, A_S0, 0u - imm);
  else { a64_movi(A_S1, imm); a64_rrr(a64op[op], A_S0, A_S0, A_S1); }
  a64_mem(A_STR, 2, A_S0, A_CTX, off);
}
static void be_addi(int t, u32 imm) { if (imm) a64_addi(t, t, imm); }
static void be_ori(int t, u32 imm) { a64_movi(A_S1, imm); a64_rrr(A_ORR, t, t, A_S1); }
static void be_andi(int t, u32 imm) { a64_movi(A_S1, imm); a64_rrr(A_AND, t, t, A_S1); }
static void be_xori(int t, u32 imm) { a64_movi(A_S1, imm); a64_rrr(A_EOR, t, t, A_S1); }
static void be_neg(int t) { EI(0x4B0003E0u | (t << 16) | t); }
static void be_not(int t) { EI(0x2A2003E0u | (t << 16) | t); }
static void be_shli(int t, int n) { n &= 31; if (n) EI(0x53000000u | (((32 - n) & 31) << 16) | ((31 - n) << 10) | (t << 5) | t); }
static void be_shri(int t, int n) { n &= 31; if (n) EI(0x53000000u | (n << 16) | (31 << 10) | (t << 5) | t); }
static void be_sari(int t, int n) { n &= 31; if (n) EI(0x13000000u | (n << 16) | (31 << 10) | (t << 5) | t); }
static void be_rori(int t, int n) { n &= 31; if (n) EI(0x13800000u | (t << 16) | (n << 10) | (t << 5) | t); }
static void be_sext8(int d, int s) { EI(0x13001C00u | (s << 5) | d); }
static void be_zext8(int d, int s) { EI(0x53001C00u | (s << 5) | d); }
static void be_sext16(int d, int s) { EI(0x13003C00u | (s << 5) | d); }
static void be_zext16(int d, int s) { EI(0x53003C00u | (s << 5) | d); }

enum { CC_EQ, CC_NE, CC_HI, CC_HS, CC_LO, CC_GE, CC_GT };
static const u8 a64cc[7] = { 0x0, 0x1, 0x8, 0x2, 0x3, 0xA, 0xC };
static void a64_cset(int d, int cc) { EI(0x1A9F07E0u | ((u32)(a64cc[cc] ^ 1) << 12) | d); }
static void be_setcc(int d, int a, int b, int cc) { a64_cmp(a, b); a64_cset(d, cc); }
static void be_setcci(int d, int a, u32 imm, int cc) {
  if (imm < 4096) EI(0x7100001Fu | (imm << 10) | (a << 5));
  else { a64_movi(A_S1, imm); a64_cmp(a, A_S1); }
  a64_cset(d, cc);
}
static void be_setccm(int d, int a, u32 off, int cc) { a64_mem(A_LDR, 2, A_S0, A_CTX, off); a64_cmp(a, A_S0); a64_cset(d, cc); }
static void be_dt(u32 off, int d) {
  a64_mem(A_LDR, 2, A_S0, A_CTX, off);
  EI(0x71000400u | (A_S0 << 5) | A_S0);            /* subs w9, w9, #1 */
  a64_mem(A_STR, 2, A_S0, A_CTX, off);             /* (keeps the flags; a far field would not, none here) */
  a64_cset(d, CC_EQ);
}
static void be_sr_get(int t) { EI(0x2A0003E0u | (A_SR << 16) | t); }
static void be_sr_put(int t) { EI(0x2A0003E0u | (t << 16) | A_SR); }
static void be_sr_andi(u32 imm) { a64_movi(A_S1, imm); a64_rrr(A_AND, A_SR, A_SR, A_S1); }
static void be_sr_ori(u32 imm) { a64_movi(A_S1, imm); a64_rrr(A_ORR, A_SR, A_SR, A_S1); }
static void be_setT(int t) { EI(0x33000000u | (t << 5) | A_SR); }  /* bfi w22, wt, #0, #1 */
static void be_sr_store(void) { a64_mem(A_STR, 2, A_SR, A_CTX, OFF_SR); }
static void be_sr_load(void) { a64_mem(A_LDR, 2, A_SR, A_CTX, OFF_SR); }
static void be_mul(int d, int s) { EI(0x1B007C00u | (s << 16) | (d << 5) | d); }
static void be_mul64(int a, int b, int sign) {
  EI((sign ? 0x9B207C00u : 0x9BA07C00u) | (b << 16) | (a << 5) | a);  /* smull/umull xa, wa, wb */
  EI(0xD360FC00u | (a << 5) | b);                                       /* lsr xb, xa, #32 */
}
static void be_call(void *fn) {
  EI(0xAA0003E0u | (A_CTX << 16));  /* mov x0, x19 */
  a64_movi64(A_IP, (u64)(uintptr_t)fn);
  EI(0xD63F0200u);                  /* blr x16 */
}

/* Jumps: the place to patch is the instruction itself; its kind gives the field to fill. */
typedef u8 *patch_t;
static void be_bind(patch_t p, u8 *target) {
  u32 insn;
  const s32 d = (s32)((target - p) >> 2);
  memcpy(&insn, p, 4);
  if ((insn & 0x7C000000u) == 0x14000000u) insn = (insn & 0xFC000000u) | ((u32)d & 0x03FFFFFFu);        /* b */
  else if ((insn & 0x7E000000u) == 0x36000000u) insn = (insn & 0xFFF8001Fu) | (((u32)d & 0x3FFF) << 5);  /* tbz, tbnz */
  else insn = (insn & 0xFF00001Fu) | (((u32)d & 0x7FFFF) << 5);                                          /* b.cond, cbz, cbnz, ldr literal */
  memcpy(p, &insn, 4);
}
static patch_t be_jz(int t) { EI(0x34000000u | t); return E - 4; }
static patch_t be_jnz(int t) { EI(0x35000000u | t); return E - 4; }
static patch_t be_jmp(void) { EI(0x14000000u); return E - 4; }
static void be_jmp_to(u8 *target) { patch_t p = be_jmp(); be_bind(p, target); }
static patch_t be_jT0(void) { EI(0x36000000u | A_SR); return E - 4; }  /* tbz w22, #0 */
static patch_t be_jT1(void) { EI(0x37000000u | A_SR); return E - 4; }  /* tbnz w22, #0 */
static void be_cyc_get(int t) { EI(0x2A0003E0u | (A_CYC << 16) | t); }
static void be_cyc_addr(int t) { a64_rrr(A_ADD, A_CYC, A_CYC, t); }
static void be_cyc_add(int n) { if (n) a64_addi(A_CYC, A_CYC, (u32)n); }
static void be_cyc_store(void) { a64_mem(A_STR, 2, A_CYC, A_CTX, OFF_CYC); }
static void be_cyc_load(void) { a64_mem(A_LDR, 2, A_CYC, A_CTX, OFF_CYC); }
static void be_st_cyc(u32 off) { a64_mem(A_STR, 2, A_CYC, A_CTX, off); }
static patch_t be_cyc_check(void) {
  a64_mem(A_LDR, 2, A_S0, A_CTX, OFF_TGT); a64_cmp(A_CYC, A_S0);
  EI(0x54000002u); return E - 4;                   /* b.hs */
}
static patch_t be_flag_check(void) {
  a64_mem(A_LDRB, 0, A_S0, A_DYN, DYN_EXITFLAG);
  EI(0x35000000u | A_S0); return E - 4;            /* cbnz w9 */
}
static patch_t be_header(u32 *word) {
  patch_t p = E;
  EI(0x18000000u | A_S0);                          /* ldr w9, word */
  be_bind(p, (u8 *)word);
  EI(0x35000000u | A_S0); return E - 4;            /* cbnz w9 */
}

/* Direct read of the high work RAM: address in T1 (see sh2dyn_x64.h). */
static void be_ram_check(patch_t p[3]) {
  EI(0x53000000u | (25 << 16) | (31 << 10) | (1 << 5) | A_S0);   /* lsr w9, w1, #25 */
  EI(0xB9400000u | (23 << 5) | A_S1);                              /* ldr w10, [x23] (hwKey) */
  a64_cmp(A_S0, A_S1);
  EI(0x54000001u); p[0] = E - 4;                                   /* b.ne */
  a64_mem(A_LDRB, 0, A_S0, A_CTX, OFF_ABUS);
  EI(0x7100001Fu | (1 << 10) | (A_S0 << 5));                       /* cmp w9, #1 */
  EI(0x54000001u); p[1] = E - 4;
  a64_mem(A_LDRB, 0, A_S0, A_CTX, OFF_CACHEON);
  EI(0x35000000u | A_S0); p[2] = E - 4;                            /* cbnz w9 */
}
/* Same for a read; an unaligned word or longword also leaves (address error, by the memory function). */
static int be_ram_rcheck(int size, patch_t p[4]) {
  be_ram_check(p);
  if (size == 1) return 3;
  a64_movi(A_S1, (u32)size - 1); a64_rrr(A_AND, A_S0, 1, A_S1);
  EI(0x35000000u | A_S0); p[3] = E - 4;                            /* cbnz w9 */
  return 4;
}
static void be_ram_load(int size) {
  /* coût d'un succès de cache (SH2BusHit) */
  a64_mem(A_LDRB, 0, A_S0, A_CTX, OFF_BUSQ);
  a64_addi(A_S0, A_S0, 2);
  EI(0x0B400000u | (A_S0 << 16) | (2 << 10) | (A_CYC << 5) | A_CYC);   /* add w21, w21, w9, lsr #2 */
  a64_movi(A_S1, 3); a64_rrr(A_AND, A_S0, A_S0, A_S1);
  a64_mem(A_STRB, 0, A_S0, A_CTX, OFF_BUSQ);
  a64_movi(A_S1, size == 4 ? 0xFFFFCu : size == 2 ? 0xFFFFEu : 0xFFFFFu);
  a64_rrr(A_AND, A_S0, 1, A_S1);
  if (size == 1) { a64_movi(A_S1, 1); a64_rrr(A_EOR, A_S0, A_S0, A_S1); }   /* bytes are swapped in a word */
  EI(0xF9400000u | (1 << 10) | (23 << 5) | A_S1);                  /* ldr x10, [x23, #8] (hwBase) */
  if (size == 4) { EI(0xB8606800u | (A_S0 << 16) | (A_S1 << 5)); be_rori(0, 16); }   /* ldr w0, [x10, x9] ; ror w0, w0, #16 */
  else if (size == 2) EI(0x78606800u | (A_S0 << 16) | (A_S1 << 5));
  else EI(0x38606800u | (A_S0 << 16) | (A_S1 << 5));
}

/* Direct write to the high work RAM: address in T1, value in T2. */
static int be_ram_wcheck(int size, patch_t p[5]) {
  int n = 3;
  be_ram_check(p);
  if (size > 1) {
    a64_movi(A_S1, (u32)size - 1); a64_rrr(A_AND, A_S0, 1, A_S1);
    EI(0x35000000u | A_S0); p[n++] = E - 4;                        /* cbnz w9 */
  }
  EI(0x53000000u | (12 << 16) | (19 << 10) | (1 << 5) | A_S0);     /* ubfx w9, w1, #12, #8 */
  EI(0x8B000000u | (A_S0 << 16) | (23 << 5) | A_S1);               /* add x10, x23, x9 */
  EI(0x39400000u | ((u32)offsetof(SH2DynMemFast, hwCode) << 10) | (A_S1 << 5) | A_S1);  /* ldrb w10, [x10, #hwCode] */
  EI(0x35000000u | A_S1); p[n++] = E - 4;                          /* cbnz w10 */
  return n;
}
static void be_ram_store(int size) {
  /* écriture cache allumé (SH2BusWrite) */
  a64_mem(A_LDR, 2, A_S0, A_CTX, OFF_BUSUNTIL);
  EI(0x6B000000u | (A_CYC << 16) | (A_S0 << 5) | A_S0);            /* subs w9, w9, w21 */
  EI(0x54000000u | (2 << 5) | 0xD);                                /* b.le +2 */
  a64_rrr(A_ADD, A_CYC, A_CYC, A_S0);
  a64_addi(A_S0, A_CYC, 4);
  a64_mem(A_STR, 2, A_S0, A_CTX, OFF_BUSUNTIL);
  a64_movi(A_S1, 0xFFFFFu);
  a64_rrr(A_AND, A_S0, 1, A_S1);
  if (size == 1) { a64_movi(A_S1, 1); a64_rrr(A_EOR, A_S0, A_S0, A_S1); }
  EI(0xF9400000u | (1 << 10) | (23 << 5) | A_S1);                  /* ldr x10, [x23, #8] */
  if (size == 4) {
    EI(0x13800000u | (2 << 16) | (16 << 10) | (2 << 5) | 11);      /* ror w11, w2, #16 */
    EI(0xB8206800u | (A_S0 << 16) | (A_S1 << 5) | 11);             /* str w11, [x10, x9] */
  } else if (size == 2) EI(0x78206800u | (A_S0 << 16) | (A_S1 << 5) | 2);
  else EI(0x38206800u | (A_S0 << 16) | (A_S1 << 5) | 2);
}

static void be_dyn_inc(int off) {
  a64_mem(A_LDR, 2, A_S0, A_DYN, (u32)off); a64_addi(A_S0, A_S0, 1); a64_mem(A_STR, 2, A_S0, A_DYN, (u32)off);
}

/* jump when the emulated cache is off (cacheOn == 0) */
static patch_t be_jz_cacheoff(void) { a64_mem(A_LDRB, 0, A_S0, A_CTX, OFF_CACHEON); EI(0x34000000u | A_S0); return E - 4; }

/* Exit stubs. */
static void be_stub_resume(u32 pc, u32 idx, int dni, u8 *blockTail) {
  if (dni) be_st8i(OFF_DNI, 1);
  be_sti(OFF_PC, pc);
  a64_movi(A_S0, idx); a64_mem(A_STR, 2, A_S0, A_DYN, DYN_RESIDX);
  be_jmp_to(blockTail);
}
static void be_stub_tail(void *block) {
  a64_movi64(A_S0, (u64)(uintptr_t)block); a64_mem(A_STRX, 3, A_S0, A_DYN, DYN_RESBLK);
  be_jmp_to(dynExit);
}
static void be_stub_leave(u32 pc, int dni) {
  if (dni) be_st8i(OFF_DNI, 1);
  be_sti(OFF_PC, pc);
  be_jmp_to(dynExit);
}
static void be_stub_link(u32 pc, patch_t slot) {
  be_sti(OFF_PC, pc);
  a64_movi64(A_S0, (u64)(uintptr_t)slot); a64_mem(A_STRX, 3, A_S0, A_DYN, DYN_LINK);
  be_jmp_to(dynExit);
}
static void be_flush_icache(u8 *from, u8 *to) { __builtin___clear_cache((char *)from, (char *)to); }
static void be_patch_link(patch_t slot, u8 *target) { be_bind(slot, target); be_flush_icache(slot, slot + 4); }

/* void enter(SH2_struct *ctx, Dyn *d, u8 *code), then the common exit. */
static void be_gen_trampolines(void) {
  dynEnter = (void (*)(SH2_struct *, void *, u8 *))E;
  EI(0xA9BC7BFDu);                   /* stp x29, x30, [sp, #-64]! */
  EI(0xA90153F3u);                   /* stp x19, x20, [sp, #16] */
  EI(0xA9025BF5u);                   /* stp x21, x22, [sp, #32] */
  EI(0xF9001BF7u);                   /* str x23, [sp, #48] */
  EI(0xAA0003E0u | A_CTX);           /* mov x19, x0 */
  EI(0xAA0103E0u | A_DYN);           /* mov x20, x1 */
  be_cyc_load();
  be_sr_load();
  a64_movi64(23, (u64)(uintptr_t)&SH2DynMem);
  EI(0xD61F0040u);                   /* br x2 */
  dynExit = E;
  be_cyc_store();
  be_sr_store();
  EI(0xA94153F3u);                   /* ldp x19, x20, [sp, #16] */
  EI(0xA9425BF5u);                   /* ldp x21, x22, [sp, #32] */
  EI(0xF9401BF7u);                   /* ldr x23, [sp, #48] */
  EI(0xA8C47BFDu);                   /* ldp x29, x30, [sp], #64 */
  EI(0xD65F03C0u);                   /* ret */
}
