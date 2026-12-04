/*  Fil de préparation des plans VDP2 (rendu Vulkan) et sa copie figée de l'état.

    VIDCSVdp2DrawScreens (vidcs.c) tourne dans son propre fil, de VBlankIN (ligne
    VBlankLineCount) jusqu'au premier HBlankIN de la ligne VBlankLineCount suivante, où
    la composition attend son résultat : une image entière en parallèle des SH-2.
    Pendant ce temps les SH-2 continuent d'écrire la VRAM, la CRAM et les registres ; le
    fil de préparation lit donc une copie prise au départ (même contenu que celui que la
    préparation lisait avant, dans le fil principal). Dans la seconde compilation de
    vidcs.c, vk_rename.h renvoie Vdp2Ram, Vdp2ColorRam, Vdp2Lines, Vdp2Regs,
    cell_scroll_data, Vdp2Ram_Updated et Vdp2RamIsUpdated vers cette copie.

    Ce fichier n'inclut pas vk_rename.h : il voit l'état vivant. */
#include <stdlib.h>
#include <string.h>

#include "core.h"
#include "threads.h"
#include "vdp1.h"
#include "vdp2.h"
#include "yui.h"

extern u8 Vdp2Ram_Updated;

u8* vk_Vdp2RamSnap = NULL;
u8* vk_Vdp2ColorRamSnap = NULL;
static Vdp2 snap_regs;
Vdp2* vk_Vdp2RegsSnap = &snap_regs;
Vdp2 vk_Vdp2LinesSnap[270];
struct CellScrollData vk_cell_scroll_dataSnap[270];
u8 vk_Vdp2Ram_UpdatedSnap = 0;
u16 vk_snap_vdp1_tvmr = 0;
Vdp2External_struct vk_Vdp2ExternalSnap;  /* cycles d'accès VRAM, interrupteurs d'affichage */

u8 vk_Vdp2RamIsUpdatedSnap(void) { return vk_Vdp2Ram_UpdatedSnap; }

/* --- Messagerie : écritures des SH-2 en VRAM et CRAM, datées dans l'ordre (vdp2.c) ---
   La copie du fil VDP2 est tenue à jour en rejouant ces écritures au lieu de recopier
   1,3 Mo à chaque image. Une rafale trop longue, un reset ou un chargement d'état font
   reprendre la copie en entier. */
typedef struct { u8 cram, size; u32 addr, val; } V2Msg;
static V2Msg* v2msgs = NULL;
static size_t v2n = 0, v2cap = 0;
static int v2overflow = 0;
extern void (*g_vdp2_msg_write)(int cram, int size, u32 addr, u32 val);
extern int g_vdp2_msg_resync;

static void v2_msg_write(int cram, int size, u32 addr, u32 val) {
  if (v2overflow) return;
  if (v2n == v2cap) {
    if (v2cap >= (1u << 20)) {  /* plus d'un million d'écritures : copie entière */
      v2overflow = 1;
      return;
    }
    v2cap = v2cap ? v2cap * 2 : 65536;
    v2msgs = (V2Msg*)realloc(v2msgs, v2cap * sizeof(V2Msg));
  }
  V2Msg* m = &v2msgs[v2n++];
  m->cram = (u8)cram;
  m->size = (u8)size;
  m->addr = addr;
  m->val = val;
}

/* Fil principal, au départ de la préparation : met la copie du fil VDP2 à l'état vivant. */
void vk_vdp2_snapshot(void) {
  if (!vk_Vdp2RamSnap) vk_Vdp2RamSnap = (u8*)malloc(0x100000);
  if (!vk_Vdp2ColorRamSnap) vk_Vdp2ColorRamSnap = (u8*)malloc(0x1000);
  g_vdp2_msg_write = v2_msg_write;
  if (g_vdp2_msg_resync || v2overflow) {
    memcpy(vk_Vdp2RamSnap, Vdp2Ram, 0x100000);
    memcpy(vk_Vdp2ColorRamSnap, Vdp2ColorRam, 0x1000);
    g_vdp2_msg_resync = 0;
    v2overflow = 0;
  } else {
    for (size_t i = 0; i < v2n; ++i) {
      const V2Msg* m = &v2msgs[i];
      u8* mem = m->cram ? vk_Vdp2ColorRamSnap : vk_Vdp2RamSnap;
      if (m->cram) {
        if (m->size == 1) T2WriteByte(mem, m->addr, (u8)m->val);
        else if (m->size == 2) T2WriteWord(mem, m->addr, (u16)m->val);
        else T2WriteLong(mem, m->addr, m->val);
      } else {
        if (m->size == 1) T1WriteByte(mem, m->addr, (u8)m->val);
        else if (m->size == 2) T1WriteWord(mem, m->addr, (u16)m->val);
        else T1WriteLong(mem, m->addr, m->val);
      }
    }
  }
  v2n = 0;
  memcpy(&snap_regs, Vdp2Regs, sizeof(Vdp2));
  memcpy(vk_Vdp2LinesSnap, Vdp2Lines, sizeof(vk_Vdp2LinesSnap));
  memcpy(vk_cell_scroll_dataSnap, cell_scroll_data, sizeof(vk_cell_scroll_dataSnap));
  vk_Vdp2Ram_UpdatedSnap = Vdp2Ram_Updated;
  Vdp2Ram_Updated = 0;  /* les écritures qui suivent seront vues à la préparation suivante */
  vk_snap_vdp1_tvmr = Vdp1Regs->TVMR;
  memcpy(&vk_Vdp2ExternalSnap, &Vdp2External, sizeof(Vdp2External));
}

#include <time.h>
static unsigned long long ns_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (unsigned long long)t.tv_sec * 1000000000ull + t.tv_nsec; }
unsigned long long g_tm_prep_wait_ns = 0, g_tm_rbg_flush_ns = 0, g_tm_prep_run_ns = 0;

/* --- Fil de préparation : un travail par image, sémaphores (une fois par image) --- */
static void (*prep_fn)(void) = NULL;
static YabSem* prep_go = NULL;
static YabSem* prep_done = NULL;
static int prep_busy = 0;
static int prep_started = 0;
static volatile int prep_quit = 0;

static void* prep_main(void* p) {
  (void)p;
  for (;;) {
    YabSemWait(prep_go);
    if (prep_quit) break;
    unsigned long long a = ns_now();
    prep_fn();
    g_tm_prep_run_ns += ns_now() - a;
    YabSemPost(prep_done);
  }
  return NULL;
}

/* Lance fn dans le fil de préparation ; sans fil (KRONOS_VDP2_SYNC=1), l'exécute tout de suite. */
void vk_vdp2_prep_start(void (*fn)(void)) {
  static int sync_mode = -1;
  if (sync_mode < 0) sync_mode = getenv("KRONOS_VDP2_SYNC") != NULL;
  if (sync_mode) {
    fn();
    return;
  }
  if (!prep_started) {
    prep_go = YabThreadCreateSem(0);
    prep_done = YabThreadCreateSem(0);
    prep_quit = 0;
    YabThreadStart(YAB_THREAD_VDP2_BACK, prep_main, NULL);
    prep_started = 1;
  }
  prep_fn = fn;
  prep_busy = 1;
  YabSemPost(prep_go);
}

/* Attend la fin de la préparation en cours (aucune effet s'il n'y en a pas). */
extern void vkrbg_flush(void);
void vk_vdp2_prep_join(void) {
  unsigned long long t0 = ns_now();
  if (prep_busy) {
    YabSemWait(prep_done);
    prep_busy = 0;
  }
  unsigned long long t1 = ns_now();
  vkrbg_flush();  /* calculs RBG demandés par la préparation : dans le fil principal */
  g_tm_prep_wait_ns += t1 - t0;
  g_tm_rbg_flush_ns += ns_now() - t1;
}

void vk_vdp2_prep_stop(void) {
  vk_vdp2_prep_join();
  if (!prep_started) return;
  prep_quit = 1;
  YabSemPost(prep_go);
  YabThreadWait(YAB_THREAD_VDP2_BACK);
  prep_started = 0;
}
