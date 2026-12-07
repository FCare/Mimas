// Effacement du VDP1 pendant le retour vertical (VBE), sur le VDP1 du cœur MiSTer Saturn simulé :
// combien de points il efface en un retour vertical.
//
//   vdp1efface <points par ligne> <points affichés> <lignes> <lignes affichées> <EWLR> <EWRR>
//
// Horloge du système (CLK, 2 x φ) : un point = 8 CLK (DCE_R), une ligne = <points par ligne> points dont
// <points affichés> hors du retour horizontal (HTIM_N à 1) ; retour vertical (VTIM_N à 0) sur les
// lignes affichées .. <lignes> - 1. TVMR = 0008H (VBE), FBCR = 0003H, EWDR = 1234H. Le banc fait tourner
// deux images entières et compte les écritures d'effacement (FB0_WE / FB1_WE avec la donnée EWDR)
// pendant le second retour vertical. Sortie : « points N ».
// Construction : comme vdp1ref (construire.sh), avec vdp1efface.cpp à la place de vdp1ref.cpp.
// Relevé du 7 décembre 2026 : NTSC 320 x 224, zone 320 x 224 (Guardian Heroes) : 52 259 points (manuel :
// 58 812) ; zone 512 x 256 : 52 260 ; 352 x 224 : 57 252 (manuel : 63 180) ; PAL 320 x 224 : 71 627 sur
// 71 680 (manuel : 134 212, tout effacé).
#include "VVDP1.h"
#include "verilated.h"
#include <cstdio>
#include <cstdlib>
#include <set>

int main(int argc, char **argv) {
  if (argc < 7) { std::fprintf(stderr, "usage : vdp1efface <pts/ligne> <pts affichés> <lignes> <lignes affichées> <EWLR> <EWRR>\n"); return 1; }
  const long ppl = std::atol(argv[1]), aff = std::atol(argv[2]), nl = std::atol(argv[3]), nla = std::atol(argv[4]);
  const unsigned ewlr = (unsigned)std::strtoul(argv[5], nullptr, 16), ewrr = (unsigned)std::strtoul(argv[6], nullptr, 16);
  Verilated::commandArgs(argc, argv);
  VVDP1 *t = new VVDP1;
  t->RST_N = 0; t->RES_N = 1; t->EN = 1;
  t->CS_N = 1; t->AD_N = 1; t->DTEN_N = 1; t->REQ_N = 1; t->DI = 0;
  t->VOUTI = 0; t->VRAM_RDY = 1; t->VRAM_Q = 0x8000; t->FB_RDY = 1; t->FAST = 0; t->BLUR_MESH = 0; t->DBG_EXT = 0;
  t->SIM_TVMR = 0x0008; t->SIM_FBCR = 0x0003; t->SIM_START = 0; t->SIM_FORCE = 1;
  t->SIM_EWDR = 0x1234; t->SIM_EWLR = (uint16_t)ewlr; t->SIM_EWRR = (uint16_t)ewrr;
  const long clk_ligne = ppl * 8, clk_image = clk_ligne * nl;
  std::set<unsigned> effaces;
  long n = 0;
  for (long c = 0; c < 3 * clk_image; c++) {
    const long ligne = (c / clk_ligne) % nl, x = (c % clk_ligne) / 8;
    t->CE_R = (c & 1) == 0;
    t->CE_F = (c & 1) == 1;
    t->DCE_R = (c % 8) == 0;
    t->DCE_F = (c % 8) == 4;
    t->HTIM_N = x < aff;
    t->VTIM_N = ligne < nla;
    if (c == 20) t->RST_N = 1;
    t->FB0_Q = 0; t->FB1_Q = 0;
    t->CLK = 0; t->eval();
    t->CLK = 1; t->eval();
    // second retour vertical : de la ligne affichée nla de la deuxième image au début de la troisième
    if (c >= clk_image + nla * clk_ligne && c < 2 * clk_image) {
      if (t->FB0_WE && t->FB0_D == 0x1234) { effaces.insert(0x100000u | t->FB0_A); n++; }
      if (t->FB1_WE && t->FB1_D == 0x1234) { effaces.insert(0x200000u | t->FB1_A); n++; }
    }
  }
  std::printf("points %zu ecritures %ld\n", effaces.size(), n);
  delete t;
  return 0;
}
