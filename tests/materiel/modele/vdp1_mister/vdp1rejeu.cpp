// Rejeu d'une suite d'images d'un jeu sur le VDP1 du cœur MiSTer Saturn simulé.
//
//   vdp1rejeu <rejeu.txt> <image> <sortie.ppm> [points par ligne] [points affichés] [lignes] [lignes affichées]
//
// <rejeu.txt> : enregistré par Kronos (KRONOS_V1_REJEU, vdp1.c) : écritures des registres du VDP1 et mots
// de la VRAM changés, datés en (image, ligne, déciligne). Le banc fait tourner le VDP1 avec ses temps vidéo
// (NTSC 320 par défaut : 427 points par ligne dont 320 affichés, 263 lignes dont 224 affichées ; un point =
// 8 cycles de l'horloge du système), écrit les registres par son bus et range les mots de la VRAM à leur
// date ; le VDP1 trace, efface et change de tampon lui-même. Au début de l'image <image>, il écrit le
// tampon affiché (512 x 256 points de 16 bits, octet haut en rouge, octet bas en vert, comme vdp1ref) et
// une image 320 x 224 lisible (RVB 5-5-5 du mot, transparent (0) en magenta).
// Construction : comme vdp1ref (construire.sh), avec vdp1rejeu.cpp à la place de vdp1ref.cpp.
#include "VVDP1.h"
#include "verilated.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

struct Ev { long t; int genre; unsigned reg, val; std::vector<std::pair<unsigned, unsigned>> mots; };
static uint16_t vram[0x40000], fb[2][0x20000];

int main(int argc, char **argv) {
  if (argc < 4) { std::fprintf(stderr, "usage : vdp1rejeu <rejeu.txt> <image> <sortie.ppm> [ppl aff lignes laff]\n"); return 1; }
  const long fin_image = std::atol(argv[2]);
  const long ppl = argc > 4 ? std::atol(argv[4]) : 427, aff = argc > 5 ? std::atol(argv[5]) : 320;
  const long nl = argc > 6 ? std::atol(argv[6]) : 263, nla = argc > 7 ? std::atol(argv[7]) : 224;
  const long clk_ligne = ppl * 8, clk_image = clk_ligne * nl;
  std::vector<Ev> ev;
  {
    FILE *f = std::fopen(argv[1], "r");
    if (!f) { std::perror(argv[1]); return 1; }
    char g;
    long im, li, de;
    while (std::fscanf(f, " %c %ld %ld %ld", &g, &im, &li, &de) == 4) {
      Ev e; e.t = im * clk_image + li * clk_ligne + de * clk_ligne / 10; e.genre = g;
      if (g == 'R') { if (std::fscanf(f, "%x %x", &e.reg, &e.val) != 2) break; }
      else { unsigned n, a, v; if (std::fscanf(f, "%u", &n) != 1) break; e.mots.reserve(n);
        for (unsigned k = 0; k < n; k++) { if (std::fscanf(f, "%x %x", &a, &v) != 2) break; e.mots.push_back({a, v}); } }
      ev.push_back(std::move(e));
    }
    std::fclose(f);
  }
  Verilated::commandArgs(argc, argv);
  VVDP1 *t = new VVDP1;
  t->RST_N = 0; t->RES_N = 1; t->EN = 1;
  t->CS_N = 1; t->AD_N = 1; t->DTEN_N = 1; t->REQ_N = 1; t->DI = 0;
  t->VOUTI = 0; t->VRAM_RDY = 0; t->VRAM_Q = 0; t->FB_RDY = 1; t->FAST = 0; t->BLUR_MESH = 0; t->DBG_EXT = 0;
  t->SIM_FORCE = 0; t->SIM_TVMR = 0; t->SIM_FBCR = 0; t->SIM_START = 0; t->SIM_EWDR = 0; t->SIM_EWLR = 0; t->SIM_EWRR = 0;
  bool vram_att = false;
  uint32_t vram_adr = 0;
  size_t k = 0;
  int bus = -1;                 // étape de l'écriture en cours sur le bus (-1 : libre)
  unsigned breg = 0, bval = 0;
  int dernier_trace = 0;        // tampon des dernières écritures de tracé : l'autre est affiché
  const long fin = fin_image * clk_image;
  for (long c = 0; c < fin; c++) {
    const long ligne = (c / clk_ligne) % nl, x = (c % clk_ligne) / 8;
    t->CE_R = (c & 1) == 0;
    t->CE_F = (c & 1) == 1;
    t->DCE_R = (c % 8) == 0;
    t->DCE_F = (c % 8) == 4;
    t->HTIM_N = x < aff;
    t->VTIM_N = ligne < nla;
    if (c == 20) t->RST_N = 1;
    // événements datés : mots de la VRAM tout de suite, registres par le bus, l'un après l'autre
    while (k < ev.size() && ev[k].t <= c && (ev[k].genre == 'V' || bus < 0)) {
      if (ev[k].genre == 'V') { for (auto &m : ev[k].mots) vram[m.first & 0x3FFFF] = (uint16_t)m.second; k++; }
      else { breg = ev[k].reg; bval = ev[k].val; bus = 0; k++; break; }
    }
    if (bus >= 0 && t->CE_R) {
      // adresse haute (A[20:9] = 800H : registres, écriture), adresse basse (A[8:1]), donnée, fin
      switch (bus) {
        case 0: t->CS_N = 0; t->AD_N = 1; t->DTEN_N = 1; t->REQ_N = 1; t->DI = 0x0800; break;
        case 1: t->DI = (uint16_t)(0x8000 | ((breg >> 1) & 0xFF)); break;
        case 2: t->AD_N = 0; t->DTEN_N = 0; t->REQ_N = 0; t->DI = (uint16_t)bval; break;
        case 3: break;
        default: t->CS_N = 1; t->AD_N = 1; t->DTEN_N = 1; t->REQ_N = 1; break;
      }
      if (++bus > 4) bus = -1;
    }
    t->VRAM_RDY = !vram_att;
    t->VRAM_Q = vram[vram_adr & 0x3FFFF];
    t->FB0_Q = fb[0][t->FB0_A & 0x1FFFF];
    t->FB1_Q = fb[1][t->FB1_A & 0x1FFFF];
    t->CLK = 0; t->eval();
    t->CLK = 1; t->eval();
    vram_att = t->VRAM_RD && !vram_att;
    if (t->VRAM_RD) vram_adr = t->VRAM_A;
    for (int b = 0; b < 2; b++) {
      unsigned we = b ? t->FB1_WE : t->FB0_WE, a = (b ? t->FB1_A : t->FB0_A) & 0x1FFFF, d = b ? t->FB1_D : t->FB0_D;
      if (!we) continue;
      if (we & 2) fb[b][a] = (uint16_t)((fb[b][a] & 0x00FF) | (d & 0xFF00));
      if (we & 1) fb[b][a] = (uint16_t)((fb[b][a] & 0xFF00) | (d & 0x00FF));
      if (!t->VTIM_N || !t->HTIM_N) continue;
      if (t->IRQ_N == 1 || true) { if (!(t->VTIM_N == 0)) dernier_trace = b; }
    }
  }
  // le tampon affiché est celui où le VDP1 ne trace pas : on prend celui qui n'a pas reçu la dernière
  // écriture faite pendant l'affichage (le tracé ; l'effacement VBE se fait pendant le retour vertical)
  const int aff_b = 1 - dernier_trace;
  FILE *f = std::fopen(argv[3], "wb");
  if (!f) return 1;
  std::fprintf(f, "P6\n320 224\n255\n");
  for (int y = 0; y < 224; y++)
    for (int x = 0; x < 320; x++) {
      const uint16_t w = fb[aff_b][y * 512 + x];
      uint8_t p[3] = {(uint8_t)((w & 31) << 3), (uint8_t)(((w >> 5) & 31) << 3), (uint8_t)(((w >> 10) & 31) << 3)};
      if (w == 0) { p[0] = 255; p[1] = 0; p[2] = 255; }
      std::fwrite(p, 1, 3, f);
    }
  std::fclose(f);
  std::string brut = std::string(argv[3]) + ".tampons";
  if ((f = std::fopen(brut.c_str(), "wb"))) { std::fwrite(fb, 1, sizeof fb, f); std::fclose(f); }
  std::printf("tampon affiché %d\n", aff_b);
  delete t;
  return 0;
}
