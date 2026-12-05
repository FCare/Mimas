// Banc de mesure : fait tourner le SH7604 de MiSTer (Verilator) sur prog.S et date les
// marques écrites en zone CS1. Mémoire : ROM et RAM basse sur CS0 (bus de 16 bits), RAM haute
// sur CS3 (SDRAM, 32 bits), réponse immédiate (pas d'attente externe : WAIT_N reste à 1).
// usage : banc <prog.bin> [trace]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "Vbanc.h"
#include "verilated.h"

static uint8_t rom[0x100000], lwram[0x100000], hwram[0x100000];

static uint8_t *zone(uint32_t a) {   // a : adresse sur 27 bits
  const uint32_t cs = (a >> 25) & 3;
  if (cs == 3) return &hwram[a & 0xFFFFF];
  if (cs == 0) return ((a & 0x00F00000) == 0x00200000) ? &lwram[a & 0xFFFFF] : &rom[a & 0xFFFFF];
  return nullptr;
}

int main(int argc, char **argv) {
  if (argc < 2) { fprintf(stderr, "usage : banc <prog.bin> [trace]\n"); return 2; }
  FILE *f = fopen(argv[1], "rb");
  if (!f) { perror(argv[1]); return 2; }
  size_t n = fread(rom, 1, sizeof(rom), f);
  fclose(f);
  (void)n;
  const bool trace = argc > 2;
  for (unsigned i = 0; i < sizeof(hwram); i++) { hwram[i] = (uint8_t)(i * 7); lwram[i] = (uint8_t)(i * 13); }

  Verilated::commandArgs(argc, argv);
  Vbanc *t = new Vbanc;
  t->RST_N = 0; t->RES_N = 0; t->WAIT_N = 1; t->CLK = 0; t->CE_R = 0; t->CE_F = 0; t->DI = 0;
  uint64_t cycle = 0;
  int last_state = -1;
  for (uint64_t tick = 0; tick < 40000000ull; tick++) {
    if (tick == 8) t->RST_N = 1;
    if (tick == 40) t->RES_N = 1;
    // un cycle du processeur = deux coups d'horloge : CE_R sur le premier, CE_F sur le second
    t->CE_R = (tick & 1) == 0;
    t->CE_F = (tick & 1) == 1;
    t->CLK = 0;
    t->eval();
    {  // lecture : la mémoire répond tout de suite
      const uint32_t a = t->A;
      const uint32_t cs = (a >> 25) & 3;
      const bool sel = (cs == 0 && !t->CS0_N) || (cs == 3 && !t->CS3_N);
      uint32_t d = 0;
      if (sel) {
        const uint8_t *p = zone(a);
        if (cs == 3) { const uint8_t *q = zone(a & ~3u); d = (q[0] << 24) | (q[1] << 16) | (q[2] << 8) | q[3]; }
        else { const uint8_t *q = zone(a & ~1u); d = (q[0] << 8) | q[1]; d |= d << 16; }
        (void)p;
      }
      t->DI = d;
    }
    t->eval();
    t->CLK = 1;
    t->eval();
    // écriture
    if ((t->WE_N & 0xF) != 0xF) {
      const uint32_t a = t->A;
      const uint32_t cs = (a >> 25) & 3;
      if (cs == 3 && !t->CS3_N) {
        uint8_t *q = zone(a & ~3u);
        for (int b = 0; b < 4; b++) if (!((t->WE_N >> (3 - b)) & 1)) q[b] = (uint8_t)(t->DO >> (24 - 8 * b));
      } else if (cs == 0 && !t->CS0_N) {
        uint8_t *q = zone(a & ~1u);
        if (!((t->WE_N >> 1) & 1)) q[0] = (uint8_t)(t->DO >> 8);
        if (!(t->WE_N & 1)) q[1] = (uint8_t)t->DO;
      }
    }
    {  // marque : une écriture en zone CS1, datée à son début (front de descente de WE)
      static bool in_mark = false;
      const bool w = ((t->WE_N & 0xF) != 0xF) && ((t->A >> 25) & 3) == 1 && !t->CS1_N;
      if (w && !in_mark) {
        printf("%llu %u\n", (unsigned long long)cycle, (unsigned)(t->DO & 0xFFFF));
        if ((t->DO & 0xFFFF) == 127) break;
      }
      in_mark = w;
    }
    {  // attente externe sur CS0, comme DCC.sv de MiSTer : chaque accès en zone CS0 (BIOS, SMPC,
       // sauvegarde, RAM basse) tient WAIT_N bas pendant CYC - 2 fronts CE_R (RAM basse 7, autres 8).
       // Activée par la variable DCC=1.
      static int dcc = -1;
      static bool rd_old = true, we_old = true, mem_wait = false;
      static int wait_cnt = 0;
      if (dcc < 0) dcc = getenv("DCC") ? atoi(getenv("DCC")) : 0;
      if (dcc) {
        const bool rd = t->RD_N, we = (t->WE_N & 0xF) == 0xF, cs0 = !t->CS0_N;
        const uint32_t a = t->A;
        const bool dram = ((a >> 21) & 0xF) == 1;
        if (((!rd && rd_old) || (!we && we_old)) && cs0) { mem_wait = true; wait_cnt = (dram ? 7 : 8) - 2; }
        else if (wait_cnt && t->CE_R) wait_cnt--;
        else if (!wait_cnt && t->CE_F) mem_wait = false;
        rd_old = rd; we_old = we;
        t->WAIT_N = mem_wait ? 0 : 1;
      }
    }
    if (trace && t->CE_R) {
      fprintf(stderr, "%llu A=%07x CS=%d%d%d%d BS=%d RD=%d WE=%x DI=%08x DO=%08x\n", (unsigned long long)cycle, (unsigned)t->A,
              !t->CS0_N, !t->CS1_N, !t->CS2_N, !t->CS3_N, !t->BS_N, !t->RD_N, (~t->WE_N) & 0xF, (unsigned)t->DI, (unsigned)t->DO);
    }
    (void)last_state;
    if (t->CE_F) cycle++;
  }
  delete t;
  return 0;
}
