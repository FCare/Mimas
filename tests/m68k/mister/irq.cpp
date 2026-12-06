// Interruptions et STOP du 68000 du cœur MiSTer (FX68K), simulé par Verilator, branché comme
// sur la Saturn : autovecteur (VPA = FC à 7, SCAVEC_N de SCSP.sv), DTACK dès AS.
//
// Chaque essai part d'une remise à zéro et exécute un petit programme : MOVE #sr,SR puis un
// corps (suite de NOP, MULU longs, accès mémoire, ou STOP). Le niveau L est présenté sur IPL
// au cycle T (compté depuis la fin du préchargement de la première instruction du corps,
// comme une durée de la suite SingleStepTests) et y reste. On relève :
//   - la fin du cycle de bus qui lit le deuxième mot de la routine (fin du traitement de
//     l'exception, même convention que les durées de la suite) ;
//   - le PC et le SR empilés ;
//   - la date du cycle d'acquittement (lecture avec FC = 7).
// Une ligne par essai sur la sortie : corps, L, masque, T, puis « fin pc sr iack », ou
// « - » si l'interruption n'a pas été prise dans la fenêtre.
//
//   irq [--trace] > resultats.txt
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <vector>
#include "Vfx68k.h"
#include "Vfx68k___024root.h"

static Vfx68k *top;
static uint8_t *mem;
static std::vector<uint32_t> sale;
static int phase, trace, as_avant = 1, as_fin, nouvelle_lecture;
static long cycles;
static uint32_t derniere_lecture;
static int fc_lecture;

static void pose16(uint32_t a, uint16_t v) { a &= 0xFFFFFF; mem[a] = v >> 8; mem[a + 1] = (uint8_t)v; sale.push_back(a); sale.push_back(a + 1); }
static void pose32(uint32_t a, uint32_t v) { pose16(a, v >> 16); pose16(a + 2, (uint16_t)v); }
static uint16_t lit16(uint32_t a) { return (uint16_t)(mem[a & 0xFFFFFF] << 8 | mem[(a + 1) & 0xFFFFFF]); }

static void demi(void) {
  top->enPhi1 = phase == 0; top->enPhi2 = phase == 1;
  top->clk = 0; top->eval();
  {
    const uint32_t a = ((uint32_t)top->eab << 1) & 0xFFFFFF;
    const int fc = top->FC0 | top->FC1 << 1 | top->FC2 << 2;
    top->VPAn = !(fc == 7 && !top->ASn);
    top->DTACKn = top->ASn || fc == 7;
    top->iEdb = lit16(a);
    if (!top->ASn && !top->eRWn) {
      if (!top->UDSn) { mem[a] = top->oEdb >> 8; sale.push_back(a); }
      if (!top->LDSn) { mem[(a + 1) & 0xFFFFFF] = (uint8_t)top->oEdb; sale.push_back((a + 1) & 0xFFFFFF); }
    }
    nouvelle_lecture = 0;
    if (as_avant && !top->ASn && top->eRWn) { derniere_lecture = a; nouvelle_lecture = 1; fc_lecture = fc; }
    if (trace && as_avant && !top->ASn) fprintf(stderr, "  cycle %ld : %s %06X fc %d\n", cycles, top->eRWn ? "lit" : "ecrit", a, fc);
    as_fin = !as_avant && top->ASn;
    as_avant = top->ASn;
  }
  top->eval();
  top->clk = 1; top->eval();
  if (phase == 1) cycles++;
  phase ^= 1;
}

enum { C_NOP, C_MULU, C_MEM, C_STOP, NB_CORPS };
static const char *const nom_corps[NB_CORPS] = { "nop", "mulu", "mem", "stop" };

int main(int argc, char **argv) {
  for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "--trace")) trace = 1;
  Verilated::commandArgs(argc, argv);
  top = new Vfx68k;
  mem = (uint8_t *)calloc(1, 0x1000000);
  top->HALTn = 1; top->VPAn = 1; top->BERRn = 1; top->BRn = 1; top->BGACKn = 1; top->DTACKn = 1;
  const int seul_corps = getenv("IRQ_CORPS") ? atoi(getenv("IRQ_CORPS")) : -1;
  for (int corps = 0; corps < NB_CORPS; corps++) {
    if (seul_corps >= 0 && corps != seul_corps) continue;
    for (int L = 1; L <= 7; L++)
      for (int mi = 0; mi < 3; mi++) {
        const int masque = mi == 0 ? 0 : (mi == 1 ? L - 1 : L);
        if (mi == 1 && L == 1) continue;
        for (int T = 0; T < 160; T++) {
          if (trace && (getenv("IRQ_T") ? atoi(getenv("IRQ_T")) : 0) != T) continue;
          for (uint32_t x : sale) mem[x] = 0;
          sale.clear();
          pose32(0, 0x00000800); pose32(4, 0x00000400);
          for (int v = 1; v <= 7; v++) pose32(0x60 + 4 * v, 0x2000 + 0x10 * v);
          for (int v = 1; v <= 7; v++) { pose16(0x2000 + 0x10 * v, 0x4E71); pose16(0x2002 + 0x10 * v, 0x60FE); }
          uint32_t a = 0x400;
          pose16(a, 0x46FC); pose16(a + 2, (uint16_t)(0x2000 | masque << 8)); a += 4;   // MOVE #sr,SR
          const uint32_t debut = a;
          for (int k = 0; k < 64; k++) {
            switch (corps) {
              case C_NOP: pose16(a, 0x4E71); a += 2; break;                               // NOP
              case C_MULU: pose16(a, 0xC0FC); pose16(a + 2, 0xFFFF); a += 4; break;        // MULU #$FFFF,D0 (D0 = 0 : 38 + 2x16)
              case C_MEM: pose16(a, 0x2290); a += 2; break;                                // MOVE.L (A0),(A1) : A0 = A1 = 0
              case C_STOP: if (k == 0) { pose16(a, 0x4E72); pose16(a + 2, (uint16_t)(0x2000 | masque << 8)); a += 4; } else { pose16(a, 0x4E71); a += 2; } break;
            }
          }
          // remise à zéro
          phase = 0; cycles = 0; as_avant = 1;
          top->IPL0n = top->IPL1n = top->IPL2n = 1;
          top->extReset = 1; top->pwrUp = 1;
          for (int j = 0; j < 8; j++) demi();
          top->extReset = 0; top->pwrUp = 0;
          long s = -1, fin = -1, iack = -1; int lus_routine = 0;
          const uint32_t routine = 0x2000 + 0x10 * L;
          for (long garde = 0; garde < 3000 && fin < 0; garde++) {
            demi();
            // S : fin de la lecture du deuxième mot du corps (préchargement de debut + 2)
            if (s < 0 && as_fin && derniere_lecture == debut + 2 && fc_lecture != 7) s = cycles;
            if (s >= 0 && cycles - s == T && phase == 0) { top->IPL0n = !(L & 1); top->IPL1n = !(L & 2); top->IPL2n = !(L & 4); }
            if (s >= 0 && nouvelle_lecture && fc_lecture == 7 && iack < 0) iack = cycles - s;
            if (s >= 0 && as_fin && derniere_lecture == routine) lus_routine = 1;
            if (s >= 0 && lus_routine && as_fin && derniere_lecture == routine + 2) fin = cycles - s;
            if (s >= 0 && cycles - s > 400) break;
          }
          if (fin >= 0) {
            const uint32_t sp = 0x800 - 6;
            const uint32_t pc = (uint32_t)lit16(sp + 2) << 16 | lit16(sp + 4);
            printf("%s %d %d %d %ld %X %04X %ld %ld\n", nom_corps[corps], L, masque, T, fin, pc - debut, lit16(sp), iack, s);
          } else
            printf("%s %d %d %d -\n", nom_corps[corps], L, masque, T);
        }
      }
  }
  return 0;
}
