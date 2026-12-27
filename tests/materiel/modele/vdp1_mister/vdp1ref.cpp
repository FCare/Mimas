// Modèle du tracé du VDP1 : le VDP1 du cœur MiSTer Saturn simulé par Verilator (arbitre de second
// rang : le manuel ne fixe pas les arrondis des obliques, des déformés, de la texture ni du Gouraud).
//
//   vdp1ref <état de scène> <image.ppm>
//
// L'état (« KBV1 », rangé par le programme de test, rom/trace.c) : en 4 TVMR, en 6 FBCR ; en 2000H
// les 256 premiers Ko de la VRAM du VDP1 (liste de commandes, textures, tables) ; en 42000H le
// tampon de tracé avant le tracé ; en 82000H le tampon relu après (ignoré ici). Le simulateur part
// du tampon d'avant, lance le tracé et le laisse finir ; l'image écrite (512 x 256) porte dans
// chaque point le mot du tampon : octet haut en rouge, octet bas en vert. Sur la sortie standard :
// « cycles N », la durée du tracé en cycles de l'horloge du système (53,69 MHz en 320 points).
// VDP1REF_JOURNAL=<fichier> : journal de toutes les écritures dans les tampons, une par ligne,
// « cycle tampon adresse donnée octets » (en hexadécimal sauf le cycle), pour le banc tests/vdp1 ;
// et « C cycle adresse » au début de la lecture de chaque table de commande (liste en 0..FFFH).
#include "VVDP1.h"
#include "verilated.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <vector>

enum { TAILLE = 0xC2000 };
static std::vector<uint8_t> e(TAILLE);
static uint16_t vram[0x40000], fb[2][0x20000];

int main(int argc, char **argv) {
  FILE *f;
  if (argc < 3 || !(f = std::fopen(argv[1], "rb")) || std::fread(e.data(), 1, TAILLE, f) != TAILLE || std::memcmp(e.data(), "KBV1", 4)) {
    std::fprintf(stderr, "usage : vdp1ref <état KBV1> <image.ppm>\n");
    return 1;
  }
  std::fclose(f);
  for (int i = 0; i < 0x20000; i++) vram[i] = (uint16_t)((e[0x2000 + i * 2] << 8) | e[0x2001 + i * 2]);
  for (int i = 0; i < 0x20000; i++) fb[1][i] = fb[0][i] = (uint16_t)((e[0x42000 + i * 2] << 8) | e[0x42001 + i * 2]);
  Verilated::commandArgs(argc, argv);
  VVDP1 *t = new VVDP1;
  t->RST_N = 0; t->RES_N = 1; t->EN = 1;
  t->CS_N = 1; t->AD_N = 1; t->DTEN_N = 1; t->REQ_N = 1; t->DI = 0;
  t->DCE_R = 0; t->DCE_F = 0; t->HTIM_N = 1; t->VTIM_N = 1; t->VOUTI = 0;
  t->VRAM_RDY = 0; t->VRAM_Q = 0; t->FB_RDY = 1; t->FAST = 0; t->BLUR_MESH = 0; t->DBG_EXT = 0;
  t->SIM_TVMR = (uint16_t)((e[4] << 8) | e[5]); t->SIM_FBCR = (uint16_t)((e[6] << 8) | e[7]); t->SIM_START = 0; t->SIM_FORCE = 1;
  bool vram_att = false;
  uint32_t vram_adr = 0;
  long fin = -1;
  FILE *jr = std::getenv("VDP1REF_JOURNAL") ? std::fopen(std::getenv("VDP1REF_JOURNAL"), "w") : nullptr;
  long n_rd = 0, n_wr = 0, limite = std::getenv("VDP1REF_CYCLES") ? std::atol(std::getenv("VDP1REF_CYCLES")) : 400000000L;
  for (long c = 0; c < limite; c++) {
    t->CE_R = (c & 1) == 0;
    t->CE_F = (c & 1) == 1;
    if (c == 20) t->RST_N = 1;
    t->SIM_START = (c == 100);
    // VRAM (SDRAM) : VRAM_RDY dit que la mémoire est libre et que la dernière donnée lue est là ; une
    // lecture la rend occupée pendant un cycle
    t->VRAM_RDY = !vram_att;
    t->VRAM_Q = vram[vram_adr & 0x3FFFF];
    // tampons : lecture avec un cycle de retard (adresse sortie au front précédent)
    t->FB0_Q = fb[0][t->FB0_A & 0x1FFFF];
    t->FB1_Q = fb[1][t->FB1_A & 0x1FFFF];
    t->CLK = 0; t->eval();
    t->CLK = 1; t->eval();
    vram_att = t->VRAM_RD && !vram_att;
    if (t->VRAM_RD) vram_adr = t->VRAM_A;
    // début de lecture d'une table de commande (liste au début de la VRAM, pour le banc tests/vdp1)
    // jusqu'à F000H octets (1920 commandes) : au-delà, le sous-programme de D APPELS ET RETOURS, lu 200 fois, puis les textures
    if (jr && t->VRAM_RD && (t->VRAM_A & 0xF) == 0 && t->VRAM_A < 0x7800) std::fprintf(jr, "C %ld %05x\n", c - 100, (unsigned)t->VRAM_A);
    n_rd += t->VRAM_RD;
    n_wr += (t->FB1_WE != 0);
    for (int k = 0; k < 2; k++) {
      unsigned we = k ? t->FB1_WE : t->FB0_WE, a = (k ? t->FB1_A : t->FB0_A) & 0x1FFFF, d = k ? t->FB1_D : t->FB0_D;
      if (jr && we) std::fprintf(jr, "%ld %d %05x %04x %x\n", c - 100, k, a, d & 0xFFFF, we);
      if (we & 2) fb[k][a] = (uint16_t)((fb[k][a] & 0x00FF) | (d & 0xFF00));
      if (we & 1) fb[k][a] = (uint16_t)((fb[k][a] & 0xFF00) | (d & 0x00FF));
    }
    if (c > 200 && !t->IRQ_N && fin < 0) fin = c + 64;   // CEF à 1 : on laisse finir les dernières écritures
    if (fin >= 0 && c >= fin) break;
  }
  if (jr) std::fclose(jr);
  if (fin >= 0) std::printf("cycles %ld\n", fin - 64 - 100);   // de l'ordre de tracé à CEF, en cycles de l'horloge du système
  if (fin < 0) { std::fprintf(stderr, "vdp1ref : tracé non terminé (%ld lectures de VRAM, %ld écritures)\n", n_rd, n_wr); return 3; }
  if (!(f = std::fopen(argv[2], "wb"))) return 1;
  std::fprintf(f, "P6\n512 256\n255\n");
  for (int i = 0; i < 0x20000; i++) { uint8_t p[3] = {(uint8_t)(fb[1][i] >> 8), (uint8_t)fb[1][i], 0}; std::fwrite(p, 1, 3, f); }
  std::fclose(f);
  delete t;
  return 0;
}
