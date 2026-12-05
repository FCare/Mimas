// Joue des scripts d'essai de la SCU sur le SH7604 et la SCU du cœur MiSTer (Verilator).
//
// Le câblage (banc_scu.sv, ram_scu.sv) est le modèle partagé de outils/temps-sh7604/scu ; ce
// fichier en reprend le pilote C++ et y ajoute : le chargement d'un script en ROM à 00020000H,
// les lignes d'interruption commandées par le programme (écriture en 260FFFE0H), le relevé des
// résultats en RAM haute. Chaque script part d'une remise à zéro.
// Cibles des bus A et B : PROVISOIRE. Bus A : chaque mot lu est une fonction de son adresse,
// sans attente ; bus B : toujours 5678H, prêt tout de suite ; écritures perdues. Les DMA du
// banc lisent donc sur A ou B et écrivent en RAM haute (bus C).
//
//   banc <interp.bin> <amorce.bin> <scripts.bin> <resultats.bin> [trace]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "Vbanc_scu.h"
#include "verilated.h"

static uint8_t rom[0x100000], lwram[0x100000], hwram[0x100000];
static uint8_t *zone(uint32_t a) {
  const uint32_t cs = (a >> 25) & 3;
  if (cs == 3) return &hwram[a & 0xFFFFF];
  if (cs == 0) return ((a & 0x00F00000) == 0x00200000) ? &lwram[a & 0xFFFFF] : &rom[a & 0xFFFFF];
  return nullptr;
}
static uint32_t lit32(const uint8_t *q) { return (uint32_t)q[0] << 24 | q[1] << 16 | q[2] << 8 | q[3]; }

int main(int argc, char **argv) {
  if (argc < 5) { fprintf(stderr, "usage : banc <interp.bin> <amorce.bin> <scripts.bin> <resultats.bin> [trace]\n"); return 2; }
  static uint8_t interp[0x20000];
  FILE *f = fopen(argv[1], "rb"); if (!f) { perror(argv[1]); return 2; }
  const size_t ti = fread(interp, 1, sizeof interp, f); fclose(f);
  static uint8_t amorce[0x1000];
  f = fopen(argv[2], "rb"); if (!f) { perror(argv[2]); return 2; }
  const size_t ta = fread(amorce, 1, sizeof amorce, f); fclose(f);
  FILE *fs = fopen(argv[3], "rb"); if (!fs) { perror(argv[3]); return 2; }
  FILE *fr = fopen(argv[4], "wb"); if (!fr) { perror(argv[4]); return 2; }
  const bool trace = argc > 5;
  Verilated::commandArgs(argc, argv);
  long nscripts = 0, coupes = 0;
  uint32_t nmots;
  while (fread(&nmots, 4, 1, fs) == 1) {
    std::vector<uint32_t> script(nmots);
    if (fread(script.data(), 4, nmots, fs) != nmots) break;
    memset(rom, 0, sizeof rom); memcpy(rom, amorce, ta);          // amorce : réglage du bus, saut en RAM haute
    for (uint32_t i = 0; i < nmots && 0x20000 + 4 * i + 3 < sizeof rom; i++) {
      rom[0x20000 + 4 * i] = script[i] >> 24; rom[0x20001 + 4 * i] = script[i] >> 16; rom[0x20002 + 4 * i] = script[i] >> 8; rom[0x20003 + 4 * i] = script[i];
    }
    memset(hwram, 0, sizeof hwram); memset(lwram, 0, sizeof lwram);
    memcpy(hwram + 0x4000, interp, ti);                              // l'interprète, en RAM haute
    Vbanc_scu *t = new Vbanc_scu;
    t->RST_N = 0; t->RES_N = 0; t->EXT_WAIT_N = 1; t->CLK = 0; t->CE_R = 0; t->CE_F = 0; t->MEM_DI = 0;
    t->ECDI = 0; t->ECWAIT_N = 1; t->ADI = 0; t->AWAIT_N = 1; t->AIRQ_N = 1; t->BDI = 0;
    t->BRDY1_N = 0; t->BRDY2_N = 0; t->BRDYS_N = 0;
    t->IRQ1_N = 1; t->IRQV_N = 1; t->IRQH_N = 1; t->IRQL_N = 1; t->IRQS_N = 1; t->MIREQ_N = 1;
    bool rd_old = true, we_old = true, mem_wait = false, fini = false, in_cmd = false;
    int wait_cnt = 0, impulsion[8] = { 0 };
    uint64_t cycle = 0;
    for (uint64_t tick = 0; tick < 4000000ull && !fini; tick++) {
      if (tick == 8) t->RST_N = 1;
      if (tick == 40) t->RES_N = 1;
      t->CE_R = (tick & 1) == 0; t->CE_F = (tick & 1) == 1;
      t->CLK = 0; t->eval();
      {
        const uint32_t a = t->A, cs = (a >> 25) & 3;
        uint32_t d = 0;
        if ((cs == 0 && !t->CS0_N) || (cs == 3 && !t->CS3_N)) {
          if (cs == 3) d = lit32(zone(a & ~3u));
          else { const uint8_t *q = zone(a & ~1u); d = (q[0] << 8) | q[1]; d |= d << 16; }
        }
        t->MEM_DI = d;
        t->ECDI = lit32(&hwram[t->ECA & 0xFFFFC]);
        t->ADI = (uint16_t)((((uint32_t)t->AA >> 1) * 0x9E37u + 0x1234u) ^ ((uint32_t)t->AA >> 13));   // bus A : chaque mot dépend de son adresse
        t->BDI = 0x5678;
      }
      t->eval();
      t->CLK = 1; t->eval();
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
      {  // commandes du programme : fin (0FFFF0H), ligne d'interruption (0FFFE0H)
        const bool w = ((t->WE_N & 0xF) != 0xF) && !t->CS3_N;
        const uint32_t a = t->A & 0xFFFFC;
        if (w && !in_cmd) {
          if (a == 0xFFFF0 && (t->DO & 0xFFFF) == 127) fini = true;
          if (a == 0xFFFE0) switch (t->DO & 0xFF) {
            case 0: t->IRQV_N = 0; break;            // entrée dans la suppression verticale
            case 1: t->IRQV_N = 1; break;            // sortie
            case 2: impulsion[2] = 16; break;
            case 3: impulsion[3] = 16; break;
            case 4: impulsion[4] = 16; break;
            case 5: impulsion[5] = 16; break;
            case 6: impulsion[6] = 16; break;
          }
        }
        in_cmd = w;
      }
      if (t->CE_F) {
        t->IRQH_N = impulsion[2] ? 0 : 1; t->IRQS_N = impulsion[3] ? 0 : 1; t->IRQ1_N = impulsion[4] ? 0 : 1;
        t->IRQL_N = impulsion[5] ? 0 : 1; t->MIREQ_N = impulsion[6] ? 0 : 1;
        for (int k = 2; k < 7; k++) if (impulsion[k]) impulsion[k]--;
        cycle++;
      }
      {  // attente externe sur CS0, comme DCC.sv
        const bool rd = t->RD_N, we = (t->WE_N & 0xF) == 0xF, cs0 = !t->CS0_N;
        const bool dram = ((t->A >> 21) & 0xF) == 1;
        if (((!rd && rd_old) || (!we && we_old)) && cs0) { mem_wait = true; wait_cnt = (dram ? 7 : 8) - 2; }
        else if (wait_cnt && t->CE_R) wait_cnt--;
        else if (!wait_cnt && t->CE_F) mem_wait = false;
        rd_old = rd; we_old = we;
        t->EXT_WAIT_N = mem_wait ? 0 : 1;
      }
      if (trace && t->CE_R) fprintf(stderr, "%llu A=%07x CS=%d%d%d%d RD=%d WE=%x W=%d IRL=%x ECA=%06x\n", (unsigned long long)cycle, (unsigned)t->A,
                                     !t->CS0_N, !t->CS1_N, !t->CS2_N, !t->CS3_N, !t->RD_N, (~t->WE_N) & 0xF, !t->CPU_WAIT_N, (unsigned)t->CIRL_N, (unsigned)t->ECA);
    }
    delete t;
    if (!fini) coupes++;
    {  // résultats : valeurs lues (06080000H), interruptions (060C0000H)
      uint32_t n = fini ? lit32(&hwram[0x80000]) : 0xFFFFFFFF, ni = lit32(&hwram[0xC0000]);
      if (n > 4096 && fini) n = 4096;
      if (ni > 4096) ni = 4096;
      fwrite(&n, 4, 1, fr);
      for (uint32_t i = 0; fini && i < n; i++) { const uint32_t v = lit32(&hwram[0x80008 + 4 * i]); fwrite(&v, 4, 1, fr); }
      fwrite(&ni, 4, 1, fr);
      for (uint32_t i = 0; i < ni; i++) { const uint32_t v = lit32(&hwram[0xC0004 + 4 * i + 4]); fwrite(&v, 4, 1, fr); }
    }
    nscripts++;
  }
  fclose(fr); fclose(fs);
  fprintf(stderr, "%ld scripts joues, %ld coupes avant la fin\n", nscripts, coupes);
  return 0;
}
