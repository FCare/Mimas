// Le SCSP et le 68000 du cœur MiSTer (SCSP.sv et FX68K, simulés ensemble par Verilator, son.sv) :
// exécute un programme du 68000 chargé dans la mémoire du son et relève ce qui se passe sur le
// bus du son, pour le banc tests/scsp-bus.
//
//   bussim <programme.bin> <cycles du 68000> <trace.txt>
//
// Temps : demi-cycles du 68000 (h), une impulsion CE du SCSP chacun (SCCE_R ou SCCE_F), depuis le
// début de la simulation. Lignes de la trace :
//   B <h chute de AS> <h DTACK> <h remontée de AS> <adresse> <r|w> <FC> <UDS> <LDS> <donnée lue ou écrite>
//         un cycle de bus du 68000 (h DTACK = -1 s'il n'est pas venu : VPA, erreur d'adresse) ;
//   M <h> <propriétaire>   un cycle de la mémoire du son (2 cycles du 68000), pris par :
//         P générateur (PCM), D DSP, A DMA, U SCU, C 68000, R rafraîchissement (rien d'autre) ;
//   S <h>                  début d'un échantillon (créneau 0, CYCLE_NUM = 0) ;
//   R <h>                  fin de la remise à zéro du 68000 ;
//   U <h demande> <h fin> <r|w> <m|g>   accès de la SCU injecté (fichier facultatif <scu.txt> : lignes
//         « h r|w m|g », mémoire ou registre) : demande posée directement dans SCSP.sv (SCU_RPEND ou
//         SCU_WPEND, comme après le protocole du bus B), fin quand SCU_RRDY ou SCU_WRDY remonte.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include "Vson.h"
#include "Vson___024root.h"

static Vson *top;
#define R (top->rootp)
static uint16_t ram[262144];
static unsigned phase_ce;
static long h;            // demi-cycles du 68000
static FILE *out;

// Mémoire du son : comme la SDRAM de MiSTer (sdram2.sv), une lecture demandée pendant un cycle de la
// mémoire (2 cycles du 68000) rend sa donnée pendant le cycle suivant : SCSP.sv la prend au début
// de ce cycle suivant (MEM_DEV_LATCH). Les écritures se font tout de suite.
static uint16_t q_suivant, q_courant;
static int cyc_mem = -1;
static void horloge(void) {
  top->CE = (phase_ce++ % 5) == 0;
  top->RAM_Q = q_courant;
  top->CLK = 0; top->eval();
  const uint32_t a = top->RAM_A & 0x3FFFF;
  if (top->RAM_CS && top->RAM_RD) q_suivant = ram[a];
  if (top->RAM_CS && top->RAM_WE) {
    uint16_t v = ram[a];
    if (top->RAM_WE & 2) v = (uint16_t)((v & 0x00FF) | (top->RAM_D & 0xFF00));
    if (top->RAM_WE & 1) v = (uint16_t)((v & 0xFF00) | (top->RAM_D & 0x00FF));
    ram[a] = v;
  }
  top->CLK = 1; top->eval();
  const int c = R->son__DOT__SCSP__DOT__CYCLE_NUM;
  if (c != cyc_mem && !(c & 1)) q_courant = q_suivant;   // début d'un cycle de la mémoire
  cyc_mem = c;
}

int main(int argc, char **argv) {
  if (argc < 4) { fprintf(stderr, "usage : bussim <programme.bin> <cycles> <trace.txt> [scu.txt]\n"); return 2; }
  struct Scu { long h; char rw, mg; long debut; } scu[4096]; int nscu = 0, iscu = 0;
  if (argc > 4) {
    FILE *g = fopen(argv[4], "r");
    if (!g) { perror(argv[4]); return 2; }
    while (nscu < 4096 && fscanf(g, "%ld %c %c", &scu[nscu].h, &scu[nscu].rw, &scu[nscu].mg) == 3) nscu++;
    fclose(g);
  }
  int scu_en_cours = -1; long scu_libre = 0;
  FILE *f = fopen(argv[1], "rb");
  if (!f) { perror(argv[1]); return 2; }
  static uint8_t prog[524288];
  const size_t n = fread(prog, 1, sizeof prog, f); fclose(f);
  for (size_t i = 0; i + 1 < n; i += 2) ram[i / 2] = (uint16_t)(prog[i] << 8 | prog[i + 1]);
  const long cycles = atol(argv[2]);
  out = fopen(argv[3], "w");
  Verilated::commandArgs(argc, argv);
  top = new Vson;
  top->CS_N = 1; top->AD_N = 1; top->DTEN_N = 1; top->REQ_N = 1; top->DI = 0;
  top->RES_N = 1; top->M68K_RES = 1; top->RST_N = 0;
  for (int i = 0; i < 20; i++) horloge();
  top->RST_N = 1;
  int as_avant = 1, uds = 0, lds = 0, dt_vu = 0, rw = 1, fc = 0, cyc_avant = -1, slot_avant = -1;
  long as_h = -1, dt_h = -1, mc_debut = -1; uint32_t adr = 0; char proprio = 'R'; uint16_t donnee = 0;
  const long h_reset = 40;   // fin de la remise à zéro du 68000
  while (h < 2 * cycles) {
    const int ce = (phase_ce % 5) == 0;
    horloge();
    if (!ce) continue;
    h++;
    if (h == h_reset) { top->M68K_RES = 0; fprintf(out, "R %ld\n", h); }
    // cycles de la mémoire du son (2 cycles du 68000, CYCLE_NUM pair puis impair) : MEM_ST
    // quitte l'état de repos un front après MEM_START pour le cycle entier ; resté au repos :
    // rafraîchissement. Écrit au début du cycle suivant, avec la date du début du cycle.
    const int cyc = R->son__DOT__SCSP__DOT__CYCLE_NUM;
    if (cyc != cyc_avant) {
      if (!(cyc & 1)) {
        if (mc_debut >= 0) fprintf(out, "M %ld %c\n", mc_debut, proprio);
        mc_debut = h; proprio = 'R';
      }
      const int slot = R->son__DOT__SCSP__DOT__SLOT;
      if (slot == 0 && cyc == 0 && slot_avant != 0) fprintf(out, "S %ld\n", h);
      slot_avant = slot;
      cyc_avant = cyc;
    }
    switch (R->son__DOT__SCSP__DOT__MEM_ST) {
      case 0x02: proprio = 'P'; break; case 0x04: proprio = 'D'; break; case 0x08: proprio = 'A'; break;
      case 0x10: proprio = 'U'; break; case 0x20: proprio = 'C'; break;
    }
    // SCU : une demande à la fois
    if (scu_en_cours >= 0) {
      const Scu &x = scu[scu_en_cours];
      if (x.rw == 'r' ? R->son__DOT__SCSP__DOT__SCU_RRDY : R->son__DOT__SCSP__DOT__SCU_WRDY) {
        fprintf(out, "U %ld %ld %c %c\n", x.debut, h, x.rw, x.mg);
        scu_en_cours = -1;
        scu_libre = h + 8;   // le protocole du bus B sépare deux demandes de la SCU
      }
    }
    if (scu_en_cours < 0 && iscu < nscu && h >= scu[iscu].h && h >= scu_libre) {
      Scu &x = scu[iscu];
      const uint32_t adr = x.mg == 'm' ? 0x10200 : 0x100408;
      if (x.rw == 'r') { R->son__DOT__SCSP__DOT__SCU_RA = adr >> 1; R->son__DOT__SCSP__DOT__SCU_RPEND = 1; R->son__DOT__SCSP__DOT__SCU_RRDY = 0; }
      else { R->son__DOT__SCSP__DOT__SCU_WA = adr >> 1; R->son__DOT__SCSP__DOT__SCU_D = 0x1234; R->son__DOT__SCSP__DOT__SCU_WE = 3;
             R->son__DOT__SCSP__DOT__SCU_WPEND = 1; R->son__DOT__SCSP__DOT__SCU_WRDY = 0; }
      x.debut = h; scu_en_cours = iscu++;
    }
    // bus du 68000
    if (as_avant && !top->SCAS_N) {
      as_h = h; dt_h = -1; dt_vu = 0; uds = lds = 0;
      adr = (uint32_t)top->SCA << 1; rw = top->SCRW_N; fc = top->SCFC;
    }
    if (!top->SCAS_N) {
      if (!top->SCUDS_N) uds = 1;
      if (!top->SCLDS_N) lds = 1;
      if (!dt_vu && !top->SCDTACK_N) { dt_vu = 1; dt_h = h; }
    }
    if (!top->SCAS_N) donnee = rw ? R->son__DOT__SCDO : R->son__DOT__SCDI;   // lue (dernière valeur avant la remontée de AS) ou écrite
    if (!as_avant && top->SCAS_N)
      fprintf(out, "B %ld %ld %ld %06X %c %d %d %d %04X\n", as_h, dt_h, h, adr, rw ? 'r' : 'w', fc, uds, lds, donnee);
    as_avant = top->SCAS_N;
  }
  fclose(out);
  return 0;
}
