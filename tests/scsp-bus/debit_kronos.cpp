// Débit du 68000 sur le bus du son avec les pièces de Kronos seules : le 68000 (m68kbus, Moira) et
// l'arbitre (scspbus.c), sans le reste de l'émulateur. Mêmes programmes que debit.py (programme.py) ;
// rend le nombre moyen de cycles par tour, à comparer à SCSP.sv et FX68K simulés.
//
//   debit_kronos <image.bin> <voix> <pas du DSP lus, séparés par des virgules ou 0> [cycles] [--refresh]
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <vector>
#include "m68kbus.h"
#include "scspbus.h"

static uint8_t ram[0x80000];
static ScspBus bus;
static uint32_t pcm_voix;          // voix qui lisent la mémoire (bit par voix), une fois lancées
static bool dsp_pas[128];
static bool lance;                 // KYONEX écrit : les voix lisent
static std::vector<int64_t> tours;

static uint32_t lit8(uint32_t a) { a &= 0xFFFFFF; return a < 0x80000 ? ram[a] : 0; }
static uint32_t lit16(uint32_t a) { a &= 0xFFFFFE; return a < 0x80000 ? (uint32_t)ram[a] << 8 | ram[a + 1] : 0; }
static void ecrit8(uint32_t a, uint32_t v) { a &= 0xFFFFFF; if (a < 0x80000) ram[a] = (uint8_t)v; }
static void ecrit16(uint32_t a, uint32_t v) {
  a &= 0xFFFFFE;
  if (a < 0x80000) { ram[a] = (uint8_t)(v >> 8); ram[a + 1] = (uint8_t)v; if (a == 0x1002) tours.push_back(M68kBusNow()); }
  else if ((a & 0xFFF01F) == 0x100000 && (v & 0x1000)) lance = true;   // KYONEX
}
static int crochet(uint32_t adr, int ecr, int taille, int fc) {
  (void)fc;
  if (taille & M68KBUS_SUITE_RMW) return 0;
  const int64_t a = 2 * (M68kBusNow() - 2) + 1;
  const int reg = ((adr >> 20) & 0xF) != 0;
  const int64_t dt = ecr ? ScspBus68kEcriture(&bus, a, reg) : ScspBus68kLecture(&bus, a, reg);
  return dt > a + 1 ? (int)((dt - a - 1) / 2) : 0;
}
static void occupation(int64_t, ScspBusMasque *pcm, ScspBusMasque *dsp) {
  memset(pcm, 0, sizeof *pcm); memset(dsp, 0, sizeof *dsp);
  if (lance) for (int k = 0; k < 32; k++) if (pcm_voix >> k & 1) {
    const unsigned i = (4 * (k + 2) + 1) & 127, j = (i + 2) & 127;
    pcm->m[i >> 5] |= 1u << (i & 31); pcm->m[j >> 5] |= 1u << (j & 31);
  }
  for (int k = 1; k < 128; k += 2) if (dsp_pas[k]) { const unsigned i = (k + 25) & 127; dsp->m[i >> 5] |= 1u << (i & 31); }
}

int main(int argc, char **argv) {
  if (argc < 4) { fprintf(stderr, "usage : debit_kronos <image.bin> <voix> <pas du DSP> [cycles] [--refresh]\n"); return 2; }
  FILE *f = fopen(argv[1], "rb"); if (!f) { perror(argv[1]); return 2; }
  if (fread(ram, 1, sizeof ram, f) == 0) return 2;
  fclose(f);
  const int nv = atoi(argv[2]);
  for (int k = 0; k < nv; k++) pcm_voix |= 1u << k;
  for (char *p = argv[3]; *p; ) { const int k = (int)strtol(p, &p, 10); if (k > 0 && k < 128) dsp_pas[k] = true; if (*p == ',') p++; else break; }
  const long cycles = argc > 4 && argv[4][0] != '-' ? atol(argv[4]) : 400000;
  const int refresh = argc > 4 && !strcmp(argv[argc - 1], "--refresh");
  M68kBusInit(lit8, lit16, ecrit8, ecrit16);
  ScspBusInit(&bus, 0, occupation, refresh);
  M68kBusSetHook(crochet);
  M68kBusSetNow(0);
  M68kBusReset();
  M68kBusRunUntil(cycles);
  if (tours.size() < 8) { printf("pas assez de tours\n"); return 1; }
  const size_t d = tours.size() / 4;
  printf("%.3f cycles par tour (%zu tours)\n", (double)(tours.back() - tours[d]) / (double)(tours.size() - 1 - d), tours.size());
  return 0;
}
