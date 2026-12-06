/*  Copyright 2007 Guillaume Duhamel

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

/*! \file m68kmusashi.c
\brief Musashi 68000 interface.
*/

#include "savestate.h"
#include "m68kmusashi.h"
#include "musashi/m68k.h"
#include "m68kcore.h"
#include "musashi/m68kcpu.h"

struct ReadWriteFuncs
{
   M68K_READ  *r_8;
   M68K_READ  *r_16;
   M68K_WRITE *w_8;
   M68K_WRITE *w_16;
}rw_funcs;

static int M68KMusashiInit(void) {

   m68k_init();
   m68k_set_reset_instr_callback(m68k_pulse_reset);
   m68k_set_cpu_type(M68K_CPU_TYPE_68000);

   return 0;
}

static void M68KMusashiDeInit(void) {
}

static void M68KMusashiReset(void) {
   m68k_pulse_reset();
}

static s32 FASTCALL M68KMusashiExec(s32 cycle) {
   return m68k_execute(cycle);
}

static u32 M68KMusashiGetDReg(u32 num) {
   return m68k_get_reg(NULL, (m68k_register_t)(M68K_REG_D0 + num));
}

static u32 M68KMusashiGetAReg(u32 num) {
   return m68k_get_reg(NULL, (m68k_register_t)(M68K_REG_A0 + num));
}

static u32 M68KMusashiGetPC(void) {
   return m68k_get_reg(NULL, M68K_REG_PC);
}

static u32 M68KMusashiGetSR(void) {
   return m68k_get_reg(NULL, M68K_REG_SR);
}

static u32 M68KMusashiGetUSP(void) {
   return m68k_get_reg(NULL, M68K_REG_USP);
}

static u32 M68KMusashiGetMSP(void) {
   return m68k_get_reg(NULL, M68K_REG_MSP);
}

static void M68KMusashiSetDReg(u32 num, u32 val) {
   m68k_set_reg((m68k_register_t)(M68K_REG_D0 + num), val);
}

static void M68KMusashiSetAReg(u32 num, u32 val) {
   m68k_set_reg((m68k_register_t)(M68K_REG_A0 + num), val);
}

static void M68KMusashiSetPC(u32 val) {
   m68k_set_reg(M68K_REG_PC, val);
}

static void M68KMusashiSetSR(u32 val) {
   m68k_set_reg(M68K_REG_SR, val);
}

static void M68KMusashiSetUSP(u32 val) {
   m68k_set_reg(M68K_REG_USP, val);
}

static void M68KMusashiSetMSP(u32 val) {
   m68k_set_reg(M68K_REG_MSP, val);
}

static void M68KMusashiSetFetch(u32 low_adr, u32 high_adr, pointer fetch_adr) {
}

/* Niveau des lignes IPL présenté par le SCSP : un état, qui retombe à 0 quand
   l'interruption est acquittée (scsp_check_interrupt). */
static void FASTCALL M68KMusashiSetIRQ(s32 level) {
   m68k_set_irq(level > 0 ? (unsigned)level : 0);
}

/* Même chose, le niveau étant apparu ago cycles avant l'horloge actuelle du 68000 (qui a pu
   dépasser la date du SCSP en finissant une instruction). Pendant une instruction (écriture du
   68000 lui-même), la date est celle de l'accès. */
void M68KMusashiSetIRQAgo(s32 level, s32 ago) {
   m68k_set_irq_ago(level > 0 ? (unsigned)level : 0, (m68ki_in_execute || ago < 0) ? 0 : (unsigned)ago);
}

static void FASTCALL M68KMusashiWriteNotify(u32 address, u32 size) {
}

unsigned int  m68k_read_memory_8(unsigned int address)
{
   return rw_funcs.r_8(address);
}

unsigned int  m68k_read_memory_16(unsigned int address)
{
   return rw_funcs.r_16(address);
}

unsigned int  m68k_read_memory_32(unsigned int address)
{
   u16 val1 = rw_funcs.r_16(address);

   return (((u32)val1 << 16) | rw_funcs.r_16(address + 2));
}

void m68k_write_memory_8(unsigned int address, unsigned int value)
{
   rw_funcs.w_8(address, value);
}

void m68k_write_memory_16(unsigned int address, unsigned int value)
{
   rw_funcs.w_16(address, value);
}

void m68k_write_memory_32(unsigned int address, unsigned int value)
{
   rw_funcs.w_16(address, value >> 16 );
   rw_funcs.w_16(address + 2, value & 0xffff);
}

static void M68KMusashiSetReadB(M68K_READ *Func) {
   rw_funcs.r_8 = Func;
}

static void M68KMusashiSetReadW(M68K_READ *Func) {
   rw_funcs.r_16 = Func;
}

static void M68KMusashiSetWriteB(M68K_WRITE *Func) {
   rw_funcs.w_8 = Func;
}

static void M68KMusashiSetWriteW(M68K_WRITE *Func) {
   rw_funcs.w_16 = Func;
}

/* Sauvegarde d'état (docs/SAVESTATE.md) : l'état du cœur Musashi tel quel, champ par
   champ, sans repasser par les fonctions qui recalculent SR ou les piles. */
void M68KMusashiStateSync(StateIO *io) {
	int i;
	for (i = 0; i < 16; i++) ST32(io, m68ki_cpu.dar[i]);
	ST32(io, m68ki_cpu.ppc); ST32(io, m68ki_cpu.pc);
	for (i = 0; i < 7; i++) ST32(io, m68ki_cpu.sp[i]);
	ST32(io, m68ki_cpu.vbr); ST32(io, m68ki_cpu.sfc); ST32(io, m68ki_cpu.dfc);
	ST32(io, m68ki_cpu.cacr); ST32(io, m68ki_cpu.caar); ST32(io, m68ki_cpu.ir);
	ST32(io, m68ki_cpu.t1_flag); ST32(io, m68ki_cpu.t0_flag); ST32(io, m68ki_cpu.s_flag); ST32(io, m68ki_cpu.m_flag);
	ST32(io, m68ki_cpu.x_flag); ST32(io, m68ki_cpu.n_flag); ST32(io, m68ki_cpu.not_z_flag);
	ST32(io, m68ki_cpu.v_flag); ST32(io, m68ki_cpu.c_flag);
	ST32(io, m68ki_cpu.int_mask); ST32(io, m68ki_cpu.int_level); ST32(io, m68ki_cpu.int_cycles);
	ST32(io, m68ki_cpu.stopped);
	ST32(io, m68ki_cpu.pref_addr); ST32(io, m68ki_cpu.pref_data);
	ST32(io, m68ki_cpu.instr_mode); ST32(io, m68ki_cpu.run_mode);
	if (io->version >= 2) {
		/* Section SCSP version 2 : horloge et prise des interruptions au cycle près */
		extern uint m68ki_irq_delay;
		extern int m68ki_last_ir;
		extern unsigned long long m68ki_last_start;
		ST64(io, m68ki_clock);
		STS64(io, m68ki_ipl_time);
		STS32(io, m68ki_irq_check); STS32(io, m68ki_nmi);
		ST64(io, m68ki_stop_clock);
		STS32(io, m68ki_last_ir);
		ST64(io, m68ki_last_start);
		ST32(io, m68ki_irq_delay);
	}
}

M68K_struct M68KMusashi = {
   3,
   "Musashi Interface",
   M68KMusashiInit,
   M68KMusashiDeInit,
   M68KMusashiReset,
   M68KMusashiExec,
   M68KMusashiGetDReg,
   M68KMusashiGetAReg,
   M68KMusashiGetPC,
   M68KMusashiGetSR,
   M68KMusashiGetUSP,
   M68KMusashiGetMSP,
   M68KMusashiSetDReg,
   M68KMusashiSetAReg,
   M68KMusashiSetPC,
   M68KMusashiSetSR,
   M68KMusashiSetUSP,
   M68KMusashiSetMSP,
   M68KMusashiSetFetch,
   M68KMusashiSetIRQ,
   M68KMusashiWriteNotify,
   M68KMusashiSetReadB,
   M68KMusashiSetReadW,
   M68KMusashiSetWriteB,
   M68KMusashiSetWriteW
};
