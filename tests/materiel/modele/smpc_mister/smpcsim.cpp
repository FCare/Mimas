// SMPC du cœur MiSTer (microcontrôleur HMCS400 et son programme) simulé par Verilator. Joue les scripts
// de rom/smpc_scripts.h et écrit les résultats sous forme d'en-tête C (smpc_attendus.h) : une valeur par
// lecture, une durée en cycles du SMPC par attente de SF.
//   smpcsim <smpc_attendus.h>
#include "VSMPC.h"
#include "verilated.h"
#include <cstdio>
#include <cstdlib>

#include "../../rom/smpc_scripts.h"

static VSMPC *t;
static unsigned long long cycles;
static unsigned div32k;

static void tic() {
  // CLK au rythme du SMPC (4 MHz) : CE à chaque front ; CE32K tous les 122 cycles (Saturn.sv)
  t->CE = 1;
  t->CE32K = (++div32k == 122);
  if (div32k == 122) div32k = 0;
  t->CLK = 0; t->eval();
  t->CLK = 1; t->eval();
  cycles++;
}

static void ecrit(unsigned reg, unsigned v) {
  t->A = (reg >> 1) & 0x3F; t->DBI = v; t->RW_N = 0; t->CS_N = 0;
  for (int i = 0; i < 3; i++) tic();
  t->CS_N = 1; t->RW_N = 1;
  for (int i = 0; i < 3; i++) tic();
}

static unsigned lit(unsigned reg) {
  t->A = (reg >> 1) & 0x3F; t->RW_N = 1; t->CS_N = 0;
  for (int i = 0; i < 3; i++) tic();
  unsigned v = t->DBO;
  t->CS_N = 1;
  for (int i = 0; i < 3; i++) tic();
  return v;
}

int main(int argc, char **argv) {
  Verilated::commandArgs(argc, argv);
  if (argc < 2) { std::fprintf(stderr, "usage : smpcsim <smpc_attendus.h>\n"); return 1; }
  t = new VSMPC;
  t->EN = 1; t->CS_N = 1; t->RW_N = 1; t->A = 0; t->DBI = 0;
  t->D1 = 1; t->D2 = 0; t->D13_INT0 = 1; t->R01_INT2 = 1;
  t->PIOA_I = 0x7F; t->PIOB_I = 0x7F;   // ports sans périphérique (tirés à 1)
  t->R5 = 1;                              // zone : Japon
  t->R60_I = 0; t->R61_I = 1; t->R62_I = 0; t->R63_I = 0; t->R70_I = 0; t->R71_I = 0;
  t->DBG_EXT = 0;
  t->RST_N = 0; t->RESET_N = 0;
  for (int i = 0; i < 20; i++) tic();
  t->RST_N = 1;
  for (int i = 0; i < 20; i++) tic();
  t->RESET_N = 1;
  // démarrage du programme du SMPC : il lui faut plus de 0,2 s après le reset avant de servir vite
  // les commandes (essai : la première commande dure alors 200 ms) ; on attend 1 s
  { long n = std::getenv("SMPCSIM_DEMARRAGE") ? std::atol(std::getenv("SMPCSIM_DEMARRAGE")) : 4000000; for (long i = 0; i < n; i++) tic(); }
  if (std::getenv("SMPCSIM_DEBUG")) std::fprintf(stderr, "SF après démarrage %u\n", lit(0x63) & 1);
  FILE *f = std::fopen(argv[1], "w");
  if (!f) return 1;
  std::fprintf(f, "// Produit par smpcsim (SMPC du cœur MiSTer simulé) : ne pas modifier.\nstatic const unsigned smpc_attendu[] = {\n");
  for (const smpc_op *o = smpc_script; o->op != S_FIN; o++) {
    if (o->op == S_ECRIT) ecrit(o->reg, o->val);
    else if (o->op == S_ATTEND) for (int i = 0; i < o->val * 100; i++) tic();
    else if (o->op == S_LIT) {
      unsigned v = lit(o->reg);
      std::fprintf(f, "  0x%02X,   // %s\n", v, o->nom ? o->nom : "");
    } else if (o->op == S_SF) {
      unsigned long long d = cycles;
      long n = 0;
      while ((lit(0x63) & 1) && n++ < 2000000) {}
      std::fprintf(f, "  %llu,   // %s\n", cycles - d, o->nom ? o->nom : "(durée non vérifiée)");
      if (std::getenv("SMPCSIM_DEBUG")) std::fprintf(stderr, "%s : %llu cycles\n", o->nom ? o->nom : "-", cycles - d);
    }
  }
  std::fprintf(f, "};\n");
  std::fclose(f);
  delete t;
  return 0;
}
