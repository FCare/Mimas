// Validation du modèle de référence (dspref.c) contre le DSP de la SCU du cœur MiSTer,
// simulé par Verilator. Les deux exécutent les mêmes essais, pilotés par le même code
// (essai.h), et doivent passer par les mêmes états à chaque cycle.
//
//   valide [--cat N] [--debut N] [--nombre N] [--pas N] [--detail N]
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "VSCU_DSP.h"
#include "VSCU_DSP___024root.h"
#include "VSCU_DSP_SCU_DSP.h"
#include "VSCU_DSP_DSP_DATA_RAM__A6_D20.h"
#include "VSCU_DSP_DSP_PRG_RAM__D20_MBz1.h"
extern "C" {
#include "dspref.c"
}
#include "tirage.h"

static VSCU_DSP *top;
#define D (top->rootp->SCU_DSP)
static uint32_t di_tenu;

static void front(void) { top->CLK = 0; top->eval(); top->CLK = 1; top->eval(); }
static void pose(const DspIn *in, int montant) {
  top->CE_R = montant; top->CE_F = !montant; top->CE = montant && in->ce;
  top->WE = (montant && in->we) ? 15 : 0; top->A = in->we ? in->a : (in->re ? in->ra : 0);
  if (in->we) di_tenu = in->di;
  top->DI = di_tenu;
  top->RE = !montant && in->re;
  top->DMA_ACK = in->dma_ack; top->DMA_END = in->dma_end; top->DMA_DI = in->dma_di;
}
static void m_reset(void *) {
  top->RES_N = 1; top->RST_N = 0; top->CE = top->CE_R = top->CE_F = 0; top->WE = 0; top->RE = 0;
  top->DMA_ACK = 0; top->DMA_END = 0; top->CLK = 0; top->eval();
  top->RST_N = 1; top->eval();
  D->unnamedblk3__DOT__DMA_END_OLD = 0;
  di_tenu = 0;
}
static void m_charger(void *, const DspRef *e) {
  for (int i = 0; i < 256; i++) D->PRG_RAM->MEM[i] = e->prog[i];
  for (int j = 0; j < 64; j++) {
    D->DATA_RAM0->MEM[j] = e->md[0][j]; D->DATA_RAM1->MEM[j] = e->md[1][j];
    D->DATA_RAM2->MEM[j] = e->md[2][j]; D->DATA_RAM3->MEM[j] = e->md[3][j];
  }
  D->AC = e->r.ac; D->P = e->r.p; D->RX = e->r.rx; D->RY = e->r.ry;
  D->CT0 = e->r.ct[0]; D->CT1 = e->r.ct[1]; D->CT2 = e->r.ct[2]; D->CT3 = e->r.ct[3];
  D->TOP = e->r.top; D->LOP = e->r.lop;
  D->S = e->r.s; D->Z = e->r.z; D->C = e->r.c; D->V = e->r.v;
  top->CLK = 0; top->eval();
}
static void m_relever(void *, DspRef *e, int avec_ram) {
  DspRegs *r = &e->r;
  memset(r, 0, sizeof *r);
  r->ac = D->AC; r->p = D->P; r->rx = D->RX; r->ry = D->RY;
  r->ct[0] = D->CT0; r->ct[1] = D->CT1; r->ct[2] = D->CT2; r->ct[3] = D->CT3;
  r->pc = D->PC; r->top = D->TOP; r->lop = D->LOP; r->ic = D->IC;
  r->s = D->S; r->z = D->Z; r->c = D->C; r->v = D->V; r->e = D->E;
  r->ex = D->EX; r->ep = D->EP; r->es = D->ES; r->le = D->LE;
  r->t0 = D->T0; r->paused = D->PAUSED; r->lps_exe = D->LPS_EXE; r->tn0 = D->TN0;
  r->dma_req = top->DMA_REQ;
  if (avec_ram) {
    for (int i = 0; i < 256; i++) e->prog[i] = D->PRG_RAM->MEM[i];
    for (int j = 0; j < 64; j++) {
      e->md[0][j] = D->DATA_RAM0->MEM[j]; e->md[1][j] = D->DATA_RAM1->MEM[j];
      e->md[2][j] = D->DATA_RAM2->MEM[j]; e->md[3][j] = D->DATA_RAM3->MEM[j];
    }
  }
}
static int dernier_montant;
static void m_sorties(void *, const DspIn *in, DspOut *out) {
  // Les sorties sont demandées juste avant le front que le pilote va appliquer : montant
  // si in->ce ou une écriture est possible, descendant sinon. Le pilote alterne.
  pose(in, !dernier_montant);
  top->CLK = 0; top->eval();
  out->dma_req = top->DMA_REQ; out->dma_we = top->DMA_WE; out->dma_run = top->DMA_RUN; out->dma_last = top->DMA_LAST;
  out->dma_do = top->DMA_DO; out->ra0w = top->RA0W; out->wa0w = top->WA0W; out->dmaw = top->DMAW;
  out->dso = top->DSO; out->irq = top->IRQ;
}
static void m_r(void *, const DspIn *in) { pose(in, 1); front(); dernier_montant = 1; }
static uint32_t m_f(void *, const DspIn *in) { pose(in, 0); front(); dernier_montant = 0; return top->DO; }

int main(int argc, char **argv) {
  int cat_seule = -1, detail = 5;
  uint64_t debut = 0, nombre = 0, pas = 1;
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--cat")) cat_seule = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--debut")) debut = strtoull(argv[++i], 0, 0);
    else if (!strcmp(argv[i], "--nombre")) nombre = strtoull(argv[++i], 0, 0);
    else if (!strcmp(argv[i], "--pas")) pas = strtoull(argv[++i], 0, 0);
    else if (!strcmp(argv[i], "--detail")) detail = atoi(argv[++i]);
  }
  Verilated::commandArgs(argc, argv);
  top = new VSCU_DSP;
  static DspRef modele;
  const Dispositif dm = { 0, m_reset, m_charger, m_relever, m_sorties, m_r, m_f };
  const Dispositif dr = dispositif_ref(&modele);
  static Essai e; static Resultat a, b;
  uint64_t total = 0, ecarts = 0;
  for (int cat = 0; cat < NB_CAT; cat++) {
    if (cat_seule >= 0 && cat != cat_seule) continue;
    uint64_t n_ecarts = 0, n = 0, non_finis = 0;
    const uint64_t fin = nombre ? debut + nombre * pas : taille_cat[cat];
    for (uint64_t k = debut; k < fin && k < taille_cat[cat]; k += pas, n++) {
      char quoi[512];
      tirer(cat, k, &e);
      dernier_montant = 0;
      executer(&dm, &e, &a);
      memset(&modele, 0, sizeof modele);
      executer(&dr, &e, &b);
      if (b.cycles < 0) non_finis++;
      if (comparer(&a, &b, quoi, sizeof quoi)) {
        if (n_ecarts++ < (uint64_t)detail) {
          printf("  ECART cat %d essai %llu, instructions %08X %08X %08X a pc=%02X : MiSTer/modele%s\n", cat,
                 (unsigned long long)k, e.depart.prog[e.depart.r.pc], e.depart.prog[(e.depart.r.pc + 1) & 255],
                 e.depart.prog[(e.depart.r.pc + 2) & 255], e.depart.r.pc, quoi);
        }
      }
    }
    printf("%-58s : %9llu essais, %llu ecarts (%llu coupes a la duree maximale)\n", nom_cat[cat],
           (unsigned long long)n, (unsigned long long)n_ecarts, (unsigned long long)non_finis);
    fflush(stdout);
    total += n; ecarts += n_ecarts;
  }
  printf("TOTAL : %llu essais, %llu ecarts entre le modele et le DSP de MiSTer\n", (unsigned long long)total, (unsigned long long)ecarts);
  return ecarts != 0;
}
