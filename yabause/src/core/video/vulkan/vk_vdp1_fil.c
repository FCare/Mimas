/*  Fil VDP1 (rendu Vulkan) : le tracé des commandes VDP1 sort du fil des SH-2.

    Le fil des SH-2 garde tout ce que voit l'émulation : lecture de la liste de commandes,
    minutage (cycles VDP1 par ligne), registres (EDSR, COPR, découpage), interruption de fin
    de tracé (sys/vdp1/src/vdp1.c). Il n'envoie au fil VDP1 que le travail de tracé, dans
    l'ordre, par une file sans verrou :
      - les écritures dans la VRAM du VDP1 (le fil VDP1 tient sa propre copie) ;
      - chaque commande à tracer (vdp1_add / vdp1_add_upscale) avec les registres VDP1
        (découpage, TVMR) et SPCTL du VDP2 du moment ;
      - début et fin de tracé (startVdp1Render / endVdp1Render).
    Tout ce qui lit ou change le framebuffer VDP1 ou le lot de commandes GPU depuis le fil
    principal (lecture/écriture du framebuffer par le CPU, effacement, échange des tampons,
    composition, calculs RBG) attend d'abord que le fil VDP1 ait tout traité
    (vk_vdp1_sync). Le résultat ne dépend donc pas de l'ordre des fils.

    Dans vdp1_compute_vk.c et vk_vdp1.c, Vdp1Regs, Vdp1Ram, Vdp2Regs et le suivi de la
    VRAM à envoyer sont renvoyés vers l'état propre au fil VDP1 (vk_vdp1_fil.h).
    KRONOS_VDP1_FIL=0 : tracé dans le fil principal (comportement d'avant). */
#include <stdlib.h>
#include <time.h>
#include <string.h>

#include "core.h"
#include "threads.h"
#include "vdp1.h"
#include "vdp2.h"
#include "vdp1_exact.h"

/* État vu par le tracé (vk_vdp1_fil.h) */
Vdp1 vk1_regs_cur;
Vdp2 vk1_vdp2_cur;          /* seul SPCTL sert */
u8* vk1_ram = NULL;         /* copie de la VRAM du VDP1 */
int vk1_ram_start = 0x0, vk1_ram_end = 0x80000;  /* zone à envoyer au GPU */
int vk1_ram_dirty = 1;

/* Fonctions de tracé (seconde compilation de vdp1_compute.c, renommées vk_*) */
extern int vdp1_add(vdp1cmd_struct* cmd, int clipcmd);
extern int vdp1_add_upscale(vdp1cmd_struct* cmd, int clipcmd);
extern void startVdp1Render(void);
extern void endVdp1Render(void);
extern void startVdp1RenderUpscale(void);
extern void endVdp1RenderUpscale(void);

enum { V1_RAM = 0, V1_ADD = 1, V1_ADD_UP = 2, V1_START = 3, V1_END = 4, V1_START_UP = 5, V1_END_UP = 6,
       V1_XCMD = 7, V1_XLIGNE = 8 };
typedef struct {
  int type, clip;
  u32 addr, val;
  int size;
  u16 spctl;
  union {
    struct { vdp1cmd_struct cmd; Vdp1 regs; } a;   /* ancien tracé, début et fin de liste */
    V1xCmd xc;                                    /* tracé exact : commande du marcheur */
    V1xLigne xl;                                  /* tracé exact : ligne du marcheur */
  } x;
} V1Msg;

/* Tracé exact (vk_vdp1x.inc, docs/modernisation/VDP1_EXACT.md) */
extern void vk1x_cmd(const V1xCmd* c);
extern void vk1x_ligne(const V1xLigne* l);
extern void vk1x_flush_lot(void);
extern void vk1x_note_coupe_vram(void);
extern int vk1x_vram_lue(u32 adr, int taille, int en_cours);

#define V1_RING 8192
static V1Msg* ring = NULL;
static size_t ring_head = 0, ring_tail = 0;
static int fil_on = -1;
static int started = 0;
static volatile int quit = 0;
static YabSem* go = NULL;
static YabSem* idle_sem = NULL;
static volatile int sync_wanted = 0;
static int sleeping = 0;  /* le fil VDP1 attend un réveil */
static int dernier_depart_agrandi = 0;  /* tracé agrandi (2X, 4X) : ancien tracé */

/* Fin de la liste de commandes du VDP1 : le lot part tout de suite vers le GPU, qui trace
   pendant que les SH-2 continuent, au lieu d'attendre la composition en fin d'image (la
   charge du GPU s'étale dans l'image). KRONOS_VDP1_FLUSH=0 : envoi à la composition. */
extern void vk1_flush(int wait);
static void early_flush(void) {
  static int on = -1;
  if (on < 0) { const char* e = getenv("KRONOS_VDP1_FLUSH"); on = !(e && *e == '0'); }
  if (on) vk1_flush(0);
}

static void apply(const V1Msg* m) {
  switch (m->type) {
    case V1_XCMD: vk1x_cmd(&m->x.xc); return;
    case V1_XLIGNE: vk1x_ligne(&m->x.xl); return;
    case V1_RAM:
      /* une écriture dans une rangée de texture lue par une ligne du lot ouvert le clôt d'abord :
         les lignes déjà rangées lisent la VRAM d'avant (sauf celles de la commande en cours de
         tracé, m->clip : vk1x_vram_lue) */
      if (vk1x_vram_lue(m->addr, m->size, m->clip)) { vk1x_note_coupe_vram(); vk1x_flush_lot(); }
      if (m->size == 1) T1WriteByte(vk1_ram, m->addr, (u8)m->val);
      else if (m->size == 2) T1WriteWord(vk1_ram, m->addr, (u16)m->val);
      else T1WriteLong(vk1_ram, m->addr, m->val);
      vk1_ram_dirty = 1;
      if (vk1_ram_start > (int)m->addr) vk1_ram_start = (int)m->addr;
      if (vk1_ram_end < (int)(m->addr + m->size)) vk1_ram_end = (int)(m->addr + m->size);
      return;
    default:
      break;
  }
  memcpy(&vk1_regs_cur, &m->x.a.regs, sizeof(Vdp1));
  vk1_vdp2_cur.SPCTL = m->spctl;
  switch (m->type) {
    case V1_ADD: { vdp1cmd_struct c = m->x.a.cmd; vdp1_add(&c, m->clip); break; }
    case V1_ADD_UP: { vdp1cmd_struct c = m->x.a.cmd; vdp1_add_upscale(&c, m->clip); break; }
    case V1_START: startVdp1Render(); break;
    case V1_END: vk1x_flush_lot(); endVdp1Render(); early_flush(); break;
    case V1_START_UP: startVdp1RenderUpscale(); break;
    case V1_END_UP: endVdp1RenderUpscale(); early_flush(); break;
  }
}

static void drain(void) {
  for (;;) {
    const size_t head = __atomic_load_n(&ring_head, __ATOMIC_ACQUIRE);
    size_t tail = ring_tail;
    if (tail == head) return;
    while (tail != head) {
      apply(&ring[tail % V1_RING]);
      ++tail;
      __atomic_store_n(&ring_tail, tail, __ATOMIC_RELEASE);
    }
  }
}

static _Thread_local int in_worker = 0;
static void* worker(void* p) {
  (void)p;
  in_worker = 1;
  for (;;) {
    drain();
    if (__atomic_load_n(&sync_wanted, __ATOMIC_ACQUIRE)) vk1x_flush_lot();
    if (__atomic_exchange_n(&sync_wanted, 0, __ATOMIC_ACQ_REL)) YabSemPost(idle_sem);
    /* s'endormir, sauf si un message ou une demande est arrivé entre-temps */
    __atomic_store_n(&sleeping, 1, __ATOMIC_SEQ_CST);
    if (__atomic_load_n(&ring_head, __ATOMIC_SEQ_CST) != ring_tail || __atomic_load_n(&sync_wanted, __ATOMIC_SEQ_CST)) {
      if (__atomic_exchange_n(&sleeping, 0, __ATOMIC_SEQ_CST)) continue;
    }
    YabSemWait(go);
    if (quit) break;
  }
  return NULL;
}

extern void (*g_vdp1_ram_hook)(int size, u32 addr, u32 val, int en_cours);
extern void (*g_vdp1_resync_hook)(void);
static void ram_hook(int size, u32 addr, u32 val, int en_cours);
void vk_vdp1_resync_ram(void);
static int enabled(void) {
  if (fil_on < 0) {
    const char* e = getenv("KRONOS_VDP1_FIL");
    fil_on = !(e && *e == '0');
  }
  return fil_on;
}

static void ensure(void) {
  if (!vk1_ram) {
    vk1_ram = (u8*)calloc(1, 0x80000);
    if (Vdp1Ram) memcpy(vk1_ram, Vdp1Ram, 0x80000);  /* sinon : recopiée à la remise à zéro */
    vk1_ram_start = 0;
    vk1_ram_end = 0x80000;
    vk1_ram_dirty = 1;
    g_vdp1_ram_hook = ram_hook;
    g_vdp1_resync_hook = vk_vdp1_resync_ram;
  }
  if (enabled() && !started) {
    ring = (V1Msg*)malloc(sizeof(V1Msg) * V1_RING);
    go = YabThreadCreateSem(0);
    idle_sem = YabThreadCreateSem(0);
    quit = 0;
    YabThreadStart(YAB_THREAD_VDP1_0, worker, NULL);
    started = 1;
  }
}

/* Fil principal : réserve une place (attend si la file est pleine). */
static void v1_wake(void);
unsigned long long g_tm_vdp1_file_pleine_ns;   /* mesure (KRONOS_TIMING) : fil principal bloqué, file pleine */
static V1Msg* reserve(void) {
  if (ring_head - __atomic_load_n(&ring_tail, __ATOMIC_ACQUIRE) >= V1_RING) {
    struct timespec a, b;
    clock_gettime(CLOCK_MONOTONIC, &a);
    while (ring_head - __atomic_load_n(&ring_tail, __ATOMIC_ACQUIRE) >= V1_RING) {
      v1_wake();
      YabThreadYield();
    }
    clock_gettime(CLOCK_MONOTONIC, &b);
    g_tm_vdp1_file_pleine_ns += (unsigned long long)(b.tv_sec - a.tv_sec) * 1000000000ull + (b.tv_nsec - a.tv_nsec);
  }
  return &ring[ring_head % V1_RING];
}
static void v1_wake(void) {
  if (__atomic_exchange_n(&sleeping, 0, __ATOMIC_SEQ_CST)) YabSemPost(go);
}
static void commit(void) {
  __atomic_store_n(&ring_head, ring_head + 1, __ATOMIC_SEQ_CST);
  v1_wake();
}

static void post(int type, vdp1cmd_struct* cmd, int clip) {
  ensure();
  /* sans fil, ou depuis le tracé lui-même (drawQuad relance startVdp1Render) : tout de suite */
  if (!started || in_worker) {
    V1Msg m;
    m.type = type;
    m.clip = clip;
    if (cmd) m.x.a.cmd = *cmd;
    if (in_worker) { m.x.a.regs = vk1_regs_cur; m.spctl = vk1_vdp2_cur.SPCTL; }
    else { memcpy(&m.x.a.regs, Vdp1Regs, sizeof(Vdp1)); m.spctl = Vdp2Regs->SPCTL; }
    apply(&m);
    if (cmd) *cmd = m.x.a.cmd;
    return;
  }
  V1Msg* m = reserve();
  m->type = type;
  m->clip = clip;
  if (cmd) m->x.a.cmd = *cmd;
  memcpy(&m->x.a.regs, Vdp1Regs, sizeof(Vdp1));
  m->spctl = Vdp2Regs->SPCTL;
  commit();
}

void vk_vdp1_post_add(vdp1cmd_struct* cmd, int clip) { post(V1_ADD, cmd, clip); }
void vk_vdp1_post_add_upscale(vdp1cmd_struct* cmd, int clip) { post(V1_ADD_UP, cmd, clip); }
void vk_vdp1_post_start(int upscale) { dernier_depart_agrandi = upscale; post(upscale ? V1_START_UP : V1_START, NULL, 0); }
void vk_vdp1_post_end(int upscale) { post(upscale ? V1_END_UP : V1_END, NULL, 0); }

/* Écriture SH-2/DMA dans la VRAM du VDP1 (crochet de sys/vdp1/src/vdp1.c). */
static void ram_hook(int size, u32 addr, u32 val, int en_cours) {
  if (!started) {
    if (!vk1_ram) return;
    V1Msg m;
    m.type = V1_RAM; m.size = size; m.addr = addr & 0x7FFFF; m.val = val; m.clip = en_cours;
    apply(&m);
    return;
  }
  V1Msg* m = reserve();
  m->type = V1_RAM;
  m->size = size;
  m->addr = addr & 0x7FFFF;
  m->val = val;
  m->clip = en_cours;
  commit();
}

/* Fil principal : attend que le fil VDP1 ait tout tracé ; ensuite l'état du tracé est
   celui du fil principal (registres VDP1 vivants). */
#include <time.h>
unsigned long long g_tm_vdp1_sync_ns, g_vdp1_syncs, g_vdp1_syncs_waited;
void vk_vdp1_sync(void) {
  if (in_worker) return;  /* appelée par le tracé lui-même (vdp1_write…) */
  ensure();
  g_vdp1_syncs++;
  if (started && __atomic_load_n(&ring_tail, __ATOMIC_ACQUIRE) != ring_head) {
    struct timespec a, b;
    clock_gettime(CLOCK_MONOTONIC, &a);
    __atomic_store_n(&sync_wanted, 1, __ATOMIC_SEQ_CST);
    v1_wake();
    YabSemWait(idle_sem);
    clock_gettime(CLOCK_MONOTONIC, &b);
    g_tm_vdp1_sync_ns += (unsigned long long)(b.tv_sec - a.tv_sec) * 1000000000ull + (b.tv_nsec - a.tv_nsec);
    g_vdp1_syncs_waited++;
  }
  /* lot du tracé exact encore ouvert (le fil VDP1, inactif maintenant, ne le clôt qu'à la fin
     de la liste ou sur demande) : il part avant tout ce qui suit */
  vk1x_flush_lot();
  if (Vdp1Regs) memcpy(&vk1_regs_cur, Vdp1Regs, sizeof(Vdp1));
  if (Vdp2Regs) vk1_vdp2_cur.SPCTL = Vdp2Regs->SPCTL;
}

/* Fil principal, après un chargement d'état ou une remise à zéro : VRAM recopiée. */
void vk_vdp1_resync_ram(void) {
  vk_vdp1_sync();
  if (!vk1_ram || !Vdp1Ram) return;
  memcpy(vk1_ram, Vdp1Ram, 0x80000);
  vk1_ram_start = 0;
  vk1_ram_end = 0x80000;
  vk1_ram_dirty = 1;
}

/* Tracé exact : enregistrements du marcheur (fil des SH-2, sys/vdp1/src/vdp1.c), dans l'ordre
   des écritures en VRAM. KRONOS_VDP1=ancien : ancien tracé (par commande, en flottants). */
static void post_x(int type, const V1xCmd* c, const V1xLigne* l) {
  ensure();
  if (!started || in_worker) {
    V1Msg m;
    m.type = type;
    if (c) m.x.xc = *c; else m.x.xl = *l;
    apply(&m);
    return;
  }
  V1Msg* m = reserve();
  m->type = type;
  if (c) m->x.xc = *c; else m->x.xl = *l;
  commit();
}
static void hook_cmd(const V1xCmd* c) { post_x(V1_XCMD, c, NULL); }
static void hook_ligne(const V1xLigne* l) { post_x(V1_XLIGNE, NULL, l); }
static int exact_actif(void) {
  static int on = -1;
  if (on < 0) { const char* e = getenv("KRONOS_VDP1"); on = !(e && !strcmp(e, "ancien")); }
  return on && !dernier_depart_agrandi;
}
extern void (*g_v1x_cmd_hook)(const V1xCmd*);
extern void (*g_v1x_ligne_hook)(const V1xLigne*);
extern int (*g_v1x_actif)(void);
static void __attribute__((constructor)) v1x_hooks(void) {
  g_v1x_cmd_hook = hook_cmd;
  g_v1x_ligne_hook = hook_ligne;
  g_v1x_actif = exact_actif;
}
