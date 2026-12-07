/*  Fil VDP2 (rendu Vulkan) : relevés ligne par ligne, sur son propre état.

    Les SH-2 (fil principal) envoient au fil VDP2, dans l'ordre, une file de messages :
    écritures VRAM/CRAM, fin de chaque ligne visible (HBlankIN, registres de la ligne) et
    fin d'image (VBlankIN). Le fil VDP2 tient sa copie de la VRAM, de la CRAM et des
    registres par ligne à jour en rejouant ces messages ; dans vidcs.c, vk_snap_names.h
    renvoie Vdp2Ram, Vdp2ColorRam, Vdp2Lines, Vdp2Regs, cell_scroll_data et Vdp2External
    vers cette copie.

    À chaque fin de ligne : registres de la ligne et blocs de VRAM écrits pour les plans
    calculés par le GPU (vk_nbg.c), paramètres de rotation, écran de fond, écran de couleur
    de ligne et fenêtres (vidcs.c, vk_line_capture). La composition attend la fin d'image.
    KRONOS_VDP2_SYNC=1 : messages traités dans le fil principal.

    Ce fichier n'inclut pas vk_snap_names.h : il voit l'état vivant. */
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include "core.h"
#include "threads.h"
#include "vdp1.h"
#include "vdp2.h"
#include "yui.h"
#include "yabause.h"
#include "vk_nbg.h"

extern u8 Vdp2Ram_Updated;

u8* vk_Vdp2RamSnap = NULL;
u8* vk_Vdp2ColorRamSnap = NULL;
static Vdp2 snap_regs;
Vdp2* vk_Vdp2RegsSnap = &snap_regs;
Vdp2 vk_Vdp2LinesSnap[270];
struct CellScrollData vk_cell_scroll_dataSnap[270];
u16 vk_snap_vdp1_tvmr = 0;
Vdp2External_struct vk_Vdp2ExternalSnap;  /* cycles d'accès VRAM, interrupteurs d'affichage */

/* ------------------------------------------------------------------------- */
/* File de messages SH-2 → fil VDP2 (un producteur, un consommateur, sans verrou) */
/* ------------------------------------------------------------------------- */
enum { M_VRAM = 0, M_CRAM = 1, M_LINE = 2, M_END = 3, M_SYNC = 4 };
typedef struct { u8 type, size; u16 line; u32 addr, val; } V2Msg;
#define V2_RING (1u << 20)
static V2Msg* ring = NULL;
static size_t ring_head = 0;  /* écrit par le producteur */
static size_t ring_tail = 0;  /* écrit par le consommateur */
static int main_paused = 1;   /* producteur : le fil VDP2 est arrêté entre fin d'image et ligne 0 */
static int ring_overflow = 0; /* file pleine pendant l'arrêt : copie entière à la ligne 0 */

extern void (*g_vdp2_msg_write)(int cram, int size, u32 addr, u32 val);
extern void (*g_vdp2_line_hook)(int line);
extern int g_vdp2_msg_resync;
extern int g_vdp2_msg_point;

/* État du fil principal recopié pour le fil VDP2 (lu après le message qui l'annonce) */
static Vdp2 line_regs[270];
static struct CellScrollData line_cs[270];
static Vdp2 end_regs;
static Vdp2External_struct ext_start, ext_end;
static u16 end_tvmr;

/* Fonctions de vidcs.c (seconde compilation) */
static void (*cb_prologue)(void) = NULL;          /* fil principal, ligne 0, fil VDP2 arrêté */
static void (*cb_start)(void) = NULL;             /* fil VDP2 : préparer les NBG dès la ligne 0 */
static void (*cb_end)(int display, int redo) = NULL;/* fil VDP2 : fin d'image */
void vk_vdp2_set_band_callbacks(void (*prologue)(void), void (*start)(void), void (*cut)(int, int), void (*end)(int, int)) {
  cb_prologue = prologue;
  cb_start = start;
  (void)cut;  /* plus de coupure : les plans sont calculés par le GPU à chaque ligne */
  cb_end = end;
}

static void (*cb_line)(int line) = NULL;          /* fil VDP2 : fin de la ligne line, état à jour */
void vk_vdp2_set_line_callback(void (*line)(int)) { cb_line = line; }

static int sync_mode = -1;
static void read_env(void) {
  if (sync_mode < 0) sync_mode = getenv("KRONOS_VDP2_SYNC") != NULL;
}

/* --- Fil VDP2 --- */
static int max_lines(void) { return yabsys.VBlankLineCount < 270 ? yabsys.VBlankLineCount : 270; }
static int c_in_frame = 0;   /* une ligne 0 a été traitée depuis la dernière fin d'image */
static int c_next_line = 0;  /* ligne que touchent les écritures en cours */

extern void vk_cram_midline(int point);  /* vidcs.c */
int vk_cram_dirty = 1;  /* vidcs.c : CRAM de la copie changée depuis la dernière rangée relevée */
static void apply_write(const V2Msg* m) {
  if (m->type == M_CRAM) {
    u8* mem = vk_Vdp2ColorRamSnap;
    if (m->line) vk_cram_midline((int)m->line - 1);  /* écriture en cours de rangée : coupure avant elle */
    vk_cram_dirty = 1;
    if (m->size == 1) T2WriteByte(mem, m->addr, (u8)m->val);
    else if (m->size == 2) T2WriteWord(mem, m->addr, (u16)m->val);
    else T2WriteLong(mem, m->addr, m->val);
    return;
  }
  u8* mem = vk_Vdp2RamSnap;
  int same;
  if (m->size == 1) { same = T1ReadByte(mem, m->addr) == (u8)m->val; T1WriteByte(mem, m->addr, (u8)m->val); }
  else if (m->size == 2) { same = T1ReadWord(mem, m->addr) == (u16)m->val; T1WriteWord(mem, m->addr, (u16)m->val); }
  else { same = T1ReadLong(mem, m->addr) == m->val; T1WriteLong(mem, m->addr, m->val); }
  /* plans calculés par le GPU : bloc à renvoyer (une valeur inchangée ne coûte rien) */
  if (!same) vknbg_rec_write(m->addr, m->size);
}

/* Lignes [line, fin) de la copie : registres et défilement de la ligne line. */
static void set_lines_from(int line) {
  const int n = max_lines();
  const int cs = memcmp(&vk_cell_scroll_dataSnap[line], &line_cs[line], sizeof(struct CellScrollData)) != 0;
  if (line == 0 || cs || memcmp(&vk_Vdp2LinesSnap[line], &line_regs[line], sizeof(Vdp2)))
    for (int i = line; i < n; ++i) {
      memcpy(&vk_Vdp2LinesSnap[i], &line_regs[line], sizeof(Vdp2));
      memcpy(&vk_cell_scroll_dataSnap[i], &line_cs[line], sizeof(struct CellScrollData));
    }
}

/* Traite un message ; renvoie 1 s'il faut s'arrêter (fin d'image, synchronisation). */
static int process(const V2Msg* m) {
  switch (m->type) {
    case M_VRAM:
    case M_CRAM:
      apply_write(m);
      return 0;
    case M_LINE: {
      const int L = m->line;
      if (L == 0) {
        set_lines_from(0);
        memcpy(&snap_regs, &line_regs[0], sizeof(Vdp2));
        memcpy(&vk_Vdp2ExternalSnap, &ext_start, sizeof(ext_start));
        c_in_frame = 1;
        vknbg_rec_line(0);
        if (cb_line) cb_line(0);
        if (cb_start) cb_start();
      } else if (L < max_lines()) {
        vknbg_rec_line(L);
        set_lines_from(L);
        if (cb_line) cb_line(L);
        vknbg_rot_line(L);
      }
      c_next_line = L + 1;
      return 0;
    }
    case M_END: {
      const int display = (int)(m->val & 1), redo = (int)((m->val >> 1) & 1);
      { extern void vknbg_exbg_set(int k); vknbg_exbg_set((int)((m->val >> 2) & 7) - 1); }
      if (c_in_frame) { extern void vknbg_fin_image(int nl); vknbg_fin_image(max_lines()); }
      memcpy(&snap_regs, &end_regs, sizeof(Vdp2));
      memcpy(&vk_Vdp2ExternalSnap, &ext_end, sizeof(ext_end));
      vk_snap_vdp1_tvmr = end_tvmr;
      if (cb_end) cb_end(display, redo || !c_in_frame);
      c_in_frame = 0;
      c_next_line = 0;
      return 1;
    }
    case M_SYNC:
      return 1;
  }
  return 0;
}

#include <time.h>
static unsigned long long ns_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (unsigned long long)t.tv_sec * 1000000000ull + t.tv_nsec; }
unsigned long long g_tm_prep_wait_ns = 0, g_tm_prep_run_ns = 0, g_tm_prep_cpu_ns = 0;
static unsigned long long cpu_now(void) { struct timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t); return (unsigned long long)t.tv_sec * 1000000000ull + t.tv_nsec; }

static YabSem* prep_go = NULL;     /* réveille le fil VDP2 */
static YabSem* prep_stop = NULL;   /* le fil VDP2 a traité une fin d'image ou une synchronisation */
static YabSem* prep_resume = NULL; /* le fil VDP2 peut reprendre après un arrêt */
static int prep_started = 0;
static volatile int prep_quit = 0;

/* Vide la file jusqu'à une fin d'image ou une synchronisation (renvoie 1) ou jusqu'au bout. */
static int drain(void) {
  unsigned long long a = ns_now(), c = cpu_now();
  int stop = 0;
  size_t tail = ring_tail;
  for (;;) {
    const size_t head = __atomic_load_n(&ring_head, __ATOMIC_ACQUIRE);
    if (tail == head) break;
    while (tail != head) {
      const V2Msg m = ring[tail & (V2_RING - 1)];
      ++tail;
      __atomic_store_n(&ring_tail, tail, __ATOMIC_RELEASE);
      if (process(&m)) { stop = 1; break; }
    }
    if (stop) break;
  }
  g_tm_prep_run_ns += ns_now() - a;
  g_tm_prep_cpu_ns += cpu_now() - c;
  return stop;
}

static void* prep_main(void* p) {
  (void)p;
  for (;;) {
    YabSemWait(prep_go);
    if (prep_quit) break;
    if (drain()) {
      /* arrêté : le fil principal lit la copie (calculs RBG, copie entière) jusqu'à la reprise */
      YabSemPost(prep_stop);
      YabSemWait(prep_resume);
      if (prep_quit) break;
    }
  }
  return NULL;
}

/* --- Fil principal --- */
static void wake(void) {
  if (sync_mode) {
    /* traité tout de suite ; un arrêt est compté comme dans le fil */
    if (drain()) YabSemPost(prep_stop);
  } else {
    YabSemPost(prep_go);
  }
}

static void push(u8 type, u8 size, u16 line, u32 addr, u32 val) {
  if (ring_overflow) return;
  size_t head = ring_head;
  while (head - __atomic_load_n(&ring_tail, __ATOMIC_ACQUIRE) >= V2_RING) {
    if (main_paused) { ring_overflow = 1; return; }  /* reprise par copie entière à la ligne 0 */
    wake();
    YabThreadYield();
  }
  V2Msg* m = &ring[head & (V2_RING - 1)];
  m->type = type;
  m->size = size;
  m->line = line;
  m->addr = addr;
  m->val = val;
  __atomic_store_n(&ring_head, head + 1, __ATOMIC_RELEASE);
}

/* Rendu oracle (vk_oracle.c, KRONOS_ORACLE) : il reçoit les mêmes commandes, relevées ici. */
extern int vk_oracle_actif(void);
extern void vk_oracle_ecriture(int cram, int size, u32 addr, u32 val);
extern int vk_oracle_veut_resync(void);
extern void vk_oracle_resync(const u8* vram, const u8* cram_t2);
extern void vk_oracle_ligne(int line, const Vdp2* r);
extern void vk_oracle_fin_image(void);
static int oracle_on = 0;

static void v2_msg_write(int cram, int size, u32 addr, u32 val) {
  if (oracle_on) vk_oracle_ecriture(cram, size, addr, val);
  /* CRAM : point de la rangée où tombe l'écriture (vdp2.c, g_vdp2_msg_point), 0 si aucun */
  push(cram ? M_CRAM : M_VRAM, (u8)size, cram && g_vdp2_msg_point >= 0 ? (u16)(g_vdp2_msg_point + 1) : 0, addr, val);
}

static int stops_pending = 0;  /* arrêts demandés (fin d'image, synchronisation) non encore attendus */
static int consumer_paused = 0;

static void wait_stops(void) {
  while (stops_pending > 0) {
    YabSemWait(prep_stop);
    --stops_pending;
    consumer_paused = 1;
  }
}

static void resume(void) {
  if (consumer_paused && !sync_mode) YabSemPost(prep_resume);
  consumer_paused = 0;
}

/* HBlankIN d'une ligne visible (vdp2.c). */
static void v2_line(int line) {
  if (line >= 270) return;
  if (line == 0) {
    wait_stops();  /* fil VDP2 arrêté depuis la fin d'image */
    if (cb_prologue) cb_prologue();
    if (oracle_on && (g_vdp2_msg_resync || ring_overflow || vk_oracle_veut_resync())) vk_oracle_resync(Vdp2Ram, Vdp2ColorRam);
    if (g_vdp2_msg_resync || ring_overflow) {
      /* tout ce qui est en file est déjà dans la mémoire vivante */
      ring_tail = ring_head = 0;
      memcpy(vk_Vdp2RamSnap, Vdp2Ram, 0x100000);
      vknbg_rec_all();
      memcpy(vk_Vdp2ColorRamSnap, Vdp2ColorRam, 0x1000);
      vk_cram_dirty = 1;
      g_vdp2_msg_resync = 0;
      ring_overflow = 0;
    }
    memcpy(&ext_start, &Vdp2External, sizeof(ext_start));
    resume();
    main_paused = 0;
  }
  memcpy(&line_regs[line], &Vdp2Lines[line], sizeof(Vdp2));
  memcpy(&line_cs[line], &cell_scroll_data[line], sizeof(struct CellScrollData));
  if (oracle_on) vk_oracle_ligne(line, &Vdp2Lines[line]);
  push(M_LINE, 0, (u16)line, 0, 0);
  wake();
}

static void ensure_started(void) {
  read_env();
  oracle_on = vk_oracle_actif();
  if (!vk_Vdp2RamSnap) vk_Vdp2RamSnap = (u8*)calloc(1, 0x100000);
  if (!vk_Vdp2ColorRamSnap) vk_Vdp2ColorRamSnap = (u8*)calloc(1, 0x1000);
  if (!ring) ring = (V2Msg*)malloc(sizeof(V2Msg) * V2_RING);
  if (!prep_go) {
    prep_go = YabThreadCreateSem(0);
    prep_stop = YabThreadCreateSem(0);
    prep_resume = YabThreadCreateSem(0);
  }
  if (!sync_mode && !prep_started) {
    prep_quit = 0;
    YabThreadStart(YAB_THREAD_VDP2_BACK, prep_main, NULL);
    prep_started = 1;
  }
  if (!g_vdp2_msg_write) {
    g_vdp2_msg_resync = 1;
    g_vdp2_msg_write = v2_msg_write;
    g_vdp2_line_hook = v2_line;
  }
}

/* Fil principal, VBlankIN (VIDCSVdp2Draw) : fin d'image. redo : la résolution a changé
   depuis la ligne 0, tout est à refaire (le fil VDP2 a été synchronisé). */
void vk_vdp2_frame_end(int display, int redo) {
  ensure_started();
  memcpy(&end_regs, Vdp2Regs, sizeof(Vdp2));
  memcpy(&ext_end, &Vdp2External, sizeof(ext_end));
  end_tvmr = Vdp1Regs->TVMR;
  Vdp2Ram_Updated = 0;
  resume();  /* après vk_vdp2_sync */
  if (oracle_on) vk_oracle_fin_image();
  { extern int vknbg_exbg_capture(void);   /* écran externe : sortie de la carte MPEG */
    const int ex = vknbg_exbg_capture();
    push(M_END, 0, 0, 0, (u32)(display | (redo << 1) | ((ex + 1) << 2))); }
  ++stops_pending;
  main_paused = 1;
  wake();
}

/* Fil principal : attend que le fil VDP2 ait traité tout ce qui précède (fil arrêté au retour). */
void vk_vdp2_sync(void) {
  ensure_started();
  resume();  /* fil déjà arrêté par une synchronisation précédente (chargement d'état) */
  push(M_SYNC, 0, 0, 0, 0);
  ++stops_pending;
  wake();
  wait_stops();
}
/* Reprise après vk_vdp2_sync : par vk_vdp2_frame_end. */

/* Fil principal, composition : attend la fin d'image en cours de préparation. */
void vk_vdp2_prep_join(void) {
  unsigned long long t0 = ns_now();
  wait_stops();
  g_tm_prep_wait_ns += ns_now() - t0;
}

void vk_vdp2_prep_stop(void) {
  vk_vdp2_prep_join();
  if (!prep_started) return;
  prep_quit = 1;
  YabSemPost(prep_go);
  YabSemPost(prep_resume);
  YabThreadWait(YAB_THREAD_VDP2_BACK);
  prep_started = 0;
}

void vk_vdp2_init(void) { ensure_started(); }
