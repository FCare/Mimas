/* Interface M68K_struct de Kronos pour le 68000 exact au cycle de bus (Moira, m68kbus.h).
   Le SCSP (scsp.c) se sert aussi directement de m68kbus pour ce qui est daté : horloge,
   niveau IPL à sa date, échantillons au milieu d'une instruction, états d'attente. */
#include "m68kcore.h"
#include "m68kmoira.h"
#include "m68kbus.h"

static M68K_READ *rd8, *rd16;
static M68K_WRITE *wr8, *wr16;
static uint32_t lit8(uint32_t a) { return rd8(a); }
static uint32_t lit16(uint32_t a) { return rd16(a); }
static void ecrit8(uint32_t a, uint32_t v) { wr8(a, v); }
static void ecrit16(uint32_t a, uint32_t v) { wr16(a, v); }

static int M68KMoiraInit(void) { M68kBusInit(lit8, lit16, ecrit8, ecrit16); return 0; }
static void M68KMoiraDeInit(void) { }
static void M68KMoiraReset(void) { M68kBusReset(); }
static s32 FASTCALL M68KMoiraExec(s32 cycles) {
  const int64_t t0 = M68kBusNow();
  return (s32)(M68kBusRunUntil(t0 + cycles) - t0);
}
static M68kBusState lire(void) { M68kBusState s; M68kBusGetState(&s); return s; }
static u32 M68KMoiraGetDReg(u32 n) { return lire().d[n & 7]; }
static u32 M68KMoiraGetAReg(u32 n) { M68kBusState s = lire(); return n < 7 ? s.a[n] : ((s.sr & 0x2000) ? s.ssp : s.usp); }
static u32 M68KMoiraGetPC(void) { return lire().pc; }
static u32 M68KMoiraGetSR(void) { return lire().sr; }
static u32 M68KMoiraGetUSP(void) { return lire().usp; }
static u32 M68KMoiraGetMSP(void) { return lire().ssp; }
static void ecrire(void (*f)(M68kBusState *, u32, u32), u32 n, u32 v) { M68kBusState s = lire(); f(&s, n, v); M68kBusSetState(&s); }
static void fd(M68kBusState *s, u32 n, u32 v) { s->d[n & 7] = v; }
static void fa(M68kBusState *s, u32 n, u32 v) { if (n < 7) s->a[n] = v; else if (s->sr & 0x2000) s->ssp = v; else s->usp = v; }
static void fpc(M68kBusState *s, u32 n, u32 v) { (void)n; s->pc = v; }
static void fsr(M68kBusState *s, u32 n, u32 v) { (void)n; s->sr = (u16)v; }
static void fusp(M68kBusState *s, u32 n, u32 v) { (void)n; s->usp = v; }
static void fssp(M68kBusState *s, u32 n, u32 v) { (void)n; s->ssp = v; }
static void M68KMoiraSetDReg(u32 n, u32 v) { ecrire(fd, n, v); }
static void M68KMoiraSetAReg(u32 n, u32 v) { ecrire(fa, n, v); }
static void M68KMoiraSetPC(u32 v) { ecrire(fpc, 0, v); }
static void M68KMoiraSetSR(u32 v) { ecrire(fsr, 0, v); }
static void M68KMoiraSetUSP(u32 v) { ecrire(fusp, 0, v); }
static void M68KMoiraSetMSP(u32 v) { ecrire(fssp, 0, v); }
static void M68KMoiraSetFetch(u32 l, u32 h, pointer p) { (void)l; (void)h; (void)p; }
static void FASTCALL M68KMoiraSetIRQ(s32 level) { M68kBusSetIPL(level > 0 ? level : 0); }
static void FASTCALL M68KMoiraWriteNotify(u32 a, u32 s) { (void)a; (void)s; }
static void M68KMoiraSetReadB(M68K_READ *f) { rd8 = f; }
static void M68KMoiraSetReadW(M68K_READ *f) { rd16 = f; }
static void M68KMoiraSetWriteB(M68K_WRITE *f) { wr8 = f; }
static void M68KMoiraSetWriteW(M68K_WRITE *f) { wr16 = f; }

M68K_struct M68KMoira = {
  M68KCORE_MOIRA,
  "Moira (exact au cycle de bus)",
  M68KMoiraInit,
  M68KMoiraDeInit,
  M68KMoiraReset,
  M68KMoiraExec,
  M68KMoiraGetDReg,
  M68KMoiraGetAReg,
  M68KMoiraGetPC,
  M68KMoiraGetSR,
  M68KMoiraGetUSP,
  M68KMoiraGetMSP,
  M68KMoiraSetDReg,
  M68KMoiraSetAReg,
  M68KMoiraSetPC,
  M68KMoiraSetSR,
  M68KMoiraSetUSP,
  M68KMoiraSetMSP,
  M68KMoiraSetFetch,
  M68KMoiraSetIRQ,
  M68KMoiraWriteNotify,
  M68KMoiraSetReadB,
  M68KMoiraSetReadW,
  M68KMoiraSetWriteB,
  M68KMoiraSetWriteW
};
