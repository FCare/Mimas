/*  Fil VDP2 (rendu Vulkan) : préparation des plans par bandes de lignes, sur son propre état.

    Les SH-2 (fil principal) envoient au fil VDP2, dans l'ordre, une file de messages :
    écritures VRAM/CRAM, fin de chaque ligne visible (HBlankIN, registres de la ligne) et
    fin d'image (VBlankIN). Le fil VDP2 tient sa copie de la VRAM, de la CRAM et des
    registres par ligne à jour en rejouant ces messages ; dans la seconde compilation de
    vidcs.c, vk_snap_names.h renvoie Vdp2Ram, Vdp2ColorRam, Vdp2Lines, Vdp2Regs,
    cell_scroll_data, Vdp2External, Vdp2Ram_Updated et Vdp2RamIsUpdated vers cette copie.

    Rendu par bandes (docs/modernisation/RENDU_PAR_BANDES.md) : dès la fin de la ligne 0,
    les plans NBG sont préparés pour toute l'image avec l'état de ce moment. Un changement
    de registres à la ligne L, ou une écriture VRAM dans une page qu'un plan a lue, coupe
    la bande du plan à L : ce qui est déjà préparé reste pour les lignes < L, la suite est
    refaite avec le nouvel état. En fin d'image : fond, couleur de ligne, fenêtres, RBG,
    comme avant (état de fin d'image). La composition attend la fin de ce travail.
    KRONOS_VDP2_BANDES=0 : tout préparer en fin d'image (comportement d'avant, référence).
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
u8 vk_Vdp2Ram_UpdatedSnap = 0;
u16 vk_snap_vdp1_tvmr = 0;
Vdp2External_struct vk_Vdp2ExternalSnap;  /* cycles d'accès VRAM, interrupteurs d'affichage */

u8 vk_Vdp2RamIsUpdatedSnap(void) { return vk_Vdp2Ram_UpdatedSnap; }

/* ------------------------------------------------------------------------- */
/* Pages de VRAM lues par chaque plan pendant sa préparation (vk_snap_names.h renvoie  */
/* Vdp2RamRead* de vidcs.c ici).                                                  */
/* ------------------------------------------------------------------------- */
/* trk_hi[p][page] : 1 + dernière ligne d'écran pour laquelle le plan p a lu la page (0 : pas
   lue). vidcs.c renseigne vk_trk_line (ligne la plus basse servie par la lecture en cours ;
   0x7FFF quand elle n'est pas connue : toute l'image). */
static u16 trk_hi[6][256];  /* NBG0..NBG3, RBG0, RBG1 */
/* Propres au fil qui prépare : les zones « vivantes » de vidcs.c (VDP1, composition) lisent
   aussi la VRAM et la CRAM par les mêmes fonctions, dans le fil principal ; elles ne doivent
   pas entrer dans le suivi (sinon les coupures dépendraient de l'ordre des fils). */
static _Thread_local u16* trk_cur = NULL;
_Thread_local int vk_trk_line = 0x7FFF;
#define TRK_PAGE(a) (((a) & 0x7FFFF) >> 12)
static inline void trk_mark(u32 a) {
  if (!trk_cur) return;
  const u16 v = (u16)(vk_trk_line + 1);
  u16* e = &trk_cur[TRK_PAGE(a)];
  if (*e < v) *e = v;
}
u8 FASTCALL vk_trk_rb(SH2_struct* c, u8* m, u32 a) { trk_mark(a); return Vdp2RamReadByte(NULL, m, a); }
u16 FASTCALL vk_trk_rw(SH2_struct* c, u8* m, u32 a) { trk_mark(a); return Vdp2RamReadWord(NULL, m, a); }
u32 FASTCALL vk_trk_rl(SH2_struct* c, u8* m, u32 a) { trk_mark(a); return Vdp2RamReadLong(NULL, m, a); }
/* motif déjà décodé réutilisé plus bas : ses pages servent aussi à vk_trk_line */
void vk_trk_mark_range(u32 a, u32 size) {
  if (!trk_cur || size == 0) return;
  for (u32 pg = TRK_PAGE(a); pg <= TRK_PAGE(a + size - 1); ++pg) trk_mark(pg << 12);
}
/* CRAM lue par la préparation (manuel du VDP2, « Color RAM ») : bit de poids fort des
   couleurs en calcul de couleur spécial mode 3 (Vdp2GetCCOn), table de coefficients des
   RBG en CRAM (CRKTE) et couleurs des RBG résolues dans le calcul GPU, qui reçoit toute
   la CRAM. Par blocs de 64 octets, avec la dernière ligne servie comme pour la VRAM. */
static u16 trk_cram_hi[6][64];
static _Thread_local int trk_plane = -1;
static inline void trk_cram_mark(u32 a) {
  if (trk_plane < 0) return;
  const u16 v = (u16)(vk_trk_line + 1);
  u16* e = &trk_cram_hi[trk_plane][(a & 0xFFF) >> 6];
  if (*e < v) *e = v;
}
/* vidcs.c : lecture d'une couleur (index de couleur, tous modes de CRAM couverts) */
void vk_trk_cram_index(u32 colorindex) { trk_cram_mark(colorindex << 1); trk_cram_mark(colorindex << 2); }
/* rbg_compute.cpp : le calcul GPU reçoit toute la CRAM */
void vk_trk_cram_all(void) {
  if (trk_plane < 0) return;
  for (int i = 0; i < 64; ++i) trk_cram_hi[trk_plane][i] = 0x7FFF;
}
/* vidcs.c : début et fin de la préparation d'une bande du plan p (0 à 3 : NBG, 4 et 5 : RBG) */
void vk_trk_begin(int p) {
  memset(trk_hi[p], 0, sizeof(trk_hi[p]));
  memset(trk_cram_hi[p], 0, sizeof(trk_cram_hi[p]));
  trk_cur = trk_hi[p];
  trk_plane = p;
  vk_trk_line = 0x7FFF;
}
void vk_trk_end(void) { trk_cur = NULL; trk_plane = -1; vk_trk_line = 0x7FFF; }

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

/* État du fil principal recopié pour le fil VDP2 (lu après le message qui l'annonce) */
static Vdp2 line_regs[270];
static struct CellScrollData line_cs[270];
static Vdp2 end_regs;
static Vdp2External_struct ext_start, ext_end;
static u16 end_tvmr;
static u8 end_ram_updated;

/* Fonctions de vidcs.c (seconde compilation) */
static void (*cb_prologue)(void) = NULL;          /* fil principal, ligne 0, fil VDP2 arrêté */
static void (*cb_start)(void) = NULL;             /* fil VDP2 : préparer les NBG dès la ligne 0 */
static void (*cb_cut)(int planes, int line) = NULL; /* fil VDP2 : couper les plans (masque) à line */
static void (*cb_end)(int display, int redo) = NULL;/* fil VDP2 : fin d'image */
void vk_vdp2_set_band_callbacks(void (*prologue)(void), void (*start)(void), void (*cut)(int, int), void (*end)(int, int)) {
  cb_prologue = prologue;
  cb_start = start;
  cb_cut = cut;
  cb_end = end;
}

static void (*cb_line)(int line) = NULL;          /* fil VDP2 : fin de la ligne line, état à jour */
void vk_vdp2_set_line_callback(void (*line)(int)) { cb_line = line; }

static int bands_on = -1, sync_mode = -1;
static void read_env(void) {
  if (bands_on < 0) { const char* e = getenv("KRONOS_VDP2_BANDES"); bands_on = !(e && *e == '0'); }
  if (sync_mode < 0) sync_mode = getenv("KRONOS_VDP2_SYNC") != NULL;
}

/* --- Fil VDP2 --- */
static int max_lines(void) { return yabsys.VBlankLineCount < 270 ? yabsys.VBlankLineCount : 270; }
static int c_in_frame = 0;   /* une ligne 0 a été traitée depuis la dernière fin d'image */
static int c_next_line = 0;  /* ligne que touchent les écritures en cours */
static int c_pending = 0;    /* plans à couper à c_next_line (écritures VRAM) */
u8 vk_rbg_dirty_banks = 0;   /* banques VRAM écrites depuis le dernier envoi aux RBG (vidcs.c) */
extern int Vdp2GetBank(Vdp2* regs, u32 addr);

static void apply_write(const V2Msg* m) {
  if (m->type == M_CRAM) {
    u8* mem = vk_Vdp2ColorRamSnap;
    int same;
    if (m->size == 1) { same = T2ReadByte(mem, m->addr) == (u8)m->val; T2WriteByte(mem, m->addr, (u8)m->val); }
    else if (m->size == 2) { same = T2ReadWord(mem, m->addr) == (u16)m->val; T2WriteWord(mem, m->addr, (u16)m->val); }
    else { same = T2ReadLong(mem, m->addr) == m->val; T2WriteLong(mem, m->addr, m->val); }
    /* Les couleurs des NBG sont lues par ligne à la composition (commongl.c) ; ne coupent
       que les plans qui ont lu ce bloc de CRAM pendant leur préparation. */
    if (same || !c_in_frame || !bands_on || c_next_line >= max_lines()) return;
    const unsigned b0 = (m->addr & 0xFFF) >> 6, b1 = ((m->addr + m->size - 1) & 0xFFF) >> 6;
    for (int p = 0; p < 6; ++p)
      if (trk_cram_hi[p][b0] > c_next_line || trk_cram_hi[p][b1] > c_next_line) c_pending |= 1 << p;
    return;
  }
  u8* mem = vk_Vdp2RamSnap;
  int same;
  if (m->size == 1) { same = T1ReadByte(mem, m->addr) == (u8)m->val; T1WriteByte(mem, m->addr, (u8)m->val); }
  else if (m->size == 2) { same = T1ReadWord(mem, m->addr) == (u16)m->val; T1WriteWord(mem, m->addr, (u16)m->val); }
  else { same = T1ReadLong(mem, m->addr) == m->val; T1WriteLong(mem, m->addr, m->val); }
  /* Coupe les plans qui liront encore cette page pour une ligne >= c_next_line. Une valeur
     inchangée ne coupe rien. */
  if (same) return;
  vknbg_rec_write(m->addr, m->size);  /* plans NBG sur GPU : bloc à renvoyer */
  const int line = c_next_line < max_lines() ? c_next_line : max_lines() - 1;
  Vdp2* lr = &vk_Vdp2LinesSnap[line >= 0 ? line : 0];
  const int bank = Vdp2GetBank(lr, m->addr) & 3;
  vk_rbg_dirty_banks |= (u8)(1 << bank);
  if (!c_in_frame || !bands_on || c_next_line >= max_lines()) return;
  const unsigned pg = TRK_PAGE(m->addr), pg2 = TRK_PAGE(m->addr + m->size - 1);
  for (int p = 0; p < 6; ++p)
    if (trk_hi[p][pg] > c_next_line || trk_hi[p][pg2] > c_next_line) c_pending |= 1 << p;
  /* RBG : le GPU lit la VRAM sans suivi ; une écriture dans une banque réservée aux RBG
     (RAMCTL, RDBS), ou dans n'importe quelle banque si aucune ne l'est, coupe les RBG
     affichés à cette ligne. */
  if (lr->BGON & 0x30) {
    const int rdbs_all = lr->RAMCTL & 0xFF;
    if (rdbs_all == 0 || ((lr->RAMCTL >> (bank * 2)) & 3)) c_pending |= lr->BGON & 0x30;
  }
}

/* Plans (bits 0 à 3 : NBG0 à NBG3, 4 et 5 : RBG0 et RBG1) dont la préparation dépend des
   registres qui diffèrent entre a et b. Registres propres à un plan (d'après le manuel du
   VDP2) : seulement ce plan ; registres des RBG : les deux RBG ; compteurs : aucun ; tout le
   reste : tous (prudent). */
static int planes_changed(const Vdp2* a, const Vdp2* b) {
  Vdp2 x, y;
  int m = 0;
  memcpy(&x, a, sizeof(Vdp2));
  memcpy(&y, b, sizeof(Vdp2));
  /* champ entier propre à un ensemble de plans */
#define OWN(f, planes) do { if (memcmp(&x.f, &y.f, sizeof(x.f))) m |= (planes); memset(&x.f, 0, sizeof(x.f)); memset(&y.f, 0, sizeof(y.f)); } while (0)
  /* champ partagé par morceaux de bits */
#define BITS(f, mask, planes) do { if ((x.f ^ y.f) & (mask)) m |= (planes); x.f &= (u16)~(mask); y.f &= (u16)~(mask); } while (0)
  /* état et compteurs : ne décrivent pas l'image */
  OWN(TVSTAT, 0); OWN(HCNT, 0); OWN(VCNT, 0);
  /* NBG0 */
  OWN(SCXIN0, 1); OWN(SCXDN0, 1); OWN(SCYIN0, 1); OWN(SCYDN0, 1); OWN(ZMXN0, 1); OWN(ZMYN0, 1);
  OWN(PNCN0, 1); OWN(MPABN0, 1); OWN(MPCDN0, 1); OWN(VCSTA, 1 | 2); OWN(LSTA0, 1);
  /* NBG1 */
  OWN(SCXIN1, 2); OWN(SCXDN1, 2); OWN(SCYIN1, 2); OWN(SCYDN1, 2); OWN(ZMXN1, 2); OWN(ZMYN1, 2);
  OWN(PNCN1, 2); OWN(MPABN1, 2); OWN(MPCDN1, 2); OWN(LSTA1, 2);
  /* NBG2, NBG3 */
  OWN(SCXN2, 4); OWN(SCYN2, 4); OWN(PNCN2, 4); OWN(MPABN2, 4); OWN(MPCDN2, 4);
  OWN(SCXN3, 8); OWN(SCYN3, 8); OWN(PNCN3, 8); OWN(MPABN3, 8); OWN(MPCDN3, 8);
  /* RBG seuls */
#define RB 0x30
  OWN(PNCR, RB); OWN(MPOFR, RB);
  OWN(MPABRA, RB); OWN(MPCDRA, RB); OWN(MPEFRA, RB); OWN(MPGHRA, RB); OWN(MPIJRA, RB); OWN(MPKLRA, RB); OWN(MPMNRA, RB); OWN(MPOPRA, RB);
  OWN(MPABRB, RB); OWN(MPCDRB, RB); OWN(MPEFRB, RB); OWN(MPGHRB, RB); OWN(MPIJRB, RB); OWN(MPKLRB, RB); OWN(MPMNRB, RB); OWN(MPOPRB, RB);
  OWN(RPMD, RB); OWN(RPRCTL, RB); OWN(KTCTL, RB); OWN(KTAOF, RB); OWN(OVPNRA, RB); OWN(OVPNRB, RB); OWN(RPTA, RB);
  OWN(PRIR, RB); OWN(CCRR, RB);
  /* registres partagés bit à bit */
  BITS(CHCTLA, 0x00FF, 1); BITS(CHCTLA, 0xFF00, 2);
  BITS(CHCTLB, 0x000F, 4); BITS(CHCTLB, 0x00F0, 8); BITS(CHCTLB, 0xFF00, RB);
  BITS(BMPNA, 0x00FF, 1); BITS(BMPNA, 0xFF00, 2); BITS(BMPNB, 0xFFFF, RB);
  BITS(PLSZ, 0x0003, 1); BITS(PLSZ, 0x000C, 2); BITS(PLSZ, 0x0030, 4); BITS(PLSZ, 0x00C0, 8); BITS(PLSZ, 0xFF00, RB);
  BITS(MPOFN, 0x000F, 1); BITS(MPOFN, 0x00F0, 2); BITS(MPOFN, 0x0F00, 4); BITS(MPOFN, 0xF000, 8);
  BITS(ZMCTL, 0x00FF, 1); BITS(ZMCTL, 0xFF00, 2);
  OWN(SCRCTL, 1 | 2);  /* NBG0 et NBG1 lisent chacun le défilement vertical par cellule de l'autre */
  BITS(PRINA, 0x00FF, 1); BITS(PRINA, 0xFF00, 2); BITS(PRINB, 0x00FF, 4); BITS(PRINB, 0xFF00, 8);
  BITS(CCRNA, 0x00FF, 1); BITS(CCRNA, 0xFF00, 2); BITS(CCRNB, 0x00FF, 4); BITS(CCRNB, 0xFF00, 8);
  BITS(CRAOFA, 0x000F, 1); BITS(CRAOFA, 0x00F0, 2); BITS(CRAOFA, 0x0F00, 4); BITS(CRAOFA, 0xF000, 8);
#undef OWN
#undef BITS
#undef RB
  if (memcmp(&x, &y, sizeof(Vdp2))) m = 0x3F;
  return m;
}

/* Lignes [line, fin) de la copie : registres et défilement de la ligne line. Renvoie les
   plans NBG touchés par le changement (0 : rien n'a changé pour eux). */
static int set_lines_from(int line) {
  const int n = max_lines();
  int planes = planes_changed(&vk_Vdp2LinesSnap[line], &line_regs[line]);
  const int cs = memcmp(&vk_cell_scroll_dataSnap[line], &line_cs[line], sizeof(struct CellScrollData)) != 0;
  if (cs) planes |= 1 | 2;  /* défilement vertical par cellule : NBG0 et NBG1 */
  if (line == 0 || cs || memcmp(&vk_Vdp2LinesSnap[line], &line_regs[line], sizeof(Vdp2)))
    for (int i = line; i < n; ++i) {
      memcpy(&vk_Vdp2LinesSnap[i], &line_regs[line], sizeof(Vdp2));
      memcpy(&vk_cell_scroll_dataSnap[i], &line_cs[line], sizeof(struct CellScrollData));
    }
  return planes;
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
        c_pending = 0;
        vknbg_rec_line(0);
        if (cb_line) cb_line(0);
        if (bands_on && cb_start) cb_start();
      } else if (L < max_lines()) {
        vknbg_rec_line(L);
        c_pending |= set_lines_from(L);
        if (cb_line) cb_line(L);
        vknbg_rot_line(L);
        if (c_in_frame && bands_on && c_pending && cb_cut) cb_cut(c_pending, L);
        c_pending = 0;
      }
      c_next_line = L + 1;
      return 0;
    }
    case M_END: {
      const int display = (int)(m->val & 1), redo = (int)((m->val >> 1) & 1);
      if (c_in_frame) { extern void vknbg_fin_image(int nl); vknbg_fin_image(max_lines()); }
      memcpy(&snap_regs, &end_regs, sizeof(Vdp2));
      memcpy(&vk_Vdp2ExternalSnap, &ext_end, sizeof(ext_end));
      vk_snap_vdp1_tvmr = end_tvmr;
      /* sans bandes : comme avant ; avec : banques écrites depuis le dernier envoi aux RBG */
      vk_Vdp2Ram_UpdatedSnap = bands_on ? vk_rbg_dirty_banks : end_ram_updated;
      if (cb_end) cb_end(display, redo || !bands_on || !c_in_frame);
      c_in_frame = 0;
      c_pending = 0;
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
unsigned long long g_tm_prep_wait_ns = 0, g_tm_rbg_flush_ns = 0, g_tm_prep_run_ns = 0, g_tm_prep_cpu_ns = 0;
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
  push(cram ? M_CRAM : M_VRAM, (u8)size, 0, addr, val);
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
      g_vdp2_msg_resync = 0;
      ring_overflow = 0;
      vk_rbg_dirty_banks = 0xF;  /* les RBG relisent toute la VRAM */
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
  end_ram_updated = Vdp2Ram_Updated;
  Vdp2Ram_Updated = 0;
  resume();  /* après vk_vdp2_sync */
  if (oracle_on) vk_oracle_fin_image();
  push(M_END, 0, 0, 0, (u32)(display | (redo << 1)));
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
extern void vkrbg_flush(void);
void vk_vdp2_prep_join(void) {
  unsigned long long t0 = ns_now();
  wait_stops();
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
  YabSemPost(prep_resume);
  YabThreadWait(YAB_THREAD_VDP2_BACK);
  prep_started = 0;
}

void vk_vdp2_init(void) { ensure_started(); }
