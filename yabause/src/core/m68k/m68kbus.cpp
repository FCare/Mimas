/* 68000 du son exact au cycle de bus : Moira habillé pour Kronos (voir m68kbus.h).
   Réglages de Moira (définis pour toutes ses unités par CMake et tests/m68k/construire.sh) :
   MOIRA_PRECISE_TIMING (le temps avance cycle de bus par cycle de bus, chaque accès à sa
   date), MOIRA_EMULATE_ADDRESS_ERROR, MOIRA_EMULATE_FC, compatibilité DEFAULT (le vrai
   68000). */
#include "Moira.h"
#include "MoiraSerialization.h"
#include "m68kbus.h"
#include <cstring>

#if !MOIRA_PRECISE_TIMING || !MOIRA_EMULATE_ADDRESS_ERROR
#error "Moira doit être compilé avec MOIRA_PRECISE_TIMING et MOIRA_EMULATE_ADDRESS_ERROR"
#endif

using namespace moira;

namespace {

M68kBusRead g_rd8, g_rd16;
M68kBusWrite g_wr8, g_wr16;
M68kBusHook g_hook;
M68kBusEventFn g_event;
M68kBusIackFn g_iack;
int64_t g_event_date = INT64_MAX;
/* Changements du niveau présenté sur IPL0-2 pas encore vus par le 68000 (deux au plus) */
int64_t g_ipl_date[2] = { INT64_MAX, INT64_MAX };
int g_ipl_niv[2];
int64_t g_prochain = INT64_MAX;   /* min(g_event_date, g_ipl_date[0]) */
int64_t g_e0;                      /* horloge à la remise à zéro : origine de l'horloge E */

class Saturn68k : public Moira {
public:
  Saturn68k() { setModel(CPUModel::M68000); }

  /* Le temps passe : avant chaque cycle de bus (2 cycles d'adresse) et pendant les
     opérations internes. Un événement daté (échantillon du SCSP...) tombe ici, à sa date. */
  void sync(int cycles) override {
    clock += cycles;
    while (clock >= g_prochain) {
      if (clock >= g_ipl_date[0]) {
        setIPL((u8)g_ipl_niv[0]);
        g_ipl_date[0] = g_ipl_date[1]; g_ipl_niv[0] = g_ipl_niv[1]; g_ipl_date[1] = INT64_MAX;
      } else {
        const int64_t d = g_event_date;
        g_event_date = INT64_MAX;
        g_event(d);
      }
      g_prochain = g_event_date < g_ipl_date[0] ? g_event_date : g_ipl_date[0];
    }
  }
  void wait(int cycles) { sync(cycles); }

  int debut(u32 a, int ecr, int taille) const {
    if (!g_hook) return 0;
    /* TAS : l'écriture fait partie du même cycle de bus que la lecture (AS tenu) ; DTACK,
       déjà donné, reste présent (FX68K, SCSP de MiSTer) : pas d'attente. */
    if (ecr && rmwCycle) { g_hook(a, ecr, taille | M68KBUS_SUITE_RMW, getFC()); return 0; }
    return g_hook(a, ecr, taille, getFC());
  }
  void attendre(int w) const { if (w > 0) const_cast<Saturn68k *>(this)->wait(w); }

  u8 read8(u32 a) const override { const int w = debut(a, 0, 1); const u8 v = (u8)g_rd8(a); attendre(w); return v; }
  u16 read16(u32 a) const override { const int w = debut(a, 0, 2); const u16 v = (u16)g_rd16(a); attendre(w); return v; }
  u32 read32(u32 a) const override { return (u32)read16(a) << 16 | read16(a + 2); }
  u16 read16OnReset(u32 a) const override { return (u16)g_rd16(a); }
  u16 read16Dasm(u32 a) const override { return (u16)g_rd16(a); }
  void write8(u32 a, u8 v) const override { const int w = debut(a, 1, 1); g_wr8(a, v); attendre(w); }
  void write16(u32 a, u16 v) const override { const int w = debut(a, 1, 2); g_wr16(a, v); attendre(w); }
  void write32(u32 a, u32 v) const override { write16(a, (u16)(v >> 16)); write16(a + 2, (u16)v); }

  /* Saturn : le SCSP répond à tout acquittement d'interruption par VPA (autovecteur, MiSTer
     SCAVEC_N = FC2 & FC1 & FC0). */
  IrqMode readIrqVector(u8 niveau, u8 *) const override {
    /* Cycle d'acquittement par VPA : le 68000 le cale sur son horloge E (une période de 10
       cycles, comptée depuis sa remise à zéro). Durée relevée sur FX68K (tests/m68k/irq_moira,
       12 720 essais) : 5 à 14 cycles de plus que ce que Moira compte, selon la phase de E. */
    const int phase = (int)((clock - g_e0) % 10);
    int w = 5 + ((6 - phase) % 10 + 10) % 10;
    if (g_iack) w += g_iack(clock, niveau);
    attendre(w);
    return IrqMode::AUTO;
  }

  void setState(const M68kBusState *s) {
    setSR(s->sr | 0x2000);
    setISP(s->ssp);
    setUSP(s->usp);
    setSR(s->sr);
    for (int i = 0; i < 8; i++) setD(i, s->d[i]);
    for (int i = 0; i < 7; i++) setA(i, s->a[i]);
    setPC(s->pc);
    setPC0(s->pc);
    queue.ird = s->ird;
    queue.irc = s->irc;
    g_ipl_date[0] = g_ipl_date[1] = INT64_MAX;
    setIPL(s->ipl);
    reg.ipl = s->ipl;
    if (s->stopped) flags |= State::STOPPED; else flags &= ~State::STOPPED;
  }
  template <class A> void serializeAll(A &ar) {
    serialize(ar);
    ar << g_e0 << g_ipl_date[0] << g_ipl_date[1] << g_ipl_niv[0] << g_ipl_niv[1];
    g_prochain = g_event_date < g_ipl_date[0] ? g_event_date : g_ipl_date[0];
  }
  void getState(M68kBusState *s) const {
    for (int i = 0; i < 8; i++) s->d[i] = getD(i);
    for (int i = 0; i < 7; i++) s->a[i] = getA(i);
    s->usp = getUSP(); s->ssp = getISP(); s->sr = getSR(); s->pc = getPC();
    s->ird = queue.ird; s->irc = queue.irc;
    s->stopped = isStopped(); s->ipl = getIPL();
  }
};

Saturn68k *g_cpu;

}  // namespace

extern "C" {

void M68kBusInit(M68kBusRead rd8, M68kBusRead rd16, M68kBusWrite wr8, M68kBusWrite wr16) {
  g_rd8 = rd8; g_rd16 = rd16; g_wr8 = wr8; g_wr16 = wr16;
  if (!g_cpu) g_cpu = new Saturn68k();
}
void M68kBusSetHook(M68kBusHook hook) { g_hook = hook; }
void M68kBusSetIack(M68kBusIackFn fn) { g_iack = fn; }
void M68kBusReset(void) { g_e0 = g_cpu->getClock(); g_cpu->reset(); }
int64_t M68kBusNow(void) { return g_cpu->getClock(); }
void M68kBusSetNow(int64_t t) { g_cpu->setClock(t); }
void M68kBusWait(int cycles) { if (cycles > 0) g_cpu->wait(cycles); }
void M68kBusStep(void) { g_cpu->execute(); }
int64_t M68kBusRunUntil(int64_t t) {
  while (g_cpu->getClock() < t) g_cpu->execute();
  return g_cpu->getClock();
}
/* FX68K prend une interruption à la fin de la première instruction dont le dernier cycle de
   bus commence au moins 2 cycles après l'apparition du niveau (synchronisation des broches
   IPL) ; Moira regarde IPL 2 cycles après le début de ce cycle : le niveau lui parvient
   4 cycles après son apparition (tests/m68k/irq_moira, 12 720 essais). */
enum { IPL_RETARD = 4 };
void M68kBusSetIPLAt(int niveau, int64_t date) {
  const int64_t d = date + IPL_RETARD;
  if (g_ipl_date[0] == INT64_MAX) { g_ipl_date[0] = d; g_ipl_niv[0] = niveau; }
  else if (g_ipl_date[1] == INT64_MAX && d >= g_ipl_date[0]) { g_ipl_date[1] = d; g_ipl_niv[1] = niveau; }
  else { g_ipl_date[1] = d; g_ipl_niv[1] = niveau; }   /* plus de deux changements en 4 cycles : le dernier gagne */
  if (d < g_prochain) g_prochain = d;
  if (g_cpu->getClock() >= d) g_cpu->wait(0);
}
void M68kBusSetIPL(int niveau) { M68kBusSetIPLAt(niveau, g_cpu->getClock()); }
int M68kBusGetIPL(void) { return g_ipl_date[1] != INT64_MAX ? g_ipl_niv[1] : g_ipl_date[0] != INT64_MAX ? g_ipl_niv[0] : g_cpu->getIPL(); }
void M68kBusSetEvent(int64_t date, M68kBusEventFn fn) {
  g_event_date = date; g_event = fn;
  g_prochain = g_event_date < g_ipl_date[0] ? g_event_date : g_ipl_date[0];
}
int M68kBusStopped(void) { return g_cpu->isStopped(); }
int M68kBusHalted(void) { return g_cpu->isHalted(); }
void M68kBusGetState(M68kBusState *s) { g_cpu->getState(s); }
void M68kBusSetState(const M68kBusState *s) { g_cpu->setState(s); }
uint32_t M68kBusStateSize(void) { ByteWriter w; g_cpu->serializeAll(w); return (uint32_t)w.size(); }
void M68kBusSave(uint8_t *dst) {
  ByteWriter w; g_cpu->serializeAll(w);
  memcpy(dst, w.data().data(), w.size());
}
int M68kBusLoad(const uint8_t *src, uint32_t n) {
  try { ByteReader r(src, n); g_cpu->serializeAll(r); return r.consumed() == n ? 0 : -1; } catch (...) { return -1; }
}
uint64_t M68kBusChecksum(void) { return g_cpu->checksum(); }

}  // extern "C"
