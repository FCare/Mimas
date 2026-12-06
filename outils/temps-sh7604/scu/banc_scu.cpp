// Banc de mesure du SH7604 et du SCU de MiSTer (Verilator) : fait tourner prog_scu.S et date les
// marques (écritures en RAM haute à l'adresse 0x0FFFF0 par la zone sans cache).
// Mémoires : ROM et RAM basse sur CS0 (16 bits, attente externe de DCC.sv), RAM haute sur CS3
// (et sur le bus C du SCU, pour les DMA).
// Cibles des bus A et B (PROVISOIRE, modèles simples) :
//   - bus A, CS2 (bloc CD) : attente comme YGR019.sv, comptée en cycles du SH-1 (20 MHz),
//     convertie en cycles du bus (28,6 MHz) : registre lu 4 cycles du SH-1, port de données
//     lu 5, écrit 3 (FIFO supposée prête) ; les autres zones du bus A répondent sans attente ;
//   - bus B (VDP1, VDP2, SCSP) : prêts tout de suite (RDY bas). Les attentes propres des
//     cibles (créneaux d'accès à la VRAM du VDP2, VDP1 occupé, SCSP) ne sont pas modélisées.
// usage : banc_scu <prog.bin> [trace]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "Vbanc_scu.h"
#include "verilated.h"

static uint8_t rom[0x100000], lwram[0x100000], hwram[0x100000];

static uint8_t *zone(uint32_t a) {
  const uint32_t cs = (a >> 25) & 3;
  if (cs == 3) return &hwram[a & 0xFFFFF];
  if (cs == 0) return ((a & 0x00F00000) == 0x00200000) ? &lwram[a & 0xFFFFF] : &rom[a & 0xFFFFF];
  return nullptr;
}

int main(int argc, char **argv) {
  if (argc < 2) { fprintf(stderr, "usage : banc_scu <prog.bin> [trace]\n"); return 2; }
  FILE *f = fopen(argv[1], "rb");
  if (!f) { perror(argv[1]); return 2; }
  if (fread(rom, 1, sizeof(rom), f) == 0) { fprintf(stderr, "programme vide\n"); return 2; }
  fclose(f);
  const bool trace = argc > 2;
  for (unsigned i = 0; i < sizeof(hwram); i++) { hwram[i] = (uint8_t)(i * 7); lwram[i] = (uint8_t)(i * 13); }

  Verilated::commandArgs(argc, argv);
  Vbanc_scu *t = new Vbanc_scu;
  t->RST_N = 0; t->RES_N = 0; t->EXT_WAIT_N = 1; t->CLK = 0; t->CE_R = 0; t->CE_F = 0; t->MEM_DI = 0;
  t->ECDI = 0; t->ECWAIT_N = 1; t->ADI = 0; t->AWAIT_N = 1; t->AIRQ_N = 1; t->BDI = 0;
  t->BRDY1_N = 0; t->BRDY2_N = 0; t->BRDYS_N = 0;
  t->IRQ1_N = 1; t->IRQV_N = 1; t->IRQH_N = 1; t->IRQL_N = 1; t->IRQS_N = 1; t->MIREQ_N = 1;
  uint64_t cycle = 0, bus_first = 0, bus_last = 0;
  bool ard_old = true, awr_old = true;
  int await_cnt = 0;          // fronts CE_R restants avec AWAIT_N bas
  bool rd_old = true, we_old = true, mem_wait = false;
  int wait_cnt = 0;
  for (uint64_t tick = 0; tick < 40000000ull; tick++) {
    if (tick == 8) t->RST_N = 1;
    if (tick == 40) t->RES_N = 1;
    t->CE_R = (tick & 1) == 0;
    t->CE_F = (tick & 1) == 1;
    t->CLK = 0;
    t->eval();
    {  // lectures : mémoires du processeur et bus C, réponse immédiate
      const uint32_t a = t->A, cs = (a >> 25) & 3;
      uint32_t d = 0;
      if ((cs == 0 && !t->CS0_N) || (cs == 3 && !t->CS3_N)) {
        if (cs == 3) { const uint8_t *q = zone(a & ~3u); d = (q[0] << 24) | (q[1] << 16) | (q[2] << 8) | q[3]; }
        else { const uint8_t *q = zone(a & ~1u); d = (q[0] << 8) | q[1]; d |= d << 16; }
      }
      t->MEM_DI = d;
      const uint8_t *e = &hwram[t->ECA & 0xFFFFC];
      t->ECDI = (e[0] << 24) | (e[1] << 16) | (e[2] << 8) | e[3];
      t->ADI = 0x1234;
      t->BDI = 0x5678;
    }
    t->eval();
    t->CLK = 1;
    t->eval();
    // écritures : RAM haute par CS3 et par le bus C, RAM basse par CS0
    if ((t->WE_N & 0xF) != 0xF) {
      const uint32_t a = t->A, cs = (a >> 25) & 3;
      if (cs == 3 && !t->CS3_N) {
        uint8_t *q = zone(a & ~3u);
        for (int b = 0; b < 4; b++) if (!((t->WE_N >> (3 - b)) & 1)) q[b] = (uint8_t)(t->DO >> (24 - 8 * b));
      } else if (cs == 0 && !t->CS0_N) {
        uint8_t *q = zone(a & ~1u);
        if (!((t->WE_N >> 1) & 1)) q[0] = (uint8_t)(t->DO >> 8);
        if (!(t->WE_N & 1)) q[1] = (uint8_t)t->DO;
      }
    }
    if (!t->ECCS3_N && !t->ECRD_WR_N && (t->ECDQM_N & 0xF) != 0xF) {
      uint8_t *q = &hwram[t->ECA & 0xFFFFC];
      for (int b = 0; b < 4; b++) if (!((t->ECDQM_N >> (3 - b)) & 1)) q[b] = (uint8_t)(t->ECDO >> (24 - 8 * b));
    }
    if (t->CE_F) {  // activité des bus du SCU (DMA) : bus C, bus A, bus B
      const bool act = !t->ECCS3_N || !t->ARD_N || !(t->AWRL_N && t->AWRU_N) || !t->BCS1_N || !t->BCS2_N || !t->BCSS_N;
      if (act) { if (!bus_first) bus_first = cycle; bus_last = cycle; }
    }
    {  // marque : écriture en RAM haute à 0x0FFFF0, datée à son début
      static bool in_mark = false;
      const bool w = ((t->WE_N & 0xF) != 0xF) && !t->CS3_N && (t->A & 0xFFFFC) == 0xFFFF0;
      if (w && !in_mark) {
        // colonnes 3 et 4 : premier et dernier cycle d'activité des bus A, B et C du SCU depuis la
        // marque précédente (durée réelle d'un DMA, sans le délai de scrutation du programme)
        printf("%llu %u %llu %llu\n", (unsigned long long)cycle, (unsigned)(t->DO & 0xFFFF),
               (unsigned long long)bus_first, (unsigned long long)bus_last);
        bus_first = bus_last = 0;
        if ((t->DO & 0xFFFF) == 127) break;
      }
      in_mark = w;
    }
    {  // attente du bloc CD sur le bus A (CS2, registres AA[14:12] = 0), voir l'en-tête
      const bool ard = t->ARD_N, awr = t->AWRL_N && t->AWRU_N;
      const bool cdreg = !t->ACS2_N && ((t->AA >> 12) & 7) == 0;
      if (t->CE_F && cdreg) {
        const bool port = ((t->AA >> 2) & 0xF) == 0;
        if (!ard && ard_old) await_cnt = port ? 7 : 6;          // 5 et 4 cycles du SH-1
        else if (!awr && awr_old && port) await_cnt = 4;        // 3 cycles du SH-1
      }
      if (t->CE_F) { ard_old = ard; awr_old = awr; }
      if (t->CE_R && await_cnt) await_cnt--;
      t->AWAIT_N = await_cnt ? 0 : 1;
    }
    {  // attente externe sur CS0, comme DCC.sv (voir ../banc.cpp)
      const bool rd = t->RD_N, we = (t->WE_N & 0xF) == 0xF, cs0 = !t->CS0_N;
      const bool dram = ((t->A >> 21) & 0xF) == 1;
      if (((!rd && rd_old) || (!we && we_old)) && cs0) { mem_wait = true; wait_cnt = (dram ? 7 : 8) - 2; }
      else if (wait_cnt && t->CE_R) wait_cnt--;
      else if (!wait_cnt && t->CE_F) mem_wait = false;
      rd_old = rd; we_old = we;
      t->EXT_WAIT_N = mem_wait ? 0 : 1;
    }
    if (trace && t->CE_R) {
      fprintf(stderr, "%llu A=%07x CS=%d%d%d%d RD=%d WE=%x W=%d | AA=%07x ACS=%d%d%d ARD=%d AWR=%d AW=%d | BCS=%d%d%d ADDT=%d DTEN=%d BDO=%04x\n",
              (unsigned long long)cycle, (unsigned)t->A, !t->CS0_N, !t->CS1_N, !t->CS2_N, !t->CS3_N, !t->RD_N, (~t->WE_N) & 0xF, !t->CPU_WAIT_N,
              (unsigned)t->AA, !t->ACS0_N, !t->ACS1_N, !t->ACS2_N, !t->ARD_N, !(t->AWRL_N && t->AWRU_N), !t->AWAIT_N,
              !t->BCS1_N, !t->BCS2_N, !t->BCSS_N, !t->BADDT_N, !t->BDTEN_N, (unsigned)t->BDO);
    }
    if (t->CE_F) cycle++;
  }
  delete t;
  return 0;
}
