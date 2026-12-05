// Exécute un essai sur le DSP de la SCU de Mednafen (code assemblé par adapte.py).
#include "cale.h"
namespace MDFN_IEN_SS {
#include "scu_dsp_common.inc"
}
extern "C" {
#include "../instr.h"
}
using namespace MDFN_IEN_SS;

static Journal jr;
static bool irq_dsp;
namespace MDFN_IEN_SS {
int32 banc_cout_mot;
void SCU_SetInt(unsigned, bool active) { irq_dsp = active; }
void DSP_Init(void) { }
void banc_ecrit(int, uint32 adr, int taille, uint32 val) { j_ecrit(&jr, adr, taille, val); }
uint32 banc_lit(int, uint32 adr, int taille) { return j_lit(&jr, adr, taille); }
}

static void un_pas(void) {
  // Une instruction par appel, comme SCU_UpdateDSP avec un grain de deux cycles.
  DSP.T0_Until += 2;
  DSP.CycleCounter += 2;
  ((void (*)(void))(DSP_INSTR_BASE_UIPT + (uintptr_t)(DSP_INSTR_RECOVER_TCAST)DSP.NextInstr))();
  DSP.CycleCounter -= 2;
  if (!DSP.IsRunning() && DSP.CycleCounter < -(DSP_EndCCSubVal / 2)) DSP.CycleCounter += DSP_EndCCSubVal;
}

static uint32 lit_statut(void) {
  uint32 tmp = DSP.PC;
  tmp |= (DSP.T0_Until < DSP.CycleCounter) << 23;
  tmp |= DSP.FlagS << 22; tmp |= DSP.FlagZ << 21; tmp |= DSP.FlagC << 20; tmp |= DSP.FlagV << 19;
  tmp |= DSP.FlagEnd << 18; tmp |= DSP.IsRunning() << 16;
  DSP.FlagV = false; DSP.FlagEnd = false; irq_dsp = false;
  return tmp;
}

void mednafen_executer(const Essai *e, ResI *r) {
  const int max_instr = e->maxc * 4;
  int n = 0, nev, suiv = 0;
  EvPort ev[4];
  memset(r, 0, sizeof *r);
  memset(&jr, 0, sizeof jr); jr.e = e; jr.r = r;
  banc_cout_mot = 2 * (e->latence + 1);
  memset(&DSP, 0, sizeof DSP);
  DSP.T0_Until = 0x10000000;
  for (int i = 0; i < 256; i++) DSP.ProgRAM[i] = DSP_DecodeInstruction(e->depart.prog[i]);
  memcpy(DSP.DataRAM, e->depart.md, sizeof DSP.DataRAM);
  DSP.AC.T = e->depart.r.ac; DSP.P.T = e->depart.r.p; DSP.RX = e->depart.r.rx; DSP.RY = e->depart.r.ry;
  memcpy(DSP.CT, e->depart.r.ct, 4);
  DSP.TOP = e->depart.r.top; DSP.LOP = e->depart.r.lop;
  DSP.FlagS = e->depart.r.s; DSP.FlagZ = e->depart.r.z; DSP.FlagC = e->depart.r.c; DSP.FlagV = e->depart.r.v;
  DSP.RAO = e->ra0; DSP.WAO = e->wa0;
  DSP.PC = e->depart.r.pc;
  DSP.NextInstr = DSP_DecodeInstruction(0);
  DSP.State = DSPS::STATE_MASK_EXECUTE;
  r->instr = -1;
  // n compte les appels ; le premier exécute le NOP d'amorce (lecture de la première instruction).
  nev = evenements_port(e, ev);
  for (;;) {
    const int faites = n - 1;   // instructions du programme déjà exécutées
    while (suiv < nev && faites >= instr_avant(ev[suiv].cycle)) {
      switch (ev[suiv++].type) {
        case 0: r->statut_milieu = lit_statut(); break;
        case 1:
          if (DSP.State & DSPS::STATE_MASK_EXECUTE) {
            DSP.State &= ~DSPS::STATE_MASK_EXECUTE;
            if (DSP.CycleCounter < 0) DSP.CycleCounter = 0;
            if (DSP.T0_Until < 0) DSP.T0_Until = 0;
          }
          break;
        case 2: DSP.State |= DSPS::STATE_MASK_PAUSE; break;
        default: DSP.State &= ~DSPS::STATE_MASK_PAUSE; break;
      }
    }
    if (!(DSP.State & DSPS::STATE_MASK_EXECUTE)) { if (r->instr < 0) r->instr = faites; if (suiv >= nev) break; }
    if (n >= max_instr) break;
    if (DSP.IsRunning()) un_pas(); else DSP.T0_Until += 2;
    n++;
  }
  r->ac = DSP.AC.T & 0xFFFFFFFFFFFFull; r->p = DSP.P.T & 0xFFFFFFFFFFFFull; r->rx = DSP.RX; r->ry = DSP.RY;
  memcpy(r->ct, DSP.CT, 4);
  // Mednafen a déjà lu l'instruction suivante : la reprise se fait une adresse avant PC.
  r->pc = DSP.PC - 1; r->top = DSP.TOP; r->lop = DSP.LOP;
  r->s = DSP.FlagS; r->z = DSP.FlagZ; r->c = DSP.FlagC; r->v = DSP.FlagV; r->e = DSP.FlagEnd;
  r->ex = (DSP.State & DSPS::STATE_MASK_EXECUTE) != 0;
  r->ra0 = DSP.RAO; r->wa0 = DSP.WAO;
  memcpy(r->md, DSP.DataRAM, sizeof r->md);
  for (int i = 0; i < 256; i++) r->prog[i] = (uint32)(DSP.ProgRAM[i] >> 32);
  DSP.T0_Until += 0x100000;   // le temps passe : T0 retombe
  r->statut = lit_statut();
  r->statut = (r->statut & ~0xFFu) | ((r->statut - 1) & 0xFF);   // même convention que pc
  if (r->statut_milieu) r->statut_milieu = (r->statut_milieu & ~0xFFu) | ((r->statut_milieu - 1) & 0xFF);
}
