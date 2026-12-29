/*
 * Copyright 2004 Stephane Dallongeville
 * Copyright 2004-2007 Theo Berkau
 * Copyright 2006 Guillaume Duhamel
 * Copyright 2012 Chris Lord
 *
 * This file is part of Yabause.
 *
 * Yabause is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * Yabause is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Yabause; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301  USA
 */

/*! \file scsp.c
    \brief SCSP emulation functions.
*/

////////////////////////////////////////////////////////////////
// Custom Sound Processor

// note: model2 scsp is mapped to 0x100000~0x100ee4 of the space, but seems to
//       have additional hw ports ($40a~$410)
// note: it seems that the user interrupt is used by the sound driver to reset
//       the subsystem

//--------------------------------------------------------------
//
// Common Control Register (CCR)
//
//      $+00      $+01
// $400 ---- --12 3333 4444 1:MEM4MB memory size 2:DAC18B dac for digital output 3:VER version number 4:MVOL
// $402 ---- ---1 1222 2222 1:RBL ring buffer length 2:RBP lead address
// $404 ---1 2345 6666 6666 1:MOFULL out fifo full 2:MOEMP empty 3:MIOVF overflow 4:MIFULL in 5:MIEMP 6:MIBUF
// $406 ---- ---- 1111 1111 1:MOBUF midi output data buffer
// $408 1111 1222 2334 4444 1:MSLC monitor slot 2:CA call address 3:SGC Slot phase 4:EG Slot envelope
// $40a ---- ---- ---- ----
// $40c ---- ---- ---- ----
// $40e ---- ---- ---- ----
// $410 ---- ---- ---- ----
// $412 1111 1111 1111 111- 1:DMEAL transfer start address (sound)
// $414 1111 2222 2222 222- 1:DMEAH transfer start address hi 2:DRGA start register address (dsp)
// $416 -123 4444 4444 444- 1:DGATE transfer gate 0 clear 2:DDIR direction 3:DEXE start 4:DTLG data count
// $418 ---- -111 2222 2222 1:TACTL timer a prescalar control 2:TIMA timer a count data
// $41a ---- -111 2222 2222 1:TBCTL timer b prescalar control 2:TIMB timer b count data
// $41c ---- -111 2222 2222 2:TCCTL timer c prescalar control 2:TIMC timer c count data
// $41e ---- -111 1111 1111 1:SCIEB allow sound cpu interrupt
// $420 ---- -111 1111 1111 1:SCIPD request sound cpu interrupt
// $422 ---- -111 1111 1111 1:SCIRE reset sound cpu interrupt
// $424 ---- ---- 1111 1111 1:SCILV0 sound cpu interrupt level bit0
// $426 ---- ---- 1111 1111 1:SCILV1 sound cpu interrupt level bit1
// $428 ---- ---- 1111 1111 1:SCILV2 sound cpu interrupt level bit2
// $42a ---- -111 1111 1111 1:MCIEB allow main cpu interrupt
// $42c ---- -111 1111 1111 1:MCIPD request main cpu interrupt
// $42e ---- -111 1111 1111 1:MCIRE reset main cpu interrupt
//
//--------------------------------------------------------------
//
// Individual Slot Register (ISR)
//
//     $+00      $+01
// $00 ---1 2334 4556 7777 1:KYONEX 2:KYONB 3:SBCTL 4:SSCTL 5:LPCTL 6:PCM8B 7:SA start address
// $02 1111 1111 1111 1111 1:SA start address
// $04 1111 1111 1111 1111 1:LSA loop start address
// $06 1111 1111 1111 1111 1:LEA loop end address
// $08 1111 1222 2234 4444 1:D2R decay 2 rate 2:D1R decay 1 rate 3:EGHOLD eg hold mode 4:AR attack rate
// $0a -122 2233 3334 4444 1:LPSLNK loop start link 2:KRS key rate scaling 3:DL decay level 4:RR release rate
// $0c ---- --12 3333 3333 1:STWINH stack write inhibit 2:SDIR sound direct 3:TL total level
// $0e 1111 2222 2233 3333 1:MDL modulation level 2:MDXSL modulation input x 3:MDYSL modulation input y
// $10 -111 1-22 2222 2222 1:OCT octave 2:FNS frequency number switch
// $12 1222 2233 4445 5666 1:LFORE 2:LFOF 3:PLFOWS 4:PLFOS 5:ALFOWS 6:ALFOS
// $14 ---- ---- -111 1222 1:ISEL input select 2:OMXL input mix level
// $16 1112 2222 3334 4444 1:DISDL 2:DIPAN 3:EFSDL 4:EFPAN
//
//--------------------------------------------------------------

#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <stdarg.h>
#include <math.h>
#include <limits.h>
#include <string.h>
#include <stdbool.h>

#include "cs2.h"
#include "debug.h"
#include "error.h"
#include "memory.h"
#include "m68kcore.h"
#include "m68kbus.h"
#include "scspbus.h"
#include "scu.h"
#include "yabause.h"
#include "yui.h"
#include "scsp.h"
#include "scspdsp.h"
#include "savestate.h"
#include "threads.h"

#ifndef max
#define max(a,b) (((a) > (b)) ? (a) : (b))
#endif

#ifndef min
#define min(a,b) (((a) < (b)) ? (a) : (b))
#endif



#ifdef PSP
# include "psp/common.h"

/* Macro to write a variable's value through the cache to main memory */
# define WRITE_THROUGH(var)  (*(u32 *)((u32)&(var) | 0x40000000) = (var))

/* Macro to flush SCSP state so it can be read from the ME */
# define FLUSH_SCSP()  sceKernelDcacheWritebackRange(&scsp, sizeof(scsp))

#else  // !PSP
# define WRITE_THROUGH(var)  /*nothing*/
# define FLUSH_SCSP()  /*nothing*/
#endif

int new_scsp_outbuf_pos = 0;
s32 new_scsp_outbuf_l[900] = { 0 };
s32 new_scsp_outbuf_r[900] = { 0 };
int new_scsp_cycles = 0;
int g_scsp_lock = 0;

static volatile int fps = 60;


#include "sh2core.h"

#if defined(__GNUC__)
//#include <stdatomic.h>
/*_Atomic*/ u32 m68kcycle = 0;
#else
u32 m68kcycle = 0;
#endif

YabSem * g_scsp_ready = NULL;
YabSem * g_cpu_ready = NULL;
/* Instrumentation (étape 5) : accès des SH-2 au son, pour dimensionner un fil
   68000/SCSP déterministe. MIMAS_COUNT_SOUND=1 les écrit à l'arrêt. */
struct { u64 reg_r, reg_w, ram_r, ram_w; } g_sh2_sound_access;

/* Fil son par horizons (étape 5, voir docs/modernisation/ETAT.md).
   Le 68000 et le SCSP avancent dans leur fil une ligne derrière les SH-2 ; au bout de
   chaque ligne, rendez-vous et échange de messages datés par la ligne :
   - les écritures des SH-2 (mémoire son, registres SCSP) de la ligne L sont appliquées
     par le fil son au début de sa ligne L ;
   - les écritures du côté son (68000, DMA du SCSP) de la ligne L-1 sont reportées dans
     la copie de la mémoire son vue par les SH-2 (SoundRamSh2) ; les écritures des SH-2
     de la ligne L, plus tardives, sont réappliquées par-dessus ;
   - les interruptions du son vers le SCU levées pendant L-1 sont remises au rendez-vous.
   Les lectures de registres par les SH-2 et les opérations qui touchent l'état du son
   (reset, marche et arrêt du 68000, sauvegardes, son du CD) attendent que le fil son
   soit à l'arrêt au rendez-vous (ScspHorizonIdle). Le résultat ne dépend que de ces
   dates, pas de la vitesse des fils. */
int g_scsp_horizon = 0;
static __thread int tls_sound_thread = 0;  /* 1 dans le fil son */
static __thread int tls_applying = 0;      /* 1 pendant l'application des écritures des SH-2 */
typedef struct { u8 reg; u8 size; u32 addr; u32 val; } SndOp;
typedef struct { SndOp* v; size_t n, cap; } SndLog;
static SndLog hz_sh2_log;      /* écritures des SH-2 pendant la ligne en cours */
static SndLog hz_job_log;      /* celles de la ligne confiée au fil son */
static SndLog hz_snd_log;      /* écritures du côté son pendant sa ligne */
static u8* SoundRamSh2 = NULL; /* mémoire son vue par les SH-2 */
static int hz_sh2_mem4b = 0;   /* scsp.mem4b vu par les SH-2, recopié au rendez-vous */
static int hz_pending_irq = 0; /* interruptions du son vers le SCU, levées dans le fil son */
static int hz_busy = 0;        /* une ligne est confiée au fil son */
static int hz_copy_dirty = 0;  /* la copie des SH-2 doit être reprise en entier */
static u64 hz_job_cycles = 0;
static u64 hz_job_frame_add = 0;
static int hz_job_frame_end = 0;
static u64 hz_frame_add = 0;   /* budget de l'image à transmettre avec la prochaine ligne */
/* Rendez-vous par compteurs atomiques. L'attente tourne d'abord sur place : un réveil par
   le noyau coûte à peu près une ligne émulée, et il y en a 15 000 par seconde ; tant que
   l'émulation avance, l'autre fil répond bien avant la fin de cette attente active.
   Le fil son, s'il n'a rien reçu depuis HZ_SLEEP_NS (l'émulation dort entre deux images,
   pause), s'endort sur un futex au lieu de garder un cœur entier ; le fil principal le
   réveille en lui confiant la ligne suivante. Le délai est long devant une ligne et court
   devant une image : sur une machine surchargée, un sommeil à chaque ligne coûterait
   deux réveils par ligne (mesuré : VF2 trois fois plus lent avec 16 processus en boucle).
   Le fil principal, lui, n'attend le fil son que pendant qu'il travaille : il ne dort pas.
   Hors Linux et Android, on cède le processeur en boucle comme avant.
   MIMAS_SCSP_SPIN=1 : jamais de sommeil (comparaison). */
static volatile int hz_job_seq = 0, hz_done_seq = 0;
static volatile int hz_job_sleeper = 0;  /* le fil son dort sur hz_job_seq */
#if defined(__linux__)
#include <unistd.h>
#include <sys/syscall.h>
#include <linux/futex.h>
#define HZ_FUTEX 1
static int hz_spin_only = -1;
static void hz_futex_wait(volatile int* v, int seen) { syscall(SYS_futex, (int*)v, FUTEX_WAIT_PRIVATE, seen, NULL, NULL, 0); }
static void hz_futex_wake(volatile int* v) { syscall(SYS_futex, (int*)v, FUTEX_WAKE_PRIVATE, 1, NULL, NULL, 0); }
static unsigned long long hz_now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (unsigned long long)t.tv_sec * 1000000000ull + t.tv_nsec; }
#endif
#define HZ_SPINS 4000          /* pauses du processeur avant de céder la main */
#define HZ_SLEEP_NS 2000000ull /* attente sans réponse avant de dormir (fil son) : 2 ms */
/* Attend que *v vaille target. sleeper : annonce de sommeil (NULL : ce fil ne dort jamais). */
static void hz_wait_until(volatile int* v, volatile int* sleeper, int target) {
  unsigned spins = 0;
#ifdef HZ_FUTEX
  unsigned long long since = 0;
#endif
  while (__atomic_load_n(v, __ATOMIC_ACQUIRE) != target) {
    if (++spins < HZ_SPINS) {
#if defined(__x86_64__) || defined(__i386__)
      __builtin_ia32_pause();
#elif defined(__aarch64__)
      __asm__ __volatile__("yield");
#endif
    } else {
#ifdef HZ_FUTEX
      if ((sleeper != NULL) && ((spins & 31) == 0)) {
        if (hz_spin_only < 0) hz_spin_only = getenv("MIMAS_SCSP_SPIN") != NULL;
        if (!hz_spin_only) {
          const unsigned long long now = hz_now_ns();
          if (since == 0) since = now;
          else if (now - since >= HZ_SLEEP_NS) {
            /* On s'annonce, puis on revérifie : celui qui change le compteur l'écrit avant
               de lire l'annonce, donc l'un des deux voit l'autre. Le noyau ne nous endort
               que si le compteur vaut encore la valeur lue. */
            __atomic_store_n(sleeper, 1, __ATOMIC_SEQ_CST);
            const int seen = __atomic_load_n(v, __ATOMIC_SEQ_CST);
            if (seen != target) hz_futex_wait(v, seen);
            __atomic_store_n(sleeper, 0, __ATOMIC_SEQ_CST);
            since = 0;
            continue;
          }
        }
      }
#endif
      YabThreadYield();
    }
  }
}
/* Change un compteur de rendez-vous et réveille le fil qui dormait dessus. */
static void hz_post(volatile int* v, volatile int* sleeper, int value) {
  __atomic_store_n(v, value, __ATOMIC_SEQ_CST);
#ifdef HZ_FUTEX
  if ((sleeper != NULL) && __atomic_load_n(sleeper, __ATOMIC_SEQ_CST)) hz_futex_wake(v);
#endif
}
static int hz_defer_output = 0; /* la sortie audio se fait dans le fil principal */

static void hz_log_push(SndLog* l, u8 reg, u8 size, u32 addr, u32 val) {
  if (l->n == l->cap) {
    l->cap = l->cap ? l->cap * 2 : 4096;
    l->v = (SndOp*)realloc(l->v, l->cap * sizeof(SndOp));
  }
  SndOp* o = &l->v[l->n++];
  o->reg = reg;
  o->size = size;
  o->addr = addr;
  o->val = val;
}

/* côté SH-2 : fil principal, sauf pendant l'application de ses propres écritures */
void ScspHorizonIdle(void);
static int hz_sh2_side(void) { return g_scsp_horizon && !tls_sound_thread && !tls_applying; }
/* Écriture des SH-2 dans l'état du son. Un journal trop long (rafale de DMA vers un
   registre, vue dans VF2 : des millions d'écritures en une ligne) est appliqué tout de
   suite, le fil son à l'arrêt : la mémoire reste bornée et le moment ne dépend que du
   nombre d'écritures, donc reste déterministe. */
static void hz_sh2_write(u8 reg, u8 size, u32 addr, u32 val) {
  hz_log_push(&hz_sh2_log, reg, size, addr, val);
  if (hz_sh2_log.n >= 65536) ScspHorizonIdle();
}
static INLINE void ScspExactSync(SH2_struct *context);  /* mode exact : rattrape le son avant un accès */
static int hz_snd_logging(void) { return g_scsp_horizon && tls_sound_thread && !tls_applying; }
void ScspHorizonIdle(void);
static void hz_join(void);
static void* ScspHorizonThread(void* p);
YabMutex * g_scsp_set_cyc_mtx = NULL;
YabMutex * g_scsp_set_cond_mtx = NULL;
YabCond * g_scsp_set_cyc_cond = NULL;


enum EnvelopeStates
{
   ATTACK = 1,
   DECAY1,
   DECAY2,
   RELEASE
};



//unknown stored bits are unknown1-5
struct SlotRegs
{
   u8 kx;
   u8 kb;
   u8 sbctl;
   u8 ssctl;
   u8 lpctl;
   u8 pcm8b;
   u32 sa;
   u16 lsa;
   u16 lea;
   u8 d2r;
   u8 d1r;
   u8 hold;
   u8 ar;
   u8 unknown1;
   u8 ls;
   u8 krs;
   u8 dl;
   u8 rr;
   u8 unknown2;
   u8 si;
   u8 sd;
   u16 tl;
   u8 mdl;
   u8 mdxsl;
   u8 mdysl;
   u8 unknown3;
   u8 oct;
   u8 unknown4;
   u16 fns;
   u8 re;
   u8 lfof;
   u8 plfows;
   u8 plfos;
   u8 alfows;
   u8 alfos;
   u8 unknown5;
   u8 isel;
   u8 imxl;
   u8 disdl;
   u8 dipan;
   u8 efsdl;
   u8 efpan;
};

struct SlotState
{
   u16 wave;
   int backwards;
   enum EnvelopeStates envelope;
   s16 output;
   u16 attenuation;
   int step_count;
   u32 sample_counter;
   u32 envelope_steps_taken;
   s32 waveform_phase_value;
   s32 sample_offset;
   u32 address_pointer;
   u32 lfo_counter;
   u32 lfo_pos;

   int num;
   int is_muted;
};

struct Slot
{
   //registers
   struct SlotRegs regs;

   //internal state
   struct SlotState state;
};

struct Scsp
{
   u16 sound_stack[64];
   struct Slot slots[32];

   int debug_mode;
}new_scsp = {0};

//samples per step through a 256 entry lfo table
const int lfo_step_table[0x20] = {
   0x3fc,//0
   0x37c,//1
   0x2fc,//2
   0x27c,//3
   0x1fc,//4
   0x1bc,//5
   0x17c,//6
   0x13c,//7
   0x0fc,//8
   0x0bc,//9
   0x0dc,//0xa
   0x08c,//0xb
   0x07c,//0xc
   0x06c,//0xd
   0x05c,//0xe
   0x04c,//0xf

   0x03c,//0x10
   0x034,//0x11
   0x02c,//0x12
   0x024,//0x13
   0x01c,//0x14
   0x018,//0x15
   0x014,//0x16
   0x010,//0x17
   0x00c,//0x18
   0x00a,//0x19
   0x008,//0x1a
   0x006,//0x1b
   0x004,//0x1c
   0x003,//0x1d
   0x002,//0x1e
   0x001,//0x1f
};

struct PlfoTables
{
   s8 saw_table[256];
   s8 square_table[256];
   s8 tri_table[256];
   s8 noise_table[256];
};

struct PlfoTables plfo;

struct AlfoTables
{
   u8 saw_table[256];
   u8 square_table[256];
   u8 tri_table[256];
   u8 noise_table[256];
};

struct AlfoTables alfo;

void scsp_main_interrupt (u32 id);
void scsp_sound_interrupt (u32 id);
void* ScspAsynMainCpu( void * p );

void fill_plfo_tables()
{
   int i;

   // Formes du LFO de hauteur selon Mednafen (scsp.inc, GetPLFO), que suit SCSP.sv de MiSTer : le
   // manuel (table 4.23) ne donne que l'allure des courbes
   for (i = 0; i < 256; i++)
   {
      plfo.saw_table[i] = (s8)(i & ~1);
      plfo.square_table[i] = (i & 0x80) ? -128 : 0x7E;
      plfo.tri_table[i] = (s8)(((i & 0x3F) ^ ((i & 0x40) ? 0x3F : 0) ^ ((i & 0x80) ? 0x7F : 0)) << 1);
   }

   //noise
   for (i = 0; i < 256; i++)
   {
      plfo.noise_table[i] = rand() & 0xff;
   }
}

void fill_alfo_tables()
{
   int i;

   // Formes du LFO d'amplitude selon Mednafen (GetALFO), comme SCSP.sv de MiSTer
   for (i = 0; i < 256; i++)
   {
      alfo.saw_table[i] = (u8)(i & ~1);
      alfo.square_table[i] = (i & 0x80) ? 0xFE : 0;
      alfo.tri_table[i] = (u8)((i ^ ((i & 0x80) ? 0xFF : 0)) << 1);
   }

   //noise
   for (i = 0; i < 256; i++)
   {
      alfo.noise_table[i] = rand() & 0xff;
   }
}

// Bruit des tranches (SSCTL = 1) : registre de Mednafen sur 17 bits, avancé à chaque tranche.
// PROVISOIRE : hors des sauvegardes d'état (le bruit reprend à sa graine).
static u32 scsp_lfsr = 1;

//pg, plfo
void op1(struct Slot * slot)
{
   u32 oct = slot->regs.oct ^ 8;
   u32 fns = 0x400 ^ slot->regs.fns;
   u32 phase_increment = fns << oct;
   int plfo_val = 0;
   int plfo_shifted = 0;

   // le LFO tourne pour toutes les tranches, jouées ou non (Mednafen : RunLFO à chaque échantillon)
   if (slot->state.lfo_counter % lfo_step_table[slot->regs.lfof] == 0)
   {
      slot->state.lfo_counter = 0;
      slot->state.lfo_pos++;

      if (slot->state.lfo_pos > 0xff)
         slot->state.lfo_pos = 0;
   }
   // LFORE : le LFO reste remis à zéro tant que le bit est à 1 (manuel, LFORE ; Mednafen, RunLFO)
   if (slot->regs.re)
      slot->state.lfo_pos = 0;

   if (slot->state.attenuation >= 0x3bf)
      return;

   if (slot->regs.plfows == 0)
      plfo_val = plfo.saw_table[slot->state.lfo_pos];
   else if (slot->regs.plfows == 1)
      plfo_val = plfo.square_table[slot->state.lfo_pos];
   else if (slot->regs.plfows == 2)
      plfo_val = plfo.tri_table[slot->state.lfo_pos];
   else if (slot->regs.plfows == 3)
      plfo_val = plfo.noise_table[slot->state.lfo_pos];

   // Mednafen (GetPLFO) : forme >> (7 - PLFOS), nulle à PLFOS = 0, puis pondérée par le haut de FNS ;
   // elle s'ajoute à 400H ^ FNS avant le décalage d'octave
   if (slot->regs.plfows == 3)
      plfo_val &= ~1;
   if (slot->regs.plfos)
   {
      plfo_val >>= (7 - slot->regs.plfos);
      plfo_val = ((int)(0x40 ^ (slot->regs.fns >> 4)) * plfo_val) >> 6;
      plfo_shifted = plfo_val * (1 << oct);
   }

   slot->state.waveform_phase_value &= (1 << 18) - 1;//18 fractional bits
   slot->state.waveform_phase_value += (phase_increment + plfo_shifted);
}

int get_slot(struct Slot * slot, int mdsl)
{
   return (mdsl + slot->state.num) & 0x1f;
}

//address pointer calculation
//modulation data read
void op2(struct Slot * slot, struct Scsp * s)
{
   s32 md_out = 0;
   s32 sample_delta = slot->state.waveform_phase_value >> 18;

   if (slot->state.attenuation >= 0x3bf)
      return;

   // manuel, table 4.17 : aucun décalage de MDL 0 à 4 ; au-delà (X + Y) >> (16 - MDL) (Mednafen)
   if (slot->regs.mdl > 4)
   {
      u32 x_sel = get_slot(slot, slot->regs.mdxsl);
      u32 y_sel = get_slot(slot, slot->regs.mdysl);
      s32 xd = (s16)s->sound_stack[x_sel];
      s32 yd = (s16)s->sound_stack[y_sel];

      md_out = (xd + yd) >> (16 - slot->regs.mdl);
   }

   //address pointer

   if (slot->regs.lpctl == 0)//no loop
   {
      slot->state.sample_offset += sample_delta;
      if (slot->state.sample_offset >= slot->regs.lea)
      {
         slot->state.attenuation = 0x3ff;
      }
   }
   else if (slot->regs.lpctl == 1)//normal loop
   {
      slot->state.sample_offset += sample_delta;

      if (slot->state.sample_offset >= slot->regs.lea)
         slot->state.sample_offset = slot->regs.lsa;
   }
   else if (slot->regs.lpctl == 2)//reverse
   {
      if (!slot->state.backwards)
         slot->state.sample_offset += sample_delta;
      else
         slot->state.sample_offset -= sample_delta;

      if (!slot->state.backwards)
      {
         if (slot->state.sample_offset >= slot->regs.lea)
         {
            slot->state.sample_offset = slot->regs.lea;
            slot->state.backwards = 1;
         }
      }
      else
      {
         //backwards
         if (slot->state.sample_offset <= slot->regs.lsa)
            slot->state.sample_offset = slot->regs.lea;
      }
   }
   else if (slot->regs.lpctl == 3)//ping pong
   {
      if(!slot->state.backwards)
         slot->state.sample_offset += sample_delta;
      else
         slot->state.sample_offset -= sample_delta;

      if (!slot->state.backwards)
      {
         if (slot->state.sample_offset >= slot->regs.lea)
         {
            slot->state.sample_offset = slot->regs.lea;
            slot->state.backwards = 1;
         }
      }
      else
      {
         if (slot->state.sample_offset <= slot->regs.lsa)
         {
            slot->state.sample_offset = slot->regs.lsa;
            slot->state.backwards = 0;
         }
      }
   }

   if (!slot->regs.pcm8b)
      slot->state.address_pointer = (s32)slot->regs.sa + (slot->state.sample_offset + md_out) * 2;
   else
      slot->state.address_pointer = (s32)slot->regs.sa + (slot->state.sample_offset + md_out);
}


//waveform dram read
void op3(struct Slot * slot)
{
   u32 addr = (slot->state.address_pointer);

   if (slot->state.attenuation >= 0x3bf)
      return;

   if (!slot->regs.pcm8b)
     slot->state.wave = SoundRamReadWord(NULL, SoundRam, addr); //SoundRamReadWord(addr);
   else
     slot->state.wave = SoundRamReadByte(NULL, SoundRam, addr) << 8; //SoundRamReadByte(addr) << 8;

   // SSCTL (table 4.12) : 0 onde en mémoire, 1 bruit, 2 et 3 données nulles ; SBCTL (table 4.11) :
   // bits 14-0 et bit 15 inversés, sur la source choisie (Mednafen : SB_XOR_Table)
   {
      static const u16 sb_xor[4] = { 0x0000, 0x7FFF, 0x8000, 0xFFFF };
      u16 e = slot->regs.ssctl == 0 ? slot->state.wave : slot->regs.ssctl == 1 ? (u16)(scsp_lfsr << 8) : 0;
      slot->state.output = (s16)(e ^ sb_xor[slot->regs.sbctl & 3]);
   }
}

void change_envelope_state(struct Slot * slot, enum EnvelopeStates new_state)
{
  if (slot->state.envelope != new_state) {
   slot->state.envelope = new_state;
   slot->state.step_count = 0;
  }
}

// Enveloppe (EG) selon Mednafen (scsp.inc, RunEG), que suit SCSP.sv de MiSTer : le manuel ne donne
// pas les durées. key_eg_scale : KRS = FH -> 0, sinon KRS + OCT signé, borné à 0..FH. Compteur
// d'échantillons commun : sample_counter de la tranche, avancé une fois par échantillon pour toutes
// (op7) et jamais remis à zéro.
static unsigned eg_key_scale(struct Slot * slot)
{
   int k;
   if (slot->regs.krs == 0xf)
      return 0;
   k = (int)slot->regs.krs + (int)(slot->regs.oct ^ 8) - 8;
   return k < 0 ? 0 : k > 0xf ? 0xf : (unsigned)k;
}

//interpolation
//eg
void op4(struct Slot * slot)
{
   const u32 sc = slot->state.sample_counter;
   const u32 scxc = (sc ^ (sc - 1)) & (sc ^ 1);
   const unsigned ks = eg_key_scale(slot);
   const u32 cache = slot->state.attenuation;
   unsigned brut, taux, wbt, adj;
   int horloge;

   switch (slot->state.envelope)
   {
   case ATTACK: brut = slot->regs.ar; break;
   case DECAY1: brut = slot->regs.d1r; break;
   case DECAY2: brut = slot->regs.d2r; break;
   default: brut = slot->regs.rr; break;
   }
   taux = brut + ks > 0x1f ? 0x1f : brut + ks;
   wbt = (0x18 - (taux < 0x18 ? taux : 0x18)) >> 1;
   adj = (taux < 0x18) & taux;
   horloge = (((scxc | (scxc >> adj)) >> (wbt + adj)) & 1) && brut;
   if (slot->state.envelope == ATTACK && brut + ks >= 0x20)
      horloge = 0;

   if (horloge)
   {
      const unsigned em = taux < 0x18 ? 0x18 : taux > 0x1e ? 0x1e : taux;
      const u32 srac = ((0x20 - em) >> 1) + (em & 1 & (sc >> (wbt + 1)));
      const s32 base = slot->state.envelope == ATTACK ? (s32)~cache : 16;
      s32 n = (s32)cache + (base >> srac);
      slot->state.attenuation = n > 0x3ff ? 0x3ff : n < 0 ? 0 : (u16)n;
   }

   if (slot->state.envelope == DECAY1)
   {
      if ((cache >> 5) == slot->regs.dl)
         change_envelope_state(slot, DECAY2);
   }
   else if (slot->state.envelope == ATTACK)
   {
      // LPSLNK : passage en décroissance à l'entrée dans la boucle
      if ((slot->regs.ls && slot->state.sample_offset >= slot->regs.lsa) || (!slot->regs.ls && cache == 0))
         change_envelope_state(slot, DECAY1);
   }
}

s16 apply_volume(u16 tl, u16 slot_att, const s16 s)
{
   s32 sample_att = 0;
   s32 v = 0;

   v += tl * 4;
   v += slot_att;
   if (v > 0x3ff)
     v = 0x3ff;

   sample_att = (s * ((v & 0x3F) ^ 0x7F)) >> ((v >> 6) + 7);

   return sample_att;
}

//level 1
void op5(struct Slot * slot)
{
   if (slot->state.attenuation >= 0x3bf)
   {
      slot->state.output = 0;
      return;
   }
   else
   {
      int alfo_val = 0;
      int lfo_add = 0;
      s16 sample = 0;

      if (slot->regs.alfows == 0)
         alfo_val = alfo.saw_table[slot->state.lfo_pos];
      else if (slot->regs.alfows == 1)
         alfo_val = alfo.square_table[slot->state.lfo_pos];
      else if (slot->regs.alfows == 2)
         alfo_val = alfo.tri_table[slot->state.lfo_pos];
      else if (slot->regs.alfows == 3)
         alfo_val = alfo.noise_table[slot->state.lfo_pos];

      // Direct Sound
      if( slot->regs.sd ){
        sample = slot->state.output;
      }else{
        // Mednafen (GetALFO) : forme >> (7 - ALFOS), nulle à ALFOS = 0 ; EGHOLD tient l'enveloppe à 0
        // pendant l'attaque, EGBP la contourne (figure 4.12)
        if (slot->regs.alfows == 3)
           alfo_val &= ~1;
        lfo_add = slot->regs.alfos ? (alfo_val >> (7 - slot->regs.alfos)) : 0;
        sample = apply_volume(slot->regs.tl,
                              ((slot->state.envelope == ATTACK && slot->regs.hold) || slot->regs.unknown1) ? lfo_add : slot->state.attenuation + lfo_add,
                              slot->state.output);
      }
      slot->state.output = sample;
   }
}

//level 2
void op6(struct Slot * slot)
{

}

//sound stack write
void op7(struct Slot * slot, struct Scsp*s)
{
   u32 previous = s->sound_stack[slot->state.num + 32];
   s->sound_stack[slot->state.num + 32] = slot->state.output;
   s->sound_stack[slot->state.num] = previous;

   slot->state.sample_counter++;
   slot->state.lfo_counter++;
}

struct DebugInstrument
{
   u32 sa;
   int is_muted;
};

#define NUM_DEBUG_INSTRUMENTS 24

struct DebugInstrument debug_instruments[NUM_DEBUG_INSTRUMENTS] = { 0 };
int debug_instrument_pos = 0;

void scsp_debug_search_instruments(const u32 sa, int* found, int * offset)
{
   int i = 0;
   *found = 0;
   for (i = 0; i < NUM_DEBUG_INSTRUMENTS; i++)
   {
      if (debug_instruments[i].sa == sa)
      {
         *found = 1;
         break;
      }
   }

   *offset = i;
}

void scsp_debug_add_instrument(u32 sa)
{
   int found = 0, offset = 0;

   if (debug_instrument_pos >= NUM_DEBUG_INSTRUMENTS)
      return;

   scsp_debug_search_instruments(sa, &found, &offset);

   //new instrument discovered
   if (!found)
      debug_instruments[debug_instrument_pos++].sa = sa;
}

int scsp_debug_instrument_check_is_muted(u32 sa)
{
   int found = 0, offset = 0;
   scsp_debug_search_instruments(sa, &found, &offset);

   if (offset >= NUM_DEBUG_INSTRUMENTS)
      return 0;

   if (found && debug_instruments[offset].is_muted)
      return 1;

   return 0;
}

void keyon(struct Slot * slot)
{
   if (slot->state.envelope == RELEASE )
   {
     change_envelope_state(slot, ATTACK);
      // Mednafen et MiSTer : départ de l'attaque à 280H, ou 0 si elle est instantanée
      slot->state.attenuation = (slot->regs.ar + eg_key_scale(slot) >= 0x20) ? 0 : 0x280;
      slot->state.sample_offset = 0;
      slot->state.envelope_steps_taken = 0;

      if ( !slot->regs.pcm8b && (slot->regs.sa&0x01) ) {
        slot->regs.sa &= 0xFFFFFE ;
      }


      if (new_scsp.debug_mode)
         scsp_debug_add_instrument(slot->regs.sa);
   }
   //otherwise ignore
}

void keyoff(struct Slot * slot)
{
   change_envelope_state(slot, RELEASE);
}

void keyonex(struct Scsp *s)
{
   int channel;
   for (channel = 0; channel < 32; channel++)
   {
     if (s->slots[channel].regs.kb) {

       //if ( s->slots[channel].state.envelope == RELEASE) {
       //LOG("keyon %d", channel);
       //}
       keyon(&s->slots[channel]);
     }
     else {
       //if ( s->slots[channel].state.envelope != RELEASE) {
       //  LOG("keyoff %d state %d", channel, s->slots[channel].state.envelope );
       //}
       keyoff(&s->slots[channel]);
     }
   }
}

void scsp_slot_write_byte(struct Scsp *s, u32 addr, u8 data)
{
   int slot_num = (addr >> 5) & 0x1f;
   struct Slot * slot = &s->slots[slot_num];
   u32 offset = (addr - (0x20 * slot_num));

   //SCSPLOG("Slot Write %d:%d \n", slot_num, addr);

   switch (offset)
   {
   case 0:
      slot->regs.kb = (data >> 3) & 1;//has to be done first

      if ((data >> 4) & 1) { //keyonex
        keyonex(s);
      }

      slot->regs.sbctl = (data >> 1) & 3;
      slot->regs.ssctl = (slot->regs.ssctl & 1) | ((data & 1) << 1);
      break;
   case 1:
      slot->regs.ssctl = (slot->regs.ssctl & 2) | ((data >> 7) & 1);
      slot->regs.lpctl = (data >> 5) & 3;
      slot->regs.pcm8b = (data >> 4) & 1;
      slot->regs.sa = (slot->regs.sa & 0xffff) | ((data & 0xf) << 16);
      break;
   case 2:
      slot->regs.sa = (slot->regs.sa & 0xf00ff) | (data << 8);
      break;
   case 3:
      slot->regs.sa = (slot->regs.sa & 0xfff00) | data;
      break;
   case 4:
      slot->regs.lsa = (slot->regs.lsa & 0x00ff) | (data << 8);
      break;
   case 5:
      slot->regs.lsa = (slot->regs.lsa & 0xff00) | data;
      break;
   case 6:
      slot->regs.lea = (slot->regs.lea & 0x00ff) | (data << 8);
      break;
   case 7:
      slot->regs.lea = (slot->regs.lea & 0xff00) | data;
      break;
   case 8:
      slot->regs.d2r = (data >> 3) & 0x1f;
      slot->regs.d1r = (slot->regs.d1r & 3) | ((data & 0x7) << 2);
      break;
   case 9:
      slot->regs.d1r = (slot->regs.d1r & 0x1c) | ((data >> 6) & 3);
      slot->regs.hold = (data >> 5) & 1;
      slot->regs.ar = data & 0x1f;
      break;
   case 10:
      slot->regs.unknown1 = (data >> 7) & 1;
      slot->regs.ls = (data >> 6) & 1;
      slot->regs.krs = (data >> 2) & 0xf;
      slot->regs.dl = (slot->regs.dl & 0x7) | ((data & 3) << 3);
      break;
   case 11:
      slot->regs.dl = (slot->regs.dl & 0x18) | ((data >> 5) & 7);
      slot->regs.rr = data & 0x1f;
      break;
   case 12:
      slot->regs.unknown2 = (data >> 2) & 3;
      slot->regs.si = (data >> 1) & 1;
      slot->regs.sd = data & 1;
      break;
   case 13:
      slot->regs.tl = data;
      break;
   case 14:
      slot->regs.mdl = (data >> 4) & 0xf;
      slot->regs.mdxsl = (slot->regs.mdxsl & 0x3) | ((data & 0xf) << 2);
      break;
   case 15:
      slot->regs.mdxsl = (slot->regs.mdxsl & 0x3C) | ((data >> 6) & 3);
      slot->regs.mdysl = data & 0x3f;
      break;
   case 16:
      slot->regs.unknown3 = (data >> 7) & 1;
      slot->regs.oct = (data >> 3) & 0xf;
      slot->regs.unknown4 = (data >> 2) & 1;
      slot->regs.fns = (slot->regs.fns & 0xff) | ((data & 0x7) << 8);
      break;
   case 17:
      slot->regs.fns = (slot->regs.fns & 0x700) | data;
      break;
   case 18:
      slot->regs.re = (data >> 7) & 1;
      slot->regs.lfof = (data >> 2) & 0x1f;
      slot->regs.plfows = data & 3;
      break;
   case 19:
      slot->regs.plfos = (data >> 5) & 7;
      slot->regs.alfows = (data >> 3) & 3;
      slot->regs.alfos = data & 7;
      break;
   case 20:
      //nothing here
      break;
   case 21:
      slot->regs.unknown5 = (data >> 7) & 1;
      slot->regs.isel = (data >> 3) & 0xf;
      slot->regs.imxl = data & 7;
      break;
   case 22:
      slot->regs.disdl = (data >> 5) & 7;
      slot->regs.dipan = data & 0x1f;
      break;
   case 23:
      slot->regs.efsdl = (data >> 5) & 7;
      slot->regs.efpan = data & 0x1f;
      break;
   default:
      break;
   }
}

u8 scsp_slot_read_byte(struct Scsp *s, u32 addr)
{
   int slot_num = (addr >> 5) & 0x1f;
   struct Slot * slot = &s->slots[slot_num];
   u32 offset = (addr - (0x20 * slot_num));
   u8 data = 0;

   switch (offset)
   {
   case 0:
      data |= slot->regs.kb << 3;
      data |= slot->regs.sbctl << 1;
      data |= (slot->regs.ssctl >> 1) & 1;
      break;
   case 1:
      data |= (slot->regs.ssctl & 1) << 7;
      data |= slot->regs.lpctl << 5;
      data |= slot->regs.pcm8b << 4;
      data |= (slot->regs.sa & 0xf0000) >> 16;
      break;
   case 2:
      data |= (slot->regs.sa & 0xff00) >> 8;
      break;
   case 3:
      data |= slot->regs.sa & 0xff;
      break;
   case 4:
      data |= (slot->regs.lsa & 0xff00) >> 8;
      break;
   case 5:
      data |= slot->regs.lsa & 0xff;
      break;
   case 6:
      data |= (slot->regs.lea & 0xff00) >> 8;
      break;
   case 7:
      data |= slot->regs.lea & 0xff;
      break;
   case 8:
      data |= slot->regs.d2r << 3;
      data |= slot->regs.d1r >> 2;
      break;
   case 9:
      data |= slot->regs.d1r << 6;
      data |= slot->regs.hold << 5;
      data |= slot->regs.ar;
      break;
   case 10:
      data |= slot->regs.unknown1 << 7;
      data |= slot->regs.ls << 6;
      data |= slot->regs.krs << 2;
      data |= slot->regs.dl >> 3;
      break;
   case 11:
      data |= slot->regs.dl << 5;
      data |= slot->regs.rr;
      break;
   case 12:
      data |= slot->regs.unknown2 << 2;
      data |= slot->regs.si << 1;
      data |= slot->regs.sd;
      break;
   case 13:
      data |= slot->regs.tl;
      break;
   case 14:
      data |= slot->regs.mdl << 4;
      data |= slot->regs.mdxsl >> 2;
      break;
   case 15:
      data |= slot->regs.mdxsl << 6;
      data |= slot->regs.mdysl;
      break;
   case 16:
      data |= slot->regs.unknown3 << 7;
      data |= slot->regs.oct << 3;
      data |= slot->regs.unknown4 << 2;
      data |= slot->regs.fns >> 8;
      break;
   case 17:
      data |= slot->regs.fns;
      break;
   case 18:
      data |= slot->regs.re << 7;
      data |= slot->regs.lfof << 2;
      data |= slot->regs.plfows;
      break;
   case 19:
      data |= slot->regs.plfos << 5;
      data |= slot->regs.alfows << 3;
      data |= slot->regs.alfos;
      break;
   case 20:
      //nothing
      break;
   case 21:
      data |= slot->regs.unknown5 << 7;
      data |= slot->regs.isel << 3;
      data |= slot->regs.imxl;
      break;
   case 22:
      data |= slot->regs.disdl << 5;
      data |= slot->regs.dipan;
      break;
   case 23:
      data |= slot->regs.efsdl << 5;
      data |= slot->regs.efpan;
      break;
   }

   return data;
}

void scsp_slot_write_word(struct Scsp *s, u32 addr, u16 data)
{
   int slot_num = (addr >> 5) & 0x1f;
   struct Slot * slot = &s->slots[slot_num];
   u32 offset = (addr - (0x20 * slot_num));

   //SCSPLOG("Slot Write %d:%d\n", slot_num, addr);

   switch (offset >> 1)
   {
   case 0:
      slot->regs.kb = (data >> 11) & 1;//has to be done before keyonex

      if (data & (1 << 12)){
        keyonex(s);
      }

      slot->regs.sbctl = (data >> 9) & 3;
      slot->regs.ssctl = (data >> 7) & 3;
      slot->regs.lpctl = (data >> 5) & 3;
      slot->regs.pcm8b = (data >> 4) & 1;
      slot->regs.sa = (slot->regs.sa & 0xffff) | ((data & 0xf) << 16);
      break;
   case 1:
      slot->regs.sa = (slot->regs.sa & 0xf0000) | data;
      break;
   case 2:
      slot->regs.lsa = data;
      break;
   case 3:
      slot->regs.lea = data;
      break;
   case 4:
      slot->regs.d2r = data >> 11;
      slot->regs.d1r = (data >> 6) & 0x1f;
      slot->regs.hold = (data >> 5) & 1;
      slot->regs.ar = data & 0x1f;
      break;
   case 5:
      slot->regs.unknown1 = (data >> 15) & 1;
      slot->regs.ls = (data >> 14) & 1;
      slot->regs.krs = (data >> 10) & 0xf;
      slot->regs.dl = (data >> 5) & 0x1f;
      slot->regs.rr = data & 0x1f;
      break;
   case 6:
      slot->regs.unknown2 = (data >> 10) & 3;
      slot->regs.si = (data >> 9) & 1;
      slot->regs.sd = (data >> 8) & 1;
      slot->regs.tl = data & 0xff;
      break;
   case 7:
      slot->regs.mdl = (data >> 12) & 0xf;
      slot->regs.mdxsl = (data >> 6) & 0x3f;
      slot->regs.mdysl = data & 0x3f;
      break;
   case 8:
      slot->regs.unknown3 = (data >> 15) & 1;
      slot->regs.unknown4 = (data >> 10) & 1;
      slot->regs.oct = (data >> 11) & 0xf;
      slot->regs.fns = data & 0x7ff;
      break;
   case 9:
      slot->regs.re = (data >> 15) & 1;
      slot->regs.lfof = (data >> 10) & 0x1f;
      slot->regs.plfows = (data >> 8) & 3;
      slot->regs.plfos = (data >> 5) & 7;
      slot->regs.alfows = (data >> 3) & 3;
      slot->regs.alfos = data & 7;
      break;
   case 10:
      slot->regs.unknown5 = (data >> 7) & 1;
      slot->regs.isel = (data >> 3) & 0xf;
      slot->regs.imxl = data & 7;
      break;
   case 11:
      slot->regs.disdl = (data >> 13) & 7;
      slot->regs.dipan = (data >> 8) & 0x1f;
      slot->regs.efsdl = (data >> 5) & 7;
      slot->regs.efpan = data & 0x1f;
      break;
   default:
      break;
   }
}

u16 scsp_slot_read_word(struct Scsp *s, u32 addr)
{
   int slot_num = (addr >> 5) & 0x1f;
   struct Slot * slot = &s->slots[slot_num];
   u32 offset = (addr - (0x20 * slot_num));
   u16 data = 0;

   switch (offset >> 1)
   {
   case 0:
      //keyonex not stored
      data |= slot->regs.kb << 11;
      data |= slot->regs.sbctl << 9;
      data |= slot->regs.ssctl << 7;
      data |= slot->regs.lpctl << 5;
      data |= slot->regs.pcm8b << 4;
      data |= (slot->regs.sa >> 16) & 0xf;
      break;
   case 1:
      data = slot->regs.sa & 0xffff;
      break;
   case 2:
      data = slot->regs.lsa;
      break;
   case 3:
      data = slot->regs.lea;
      break;
   case 4:
      data |= slot->regs.d2r << 11;
      data |= slot->regs.d1r << 6;
      data |= slot->regs.hold << 5;
      data |= slot->regs.ar;
      break;
   case 5:
      data |= slot->regs.unknown1 << 15;
      data |= slot->regs.ls << 14;
      data |= slot->regs.krs << 10;
      data |= slot->regs.dl << 5;
      data |= slot->regs.rr;
      break;
   case 6:
      data |= slot->regs.unknown2 << 10;
      data |= slot->regs.si << 9;
      data |= slot->regs.sd << 8;
      data |= slot->regs.tl;
      break;
   case 7:
      data |= slot->regs.mdl << 12;
      data |= slot->regs.mdxsl << 6;
      data |= slot->regs.mdysl;
      break;
   case 8:
      data |= slot->regs.unknown3 << 15;
      data |= slot->regs.oct << 11;
      data |= slot->regs.unknown4 << 10;
      data |= slot->regs.fns;
      break;
   case 9:
      data |= slot->regs.re << 15;
      data |= slot->regs.lfof << 10;
      data |= slot->regs.plfows << 8;
      data |= slot->regs.plfos << 5;
      data |= slot->regs.alfows << 3;
      data |= slot->regs.alfos;
      break;
   case 10:
      data |= slot->regs.unknown5 << 7;
      data |= slot->regs.isel << 3;
      data |= slot->regs.imxl;
      break;
   case 11:
      data |= slot->regs.disdl << 13;
      data |= slot->regs.dipan << 8;
      data |= slot->regs.efsdl << 5;
      data |= slot->regs.efpan;
      break;
   }
   return data;
}

void get_panning(int pan, int * pan_val_l, int * pan_val_r)
{
   if (pan & 0x10)
   {
      //negative values
      *pan_val_l = 0;
      *pan_val_r = pan & 0xf;
   }
   else
   {
      *pan_val_l = pan & 0xf;
      *pan_val_r = 0;
   }
}

int get_sdl_shift(int sdl)
{
   if (sdl == 0)
      return 16;//-infinity
   else return (7 - sdl);
}

static void scsp_midi_tick(void);

void generate_sample(struct Scsp * s, int rbp, int rbl, s16 * out_l, s16* out_r, int mvol, s16 cd_in_l, s16 cd_in_r)
{
   int step_num = 0;
   int i = 0;
   int mvol_shift = 0;
   s32 outl32 = 0;
   s32 outr32 = 0;

   scsp_midi_tick();

   //run 32 steps to generate 1 full sample (512 clock cycles at 22579200hz)
   //7 operations happen simultaneously on different channels due to pipelining
   for (step_num = 0; step_num < 32; step_num++)
   {
      int last_step = (step_num - 6) & 0x1f;
      int debug_muted = 0;

      scsp_lfsr = (scsp_lfsr >> 1) | ((((scsp_lfsr >> 5) ^ scsp_lfsr) & 1) << 16);
      op1(&s->slots[step_num]);//phase, pitch lfo
      op2(&s->slots[(step_num - 1) & 0x1f],s);//address pointer, modulation data read
      op3(&s->slots[(step_num - 2) & 0x1f]);//waveform dram read
      op4(&s->slots[(step_num - 3) & 0x1f]);//interpolation, eg, amplitude lfo
      op5(&s->slots[(step_num - 4) & 0x1f]);//level calc 1
      op6(&s->slots[(step_num - 5) & 0x1f]);//level calc 2
      op7(&s->slots[(step_num - 6) & 0x1f],s);//sound stack write

      if (s->debug_mode)
      {
         if (scsp_debug_instrument_check_is_muted(s->slots[last_step].regs.sa))
            debug_muted = 1;
      }

      if (!debug_muted)
      {
         int disdl = get_sdl_shift(s->slots[last_step].regs.disdl);

         s16 disdl_applied = (s->slots[last_step].state.output >> disdl);

         s16 mixs_input = s->slots[last_step].state.output >>
            get_sdl_shift(s->slots[last_step].regs.imxl);

         int pan_val_l = 0, pan_val_r = 0;

         get_panning(s->slots[last_step].regs.dipan, &pan_val_l, &pan_val_r);

         outl32 = outl32 + ((disdl_applied >> pan_val_l));
         outr32 = outr32 + ((disdl_applied >> pan_val_r));
         scsp_dsp.mixs[s->slots[last_step].regs.isel] += (mixs_input * 16);
      }
   }

   scsp_dsp.rbp = rbp;
   scsp_dsp.rbl = rbl;

   scsp_dsp.exts[0] = cd_in_l;
   scsp_dsp.exts[1] = cd_in_r;

   // Les 128 pas s'exécutent à chaque échantillon, instructions nulles comprises : elles
   // font avancer le registre de décalage et terminent les accès mémoire en attente
   // (cœur MiSTer et Mednafen). S'arrêter au dernier pas non nul changeait le résultat.
   // ScspDspEchantillon s'arrête trois pas après le dernier non nul : même état au bit près.
   ScspDspEchantillon(&scsp_dsp, SoundRam);

   if (!scsp_dsp.mdec_ct){
     scsp_dsp.mdec_ct = (0x2000 << rbl);
   }
   scsp_dsp.mdec_ct--;

   for (i = 0; i < 16; i++)
      scsp_dsp.mixs[i] = 0;

   for (i = 0; i < 18; i++)//16,17 are exts0/1
   {
      int efsdl = get_sdl_shift(s->slots[i].regs.efsdl);
      s16 efsdl_applied = 0;

      int pan_val_l = 0, pan_val_r = 0;
      s16 panned_l = 0, panned_r = 0;

      if (i < 16)
        efsdl_applied = (scsp_dsp.efreg[i] >> efsdl);
      else if (i == 16)
        efsdl_applied = scsp_dsp.exts[0] >>  efsdl;
      else if (i == 17)
        efsdl_applied = scsp_dsp.exts[1] >>  efsdl;

      get_panning(s->slots[i].regs.efpan, &pan_val_l, &pan_val_r);

      panned_l = (efsdl_applied >> pan_val_l);
      panned_r = (efsdl_applied >> pan_val_r);

      outl32 = outl32 + panned_l;
      outr32 = outr32 + panned_r;
   }
   mvol_shift = 0xf - mvol;


   outl32 = outl32 >> mvol_shift;
   *out_l = min(SHRT_MAX, max(SHRT_MIN, outl32));
   outr32 = outr32 >> mvol_shift;
   *out_r = min(SHRT_MAX, max(SHRT_MIN, outr32));
}

void new_scsp_reset(struct Scsp* s)
{
   int slot_num;
   memset(s, 0, sizeof(struct Scsp));

   for (slot_num = 0; slot_num < 32; slot_num++)
   {
      s->slots[slot_num].state.attenuation = 0x3FF;
      s->slots[slot_num].state.envelope = RELEASE;
      s->slots[slot_num].state.num = slot_num;
   }

   fill_plfo_tables();
   fill_alfo_tables();

   memset(&scsp_dsp, 0, sizeof(ScspDsp));

   new_scsp_outbuf_pos = 0;
   new_scsp_cycles = 0;
}

////////////////////////////////////////////////////////////////


#define SCSP_FREQ         44100                                     // SCSP frequency


#define SCSP_MIDI_IN_EMP  0x01                                      // MIDI flags
#define SCSP_MIDI_IN_FUL  0x02
#define SCSP_MIDI_IN_OVF  0x04
#define SCSP_MIDI_OUT_EMP 0x08
#define SCSP_MIDI_OUT_FUL 0x10

#define SCSP_ENV_RELEASE  3                                         // Envelope phase


#define SCSP_ENV_HB       10                                        // Env counter int part
#define SCSP_ENV_LB       10                                        // Env counter float part

#define SCSP_LFO_HB       10                                        // LFO counter int part
#define SCSP_LFO_LB       10                                        // LFO counter float part

#define SCSP_ENV_LEN      (1 << SCSP_ENV_HB)                        // Env table len
#define SCSP_ENV_MASK     (SCSP_ENV_LEN - 1)                        // Env table mask


#define SCSP_LFO_LEN      (1 << SCSP_LFO_HB)                        // LFO table len
#define SCSP_LFO_MASK     (SCSP_LFO_LEN - 1)                        // LFO table mask

#define SCSP_ENV_DS       (SCSP_ENV_LEN << SCSP_ENV_LB)             // Env Decay Start
#define SCSP_ENV_AE       (SCSP_ENV_DS - 1)                         // Env Attack End
#define SCSP_ENV_DE       (((2 * SCSP_ENV_LEN) << SCSP_ENV_LB) - 1) // Env Decay End

#define SCSP_ATTACK_R     (u32) (8 * 44100)
#define SCSP_DECAY_R      (u32) (12 * SCSP_ATTACK_R)

////////////////////////////////////////////////////////////////

typedef struct slot_t
{
  u8 swe;      // stack write enable
  u8 sdir;     // sound direct
  u8 pcm8b;    // PCM sound format

  u8 sbctl;    // source bit control
  u8 ssctl;    // sound source control
  u8 lpctl;    // loop control

  u8 key;      // KEY_ state
  u8 keyx;     // still playing regardless the KEY_ state (hold, decay)

  s8 *buf8;    // sample buffer 8 bits
  s16 *buf16;  // sample buffer 16 bits

  u32 fcnt;    // phase counter
  u32 finc;    // phase step adder
  u32 finct;   // non adjusted phase step

  s32 ecnt;    // envelope counter
  s32 *einc;    // envelope current step adder
  s32 einca;   // envelope step adder for attack
  s32 eincd;   // envelope step adder for decay 1
  s32 eincs;   // envelope step adder for decay 2
  s32 eincr;   // envelope step adder for release
  s32 ecmp;    // envelope compare to raise next phase
  u32 ecurp;   // envelope current phase (attack / decay / release ...)
  s32 env;     // envelope multiplier (at time of last update)

  void (*enxt)(struct slot_t *);  // envelope function pointer for next phase event

  u32 lfocnt;   // lfo counter
  s32 lfoinc;   // lfo step adder

  u32 sa;       // start address
  u32 lsa;      // loop start address
  u32 lea;      // loop end address

  s32 tl;       // total level
  s32 sl;       // sustain level

  s32 ar;       // attack rate
  s32 dr;       // decay rate
  s32 sr;       // sustain rate
  s32 rr;       // release rate

  s32 *arp;     // attack rate table pointer
  s32 *drp;     // decay rate table pointer
  s32 *srp;     // sustain rate table pointer
  s32 *rrp;     // release rate table pointer

  u32 krs;      // key rate scale

  s32 *lfofmw;  // lfo frequency modulation waveform pointer
  s32 *lfoemw;  // lfo envelope modulation waveform pointer
  u8 lfofms;    // lfo frequency modulation sensitivity
  u8 lfoems;    // lfo envelope modulation sensitivity
  u8 fsft;      // frequency shift (used for freq lfo)

  u8 mdl;       // modulation level
  u8 mdx;       // modulation source X
  u8 mdy;       // modulation source Y

  u8 imxl;      // input sound level
  u8 disll;     // direct sound level left
  u8 dislr;     // direct sound level right
  u8 efsll;     // effect sound level left
  u8 efslr;     // effect sound level right

  u8 eghold;    // eg type envelope hold
  u8 lslnk;     // loop start link (start D1R when start loop adr is reached)

  // NOTE: Previously there were u8 pads here to maintain 4-byte alignment.
  //       There are current 22 u8's in this struct and 1 u16. This makes 24
  //       bytes, so there are no pads at the moment.
  //
  //       I'm not sure this is at all necessary either, but keeping this note
  //       in case.
} slot_t;

typedef struct scsp_t
{
  u32 mem4b;            // 4mbit memory
  u32 mvol;             // master volume

  u32 rbl;              // ring buffer lenght
  u32 rbp;              // ring buffer address (pointer)

  u32 mslc;             // monitor slot
  u32 ca;               // call address
  u32 sgc;              // phase
  u32 eg;               // envelope

  u32 dmea;             // dma memory address start
  u32 drga;             // dma register address start
  u32 dmfl;             // dma flags (direction / gate 0 ...)
  u32 dmlen;            // dma transfer len

  u8 midinbuf[4];       // midi in buffer
  u8 midoutbuf[4];      // midi out buffer
  u8 midincnt;          // midi in buffer size
  u8 midoutcnt;         // midi out buffer size
  u8 midflag;           // midi flag (empty, full, overflow ...)
  u8 midflag2;          // midi flag 2 (here only for alignement)

  s32 timacnt;          // timer A counter
  u32 timasd;           // timer A step diviser
  s32 timbcnt;          // timer B counter
  u32 timbsd;           // timer B step diviser
  s32 timccnt;          // timer C counter
  u32 timcsd;           // timer C step diviser

  u32 scieb;            // allow sound cpu interrupt
  u32 scipd;            // pending sound cpu interrupt

  u32 scilv0;           // IL0 M68000 interrupt pin state
  u32 scilv1;           // IL1 M68000 interrupt pin state
  u32 scilv2;           // IL2 M68000 interrupt pin state

  u32 mcieb;            // allow main cpu interrupt
  u32 mcipd;            // pending main cpu interrupt

  u8 *scsp_ram;         // scsp ram pointer
  void (*mintf)(void);  // main cpu interupt function pointer
  void (*sintf)(u32);   // sound cpu interrupt function pointer

  s32 stack[32 * 2];    // two last generation slot output (SCSP STACK)
  slot_t slot[32];      // 32 slots
} scsp_t;

////////////////////////////////////////////////////////////////

static s32 scsp_env_table[SCSP_ENV_LEN * 2];  // envelope curve table (attack & decay)

static s32 scsp_lfo_sawt_e[SCSP_LFO_LEN];     // lfo sawtooth waveform for envelope
static s32 scsp_lfo_squa_e[SCSP_LFO_LEN];     // lfo square waveform for envelope
static s32 scsp_lfo_tri_e[SCSP_LFO_LEN];      // lfo triangle waveform for envelope
static s32 scsp_lfo_noi_e[SCSP_LFO_LEN];      // lfo noise waveform for envelope

static s32 scsp_lfo_sawt_f[SCSP_LFO_LEN];     // lfo sawtooth waveform for frequency
static s32 scsp_lfo_squa_f[SCSP_LFO_LEN];     // lfo square waveform for frequency
static s32 scsp_lfo_tri_f[SCSP_LFO_LEN];      // lfo triangle waveform for frequency
static s32 scsp_lfo_noi_f[SCSP_LFO_LEN];      // lfo noise waveform frequency

static s32 scsp_attack_rate[0x40 + 0x20];     // envelope step for attack
static s32 scsp_decay_rate[0x40 + 0x20];      // envelope step for decay
static s32 scsp_null_rate[0x20];              // null envelope step

static s32 scsp_lfo_step[32];                 // directly give the lfo counter step

static s32 scsp_tl_table[256];                // table of values for total level attentuation

static u8 scsp_reg[0x1000];

static u8 *scsp_isr;
static u8 *scsp_ccr;
static u8 *scsp_dcr;

static scsp_t   scsp;                         // SCSP structure

#define CDDA_NUM_BUFFERS	2*75

static union {
   u8 data[CDDA_NUM_BUFFERS*2352];
} cddabuf;
static unsigned int cdda_next_in=0;               // Next sector buffer offset to receive into
static u32 cdda_out_left;                       // Bytes of CDDA left to output

////////////////////////////////////////////////////////////////


//////////////////////////////////////////////////////////////////////////////

static int scsp_mute_flags = 0;
static int scsp_volume = 100;
static bool thread_running = false;
static int scsp_sample_count = 0;
static int scsp_checktime = 0;
////////////////////////////////////////////////////////////////
// Misc

static int
scsp_round (double val)
{
  return (int)(val + 0.5);
}


////////////////////////////////////////////////////////////////
// Interrupts

/* Interruptions (d'après SCSP.sv de MiSTer, décembre 2026).
   - Vers le 68000 : le niveau est un état, recalculé à chaque changement de SCIPD, SCIEB
     ou SCILV, et il retombe à 0 (Mimas ne faisait que le monter : le 68000 restait
     interrompu après son acquittement). C'est le niveau du bit en attente et autorisé le
     plus prioritaire, dans l'ordre 10, 8, 7, 6, 5, 4 (MiSTer), lu dans SCILV0-2 au rang du
     bit (rang 7 pour les bits 7 à 10). Les bits 9 et 3 à 0 (MIDI, entrées externes), que
     MiSTer n'émule pas, viennent ensuite dans cet ordre : PROVISOIRE. Mednafen combine les
     niveaux autrement (OU des trois lignes) : MiSTer l'emporte. Le 68000 prend un
     autovecteur (SCAVEC_N = cycle d'acquittement).
   - Vers la SCU : la ligne vaut (MCIPD & MCIEB) != 0 ; la SCU ne voit que son front
     montant (SCU.sv : SCSP_REQ = !IRQS_N & IRQS_N_OLD). Mimas envoyait une demande à
     chaque bit levé, même quand la ligne était déjà active.
   - Bit 5 de SCIPD et MCIPD (interruption logicielle) : écrire 1 la lève, écrire 0 est sans
     effet (manuel ST-077, table 4.38, clair ; Mednafen d'accord) ; MiSTer recopie le bit écrit.
   Règle de Francois (6 décembre 2026, soir) : le manuel fait foi ; s'il n'est pas clair, MiSTer ;
   s'il est clair mais que MiSTer et Mednafen sont d'accord contre lui, MiSTer et Mednafen.
   Priorités entre interruptions en attente : le manuel n'en dit rien, on suit MiSTer. */
static u32 scsp_irq_level = 0;   /* niveau présenté au 68000 */
static int scsp_main_line = 0;   /* ligne d'interruption vers la SCU */

void scsp_check_interrupt() {
  static const u8 order[11] = { 10, 8, 7, 6, 5, 4, 9, 3, 2, 1, 0 };
  const u32 pend = scsp.scipd & scsp.scieb;
  u32 level = 0;
  int i;
  for (i = 0; i < 11; i++)
  {
    const u32 b = order[i];
    if (pend & (1u << b))
    {
      const u32 r = b > 7 ? 7 : b;
      level = ((scsp.scilv0 >> r) & 1) | (((scsp.scilv1 >> r) & 1) << 1) | (((scsp.scilv2 >> r) & 1) << 2);
      break;
    }
  }
  if (level != scsp_irq_level)
  {
    scsp_irq_level = level;
    scsp.sintf(level);
  }
}

static void scsp_check_main_interrupt(void)
{
  const int line = (scsp.mcipd & scsp.mcieb & 0x7FF) != 0;
  if (line && !scsp_main_line)
  {
    SCSPLOG ("scsp main interrupt %.4X\n", scsp.mcipd & scsp.mcieb);
    scsp.mintf();
  }
  scsp_main_line = line;
}

void scsp_main_interrupt (u32 id)
{
  scsp.mcipd |= id;
  WRITE_THROUGH (scsp.mcipd);
  scsp_check_main_interrupt();
}

void scsp_sound_interrupt (u32 id)
{
  scsp.scipd |= id;
  WRITE_THROUGH (scsp.scipd);
  scsp_check_interrupt();
}

////////////////////////////////////////////////////////////////
// Direct Memory Access
// 100412h	DMEA[15:1] -
// 100414h	DMEA[19:16]	DRGA[11:1] -
// 100416h - GA	DI	EX	DTLG[11:1]
static void scsp_dma_transfert(void);
static void snd_dma_lance(void);
static s64 snd_dma_fin = -1;    /* DMA du SCSP en cours : date de sa fin (horloge du 68000) ; -1 aucun */

static void
scsp_dma (void)
{
  if (snd_dma_fin >= 0) return;   /* SCSP.sv : CR7 ne s'écrit pas pendant un DMA */
  snd_dma_lance();
}

/* Le transfert, fait d'un coup à la fin du DMA (PROVISOIRE : SCSP.sv le fait mot à mot aux cycles
   de la mémoire que l'arbitre lui donne ; ni le 68000 ni la SCU ne touchent d'ordinaire la zone
   pendant le DMA), puis DEXE retombe et l'interruption de fin part. */
static void
scsp_dma_transfert (void)
{
  if (scsp.dmfl & 0x20)
    {
      // dsp -> scsp_ram
      SCSPLOG ("scsp dma: scsp_ram(%08lx) <- reg(%08lx) * %08lx\n",
               scsp.dmea, scsp.drga, scsp.dmlen);
      // registres (DRGA) vers la mémoire du son (DMEA) ; DGATE écrit des zéros (Mednafen, RunDMA)
      u32 from = scsp.drga;
      u32 to = scsp.dmea;
      u32 cnt = scsp.dmlen>>1;
      for (int i = 0; i < cnt; i++) {
        u16 val = scsp_r_w(NULL, NULL, from);
        if (scsp.dmfl & 0x40) val = 0;
        SoundRamWriteWord(NULL, SoundRam, to, val);
        from += 2;
        to += 2;
      }

    }
  else
    {
      // scsp_ram -> dsp
      SCSPLOG ("scsp dma: scsp_ram(%08lx) -> reg(%08lx) * %08lx\n",
               scsp.dmea, scsp.drga, scsp.dmlen);
      u32 from = scsp.dmea;
      u32 to = scsp.drga;
      u32 cnt = scsp.dmlen>>1;
      for (int i = 0; i < cnt; i++) {
        u16 val = SoundRamReadWord(NULL, SoundRam, from);
        if (scsp.dmfl & 0x40) val = 0;
        scsp_w_w(NULL, NULL, to,val);
        from += 2;
        to += 2;
      }
    }
  scsp.dmfl &= ~0x10;
  scsp_ccr[0x16 ^ 3] &= 0xE0;

  scsp_sound_interrupt (0x10);
  scsp_main_interrupt (0x10);
}

////////////////////////////////////////////////////////////////
// Key ON/OFF event handler

/*
   Envelope Events Handler

   Max EG level = 0x3FF      /|\
                            / | \
                           /  |  \_____
   Min EG level = 0x000 __/   |  |    |\___
                          A   D1 D2   R
*/

////////////////////////////////////////////////////////////////
// Slot Access

////////////////////////////////////////////////////////////////
// SCSP Access

static void
scsp_set_b (u32 a, u8 d)
{
  if ((a != 0x408) && (a != 0x41D))
    {
      //SCSPLOG("scsp : reg %.2X = %.2X\n", a & 0x3F, d);
    }

  /* registres communs relus par scsp_get_b/w à l'adresse masquée (0x00-0x3F) : l'écriture était
     rangée à l'adresse entière (0x400-0x43F, donc hors de scsp_ccr, dans la zone de MPRO) et
     DEXE, RBL/RBP, DMEA... ne se relisaient pas (le DMA instantané le cachait) */
  scsp_ccr[(a & 0x3F) ^ 3] = d;

  switch (a & 0x3F)
    {
    case 0x00: // MEM4MB/DAC18B
      scsp.mem4b = (d >> 1) & 0x1;
      if (scsp.mem4b)
        {
          M68K->SetFetch(0x000000, 0x080000, (pointer)SoundRam);
        }
      else
        {
          M68K->SetFetch(0x000000, 0x040000, (pointer)SoundRam);
          M68K->SetFetch(0x040000, 0x080000, (pointer)SoundRam);
          M68K->SetFetch(0x080000, 0x0C0000, (pointer)SoundRam);
          M68K->SetFetch(0x0C0000, 0x100000, (pointer)SoundRam);
        }
      return;

    case 0x01: // VER/MVOL
      scsp.mvol = d & 0xF;
      return;

    case 0x02: // RBL(high bit)
      scsp.rbl = (scsp.rbl & 1) | ((d & 1) << 1);
      return;

    case 0x03: // RBL(low bit)/RBP
      scsp.rbl = (scsp.rbl & 2) | ((d >> 7) & 1);
      scsp.rbp = (d & 0x7F);
      return;

    case 0x07: // MOBUF
      scsp_midi_out_send(d);
      return;

    case 0x08: // MSLC
      scsp.mslc = (d >> 3) & 0x1F;
      scsp_update_monitor ();
      return;

    case 0x12: // DMEAL(high byte)
      scsp.dmea = (scsp.dmea & 0x700FE) | (d << 8);
      return;

    case 0x13: // DMEAL(low byte)
      scsp.dmea = (scsp.dmea & 0x7FF00) | (d & 0xFE);
      return;

    case 0x14: // DMEAH(high byte)
      scsp.dmea = (scsp.dmea & 0xFFFE) | ((d & 0x70) << 12);
      scsp.drga = (scsp.drga & 0xFE) | ((d & 0xF) << 8);
      return;

    case 0x15: // DMEAH(low byte)
      scsp.drga = (scsp.drga & 0xF00) | (d & 0xFE);
      return;

    case 0x16: // DGATE/DDIR/DEXE/DTLG(upper 4 bits)
      scsp.dmlen = (scsp.dmlen & 0xFE) | ((d & 0xF) << 8);
      if ((scsp.dmfl = d & 0xF0) & 0x10) scsp_dma ();
      return;

    case 0x17: // DTLG(lower byte)
      scsp.dmlen = (scsp.dmlen & 0xF00) | (d & 0xFE);
      return;

    case 0x18: // TACTL
      scsp.timasd = d & 7;
      return;

    case 0x19: // TIMA
      scsp.timacnt = d << 8;
      return;

    case 0x1A: // TBCTL
      scsp.timbsd = d & 7;
      return;

    case 0x1B: // TIMB
      scsp.timbcnt = d << 8;
      return;

    case 0x1C: // TCCTL
      scsp.timcsd = d & 7;
      return;

    case 0x1D: // TIMC
      scsp.timccnt = d << 8;
      return;

    case 0x1E: // SCIEB(high byte)
    {
      scsp.scieb = (scsp.scieb & 0xFF) | (d << 8);
      scsp_check_interrupt();
      return;
    }
    case 0x1F: // SCIEB(low byte)
    {
      scsp.scieb = (scsp.scieb & 0x700) | d;
      scsp_check_interrupt();
      return;
    }
    case 0x21: // SCIPD(low byte) : 1 au bit 5 lève l'interruption, 0 est sans effet (manuel ST-077, table 4.38 ; Mednafen)
      scsp.scipd |= (d & 0x20);
      scsp_check_interrupt();
      return;

    case 0x22: // SCIRE(high byte)
      scsp.scipd &= ~(d << 8);
      scsp_check_interrupt();
      return;

    case 0x23: // SCIRE(low byte)
      scsp.scipd &= ~(u32)d;
      scsp_check_interrupt();
      return;

    case 0x25: // SCILV0
      scsp.scilv0 = d;
      scsp_check_interrupt();
      return;

    case 0x27: // SCILV1
      scsp.scilv1 = d;
      scsp_check_interrupt();
      return;

    case 0x29: // SCILV2
      scsp.scilv2 = d;
      scsp_check_interrupt();
      return;

    case 0x2A: // MCIEB(high byte)
      scsp.mcieb = (scsp.mcieb & 0xFF) | ((d & 7) << 8);
      scsp_check_main_interrupt();
      return;

    case 0x2B: // MCIEB(low byte)
      scsp.mcieb = (scsp.mcieb & 0x700) | d;
      scsp_check_main_interrupt();
      return;

    case 0x2D: // MCIPD(low byte) : 1 au bit 5 lève l'interruption, 0 est sans effet (manuel ST-077, table 4.38 ; Mednafen)
      scsp.mcipd |= (d & 0x20);
      scsp_check_main_interrupt();
      return;

    case 0x2E: // MCIRE(high byte)
      scsp.mcipd &= ~(d << 8);
      scsp_check_main_interrupt();
      return;

    case 0x2F: // MCIRE(low byte)
      scsp.mcipd &= ~(u32)d;
      scsp_check_main_interrupt();
      return;
    }
}

static void
scsp_set_w (u32 a, u16 d)
{
  if ((a != 0x418) && (a != 0x41A) && (a != 0x422))
    {
      //SCSPLOG("scsp : reg w %.2X = %.4X\n", a & 0x3E, d);
    }

  //SCSPLOG("SCSP REG WRITE WORD: addr=%08X, val = %04X\n",a,d);

  *(u16 *)&scsp_ccr[(a & 0x3E) ^ 2] = d;   /* voir scsp_set_b */

  switch (a & 0x3E)
    {
    case 0x00: // MEM4MB/DAC18B/VER/MVOL
      scsp.mem4b = (d >> 9) & 0x1;
      scsp.mvol = d & 0xF;
      if (scsp.mem4b)
        {
          M68K->SetFetch(0x000000, 0x080000, (pointer)SoundRam);
        }
      else
        {
          M68K->SetFetch(0x000000, 0x040000, (pointer)SoundRam);
          M68K->SetFetch(0x040000, 0x080000, (pointer)SoundRam);
          M68K->SetFetch(0x080000, 0x0C0000, (pointer)SoundRam);
          M68K->SetFetch(0x0C0000, 0x100000, (pointer)SoundRam);
        }
      return;

    case 0x02: // RBL/RBP
      scsp.rbl = (d >> 7) & 3;
      scsp.rbp = (d & 0x7F);

      return;

    case 0x06: // MOBUF
      scsp_midi_out_send(d & 0xFF);
      return;

    case 0x08: // MSLC
      scsp.mslc = (d >> 11) & 0x1F;
      scsp_update_monitor();
      return;

    case 0x12: // DMEAL
      scsp.dmea = (scsp.dmea & 0x70000) | (d & 0xFFFE);
      return;

    case 0x14: // DMEAH/DRGA
      scsp.dmea = (scsp.dmea & 0xFFFE) | ((d & 0x7000) << 4);
      scsp.drga = d & 0xFFE;
      return;

    case 0x16: // DGATE/DDIR/DEXE/DTLG
      scsp.dmlen = d & 0xFFE;
      if ((scsp.dmfl = ((d >> 8) & 0xF0)) & 0x10) scsp_dma ();
      return;

    case 0x18: // TACTL/TIMA
      scsp.timasd = (d >> 8) & 7;
      scsp.timacnt = (d & 0xFF) << 8;
      return;

    case 0x1A: // TBCTL/TIMB
      scsp.timbsd = (d >> 8) & 7;
      scsp.timbcnt = (d & 0xFF) << 8;
      return;

    case 0x1C: // TCCTL/TIMC
      scsp.timcsd = (d >> 8) & 7;
      scsp.timccnt = (d & 0xFF) << 8;
      return;

    case 0x1E: // SCIEB
    {
      scsp.scieb = d & 0x7FF;
      scsp_check_interrupt();
      return;
    }
    case 0x20: // SCIPD : 1 au bit 5 lève l'interruption, 0 est sans effet (manuel ST-077, table 4.38)
      scsp.scipd |= (d & 0x20);
      scsp_check_interrupt();
      return;

    case 0x22: // SCIRE
      scsp.scipd &= ~d;
      scsp_check_interrupt();
      return;

    case 0x24: // SCILV0
      scsp.scilv0 = d & 0xFF;
      scsp_check_interrupt();
      return;

    case 0x26: // SCILV1
      scsp.scilv1 = d & 0xFF;
      scsp_check_interrupt();
      return;

    case 0x28: // SCILV2
      scsp.scilv2 = d & 0xFF;
      scsp_check_interrupt();
      return;

    case 0x2A: // MCIEB
      scsp.mcieb = d & 0x7FF;
      scsp_check_main_interrupt();
      return;

    case 0x2C: // MCIPD : 1 au bit 5 lève l'interruption, 0 est sans effet (manuel ST-077, table 4.38)
      scsp.mcipd |= (d & 0x20);
      scsp_check_main_interrupt();
      return;

    case 0x2E: // MCIRE
      scsp.mcipd &= ~d;
      scsp_check_main_interrupt();
      return;
    }
}

static u8
scsp_get_b (u32 a)
{
  a &= 0x3F;

  if ((a != 0x09) && (a != 0x21))
    {
      SCSPLOG("r_b s %.2X\n", a);
    }
//  if (a == 0x09) SCSPLOG("r_b scsp 09 = %.2X\n", ((scsp.slot[scsp.mslc].fcnt >> (SCSP_FREQ_LB + 12)) & 0x1) << 7);

  switch (a)
    {
    case 0x01: // VER/MVOL
      scsp_ccr[a ^ 3] &= 0x0F;
      break;

    case 0x04: // Midi flags register
      return scsp.midflag;

    case 0x05: // MIBUF
      return scsp_midi_in_read();

    case 0x07: // MOBUF : écriture seule (Mednafen), la sortie se vide au rythme du MIDI
      return 0;

    case 0x08: // CA(highest 3 bits)
      return (scsp.ca >> 8);

    case 0x09: // CA(lowest bit)/SGC/EG
      return (scsp.ca & 0xE0) | (scsp.sgc << 5) | scsp.eg;

    case 0x1E: // SCIEB(high byte)
      return (scsp.scieb >> 8);

    case 0x1F: // SCIEB(low byte)
      return scsp.scieb;

    case 0x20: // SCIPD(high byte)
      return (scsp.scipd >> 8);

    case 0x21: // SCIPD(low byte)
      return scsp.scipd;

    case 0x2C: // MCIPD(high byte)
      return (scsp.mcipd >> 8);

    case 0x2D: // MCIPD(low byte)
      return scsp.mcipd;
    }

  return scsp_ccr[a ^ 3];
}

static u16
scsp_get_w (u32 a)
{
  a &= 0x3E;

  if ((a != 0x20) && (a != 0x08))
    {
      SCSPLOG("r_w scsp : reg %.2X\n", a * 2);
    }

  switch (a)
    {
    case 0x00: // MEM4MB/DAC18B/VER/MVOL
      *(u16 *)&scsp_ccr[a ^ 2] &= 0xFF0F;
      break;

    case 0x04: // Midi flags/MIBUF
    {
      u16 d = (scsp.midflag << 8); // this needs to be done to keep midfi status before midi in read
      d |= scsp_midi_in_read();
      return d;
    }

    case 0x06: // MOBUF : écriture seule
      return 0;

    case 0x08: // CA/SGC/EG
      return (scsp.ca & 0x780) | (scsp.sgc << 5) | scsp.eg;

    case 0x18: // TACTL
      return (scsp.timasd << 8);

    case 0x1A: // TBCTL
      return (scsp.timbsd << 8);

    case 0x1C: // TCCTL
      return (scsp.timcsd << 8);

    case 0x1E: // SCIEB
      return scsp.scieb;

    case 0x20: // SCIPD
      return scsp.scipd;

    case 0x22:
      return scsp.scipd;

    case 0x2C: // MCIPD
      return scsp.mcipd;
    default:
      SCSPLOG("SCSP: unasined read %08X\n",a );
    }

  return *(u16 *)&scsp_ccr[a ^ 2];
}

void
scsp_update_monitor(void)
{
   // Mednafen (SlotMonitorData) : CA = bits 15-12 de la position, SGC = phase (0 attaque à 3
   // relâchement), EG = 5 bits hauts du niveau (0 pendant l'attaque tenue par EGHOLD, ou avec EGBP)
   struct Slot *m = &new_scsp.slots[scsp.mslc];
   scsp.ca = m->state.sample_offset >> 5;
   scsp.sgc = (m->state.envelope - 1) & 3;
   scsp.eg = ((m->state.envelope == ATTACK && m->regs.hold) || m->regs.unknown1) ? 0 : (m->state.attenuation >> 5);
#ifdef PSP
   WRITE_THROUGH(scsp.ca);
   WRITE_THROUGH(scsp.sgc);
   WRITE_THROUGH(scsp.eg);
#endif
}

/* Minuteries A, B, C. Le manuel ST-077 n'est pas cohérent : sa formule donne
   (FFH - TIM) cycles, mais sa table 4.37 donne 1 cycle au plus court et 256 au plus long,
   soit (100H - TIM) ; MiSTer et Mednafen comptent tous deux (100H - TIM) : c'est le choix
   (règle : manuel pas clair, MiSTer, confirmé par Mednafen). D'après SCSP.sv : un compteur d'échantillons commun
   (CNT, 7 bits) donne les cadences 1, 2, 4... 128 échantillons ; TIMx (8 bits, rangé dans
   timxcnt << 8) avance au top choisi par TxCTL, et l'interruption est levée quand il passe
   de FF à 00. Mimas levait l'interruption en arrivant à FF, avec un diviseur propre à
   chaque minuterie. */
static INLINE int scsp_timer_tick(s32 *cnt, u32 sd, u32 ce)
{
   int ovf;
   if (!(ce >> sd & 1)) return 0;
   ovf = ((*cnt >> 8) & 0xFF) == 0xFF;
   *cnt = ((((*cnt >> 8) + 1) & 0xFF) << 8);
   return ovf;
}

void
scsp_update_timer (u32 len)
{
   while (len--)
   {
      const u32 c = (u32)scsp_sample_count & 0x7F;
      u32 ce = 1, k, pend = 0x400;
      for (k = 1; k < 8; k++) if ((c & ((1u << k) - 1)) == 0) ce |= 1u << k;
      scsp_sample_count++;
      if (scsp_timer_tick(&scsp.timacnt, scsp.timasd, ce)) pend |= 0x40;
      if (scsp_timer_tick(&scsp.timbcnt, scsp.timbsd, ce)) pend |= 0x80;
      if (scsp_timer_tick(&scsp.timccnt, scsp.timcsd, ce)) pend |= 0x100;
      scsp.scipd |= pend;
      scsp.mcipd |= pend;
      scsp_check_interrupt();
      scsp_check_main_interrupt();
   }
}

////////////////////////////////////////////////////////////////
// MIDI

void
scsp_midi_out_send (u8 data)
{
  scsp.midflag &= ~SCSP_MIDI_OUT_EMP;

  if (scsp.midoutcnt > 3) return;

  scsp.midoutbuf[scsp.midoutcnt++] = data;

  if (scsp.midoutcnt > 3) scsp.midflag |= SCSP_MIDI_OUT_FUL;
}

u8
scsp_midi_in_read (void)
{
  u8 data;

  scsp.midflag &= ~(SCSP_MIDI_IN_OVF | SCSP_MIDI_IN_FUL);

  if (scsp.midincnt > 0)
    {
      if (scsp.midincnt > 1)
        {
          scsp_sound_interrupt(0x8);
          scsp_main_interrupt(0x8);
        }
      else
        {
          scsp.midflag |= SCSP_MIDI_IN_EMP;
        }

      data = scsp.midinbuf[0];

      switch ((--scsp.midincnt) & 3)
        {
        case 1:
          scsp.midinbuf[0] = scsp.midinbuf[1];
          break;

        case 2:
          scsp.midinbuf[0] = scsp.midinbuf[1];
          scsp.midinbuf[1] = scsp.midinbuf[2];
          break;

        case 3:
          scsp.midinbuf[0] = scsp.midinbuf[1];
          scsp.midinbuf[1] = scsp.midinbuf[2];
          scsp.midinbuf[2] = scsp.midinbuf[3];
          break;
        }

      return data;
    }

  return 0xFF;
}

u8
scsp_midi_out_read (void)
{
  u8 data;

  scsp.midflag &= ~SCSP_MIDI_OUT_FUL;

  if (scsp.midoutcnt > 0)
    {
      if (scsp.midoutcnt == 1)
        {
          scsp.midflag |= SCSP_MIDI_OUT_EMP;
          scsp_sound_interrupt(0x200);
          scsp_main_interrupt(0x200);
        }

      data = scsp.midoutbuf[0];

      switch (--scsp.midoutcnt & 3)
        {
        case 1:
          scsp.midoutbuf[0] = scsp.midoutbuf[1];
          break;

        case 2:
          scsp.midoutbuf[0] = scsp.midoutbuf[1];
          scsp.midoutbuf[1] = scsp.midoutbuf[2];
          break;

        case 3:
          scsp.midoutbuf[0] = scsp.midoutbuf[1];
          scsp.midoutbuf[1] = scsp.midoutbuf[2];
          scsp.midoutbuf[2] = scsp.midoutbuf[3];
          break;
        }

      return data;
    }

  return 0xFF;
}

// Sortie MIDI au rythme de la ligne (31 250 bit/s, 10 bits par octet) selon Mednafen (MIDI_Run) : 32/45
// de bit par échantillon ; l'octet suivant part dès que le précédent est sorti, la sortie est vide (MOEMP,
// interruption 200H) quand le dernier quitte la file. PROVISOIRE : compteurs hors des sauvegardes d'état.
static void scsp_midi_tick(void)
{
  static u32 diviseur, bits;
  u8 data;
  diviseur += 32;
  if (diviseur < 45)
    return;
  diviseur -= 45;
  if (!bits && scsp.midoutcnt)
    {
      bits = 10;
      data = scsp_midi_out_read();
#ifdef USE_SCSPMIDI
      SNDCore->MidiOut(data);
#else
      (void)data;
#endif
    }
  if (bits)
    bits--;
}

////////////////////////////////////////////////////////////////
// Access

void FASTCALL
scsp_w_b (SH2_struct *context, UNUSED u8* m, u32 a, u8 d)
{
  ScspExactSync(context);
  if (context) g_sh2_sound_access.reg_w++;
  if (hz_sh2_side()) { hz_sh2_write(1, 1, a, d); return; }
  a &= 0xFFF;

  if (a < 0x400)
    {
      scsp_isr[a ^ 3] = d;
      scsp_slot_write_byte(&new_scsp, a, d);
      FLUSH_SCSP ();
      return;
    }
  else if (a < 0x600)
    {
      if (a < 0x440)
        {
          scsp_set_b (a, d);
          FLUSH_SCSP ();
          return;
        }
    }
  else if (a < 0x700)
    {

    }
  else if (a >= 0x700 && a < 0x780)
  {
    u32 address = (a - 0x700)>>1;
    u16 current_val = (scsp_dsp.coef[address]<<3);
    if((a & 0x1) == 0){
      scsp_dsp.coef[address] = ((current_val & 0x00FF) | (u16)d<<8)>>3;
    }
    else{
      scsp_dsp.coef[address] = ((current_val & 0xFF00) | (u16)d)>>3;
    }
    return;
  }
  else if (a >= 0x780 && a < 0x7C0){
    u32 address = (a - 0x780)>>1;
    u16 current_val = scsp_dsp.madrs[address];
    if ((a & 0x1) == 0){
      scsp_dsp.madrs[address] = (current_val & 0x00FF) | (u16)d << 8;
    }
    else{
      scsp_dsp.madrs[address] = (current_val & 0xFF00) | (u16)d;
    }
    return;
  }
  else if (a >= 0x800 && a < 0xC00){
    u32 address = (a - 0x800) / 8;
    u64 current_val = scsp_dsp.mpro[address];

    switch (a & 0xf)
    {
    case 0:
    case 8:
      scsp_dsp.mpro[address] = (current_val & 0x00ffffffffffffff) | (u64)d << (u64)56;
      break;
    case 1:
    case 9:
      scsp_dsp.mpro[address] = (current_val & 0xff00ffffffffffff) | (u64)d << (u64)48;
      break;
    case 2:
    case 10:
      scsp_dsp.mpro[address] = (current_val & 0xffff00ffffffffff) | (u64)d << (u64)40;
      break;
    case 3:
    case 11:
      scsp_dsp.mpro[address] = (current_val & 0xffffff00ffffffff) | (u64)d << (u64)32;
      break;
    case 4:
    case 12:
      scsp_dsp.mpro[address] = (current_val & 0xffffffff00ffffff) | (u64)d << (u64)24;
      break;
    case 5:
    case 13:
      scsp_dsp.mpro[address] = (current_val & 0xffffffffff00ffff) | (u64)d << (u64)16;
      break;
    case 6:
    case 14:
      scsp_dsp.mpro[address] = (current_val & 0xffffffffffff00ff) | (u64)d << (u64)8;
      break;
    case 7:
    case 15:
      scsp_dsp.mpro[address] = (current_val & 0xffffffffffffff00) | (u64)d;
      break;
    default:
      break;
    }
    /* MiSTer (DSP_MPRO_SET) : le pas n'exécute son instruction qu'une fois son dernier mot écrit */
    if ((a & 6) == 6) scsp_dsp.mpro_set[address] = 1;
    return;
  }
  else if (a > 0xC00 && a <= 0xee2)
    {
      SCSPLOG("WARNING: scsp dsp internal w_w to %08lx w/ %04x\n", a, d);
      a &= 0x3ff;
      scsp_dcr[a ^ 3] = d;
      return;
    }

  SCSPLOG("WARNING: scsp w_b to %08lx w/ %02x\n", a, d);
}

////////////////////////////////////////////////////////////////

void FASTCALL
scsp_w_w (SH2_struct *context, UNUSED u8* m, u32 a, u16 d)
{
  ScspExactSync(context);
  if (context) g_sh2_sound_access.reg_w++;
  if (hz_sh2_side()) { hz_sh2_write(1, 2, a, d); return; }
  if (a & 1)
    {
      SCSPLOG ("ERROR: scsp w_w misaligned : %.8X\n", a);
    }

  a &= 0xFFE;

  if (a < 0x400)
    {
      *(u16 *)&scsp_isr[a ^ 2] = d;
      scsp_slot_write_word(&new_scsp, a, d);
      FLUSH_SCSP ();
      return;
    }
  else if (a < 0x600)
    {
      if (a < 0x440)
        {
          scsp_set_w (a, d);
          FLUSH_SCSP ();
          return;
        }
    }
  else if (a >= 0x700 && a < 0x780)
  {
     u32 address = (a - 0x700) / 2;
     scsp_dsp.coef[address] = d >> 3;//lower 3 bits seem to be discarded
     return;
  }
  else if (a >= 0x780 && a < 0x7BF)
  {
     u32 address = (a&0x3F) / 2;
     scsp_dsp.madrs[address] = d;
     return;
  }else if (a >= 0x800 && a < 0xC00)
  {
     u32 address = (a - 0x800) / 8;
     u64 current_val = scsp_dsp.mpro[address];

     switch (a & 0xf)
     {
     case 0:
     case 8:
       scsp_dsp.mpro[address] = (current_val & 0x0000ffffffffffff) | (u64)d << (u64)48;
       break;
     case 2:
     case 0xa:
        scsp_dsp.mpro[address] = (current_val & 0xffff0000ffffffff) | (u64)d << (u64)32;
        break;
     case 4:
     case 0xc:
        scsp_dsp.mpro[address] = (current_val  & 0xffffffff0000ffff) | (u64)d << (u64)16;
        break;
     case 6:
     case 0xe:
        scsp_dsp.mpro[address] = (current_val & 0xffffffffffff0000) | d;
        scsp_dsp.mpro_set[address] = 1;   /* MiSTer : instruction armée par son dernier mot */
        break;
     default:
        break;
     }
     scsp_dsp.updated = 1;
     return;
  }
  else if (a < 0xee4)
    {
      SCSPLOG("WARNING: scsp dsp internal w_w to %08lx w/ %04x\n", a, d);
      a &= 0x3ff;
      *(u16 *)&scsp_dcr[a ^ 2] = d;
      return;
    }

  SCSPLOG ("WARNING: scsp w_w to %08lx w/ %04x\n", a, d);
}

////////////////////////////////////////////////////////////////

void FASTCALL
scsp_w_d (SH2_struct *context, UNUSED u8* m, u32 a, u32 d)
{
  ScspExactSync(context);
  if (context) g_sh2_sound_access.reg_w++;
  if (hz_sh2_side()) { hz_sh2_write(1, 4, a, d); return; }
  if (a & 3)
    {
      SCSPLOG ("ERROR: scsp w_d misaligned : %.8X\n", a);
    }

  a &= 0xFFC;

  if (a < 0x400)
    {
      *(u16 *)&scsp_isr[a ^ 2] = d >> 16;
      scsp_slot_write_word(&new_scsp, a + 0, d >> 16);
      *(u16 *)&scsp_isr[(a + 2) ^ 2] = d & 0xffff;
      scsp_slot_write_word(&new_scsp, a + 2, d & 0xffff);
      FLUSH_SCSP ();
      return;
    }
  else if (a < 0x600)
    {
      if (a < 0x440)
        {
          scsp_set_w (a + 0, d >> 16);
          scsp_set_w (a + 2, d & 0xFFFF);
          FLUSH_SCSP ();
          return;
        }
    }
  else if (a >= 0x600)
    {
      /* bus du SCSP sur 16 bits : un mot long fait deux accès mot (Mednafen, MiSTer SCSP.sv). Avant,
         les mots longs vers le DSP (COEF, MADRS, MPRO) allaient dans un tableau à part et se relisaient
         à 0 : Tunnel B1 écrit COEF 0-1 par mot long et attend de les relire (boucle sans fin). */
      scsp_w_w (context, m, a + 0, d >> 16);
      scsp_w_w (context, m, a + 2, d & 0xFFFF);
      return;
    }

  SCSPLOG ("WARNING: scsp w_d to %08lx w/ %08lx\n", a, d);
}

////////////////////////////////////////////////////////////////

u8 FASTCALL
scsp_r_b (SH2_struct *context, UNUSED u8* m, u32 a)
{
  ScspExactSync(context);
  if (context) g_sh2_sound_access.reg_r++;
  if (hz_sh2_side()) ScspHorizonIdle();  /* état du SCSP lu au rendez-vous */
  a &= 0xFFF;

  if (a < 0x400)
    {
      return scsp_slot_read_byte(&new_scsp, a);
    }
  else if (a < 0x600)
    {
      if (a < 0x440) return scsp_get_b(a);
    }
  else if (a < 0x700)
    {

    }
  else if (a < 0xC00)
    {
      /* COEF, MADRS, MPRO : octet du mot lu (Mednafen) */
      const u16 w = scsp_r_w (context, m, a & ~1);
      return (a & 1) ? (w & 0xFF) : (w >> 8);
    }
  else if (a >= 0xEC0 && a <= 0xEDF){
    u16 val = scsp_dsp.efreg[ (a>>1) & 0x1F];
    if( (a&0x01) == 0){
      return val >> 8;
    }else{
      return val & 0xFF;
     }
  }
  else if (a < 0xee4)
    {

    }

  SCSPLOG("WARNING: scsp r_b to %08lx\n", a);

  return 0;
}

////////////////////////////////////////////////////////////////

u16 FASTCALL
scsp_r_w (SH2_struct *context, UNUSED u8* m, u32 a)
{
  ScspExactSync(context);
  if (context) g_sh2_sound_access.reg_r++;
  if (hz_sh2_side()) ScspHorizonIdle();  /* état du SCSP lu au rendez-vous */
  if (a & 1)
    {
      SCSPLOG ("ERROR: scsp r_w misaligned : %.8X\n", a);
    }

  a &= 0xFFE;

  if (a < 0x400)
    {
      return scsp_slot_read_word(&new_scsp, a);
    }
  else if (a < 0x600)
    {
      if (a < 0x440) return scsp_get_w (a);
    }
  else if (a < 0x700)
    {
      u32 addr = a - 0x600;
      return new_scsp.sound_stack[(addr / 2) & 0x3f];
    }
  else if (a >= 0x700 && a < 0x780)
  {
     u32 address = (a - 0x700) / 2;
     return scsp_dsp.coef[address] << 3;
  }
  else if (a >= 0x780 && a < 0x7C0)
  {
     /* 32 MADRS de 780H à 7BEH (MASA sur 5 bits ; Mednafen, MiSTer SCSP.sv) : 7A0H-7BEH ne sont pas un
        miroir de 780H-79EH (Tunnel B1 écrit puis relit toute la zone et bouclait) */
     u32 address = (a - 0x780) / 2;
     return scsp_dsp.madrs[address];
  }
  else if (a >= 0x800 && a < 0xC00)
  {
    u32 address = (a - 0x800) / 8;

    switch (a & 0xf)
    {
    case 0:
    case 8:
      return (scsp_dsp.mpro[address] >> (u64)48) & 0xffff;
      break;
    case 2:
    case 0xa:
      return (scsp_dsp.mpro[address] >> (u64)32) & 0xffff;
      break;
    case 4:
    case 0xc:
      return (scsp_dsp.mpro[address] >> (u64)16) & 0xffff;
      break;
    case 6:
    case 0xe:
      return scsp_dsp.mpro[address] & 0xffff;
      break;
    default:
      break;
    }
  } else if (a >= 0xE80 && a <= 0xEBF){
    if (!(a & 0x2)){
      return scsp_dsp.mixs[((a & 0x3F) >> 2)]&0x00000F;
    }
    else{
      return (scsp_dsp.mixs[((a & 0x3F) >> 2)]>>4)&0xFFFF;
    }
  }else if (a >= 0xEC0 && a <= 0xEDF){
    return scsp_dsp.efreg[ (a>>1) & 0x1F];
  }else if (a == 0xee0) {
    return scsp_dsp.exts[0];
  }else if (a == 0xee2) {
    return scsp_dsp.exts[1];
  }

  SCSPLOG ("WARNING: scsp r_w to %08lx\n", a);

  return 0;
}

////////////////////////////////////////////////////////////////

u32 FASTCALL
scsp_r_d (SH2_struct *context, UNUSED u8* m, u32 a)
{
  ScspExactSync(context);
  if (context) g_sh2_sound_access.reg_r++;
  if (hz_sh2_side()) ScspHorizonIdle();  /* état du SCSP lu au rendez-vous */
  if (a & 3)
    {
      SCSPLOG ("ERROR: scsp r_d misaligned : %.8X\n", a);
    }

  a &= 0xFFC;

  if (a < 0x400)
    {
      return (scsp_slot_read_word(&new_scsp, a + 0) << 16) | scsp_slot_read_word(&new_scsp, a + 2);
    }
  else if (a < 0x600)
    {
      if (a < 0x440) return (scsp_get_w (a + 0) << 16) | scsp_get_w (a + 2);
    }
  else if (a >= 0x600)
    {
      /* deux accès mot, comme l'écriture (voir scsp_w_d) */
      const u32 hi = scsp_r_w (context, m, a + 0);
      return (hi << 16) | scsp_r_w (context, m, a + 2);
    }

  SCSPLOG("WARNING: scsp r_d to %08lx\n", a);

  return 0;
}

////////////////////////////////////////////////////////////////
// Interface

void
scsp_shutdown (void)
{

}

void
scsp_reset (void)
{
  slot_t *slot;

  memset(scsp_reg, 0, 0x1000);

  scsp.mem4b     = 0;
  scsp.mvol      = 0;
  scsp.rbl       = 0;
  scsp.rbp       = 0;
  scsp.mslc      = 0;
  scsp.ca        = 0;

  scsp.dmea      = 0;
  scsp.drga      = 0;
  scsp.dmfl      = 0;
  scsp.dmlen     = 0;

  scsp.midincnt  = 0;
  scsp.midoutcnt = 0;
  scsp.midflag   = SCSP_MIDI_IN_EMP | SCSP_MIDI_OUT_EMP;
  scsp.midflag2  = 0;

  scsp.timacnt   = 0;   /* MiSTer : registres remis à 0 */
  scsp.timbcnt   = 0;
  scsp.timccnt   = 0;
  scsp_sample_count = 0; /* compteur des cadences des minuteries (CNT de MiSTer) */
  scsp.timasd    = 0;
  scsp.timbsd    = 0;
  scsp.timcsd    = 0;

  scsp.mcieb     = 0;
  scsp.mcipd     = 0;
  scsp.scieb     = 0;
  scsp.scipd     = 0;
  scsp.scilv0    = 0;
  scsp.scilv1    = 0;
  scsp.scilv2    = 0;
  scsp_main_line = 0;
  if (scsp_irq_level != 0) { scsp_irq_level = 0; if (scsp.sintf) scsp.sintf(0); }

  for(slot = &(scsp.slot[0]); slot < &(scsp.slot[32]); slot++)
    {
      memset(slot, 0, sizeof(slot_t));
      slot->ecnt = SCSP_ENV_DE;       // slot off
      slot->ecurp = SCSP_ENV_RELEASE;
      slot->dislr = slot->disll = 31; // direct level sound off
      slot->efslr = slot->efsll = 31; // effect level sound off

		// Make sure lfofmw/lfoemw have sane values
		slot->lfofmw = scsp_lfo_sawt_f;
		slot->lfoemw = scsp_lfo_sawt_e;
    }

    new_scsp_reset(&new_scsp);
}

void
scsp_init (u8 *scsp_ram, void (*sint_hand)(u32), void (*mint_hand)(void))
{
  u32 i, j;
  double x;

  scsp_shutdown ();

  scsp_isr = &scsp_reg[0x0000];
  scsp_ccr = &scsp_reg[0x0400];
  scsp_dcr = &scsp_reg[0x0700];

  scsp.scsp_ram = scsp_ram;
  scsp.sintf = sint_hand;
  scsp.mintf = mint_hand;

  for (i = 0; i < SCSP_ENV_LEN; i++)
    {
      // Attack Curve (x^7 ?)
      x = pow (((double)(SCSP_ENV_MASK - i) / (double)SCSP_ENV_LEN), 7);
      x *= (double)SCSP_ENV_LEN;
      scsp_env_table[i] = SCSP_ENV_MASK - (s32)x;

      // Decay curve (x = linear)
      x = pow (((double)i / (double)SCSP_ENV_LEN), 1);
      x *= (double)SCSP_ENV_LEN;
      scsp_env_table[i + SCSP_ENV_LEN] = SCSP_ENV_MASK - (s32)x;
    }

  for (i = 0, j = 0; i < 32; i++)
    {
      j += 1 << (i >> 2);

      // lfo freq
      x = (SCSP_FREQ / 256.0) / (double)j;

      // converting lfo freq in lfo step
      scsp_lfo_step[31 - i] = scsp_round(x * ((double)SCSP_LFO_LEN /
                                              (double)SCSP_FREQ) *
                                         (double)(1 << SCSP_LFO_LB));
    }

  // Calculate LFO (modulation) values
  for (i = 0; i < SCSP_LFO_LEN; i++)
    {
      // Envelope modulation
      scsp_lfo_sawt_e[i] = SCSP_LFO_MASK - i;

      if (i < (SCSP_LFO_LEN / 2))
        scsp_lfo_squa_e[i] = SCSP_LFO_MASK;
      else
        scsp_lfo_squa_e[i] = 0;

      if (i < (SCSP_LFO_LEN / 2))
        scsp_lfo_tri_e[i] = SCSP_LFO_MASK - (i * 2);
      else
        scsp_lfo_tri_e[i] = (i - (SCSP_LFO_LEN / 2)) * 2;

      scsp_lfo_noi_e[i] = rand() & SCSP_LFO_MASK;

      // Frequency modulation
      scsp_lfo_sawt_f[(i + 512) & SCSP_LFO_MASK] = i - (SCSP_LFO_LEN / 2);

      if (i < (SCSP_LFO_LEN / 2))
        scsp_lfo_squa_f[i] = SCSP_LFO_MASK - (SCSP_LFO_LEN / 2) - 128;
      else
        scsp_lfo_squa_f[i] = 0 - (SCSP_LFO_LEN / 2) + 128;

      if (i < (SCSP_LFO_LEN / 2))
        scsp_lfo_tri_f[(i + 768) & SCSP_LFO_MASK] = (i * 2) -
                                                    (SCSP_LFO_LEN / 2);
      else
        scsp_lfo_tri_f[(i + 768) & SCSP_LFO_MASK] =
          (SCSP_LFO_MASK - ((i - (SCSP_LFO_LEN / 2)) * 2)) -
          (SCSP_LFO_LEN / 2) + 1;

      scsp_lfo_noi_f[i] = scsp_lfo_noi_e[i] - (SCSP_LFO_LEN / 2);
    }

  for(i = 0; i < 4; i++)
    {
      scsp_attack_rate[i] = 0;
      scsp_decay_rate[i] = 0;
    }

  for(i = 0; i < 60; i++)
    {
      x = 1.0 + ((i & 3) * 0.25);                  // bits 0-1 : x1.00, x1.25, x1.50, x1.75
      x *= (double)(1 << ((i >> 2)));              // bits 2-5 : shift bits (x2^0 - x2^15)
      x *= (double)(SCSP_ENV_LEN << SCSP_ENV_LB);  // adjust for table scsp_env_table

      scsp_attack_rate[i + 4] = scsp_round(x / (double)SCSP_ATTACK_R);
      scsp_decay_rate[i + 4] = scsp_round(x / (double)SCSP_DECAY_R);

      if (scsp_attack_rate[i + 4] == 0) scsp_attack_rate[i + 4] = 1;
      if (scsp_decay_rate[i + 4] == 0) scsp_decay_rate[i + 4] = 1;
    }

  scsp_attack_rate[63] = SCSP_ENV_AE;
  scsp_decay_rate[61] = scsp_decay_rate[60];
  scsp_decay_rate[62] = scsp_decay_rate[60];
  scsp_decay_rate[63] = scsp_decay_rate[60];

  for(i = 64; i < 96; i++)
    {
      scsp_attack_rate[i] = scsp_attack_rate[63];
      scsp_decay_rate[i] = scsp_decay_rate[63];
      scsp_null_rate[i - 64] = 0;
    }
  for(i = 0; i < 256; i++)
    scsp_tl_table[i] = scsp_round(pow(10, ((double)i * -0.3762) / 20) * 1024.0);

  scsp_reset();
  g_scsp_ready = YabThreadCreateSem(0);
  g_cpu_ready = YabThreadCreateSem(0);
  g_scsp_set_cyc_mtx = YabThreadCreateMutex();
  g_scsp_set_cond_mtx = YabThreadCreateMutex();
  g_scsp_set_cyc_cond  = YabThreadCreateCond();

  /* Par défaut le 68000 et le SCSP avancent dans la boucle principale, entrelacés
     avec les SH-2 (ScspSyncRun) : l'émulation est alors déterministe. L'ancien fil
     d'exécution reste disponible pour comparaison (MIMAS_SCSP_THREAD=1). */
  /* Mode horizons par défaut (fil son parallèle et déterministe) ; MIMAS_SCSP_SYNC=1 :
     tout dans la boucle principale ; MIMAS_SCSP_THREAD=1 : ancien fil non déterministe. */
  /* Décembre 2026 : mode exact par défaut (voir « Mode exact » plus bas) ; le fil son
     par horizons d'une ligne reste disponible (MIMAS_SCSP_MODE=horizons) pour comparer. */
  {
    const char *m = getenv("MIMAS_SCSP_MODE");
    const int horizons = (m != NULL && strcmp(m, "horizons") == 0) || getenv("MIMAS_SCSP_HORIZON") != NULL;
    g_scsp_sync = (getenv("MIMAS_SCSP_THREAD") == NULL);
    g_scsp_horizon = g_scsp_sync && horizons && (getenv("MIMAS_SCSP_SYNC") == NULL);
    g_scsp_exact = g_scsp_sync && !g_scsp_horizon && (getenv("MIMAS_SCSP_SYNC") == NULL);
  }
  thread_running = true;
  if (!g_scsp_sync) YabThreadStart(YAB_THREAD_SCSP, ScspAsynMainCpu, NULL);
  if (g_scsp_horizon) {
    if (SoundRamSh2 == NULL) SoundRamSh2 = (u8*)calloc(1, 0x80000);
    hz_copy_dirty = 1;
    hz_defer_output = 1;
    YabThreadStart(YAB_THREAD_SCSP, ScspHorizonThread, NULL);
  }
}

//////////////////////////////////////////////////////////////////////////////
// Yabause specific
//////////////////////////////////////////////////////////////////////////////

u8 *SoundRam = NULL;
ScspInternal *ScspInternalVars;
static SoundInterface_struct *SNDCore = NULL;
extern SoundInterface_struct *SNDCoreList[];

struct sounddata
{
  u32 *data32;
} scspchannel[2];

static u32 scspsoundlen;        // Samples to output per frame
static u32 scsplines;           // Lines per frame
static u32 scspsoundbufs;       // Number of "scspsoundlen"-sample buffers
static u32 scspsoundbufsize;    // scspsoundlen * scspsoundbufs
static u32 scspsoundgenpos;     // Offset of next byte to generate
static u32 scspsoundoutleft;    // Samples not yet sent to host driver

static int
scsp_alloc_bufs (void)
{
  if (scspchannel[0].data32)
    free(scspchannel[0].data32);
  scspchannel[0].data32 = NULL;
  if (scspchannel[1].data32)
    free(scspchannel[1].data32);
  scspchannel[1].data32 = NULL;

  scspchannel[0].data32 = (u32 *)calloc(scspsoundbufsize, sizeof(u32));
  if (scspchannel[0].data32 == NULL)
    return -1;
  scspchannel[1].data32 = (u32 *)calloc(scspsoundbufsize, sizeof(u32));
  if (scspchannel[1].data32 == NULL)
    return -1;

  return 0;
}

static u8 IsM68KRunning;

/* Horloge du son : celle du 68000 (m68kbus.h, cycles à 11,2896 MHz), qui avance aussi quand le
   68000 est arrêté. Le 68000 exécute des instructions entières et chaque accès au bus a sa
   date ; un échantillon (256 cycles) est produit à sa date, au milieu d'une instruction s'il
   le faut (événement de m68kbus) : ses minuteries et ses interruptions tombent au cycle près. */
static s64 snd_prochain = 256;  /* date du prochain échantillon */
static s64 snd_evt = -1;        /* date de l'échantillon en cours de production ; -1 en dehors */
static s64 snd_cible = 0;       /* modes fil et synchrone : date visée, cumulée */
static void snd_programme(void);
void new_scsp_run_sample(void);

/* Bus de la mémoire du son (scspbus.c, portage de l'arbitrage de SCSP.sv validé par
   tests/scsp-bus) : chaque accès du 68000 y prend ses états d'attente, la SCU (SH-2) son
   créneau, le DMA les siens. Temps : demi-cycles du 68000 ; les échantillons commencent aux
   multiples de 256 cycles de son horloge. MIMAS_SCSP_BUS=0 : pas d'attente (mesures). */
static ScspBus snd_bus;
static int snd_bus_actif = 1;
static void snd_bus_scu_dma(int ecriture, int n);
static int snd_refresh = 1;

/* Cycles de la mémoire pris dans l'échantillon qui commence à h : voix s aux cycles 4 (s + 2) + 1
   et + 3 (modulo 128) tant que son enveloppe est sous 3C0H (MiSTer, Mednafen ; le manuel dit 3FFH) ;
   pas impair k du DSP qui lit ou écrit (et dont l'instruction est armée) au cycle k + 25. */
static void snd_occupation(int64_t h, ScspBusMasque *pcm, ScspBusMasque *dsp)
{
  int k;
  (void)h;
  memset(pcm, 0, sizeof *pcm);
  memset(dsp, 0, sizeof *dsp);
  for (k = 0; k < 32; k++)
    if (new_scsp.slots[k].state.attenuation < 0x3C0) {
      const unsigned i = (unsigned)(4 * (k + 2) + 1) & 127, j = (i + 2) & 127;
      pcm->m[i >> 5] |= 1u << (i & 31);
      pcm->m[j >> 5] |= 1u << (j & 31);
    }
  for (k = 1; k < 128; k += 2) {
    union ScspDspInstruction inst;
    inst.all = scsp_dsp.mpro[k];
    if (scsp_dsp.mpro_set[k] && (inst.part.mrd || inst.part.mwt)) {
      const unsigned i = (unsigned)(k + 25) & 127;
      dsp->m[i >> 5] |= 1u << (i & 31);
    }
  }
}

/* Début d'un cycle de bus du 68000 (m68kbus : appelé 2 cycles après son début, avant l'accès) :
   états d'attente donnés par l'arbitre. AS tombe un demi-cycle après le début du cycle. */
static int snd_acces_68k;     /* l'accès en cours vient du 68000 (écriture de DEXE) */
static int snd_bus_68k(uint32_t adr, int ecriture, int taille, int fc)
{
  int64_t a, dt;
  int reg;
  (void)fc;
  if (!snd_bus_actif || (taille & M68KBUS_SUITE_RMW)) return 0;
  a = 2 * (M68kBusNow() - 2) + 1;
  reg = ((adr >> 20) & 0xF) != 0;   /* SCSP.sv : 000000H-0FFFFFH mémoire, au-delà registres */
  dt = ecriture ? ScspBus68kEcriture(&snd_bus, a, reg) : ScspBus68kLecture(&snd_bus, a, reg);
  return dt > a + 1 ? (int)((dt - a - 1) / 2) : 0;
}
static void snd_run_to(s64 t);

//////////////////////////////////////////////////////////////////////////////

static u32 FASTCALL
c68k_byte_read (const u32 adr)
{
  u32 rtn = 0;
  if (adr < 0x100000) {
    if (adr < 0x80000) {
      rtn = SoundRamReadByte(NULL, SoundRam, adr);
    }
  }
  else
    rtn = scsp_r_b(NULL, NULL, adr);
  return rtn;
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL
c68k_byte_write (const u32 adr, u32 data)
{
  snd_acces_68k = 1;
  if (adr < 0x100000){
	 if (adr < 0x80000) {
	    SoundRamWriteByte(NULL, SoundRam, adr, data);
	}
  }
  else{
    scsp_w_b(NULL, NULL, adr, data);
  }
  snd_acces_68k = 0;
}

//////////////////////////////////////////////////////////////////////////////

/* exported to m68kd.c */
u32 FASTCALL
c68k_word_read (const u32 adr)
{
  u32 rtn = 0;
  if (adr < 0x100000) {
	if (adr < 0x80000) {
	    rtn = SoundRamReadWord(NULL, SoundRam, adr);
	}
  }
  else
    rtn = scsp_r_w(NULL, NULL, adr);
  return rtn;
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL
c68k_word_write (const u32 adr, u32 data)
{
  snd_acces_68k = 1;
  if (adr < 0x100000){
	if (adr < 0x80000) {
	    SoundRamWriteWord(NULL, SoundRam, adr, data);
	}
  }
  else{
    scsp_w_w(NULL, NULL, adr, data);
  }
  snd_acces_68k = 0;
}

//////////////////////////////////////////////////////////////////////////////

static void
c68k_interrupt_handler (u32 level)
{
  /* Niveau présenté sur IPL0-2, à sa date : celle de l'échantillon en cours (minuteries), sinon
     l'horloge du 68000 (accès du 68000 lui-même, ou d'un SH-2 après rattrapage du son). Le
     68000 le voit 4 cycles plus tard (m68kbus.cpp, d'après FX68K). */
  M68kBusSetIPLAt((int)level, snd_evt >= 0 ? snd_evt : M68kBusNow());
}

//////////////////////////////////////////////////////////////////////////////

static void
scu_interrupt_handler (void)
{
  // send interrupt to scu
  if (g_scsp_horizon && tls_sound_thread) { hz_pending_irq++; return; }  /* remise au rendez-vous */
  ScuSendSoundRequest ();
}

//////////////////////////////////////////////////////////////////////////////

u8 FASTCALL
SoundRamReadByte (SH2_struct *context, u8* mem, u32 addr)
{
  ScspExactSync(context);
  if (!context) snd_bus_scu_dma(0, 1);   /* DMA de la SCU : cycles de la mémoire pris */
  if (context) g_sh2_sound_access.ram_r++;
  if (hz_sh2_side()) {
    addr &= 0x7FFFF;
    if (hz_sh2_mem4b == 0) addr &= 0x1FFFF;
    return T2ReadByte(SoundRamSh2, addr);
  }
  addr &= 0x7FFFF;
  u8 val = 0;

  // If mem4b is set, mirror ram every 256k
  if (scsp.mem4b == 0)
    addr &= 0x1FFFF;

  val = T2ReadByte(mem, addr);
  return val;
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL
SoundRamWriteByte (SH2_struct *context, u8* mem, u32 addr, u8 val)
{
  ScspExactSync(context);
  if (!context) snd_bus_scu_dma(1, 1);   /* DMA de la SCU : cycles de la mémoire pris */
  if (context) g_sh2_sound_access.ram_w++;
  if (hz_sh2_side()) {
    addr &= 0x7FFFF;
    if (hz_sh2_mem4b == 0) addr &= 0x1FFFF;
    T2WriteByte(SoundRamSh2, addr, val);
    hz_sh2_write(0, 1, addr, val);
    return;
  }
  addr &= 0x7FFFF;

  // If mem4b is set, mirror ram every 256k
  if (scsp.mem4b == 0)
    addr &= 0x1FFFF;

  T2WriteByte (mem, addr, val);
  M68K->WriteNotify (addr, 1);
  if (hz_snd_logging()) hz_log_push(&hz_snd_log, 0, 1, addr, val);
}

//////////////////////////////////////////////////////////////////////////////

// From CPU
static int mem_access_counter = 0;
void SyncSh2And68k(SH2_struct *context){
  if (IsM68KRunning) {
    // Memory Access cycle = 128 times per 44.1Khz
    // 28437500 / 4410 / 128 = 50
    /* bus partagé (g_bus_arb : mode exact, référence à un cycle) : l'attente de la mémoire du son
       est comptée par les créneaux du SCSP (scspSlotWait, sh2core.c) */
    (void)0;   /* plus de +50 cycles par accès : créneaux du SCSP comptés par scspSlotWait (sh2core.c), tous modes */

    if (!g_scsp_horizon && mem_access_counter++ >= 128) {
      YabThreadYield();
      mem_access_counter = 0;
    }
  }
}

u16 FASTCALL
SoundRamReadWord (SH2_struct *context, u8* mem, u32 addr)
{
  ScspExactSync(context);
  if (!context) snd_bus_scu_dma(0, 1);   /* DMA de la SCU : cycles de la mémoire pris */
  if (context) g_sh2_sound_access.ram_r++;
  if (hz_sh2_side()) {
    addr &= 0xFFFFF;
    if (hz_sh2_mem4b == 0) addr &= 0x1FFFF;
    else if (addr > 0x7FFFF) return 0xFFFF;
    if (context != NULL) SyncSh2And68k(context);
    return T2ReadWord(SoundRamSh2, addr);
  }
  addr &= 0xFFFFF;
  u16 val = 0;

  if (scsp.mem4b == 0)
    addr &= 0x1FFFF;
  else if (addr > 0x7FFFF)
    return 0xFFFF;

  //SCSPLOG("SoundRamReadLong %08X:%08X time=%d", addr, val, MSH2->cycles);
  if (context != NULL) SyncSh2And68k(context);

  val = T2ReadWord (mem, addr);

  return val;

}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL
SoundRamWriteWord (SH2_struct *context, u8* mem, u32 addr, u16 val)
{
  ScspExactSync(context);
  if (!context) snd_bus_scu_dma(1, 1);   /* DMA de la SCU : cycles de la mémoire pris */
  if (context) g_sh2_sound_access.ram_w++;
  if (hz_sh2_side()) {
    addr &= 0xFFFFF;
    if (hz_sh2_mem4b == 0) addr &= 0x1FFFF;
    else if (addr > 0x7FFFF) return;
    T2WriteWord(SoundRamSh2, addr, val);
    hz_sh2_write(0, 2, addr, val);
    return;
  }
  addr &= 0xFFFFF;

  // If mem4b is set, mirror ram every 256k
  if (scsp.mem4b == 0)
    addr &= 0x1FFFF;
  else if (addr > 0x7FFFF)
    return;

  //SCSPLOG("SoundRamWriteWord %08X:%04X", addr, val);
  T2WriteWord (mem, addr, val);
  M68K->WriteNotify (addr, 2);
  if (hz_snd_logging()) hz_log_push(&hz_snd_log, 0, 2, addr, val);
}

//////////////////////////////////////////////////////////////////////////////

u32 FASTCALL
SoundRamReadLong (SH2_struct *context, u8* mem, u32 addr)
{
  ScspExactSync(context);
  if (!context) snd_bus_scu_dma(0, 2);   /* DMA de la SCU : cycles de la mémoire pris */
  if (context) g_sh2_sound_access.ram_r++;
  if (hz_sh2_side()) {
    addr &= 0xFFFFF;
    if (context != NULL) SyncSh2And68k(context);
    if (hz_sh2_mem4b == 0) addr &= 0x1FFFF;
    else if (addr > 0x7FFFF) return 0xFFFFFFFF;
    return T2ReadLong(SoundRamSh2, addr);
  }
  addr &= 0xFFFFF;
  u32 val;

  // If mem4b is set, mirror ram every 256k
  if (scsp.mem4b == 0)
    addr &= 0x1FFFF;
  else if (addr > 0x7FFFF) {
     val = 0xFFFFFFFF;
     if (context != NULL) SyncSh2And68k(context);
     return val;
  }

  //SCSPLOG("SoundRamReadLong %08X:%08X time=%d PC=%08X", addr, val, MSH2->cycles, MSH2->regs.PC);
  if (context != NULL) SyncSh2And68k(context);

  val = T2ReadLong(mem, addr);

  return val;

}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL
SoundRamWriteLong (SH2_struct *context, u8* mem, u32 addr, u32 val)
{
  ScspExactSync(context);
  if (!context) snd_bus_scu_dma(1, 2);   /* DMA de la SCU : cycles de la mémoire pris */
  if (context) g_sh2_sound_access.ram_w++;
  if (hz_sh2_side()) {
    addr &= 0xFFFFF;
    if (hz_sh2_mem4b == 0) addr &= 0x1FFFF;
    else if (addr > 0x7FFFF) return;
    T2WriteLong(SoundRamSh2, addr, val);
    hz_sh2_write(0, 4, addr, val);
    return;
  }
  addr &= 0xFFFFF;
  //u32 pre_cycle = m68kcycle;

  // If mem4b is set, mirror ram every 256k
  if (scsp.mem4b == 0)
    addr &= 0x1FFFF;
  else if (addr > 0x7FFFF)
    return;

  //SCSPLOG("SoundRamWriteLong %08X:%08X", addr, val);
  T2WriteLong (mem, addr, val);
  M68K->WriteNotify (addr, 4);
  if (hz_snd_logging()) hz_log_push(&hz_snd_log, 0, 4, addr, val);

}

//////////////////////////////////////////////////////////////////////////////

int
ScspInit (int coreid)
{
  int i;

  if ((SoundRam = T2MemoryInit (0x80000)) == NULL)
    return -1;

  if ((ScspInternalVars = (ScspInternal *)calloc(1, sizeof(ScspInternal))) == NULL)
    return -1;

  if (M68K->Init () != 0)
    return -1;

  M68K->SetReadB (c68k_byte_read);
  M68K->SetReadW (c68k_word_read);
  M68K->SetWriteB (c68k_byte_write);
  M68K->SetWriteW (c68k_word_write);

  M68K->SetFetch (0x000000, 0x040000, (pointer)SoundRam);
  M68K->SetFetch (0x040000, 0x080000, (pointer)SoundRam);
  M68K->SetFetch (0x080000, 0x0C0000, (pointer)SoundRam);
  M68K->SetFetch (0x0C0000, 0x100000, (pointer)SoundRam);

  IsM68KRunning = 0;

  scsp_init (SoundRam, &c68k_interrupt_handler, &scu_interrupt_handler);
  ScspInternalVars->scsptiming1 = 0;
  ScspInternalVars->scsptiming2 = 0;

  for (i = 0; i < MAX_BREAKPOINTS; i++)
    ScspInternalVars->codebreakpoint[i].addr = 0xFFFFFFFF;
  ScspInternalVars->numcodebreakpoints = 0;
  ScspInternalVars->BreakpointCallBack = NULL;
  ScspInternalVars->inbreakpoint = 0;

  M68kBusSetNow(0);
  snd_prochain = 256; snd_cible = 0; snd_evt = -1; snd_dma_fin = -1;
  { const char *e = getenv("MIMAS_SCSP_BUS"); snd_bus_actif = !(e && e[0] == '0'); }
  { const char *e = getenv("MIMAS_SCSP_REFRESH"); snd_refresh = !(e && e[0] == '0'); }
  /* rafraîchissement du manuel (2 cycles par échantillon) ; PROVISOIRE : leur place ;
     MIMAS_SCSP_REFRESH=0 : sans, comme MiSTer (comparaisons) */
  ScspBusInit(&snd_bus, 0, snd_occupation, snd_refresh);
  M68kBusSetHook(snd_bus_68k);
  snd_programme();

  // Allocate enough memory for each channel buffer(may have to change)
  scspsoundlen = 44100 / fps;
  scsplines = 263;
  scspsoundbufs = 10; // should be enough to prevent skipping
  scspsoundbufsize = scspsoundlen * scspsoundbufs;
  if (scsp_alloc_bufs () < 0)
    return -1;

  // Reset output pointers
  scspsoundgenpos = 0;
  scspsoundoutleft = 0;

  g_scsp_lock = 0;

  return ScspChangeSoundCore (coreid);
}

//////////////////////////////////////////////////////////////////////////////

int
ScspChangeSoundCore (int coreid)
{
  int i;

  // Make sure the old core is freed
  if (SNDCore)
    SNDCore->DeInit();

  // So which core do we want?
  if (coreid == SNDCORE_DEFAULT)
    coreid = 0; // Assume we want the first one

  // Go through core list and find the id
  for (i = 0; SNDCoreList[i] != NULL; i++)
    {
      if (SNDCoreList[i]->id == coreid)
        {
          // Set to current core
          SNDCore = SNDCoreList[i];
          break;
        }
    }

  if (SNDCore == NULL)
    {
      SNDCore = &SNDDummy;
      return -1;
    }

  if (SNDCore->Init () == -1)
    {
      // Since it failed, instead of it being fatal, we'll just use the dummy
      // core instead

      // This might be helpful though.
      YabSetError (YAB_ERR_CANNOTINIT, (void *)SNDCore->Name);

      SNDCore = &SNDDummy;
    }

  if (SNDCore)
    {
      if (scsp_mute_flags) SNDCore->MuteAudio();
      else SNDCore->UnMuteAudio();
      SNDCore->SetVolume(scsp_volume);
    }

  return 0;
}

//////////////////////////////////////////////////////////////////////////////

void
ScspDeInit (void)
{
  ScspUnMuteAudio(1);
  scsp_mute_flags = 0;
  { extern void YabauseTimingReport(void); YabauseTimingReport(); }
  if (getenv("MIMAS_COUNT_SOUND"))
    YuiMsg("[son] accès des SH-2 sur %u images : registres SCSP %llu lectures, %llu écritures ; mémoire son %llu lectures, %llu écritures\n",
           (unsigned)yabsys.frame_count, (unsigned long long)g_sh2_sound_access.reg_r, (unsigned long long)g_sh2_sound_access.reg_w,
           (unsigned long long)g_sh2_sound_access.ram_r, (unsigned long long)g_sh2_sound_access.ram_w);
  if (g_scsp_horizon) {
    hz_join();
    thread_running = false;
    hz_post(&hz_job_seq, &hz_job_sleeper, hz_job_seq + 1);
    YabThreadWait(YAB_THREAD_SCSP);
  }
  thread_running = false;
  if (!g_scsp_sync) {
    YabThreadCondSignal(g_scsp_set_cyc_cond);
    YabSemPost(g_cpu_ready);
    YabSemPost(g_scsp_ready);
    // YabThreadWake(YAB_THREAD_SCSP);
    YabThreadWait(YAB_THREAD_SCSP);
  }

  if (scspchannel[0].data32)
    free(scspchannel[0].data32);
  scspchannel[0].data32 = NULL;

  if (scspchannel[1].data32)
    free(scspchannel[1].data32);
  scspchannel[1].data32 = NULL;

  if (SNDCore)
    SNDCore->DeInit();
  SNDCore = NULL;

  scsp_shutdown();

  if (SoundRam)
    T2MemoryDeInit (SoundRam);
  SoundRam = NULL;
}

//////////////////////////////////////////////////////////////////////////////

void
M68KStart (void)
{
  if (MSH2 != NULL) ScspExactSync(NULL);
  if (hz_sh2_side()) { ScspHorizonIdle(); hz_copy_dirty = 1; }
  if (IsM68KRunning == 0) {
    M68K->Reset ();
    //ScspReset();
    IsM68KRunning = 1;
  }
}

//////////////////////////////////////////////////////////////////////////////

void
M68KStop (void)
{
  if (MSH2 != NULL) ScspExactSync(NULL);
  if (hz_sh2_side()) { ScspHorizonIdle(); hz_copy_dirty = 1; }
  if (IsM68KRunning == 1) {
    M68K->Reset();
    //ScspReset();
    IsM68KRunning = 0;
  }
}

//////////////////////////////////////////////////////////////////////////////

void ScspHalt(void) {
  ScspLockThread();
}

void
ScspReset (void)
{
  if (MSH2 != NULL) ScspExactSync(NULL);
  if (hz_sh2_side()) { ScspHorizonIdle(); hz_copy_dirty = 1; }
  scsp_reset();
  ScspUnLockThread();
}

//////////////////////////////////////////////////////////////////////////////

int
ScspChangeVideoFormat (int type)
{
  if (MSH2 != NULL) ScspExactSync(NULL);
  if (hz_sh2_side()) ScspHorizonIdle();
  fps = type ? 50.0 : 60.0;
  scspsoundlen = 44100 / (type ? 50 : 60);
  scsplines = type ? 313 : 263;
  scspsoundbufsize = scspsoundlen * scspsoundbufs;

  if (scsp_alloc_bufs () < 0)
    return -1;

  SNDCore->ChangeVideoFormat (type ? 50 : 60);

  return 0;
}

//////////////////////////////////////////////////////////////////////////////

/* Événements datés du son : échantillons (tous les 256 cycles) et fin du DMA. */
static void snd_evenement(int64_t d);
static void snd_programme(void)
{
  M68kBusSetEvent(snd_dma_fin >= 0 && snd_dma_fin < snd_prochain ? snd_dma_fin : snd_prochain, snd_evenement);
}
static void snd_evenement(int64_t d)
{
  snd_evt = d;
  if (snd_dma_fin >= 0 && d >= snd_dma_fin) {
    snd_dma_fin = -1;
    scsp_dma_transfert();
  }
  if (d >= snd_prochain) {
    new_scsp_run_sample();
    snd_prochain += 256;
  }
  snd_evt = -1;
  snd_programme();
}

/* DEXE vient d'être écrit : le DMA prend ses cycles dans l'arbitre ; sa fin est calculée sur une
   copie de l'arbitre (le DMA passe avant la SCU et le 68000 : seuls la voix et le DSP le
   retardent), le transfert et l'interruption tombent à cette date. */
static void snd_dma_lance(void)
{
  const uint32_t mots = scsp.dmlen >> 1;
  const int dir = (scsp.dmfl & 0x20) != 0;
  int64_t fin;
  if (!snd_bus_actif || mots == 0) { scsp_dma_transfert(); return; }
  if (snd_acces_68k) ScspBusDmaEcriture(&snd_bus, mots, dir);
  else ScspBusDma(&snd_bus, 2 * M68kBusNow() + 2, mots, dir);
  fin = ScspBusDmaFin(&snd_bus);
  snd_dma_fin = (fin + 1) / 2;
  if (snd_dma_fin <= M68kBusNow()) snd_dma_fin = M68kBusNow() + 1;
  snd_programme();
}

/* Fait avancer le son jusqu'à la date t : le 68000 s'il tourne (il peut la dépasser de la fin
   d'une instruction), et les échantillons à leur date. */
static void snd_run_to(s64 t)
{
  if (LIKELY(IsM68KRunning)) {
    if (M68kBusNow() < t) M68kBusRunUntil(t);
    return;
  }
  for (;;) {
    const s64 e = snd_dma_fin >= 0 && snd_dma_fin < snd_prochain ? snd_dma_fin : snd_prochain;
    if (e > t) break;
    M68kBusSetNow(e);
    snd_evenement(e);
  }
  if (M68kBusNow() < t) M68kBusSetNow(t);
}

void new_scsp_run_sample()
{
   s32 temp = cdda_next_in - cdda_out_left;
   s32 outpos = (temp < 0) ? temp + sizeof(cddabuf.data) : temp;
   u8 *buf = &cddabuf.data[outpos];

   s16 out_l = 0;
   s16 out_r = 0;

   s16 cd_in_l = 0;
   s16 cd_in_r = 0;

   if ((s32)cdda_out_left > 0)
   {
      cd_in_l = (s16)((buf[1] << 8) | buf[0]);
      cd_in_r = (s16)((buf[3] << 8) | buf[2]);

      cdda_out_left -= 4;
   }

   scsp_update_timer(1);
   generate_sample(&new_scsp, scsp.rbp, scsp.rbl, &out_l, &out_r, scsp.mvol, cd_in_l, cd_in_r);

   if (new_scsp_outbuf_pos < 900)
   {
      new_scsp_outbuf_l[new_scsp_outbuf_pos] = out_l;
      new_scsp_outbuf_r[new_scsp_outbuf_pos] = out_r;
   }
   else
   {
      //buffer overrun
   }

   scsp_update_monitor();
   new_scsp_outbuf_pos++;
}


//----------------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

void
ScspReceiveCDDA (const u8 *sector)
{
  if (MSH2 != NULL) ScspExactSync(NULL);
  if (hz_sh2_side()) ScspHorizonIdle();  /* tampon CDDA et rythme du CD : état du fil son */
   // If buffer is half empty or less, boost timing for a bit until we've buffered a few sectors
   if (cdda_out_left < (sizeof(cddabuf.data) / 2))
   {
      Cs2Area->isaudio = 0;
      Cs2SetTiming(1);
		Cs2Area->isaudio = 1;
   }
	else if (cdda_out_left > (sizeof(cddabuf.data) * 3 / 4 ))
		Cs2SetTiming(0);
   else
   {
      Cs2Area->isaudio = 1;
      Cs2SetTiming(1);
   }

  if (cdda_next_in > sizeof(cddabuf.data) - 2352) cdda_next_in = 0;   /* après du son MPEG */
  memcpy(cddabuf.data+cdda_next_in, sector, 2352);
  if (sizeof(cddabuf.data)-cdda_next_in <= 2352)
     cdda_next_in = 0;
  else
     cdda_next_in += 2352;

  cdda_out_left += 2352;

  if (cdda_out_left > sizeof(cddabuf.data))
    {
      SCSPLOG ("WARNING: CDDA buffer overrun\n");
      cdda_out_left = sizeof(cddabuf.data);
    }
}


/* Son de la carte MPEG : il arrive au SCSP par la même liaison série que le son du CD
   (guide Sega, MPEG library, annexe A.2). n échantillons stéréo 16 bits, 44,1 kHz. */
void ScspReceiveMpeg(const s16 *pcm, u32 n)
{
  u32 i;
  if (MSH2 != NULL) ScspExactSync(NULL);
  if (hz_sh2_side()) ScspHorizonIdle();
  for (i = 0; i < n; i++) {
    u8 *d = cddabuf.data + cdda_next_in;
    d[0] = (u8)pcm[i * 2]; d[1] = (u8)((u16)pcm[i * 2] >> 8);
    d[2] = (u8)pcm[i * 2 + 1]; d[3] = (u8)((u16)pcm[i * 2 + 1] >> 8);
    cdda_next_in += 4;
    if (cdda_next_in >= sizeof(cddabuf.data)) cdda_next_in = 0;
  }
  cdda_out_left += n * 4;
  if (cdda_out_left > sizeof(cddabuf.data)) cdda_out_left = sizeof(cddabuf.data);
}

void new_scsp_update_samples(s32 *bufL, s32 *bufR, int scspsoundlen)
{
   int i;
   for (i = 0; i < new_scsp_outbuf_pos; i++)
   {
      if (i >= scspsoundlen)
         break;

      bufL[i] = new_scsp_outbuf_l[i];
      bufR[i] = new_scsp_outbuf_r[i];
   }

   new_scsp_outbuf_pos = 0;
}

void ScspLockThread() {
  g_scsp_lock = 1;
}

void ScspUnLockThread() {
  g_scsp_lock = 0;
}


//////////////////////////////////////////////////////////////////////////////

u64 newCycles = 0;

void* ScspAsynMainCpu( void * p ){

  const int samplecnt = 256; // 11289600/44100
  int frame = 0;
  u64 cycleRequest = 0;
  u64 m68k_inc = 0; //how much remaining samples should be played

  while (thread_running)
  {
    int framecnt = (44100 * samplecnt) / fps; // 11289600/60
    while (g_scsp_lock)
    {
	    YabThreadUSleep(1000);
    }

    YabThreadLock(g_scsp_set_cyc_mtx);
    cycleRequest = newCycles;
    newCycles = 0;
    YabThreadUnLock(g_scsp_set_cyc_mtx);
    if (cycleRequest == 0){
      YabThreadCondWait(g_scsp_set_cyc_cond, g_scsp_set_cond_mtx);
      YabThreadLock(g_scsp_set_cyc_mtx);
      cycleRequest = newCycles;
      newCycles = 0;
      YabThreadUnLock(g_scsp_set_cyc_mtx);
    }

    m68k_inc += cycleRequest;
    // Sync 44100KHz
    while (m68k_inc >= samplecnt)
    {
      m68k_inc = m68k_inc - samplecnt;
      snd_cible += samplecnt;
      snd_run_to(snd_cible);

      frame += samplecnt;
      if (frame >= framecnt)
      {
        frame = frame - framecnt;
        ScspInternalVars->scsptiming2 = 0;
        ScspInternalVars->scsptiming1 = scsplines;
        ScspExecAsync();
        YabSemPost(g_scsp_ready);
        // YabThreadYield();
        YabSemWait(g_cpu_ready);
        m68k_inc = 0;
        break;
      }
    }
  }
  // YabThreadWake(YAB_THREAD_SCSP);
  return NULL;
}

/* Sortie audio vers le frontal (fin de ScspExecAsync) : en mode horizons, faite par
   le fil principal, le seul autorisé à appeler le frontal libretro. */
void ScspOutputAudio(void)
{
  u32 audiosize;
  while (scspsoundoutleft > 0 &&
     (audiosize = SNDCore->GetAudioSpace()) > 0)
  {
     s32 outstart = (s32)scspsoundgenpos - (s32)scspsoundoutleft;

     if (outstart < 0)
        outstart += scspsoundbufsize;
     if (audiosize > scspsoundoutleft)
        audiosize = scspsoundoutleft;
     if (audiosize > scspsoundbufsize - outstart)
        audiosize = scspsoundbufsize - outstart;

    if (scsp_mute_flags == 0) {
     SNDCore->UpdateAudio(&scspchannel[0].data32[outstart],
        &scspchannel[1].data32[outstart], audiosize);
    }
     scspsoundoutleft -= audiosize;

}
}

/* Mode synchrone : même travail que ScspAsynMainCpu (par échantillon : 256 cycles
   du 68000 puis le SCSP ; fin d'image après framecnt cycles), mais exécuté par la
   boucle principale entre deux tranches des SH-2. */
int g_scsp_sync = 1;
static u64 sync_budget = 0;     /* m68k_inc du fil */
static int sync_frame = 0;      /* frame du fil */
static int sync_frame_done = 1;

u64 ScspSyncRun(u64 max_cycles)
{
  const int samplecnt = 256;
  u64 done = 0;
  const int framecnt = (44100 * samplecnt) / fps;
  while (!sync_frame_done && sync_budget >= (u64)samplecnt && max_cycles >= (u64)samplecnt)
  {
    sync_budget -= samplecnt;
    max_cycles -= samplecnt;
    done += samplecnt;
    snd_cible += samplecnt;
    snd_run_to(snd_cible);
    sync_frame += samplecnt;
    if (sync_frame >= framecnt)
    {
      sync_frame = sync_frame - framecnt;
      ScspInternalVars->scsptiming2 = 0;
      ScspInternalVars->scsptiming1 = scsplines;
      ScspExecAsync();
      sync_budget = 0;
      sync_frame_done = 1;
    }
  }
  return done;
}

/* --- Mode exact (par défaut depuis décembre 2026) ---
   Le 68000 et le SCSP avancent dans le fil principal, en retard sur les SH-2, et sont
   rattrapés jusqu'à la date de l'accès avant tout accès d'un SH-2 ou de la SCU aux
   registres du SCSP ou à la mémoire son (ScspExactSync), et à la fin de chaque tranche des
   SH-2 (ScspExactSyncTo, appelé par sh2RunSpan). Un accès voit donc l'état du son à sa
   date, et une interruption du SCSP vers la SCU part au plus tard à la fin de la tranche
   où elle est levée ; celles des minuteries, prévisibles, bornent la tranche
   (ScspExactNextEvent) et tombent à leur date.
   Temps du son : cycles du 68000 (11,2896 MHz, 256 par échantillon) depuis le début de
   l'image. Date d'un SH-2 : ses cycles depuis le début de l'image (SH2_struct.cycles),
   convertis au prorata des durées de l'image (SH-2 : somme de la table des décilignes,
   donnée par ScspExactFrameBegin ; son : 44100 x 256 / fps). Le 68000 exécute des
   instructions entières : il peut dépasser la cible de quelques cycles (son horloge est
   absolue : rien n'est perdu). L'échantillon k de l'image est produit à la date 256 (k + 1),
   au milieu d'une instruction s'il le faut ; le 68000 voit le niveau IPL qui en résulte
   4 cycles plus tard (m68kbus.cpp).
   Limite connue : les deux SH-2 s'exécutent l'un après l'autre sur une tranche ; un accès de
   l'esclave daté avant la fin de la tranche du maître voit le son à la date déjà atteinte
   (jamais de retour en arrière). */
int g_scsp_exact = 0;
static int ex_in_sound = 0;     /* rattrapage en cours : les accès viennent du 68000 ou du SCSP */
static s64 ex_origine = 0;      /* horloge du son au début de l'image */
static u64 ex_frame = 188160;   /* durée de l'image du son */
static u64 ex_sh2_frame = 1;    /* durée de l'image des SH-2 */
unsigned long long g_scsp_exact_syncs = 0;  /* mesure : rattrapages qui ont fait avancer le son */

static u64 ex_sh2_to_snd(u32 sh2_cycles)
{
  const u64 c = sh2_cycles < ex_sh2_frame ? sh2_cycles : ex_sh2_frame;
  return ex_frame * c / ex_sh2_frame;
}

/* Fait avancer le 68000 et le SCSP jusqu'à la date target du son. */
static void ex_run_to(u64 target)
{
  if (target > ex_frame) target = ex_frame;
  if (ex_origine + (s64)target <= M68kBusNow()) return;
  g_scsp_exact_syncs++;
  ex_in_sound = 1;
  snd_run_to(ex_origine + (s64)target);
  ex_in_sound = 0;
}

void ScspExactFrameBegin(u64 sh2_frame_cycles)
{
  ex_sh2_frame = sh2_frame_cycles ? sh2_frame_cycles : 1;
  ex_frame = (u64)(44100 * 256) / (u64)fps;
}

void ScspExactSyncTo(u32 sh2_cycles)
{
  if (!g_scsp_exact || ex_in_sound) return;
  ex_run_to(ex_sh2_to_snd(sh2_cycles));
}

/* Accès d'un SH-2 (context) ou de la SCU (context NULL hors rattrapage : date du maître,
   la SCU s'exécute après lui sur la tranche) à l'état du son. */
static INLINE void ScspExactSync(SH2_struct *context)
{
  if (!g_scsp_exact || ex_in_sound) return;
  {
    /* bus partagé (mode exact et référence à un cycle, bus-cycle-exact) : temps de l'image =
       cycles + frameOff, le même pour les deux SH-2 (l'esclave démarré en cours d'image a un frameOff) */
    const SH2_struct *c = context ? context : MSH2;
    ex_run_to(ex_sh2_to_snd(c->cycles + (u32)c->frameOff));
  }
}

/* Accès sans SH-2 à la mémoire du son, hors du son (DMA de la SCU sur le bus B) : en mode exact, le
   son vient d'être rattrapé (ScspExactSync) ; l'accès prend son cycle dans l'arbitre (n accès de
   16 bits) pour que le 68000 le voie. La durée du DMA de la SCU reste la sienne (scu.c). */
static void snd_bus_scu_dma(int ecriture, int n)
{
  int64_t h;
  if (!g_scsp_exact || !snd_bus_actif || ex_in_sound) return;
  h = 2 * M68kBusNow();
  ScspBusAvance(&snd_bus, h - 1);
  while (n--) h = ScspBusScu(&snd_bus, h, ecriture, 0);
}

/* Accès d'un SH-2 à la mémoire ou aux registres du SCSP par la SCU (bus B), demande arrivée au
   SCSP à la date t (cycles SH-2 de l'image) : cycles SH-2 jusqu'à la fin de l'accès, d'après
   l'arbitre (le créneau que la voix, le DSP, le rafraîchissement et le DMA laissent ; voir
   scspbus.c). Rend (u32)-1 hors du mode exact : l'appelant compte alors les créneaux seuls. */
u32 ScspBusSh2Attente(u32 t, int ecriture, int reg)
{
  u64 h, d;
  s64 fin;
  if (!g_scsp_exact || !snd_bus_actif || ex_in_sound) return (u32)-1;
  ScspExactSyncTo(t);
  {
    const u64 c = t < ex_sh2_frame ? t : ex_sh2_frame;
    h = (u64)(2 * ex_origine) + (2 * ex_frame * c + ex_sh2_frame - 1) / ex_sh2_frame;
  }
  /* le son est à la date de la demande : les cycles d'avant sont décidés pour de bon (sinon la
     copie de l'arbitre que fait ScspBusScu les referait à chaque accès) */
  ScspBusAvance(&snd_bus, (int64_t)h - 1);
  fin = ScspBusScu(&snd_bus, (int64_t)h, ecriture, reg);
  d = fin > 2 * ex_origine ? (u64)(fin - 2 * ex_origine) : 0;
  d = (d * ex_sh2_frame + 2 * ex_frame - 1) / (2 * ex_frame);   /* cycles SH-2 de l'image */
  return d > t ? (u32)(d - t) : 0;
}

/* Cycles SH-2 entre sh2_now et la prochaine interruption prévisible du SCSP vers la SCU
   (débordement d'une minuterie ou échantillon autorisés par MCIEB), quand la ligne est
   au repos (sinon aucun front n'est possible) ; un grand nombre s'il n'y en a pas. */
u32 ScspExactNextEvent(u32 sh2_now)
{
  u64 best = (u64)-1;
  u32 i;
  if (!g_scsp_exact || !IsM68KRunning || scsp_main_line) return 0x7FFFFFFF;
  if (scsp.mcieb & 0x400) best = 1;
  for (i = 0; i < 3; i++)
  {
    const u32 bit = 0x40u << i;
    const s32 cnt = i == 0 ? scsp.timacnt : (i == 1 ? scsp.timbcnt : scsp.timccnt);
    const u32 sd = i == 0 ? scsp.timasd : (i == 1 ? scsp.timbsd : scsp.timcsd);
    const u32 p = 1u << sd, c = (u32)scsp_sample_count;
    const u64 ticks = 0x100 - ((cnt >> 8) & 0xFF);  /* tops jusqu'au passage de FF à 00 */
    /* l'échantillon produit avec le compteur c donne un top si c est multiple de p */
    const u64 n = (u64)((p - (c & (p - 1))) & (p - 1)) + (ticks - 1) * p + 1;
    if (!(scsp.mcieb & bit)) continue;
    if (n < best) best = n;
  }
  if (best == (u64)-1) return 0x7FFFFFFF;
  {
    /* l'échantillon n (1 = le prochain) est produit à la date snd_prochain + (n - 1) x 256 */
    const s64 tp = snd_prochain - ex_origine + (s64)(best - 1) * 256;
    const u64 t = tp > 0 ? (u64)tp : 0;
    const u64 sh2 = (t * ex_sh2_frame + ex_frame - 1) / ex_frame;
    if (sh2 <= sh2_now) return 1;
    return sh2 - sh2_now > 0x7FFFFFFF ? 0x7FFFFFFF : (u32)(sh2 - sh2_now);
  }
}

/* Fin d'image : le son rattrape la fin de son image, produit la sortie et repart de 0. */
void ScspExactFrameEnd(void)
{
  if (!g_scsp_exact) return;
  ex_run_to(ex_frame);
  ScspInternalVars->scsptiming2 = 0;
  ScspInternalVars->scsptiming1 = scsplines;
  ScspExecAsync();
  ex_origine += (s64)ex_frame;
}

/* --- Fil son par horizons --- */

static void hz_apply_sh2_ops(const SndLog* l) {
  /* écritures des SH-2 dans l'état du son (fil son au début de sa ligne, ou fil principal
     quand le fil son est à l'arrêt) */
  tls_applying = 1;
  for (size_t i = 0; i < l->n; ++i) {
    const SndOp* o = &l->v[i];
    if (o->reg) {
      if (o->size == 1) scsp_w_b(NULL, NULL, o->addr, (u8)o->val);
      else if (o->size == 2) scsp_w_w(NULL, NULL, o->addr, (u16)o->val);
      else scsp_w_d(NULL, NULL, o->addr, o->val);
    } else {
      if (o->size == 1) T2WriteByte(SoundRam, o->addr, (u8)o->val);
      else if (o->size == 2) T2WriteWord(SoundRam, o->addr, (u16)o->val);
      else T2WriteLong(SoundRam, o->addr, o->val);
      M68K->WriteNotify(o->addr, o->size);
    }
  }
  tls_applying = 0;
}

static void hz_apply_ram_to_sh2(const SndLog* l) {
  for (size_t i = 0; i < l->n; ++i) {
    const SndOp* o = &l->v[i];
    if (o->reg) continue;
    if (o->size == 1) T2WriteByte(SoundRamSh2, o->addr, (u8)o->val);
    else if (o->size == 2) T2WriteWord(SoundRamSh2, o->addr, (u16)o->val);
    else T2WriteLong(SoundRamSh2, o->addr, o->val);
  }
}

static void* ScspHorizonThread(void* p) {
  (void)p;
  tls_sound_thread = 1;
  int seq = 0;
  u64 carry = 0;  /* cycles de la ligne précédente pas encore joués (moins d'un échantillon) */
  for (;;) {
    hz_wait_until(&hz_job_seq, &hz_job_sleeper, ++seq);
    if (!thread_running) break;
    hz_apply_sh2_ops(&hz_job_log);
    hz_job_log.n = 0;
    if (hz_job_frame_add) {
      sync_budget += hz_job_frame_add;
      sync_frame_done = 0;
    }
    /* Le SCSP avance par échantillons de 256 cycles : ce qui reste d'une ligne (sa part
       n'est pas un multiple de 256) passe à la ligne suivante. Sans ce report, chaque ligne
       perdait jusqu'à 255 cycles (2 échantillons par ligne au lieu de 2,8 en NTSC) et le
       retard de l'image était rattrapé d'un bloc à sa dernière ligne : minuteries, son et
       interruptions du 68000 arrivaient en paquets (banc matériel, section SCSP). */
    if (hz_job_frame_end) {
      ScspSyncRun((u64)-1);
      carry = 0;
    } else {
      const u64 m = hz_job_cycles + carry;
      const u64 done = ScspSyncRun(m);
      carry = sync_frame_done ? 0 : m - done;
    }
    hz_post(&hz_done_seq, NULL, seq);
  }
  return NULL;
}

/* Attend que le fil son ait fini sa ligne et remet ce qu'il a produit : écritures dans
   la mémoire son (copie des SH-2), interruptions vers le SCU. Les écritures des SH-2 de
   la ligne en cours, plus tardives, sont réappliquées par-dessus. */
unsigned long long g_tm_hz_join_ns = 0;  /* mesure (MIMAS_TIMING) : attente du fil son par le fil principal */
static void hz_join(void) {
  if (!hz_busy) return;
  static int tm = -1;
  if (tm < 0) tm = getenv("MIMAS_TIMING") != NULL;
  if (tm) {
    struct timespec t0_, t1_;
    clock_gettime(CLOCK_MONOTONIC, &t0_);
    hz_wait_until(&hz_done_seq, NULL, hz_job_seq);
    clock_gettime(CLOCK_MONOTONIC, &t1_);
    g_tm_hz_join_ns += (unsigned long long)(t1_.tv_sec - t0_.tv_sec) * 1000000000ull + (t1_.tv_nsec - t0_.tv_nsec);
  } else
  hz_wait_until(&hz_done_seq, NULL, hz_job_seq);
  hz_busy = 0;
  if (hz_copy_dirty) {
    memcpy(SoundRamSh2, SoundRam, 0x80000);
    hz_copy_dirty = 0;
  } else {
    hz_apply_ram_to_sh2(&hz_snd_log);
  }
  hz_snd_log.n = 0;
  hz_apply_ram_to_sh2(&hz_sh2_log);
  hz_sh2_mem4b = scsp.mem4b;
  while (hz_pending_irq > 0) {
    hz_pending_irq--;
    ScuSendSoundRequest();
  }
}

/* Le fil son à l'arrêt, à la fin de sa ligne : on peut lire ou modifier l'état du son.
   Les écritures des SH-2 en attente sont appliquées tout de suite (rien ne se passe dans
   le fil son entre ce moment et le début de sa ligne suivante). */
void ScspHorizonIdle(void) {
  if (!g_scsp_horizon) return;
  hz_join();
  hz_apply_sh2_ops(&hz_sh2_log);
  hz_sh2_log.n = 0;
  if (hz_copy_dirty) {
    memcpy(SoundRamSh2, SoundRam, 0x80000);
    hz_copy_dirty = 0;
  }
}

/* Rendez-vous de fin de ligne (fil principal) : confie au fil son la ligne qui vient
   d'être émulée par les SH-2. frame_end : dernière ligne de l'image. */
void ScspHorizonLine(u64 cycles, int frame_end) {
  hz_join();
  if (hz_copy_dirty) {  /* état du son modifié pendant la ligne (reset...) */
    memcpy(SoundRamSh2, SoundRam, 0x80000);
    hz_copy_dirty = 0;
    hz_apply_ram_to_sh2(&hz_sh2_log);
  }
  SndLog t = hz_job_log;  /* vide */
  hz_job_log = hz_sh2_log;
  hz_sh2_log = t;
  hz_sh2_log.n = 0;
  hz_job_cycles = cycles;
  hz_job_frame_end = frame_end;
  hz_job_frame_add = hz_frame_add;
  hz_frame_add = 0;
  hz_busy = 1;
  hz_post(&hz_job_seq, &hz_job_sleeper, hz_job_seq + 1);
  if (frame_end) {
    /* fin d'image : le son de l'image part vers le frontal depuis ce fil */
    hz_join();
    ScspOutputAudio();
  }
}

void ScspAddCycles(u64 cycles)
{
    if (g_scsp_exact) return;  /* mode exact : ScspExactFrameBegin */
    if (g_scsp_horizon) {
      hz_frame_add += cycles;
      return;
    }
    if (g_scsp_sync) {
      sync_budget += cycles;
      sync_frame_done = 0;
      return;
    }
    YabThreadLock(g_scsp_set_cyc_mtx);
    newCycles += cycles;
    YabThreadUnLock(g_scsp_set_cyc_mtx);
    YabThreadCondSignal(g_scsp_set_cyc_cond);
}

void ScspExecAsync() {
  u32 audiosize;


  if (ScspInternalVars->scsptiming1 >= scsplines)
  {
     s32 *bufL, *bufR;

     ScspInternalVars->scsptiming1 -= scsplines;
     ScspInternalVars->scsptiming2 = 0;

     // Update sound buffers
     if (scspsoundgenpos + scspsoundlen > scspsoundbufsize)
        scspsoundgenpos = 0;

     if (scspsoundoutleft + scspsoundlen > scspsoundbufsize)
     {
        u32 overrun = (scspsoundoutleft + scspsoundlen) -
           scspsoundbufsize;
        SCSPLOG("WARNING: Sound buffer overrun, %lu samples\n",
           (long)overrun);
        scspsoundoutleft -= overrun;
     }

     bufL = (s32 *)&scspchannel[0].data32[scspsoundgenpos];
     bufR = (s32 *)&scspchannel[1].data32[scspsoundgenpos];
     memset(bufL, 0, sizeof(u32) * scspsoundlen);
     memset(bufR, 0, sizeof(u32) * scspsoundlen);
     new_scsp_update_samples(bufL, bufR, scspsoundlen);
     scspsoundgenpos += scspsoundlen;
     scspsoundoutleft += scspsoundlen;
  }

  if (hz_defer_output) return;  /* sortie faite par le fil principal (ScspOutputAudio) */
  while (scspsoundoutleft > 0 &&
     (audiosize = SNDCore->GetAudioSpace()) > 0)
  {
     s32 outstart = (s32)scspsoundgenpos - (s32)scspsoundoutleft;

     if (outstart < 0)
        outstart += scspsoundbufsize;
     if (audiosize > scspsoundoutleft)
        audiosize = scspsoundoutleft;
     if (audiosize > scspsoundbufsize - outstart)
        audiosize = scspsoundbufsize - outstart;

    if (scsp_mute_flags == 0) {
     SNDCore->UpdateAudio(&scspchannel[0].data32[outstart],
        &scspchannel[1].data32[outstart], audiosize);
    }
     scspsoundoutleft -= audiosize;

}

#ifdef USE_SCSPMIDI
  // Process Midi ports
  while (scsp.midincnt < 4)
  {
     u8 data;
     int isdata;

     data = SNDCore->MidiIn(&isdata);
     if (!isdata)
        break;
     scsp_midi_in_send(data);
  }


#endif

}

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

void
ScspUnMuteAudio (int flags)
{
  if (hz_sh2_side()) ScspHorizonIdle();
  scsp_mute_flags &= ~flags;
  if (SNDCore && (scsp_mute_flags == 0)) {
    SNDCore->UnMuteAudio ();
  }
}

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

/* Sauvegarde d'état, section « SCSP » (docs/SAVESTATE.md) : 68000, SCSP, DSP, mémoire son,
   tampon du son du CD, avancement dans l'image. Écrit le fil son à l'arrêt au rendez-vous
   (ScspHorizonIdle), écritures des SH-2 appliquées : ses journaux sont vides.
   Au chargement, rien n'est rejoué : l'ancien code réécrivait les registres des voix pour
   reconstruire l'ancien moteur de voix (scsp.slot[], qui ne produit plus de son), ce qui
   repassait par le journal du fil son et retouchait l'état après coup. */
/* Sauvegardes d'avant la version 3 : 68000 Musashi, champ par champ ; converti en état de
   Moira à la fin de la section (il faut la mémoire son pour la file de préchargement). */
typedef struct {
  u32 dar[16], ppc, pc, sp[7], vbr, sfc, dfc, cacr, caar, ir;
  u32 t1, t0, s, m, x, n, not_z, v, c, int_mask, int_level, int_cycles, stopped;
  u32 pref_addr, pref_data, instr_mode, run_mode;
  u64 clock;
} AncienMusashi;

static void AncienMusashiSync(StateIO *io, AncienMusashi *m)
{
  int i;
  for (i = 0; i < 16; i++) ST32(io, m->dar[i]);
  ST32(io, m->ppc); ST32(io, m->pc);
  for (i = 0; i < 7; i++) ST32(io, m->sp[i]);
  ST32(io, m->vbr); ST32(io, m->sfc); ST32(io, m->dfc);
  ST32(io, m->cacr); ST32(io, m->caar); ST32(io, m->ir);
  ST32(io, m->t1); ST32(io, m->t0); ST32(io, m->s); ST32(io, m->m);
  ST32(io, m->x); ST32(io, m->n); ST32(io, m->not_z); ST32(io, m->v); ST32(io, m->c);
  ST32(io, m->int_mask); ST32(io, m->int_level); ST32(io, m->int_cycles);
  ST32(io, m->stopped);
  ST32(io, m->pref_addr); ST32(io, m->pref_data);
  ST32(io, m->instr_mode); ST32(io, m->run_mode);
  if (io->version >= 2) {
    u64 x64; s64 xs64; s32 x32; u32 xu;
    ST64(io, m->clock);
    STS64(io, xs64); STS32(io, x32); STS32(io, x32);   /* ipl_time, irq_check, nmi */
    ST64(io, x64); STS32(io, x32); ST64(io, x64); ST32(io, xu);   /* stop_clock, last_ir, last_start, irq_delay */
  }
}

static void AncienMusashiVersMoira(const AncienMusashi *m)
{
  M68kBusState st;
  int i;
  const int sup = m->s != 0;
  memset(&st, 0, sizeof st);
  for (i = 0; i < 8; i++) st.d[i] = m->dar[i];
  for (i = 0; i < 7; i++) st.a[i] = m->dar[8 + i];
  st.usp = sup ? m->sp[0] : m->dar[15];
  st.ssp = sup ? m->dar[15] : m->sp[4];
  st.sr = (u16)((m->t1 & 0x8000) | (sup ? 0x2000 : 0) | (m->int_mask & 0x0700) | ((m->x >> 4) & 0x10) |
                ((m->n >> 4) & 8) | (m->not_z ? 0 : 4) | ((m->v >> 6) & 2) | ((m->c >> 8) & 1));
  st.pc = m->pc & 0xFFFFFF;
  st.ird = (u16)c68k_word_read(st.pc & 0xFFFFFE);
  st.irc = (u16)c68k_word_read((st.pc + 2) & 0xFFFFFE);
  st.stopped = (m->stopped & 1) != 0;
  st.ipl = (u8)((m->int_level >> 8) & 7);
  M68kBusSetState(&st);
}

/* Arbitre du bus du son (scspbus.h) : tout son état, champ par champ */
static void ScspBusStateSync(ScspBus *b, StateIO *io)
{
  int i;
  STS64(io, b->grille); STS64(io, b->n); STS32(io, b->demi);
  STA32(io, b->pcm.m, 4); STA32(io, b->dsp.m, 4);
  STS64(io, b->ech); STS32(io, b->refresh); STA32(io, b->libre.m, 4);
  STS64(io, b->lect_h); STS32(io, b->lect_reg); STS64(io, b->lect_dtack);
  STS64(io, b->ecr_h); STS32(io, b->ecr_reg); STS64(io, b->ecr_fin);
  ST32(io, b->ecr_dma_mots); STS32(io, b->ecr_dma_dir);
  STS32(io, b->dma_exec); STS32(io, b->dma_wr); STS32(io, b->dma_dir); ST32(io, b->dma_len);
  STS64(io, b->dma_debut); STS64(io, b->dma_fin);
  STS32(io, b->nscu);
  for (i = 0; i < (int)(sizeof b->scu / sizeof b->scu[0]); i++) { STS64(io, b->scu[i].h); ST8(io, b->scu[i].ecr); ST8(io, b->scu[i].reg); }
  STS32(io, b->scu_latch); STS64(io, b->scu_fin);
  STS32(io, b->mem_dev_latch); STS32(io, b->reg_dma); STS32(io, b->reg_scpu); ST8(io, b->proprio);
}

static void ScspSlotStateSync(struct Slot *slot, StateIO *io)
{
  struct SlotRegs *r = &slot->regs;
  struct SlotState *t = &slot->state;
  ST8(io, r->kx); ST8(io, r->kb); ST8(io, r->sbctl); ST8(io, r->ssctl); ST8(io, r->lpctl); ST8(io, r->pcm8b);
  ST32(io, r->sa); ST16(io, r->lsa); ST16(io, r->lea);
  ST8(io, r->d2r); ST8(io, r->d1r); ST8(io, r->hold); ST8(io, r->ar); ST8(io, r->unknown1); ST8(io, r->ls);
  ST8(io, r->krs); ST8(io, r->dl); ST8(io, r->rr); ST8(io, r->unknown2); ST8(io, r->si); ST8(io, r->sd);
  ST16(io, r->tl);
  ST8(io, r->mdl); ST8(io, r->mdxsl); ST8(io, r->mdysl); ST8(io, r->unknown3); ST8(io, r->oct); ST8(io, r->unknown4);
  ST16(io, r->fns);
  ST8(io, r->re); ST8(io, r->lfof); ST8(io, r->plfows); ST8(io, r->plfos); ST8(io, r->alfows); ST8(io, r->alfos);
  ST8(io, r->unknown5); ST8(io, r->isel); ST8(io, r->imxl); ST8(io, r->disdl); ST8(io, r->dipan); ST8(io, r->efsdl); ST8(io, r->efpan);

  ST16(io, t->wave);
  STS32(io, t->backwards);
  ST8(io, t->envelope);
  STS16(io, t->output);
  ST16(io, t->attenuation);
  STS32(io, t->step_count);
  ST32(io, t->sample_counter); ST32(io, t->envelope_steps_taken);
  STS32(io, t->waveform_phase_value); STS32(io, t->sample_offset);
  ST32(io, t->address_pointer); ST32(io, t->lfo_counter); ST32(io, t->lfo_pos);
  STS32(io, t->num); STS32(io, t->is_muted);
}

static void ScspDspStateSync(ScspDsp *d, StateIO *io)
{
  int i;
  STA16(io, d->coef, 64);
  STA16(io, d->madrs, 32);
  for (i = 0; i < 128; i++) ST64(io, d->mpro[i]);
  STA32(io, d->temp, 128);
  STA32(io, d->mems, 32);
  STA32(io, d->mixs, 16);
  STA16(io, d->efreg, 16);
  STA16(io, d->exts, 2);
  ST32(io, d->mdec_ct);
  STS32(io, d->inputs); STS32(io, d->b); STS32(io, d->x);
  STS16(io, d->y);
  STS32(io, d->acc); STS32(io, d->shifted); STS32(io, d->y_reg);
  ST16(io, d->frc_reg); ST16(io, d->adrs_reg);
  STS32(io, d->mul_out);
  ST32(io, d->mrd_value);
  STS32(io, d->rbl); STS32(io, d->rbp);
  STS32(io, d->need_read); STS32(io, d->need_nofl);
  ST32(io, d->io_addr);
  STS32(io, d->need_write);
  ST16(io, d->write_data);
  STS32(io, d->updated); STS32(io, d->last_step);
  STS64(io, d->product);
  ST32(io, d->read_value); ST32(io, d->write_value);
  STS32(io, d->read_pending); STS32(io, d->write_pending);
  ST32(io, d->shift_reg);
  if (io->version >= 2) {
    /* Version 2 : accès mémoire et instructions armées d'après MiSTer */
    ST16(io, d->inp_reg);
    ST8(io, d->nofl1); ST8(io, d->nofl2);
    ST8(io, d->latch_cnt); ST32(io, d->latch_addr);
    STBYTES(io, d->mpro_set, 128);
  } else if (io->loading) {
    memset(d->mpro_set, 1, sizeof(d->mpro_set));   /* avant : toutes les instructions s'exécutaient */
    d->inp_reg = 0; d->nofl1 = d->nofl2 = 0; d->latch_cnt = 0; d->latch_addr = 0;
  }
}

void SoundStateSync(StateIO *io)
{
  int i;
  ScspHorizonIdle();

  // 68000
  AncienMusashi ancien;
  s32 ancien_retard = 0;
  u64 ancien_ex_now = 0;
  ST8(io, IsM68KRunning);
  if (io->version >= 3) {
    /* Version 3 : 68000 exact au cycle de bus (Moira, m68kbus) et horloge du son */
    u32 taille = io->loading ? 0 : M68kBusStateSize();
    ST32(io, taille);
    if (io->loading) {
      u8 *b = (u8 *)malloc(taille ? taille : 1);
      STBYTES(io, b, taille);
      if (M68kBusLoad(b, taille) != 0) YabSetError(YAB_ERR_OTHER, "sauvegarde : état du 68000 illisible");
      free(b);
    } else {
      u8 *b = (u8 *)malloc(taille);
      M68kBusSave(b);
      STBYTES(io, b, taille);
      free(b);
    }
    STS64(io, snd_prochain); STS64(io, snd_cible); STS64(io, ex_origine);
    STS64(io, snd_dma_fin);
    ScspBusStateSync(&snd_bus, io);
  } else {
    memset(&ancien, 0, sizeof ancien);
    STS32(io, ancien_retard);           /* savedcycles : cycles d'avance du 68000 (négatif) */
    { u32 x; ST32(io, x); }             /* m68kcycle */
    AncienMusashiSync(io, &ancien);
  }

  // SCSP : sortie en cours, voix, registres
  if (io->version < 3) { s32 x; STS32(io, x); }   /* new_scsp_cycles (supprimé : un appel = un échantillon) */
  STS32(io, new_scsp_outbuf_pos);
  STA32(io, new_scsp_outbuf_l, 900);
  STA32(io, new_scsp_outbuf_r, 900);
  STA16(io, new_scsp.sound_stack, 64);
  for (i = 0; i < 32; i++) ScspSlotStateSync(&new_scsp.slots[i], io);
  STBYTES(io, scsp_reg, 0x1000);   // disposition mémoire de Mimas (comme les RAM)
  // Tables de bruit des LFO : tirées au hasard à l'initialisation
  STBYTES(io, plfo.noise_table, 256);
  STBYTES(io, alfo.noise_table, 256);

  ST32(io, scsp.mem4b); ST32(io, scsp.mvol); ST32(io, scsp.rbl); ST32(io, scsp.rbp);
  ST32(io, scsp.mslc); ST32(io, scsp.ca); ST32(io, scsp.sgc); ST32(io, scsp.eg);
  ST32(io, scsp.dmea); ST32(io, scsp.drga); ST32(io, scsp.dmfl); ST32(io, scsp.dmlen);
  STBYTES(io, scsp.midinbuf, 4); STBYTES(io, scsp.midoutbuf, 4);
  ST8(io, scsp.midincnt); ST8(io, scsp.midoutcnt); ST8(io, scsp.midflag); ST8(io, scsp.midflag2);
  STS32(io, scsp.timacnt); ST32(io, scsp.timasd);
  STS32(io, scsp.timbcnt); ST32(io, scsp.timbsd);
  STS32(io, scsp.timccnt); ST32(io, scsp.timcsd);
  ST32(io, scsp.scieb); ST32(io, scsp.scipd);
  ST32(io, scsp.scilv0); ST32(io, scsp.scilv1); ST32(io, scsp.scilv2);
  ST32(io, scsp.mcieb); ST32(io, scsp.mcipd);

  ScspDspStateSync(&scsp_dsp, io);

  // Mémoire son et son du CD en attente
  STBYTES(io, SoundRam, 0x80000);
  STBYTES(io, cddabuf.data, sizeof(cddabuf.data));
  ST32(io, cdda_next_in); ST32(io, cdda_out_left);

  // Avancement dans l'image
  ST32(io, ScspInternalVars->scsptiming1); ST32(io, ScspInternalVars->scsptiming2);
  ST32(io, scspsoundlen); ST32(io, scsplines);
  ST32(io, scspsoundgenpos); ST32(io, scspsoundoutleft);
  STS32(io, scsp_sample_count); STS32(io, scsp_checktime);
  ST64(io, sync_budget); STS32(io, sync_frame); STS32(io, sync_frame_done);
  ST64(io, hz_frame_add);
  STS32(io, hz_pending_irq);
  if (io->version >= 2) {
    /* Version 2 (décembre 2026) : son au cycle près (mode exact) et lignes d'interruption */
    ST32(io, scsp_irq_level);
    STS32(io, scsp_main_line);
    if (io->version < 3) ST64(io, ancien_ex_now);   /* temps du son dans l'image */
    ST64(io, ex_frame); ST64(io, ex_sh2_frame);
  }
  if (io->loading && io->version < 3) {
    /* 68000 de Musashi : converti ; l'horloge reprend au temps du son dans l'image, 68000
       compris (il était en avance de -savedcycles cycles) ; origine de l'horloge E inconnue */
    AncienMusashiVersMoira(&ancien);
    ex_origine = 0;
    M68kBusSetNow((s64)ancien_ex_now + (ancien_retard < 0 ? -ancien_retard : 0));
    snd_prochain = (s64)(ancien_ex_now / 256 + 1) * 256;
    snd_cible = (s64)ancien_ex_now;
    /* arbitre du bus du son : repart de la grille des échantillons (aucun accès en cours) */
    ScspBusInit(&snd_bus, 0, snd_occupation, snd_refresh);
    snd_dma_fin = -1;
  }
  if (io->loading) snd_programme();

  if (io->loading && io->version < 2) {
    /* ancienne sauvegarde : lignes d'interruption déduites des registres */
    scsp_main_line = (scsp.mcipd & scsp.mcieb & 0x7FF) != 0;
    scsp_irq_level = 0xFF;          /* forcé : scsp_check_interrupt présente le niveau au 68000 */
    scsp_check_interrupt();
  }
  if (io->loading) {
    hz_sh2_mem4b = scsp.mem4b;
    hz_copy_dirty = 1;     // la copie de la mémoire son vue par les SH-2 est reprise en entier
    ScspHorizonIdle();
    g_scsp_lock = 0;
  }
}

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

typedef struct
{
  char id[4];
  u32 size;
} chunk_struct;

typedef struct
{
  chunk_struct riff;
  char rifftype[4];
} waveheader_struct;

typedef struct
{
  chunk_struct chunk;
  u16 compress;
  u16 numchan;
  u32 rate;
  u32 bytespersec;
  u16 blockalign;
  u16 bitspersample;
} fmt_struct;

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////
