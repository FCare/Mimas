// DSP du SCSP du cœur MiSTer (SCSP.sv, simulé par Verilator) sur les essais du banc.
//
// Lit les essais écrits par « banc --ecrire-cas » : pour chacun, l'état de départ du DSP
// (programme, coefficients, adresses, TEMP, MEMS, EFREG, RBL, RBP, MDEC_CT), la RAM du son
// quand elle change, puis pour chaque échantillon les entrées MIXS et EXTS. Pour chaque essai
// le SCSP est créé, remis à zéro, puis, à la frontière entre deux échantillons (fin du pas 127
// du DSP, quand le SCSP échange les bancs de MIXS et prend EXTS), l'état est posé directement
// dans ses mémoires (MPRO, COEF, MADRS, TEMP, MEMS, EFREG, MIXS) et ses registres ; aucune voix
// n'est jouée. Après chaque échantillon, à la même frontière, on relève EFREG, TEMP, MEMS et
// MDEC_CT ; à la fin, la RAM du son. Les registres internes du DSP partent de 0, comme dans
// le banc.
//
//   dspsim <cas.bin> <resultats.bin>
// Résultats : par échantillon EFREG (16 x 2 octets), TEMP (128 x 4), MEMS (32 x 4), MDEC_CT (4) ;
// par essai, les mots de RAM changés (nombre, puis adresse et valeur sur 4 octets chacune).
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <vector>
#include "VSCSP.h"
#include "VSCSP___024root.h"
#include "../etat.h"

static VSCSP *top;
#define R (top->rootp)
static uint16_t ram[262144], ram0[262144];

// Horloge du système de MiSTer (2 x 53,7 MHz) et validation du SCSP (CE, 22,58 MHz) : une
// impulsion tous les 5 fronts (environ 4,76 sur le FPGA). Les mémoires ont une adresse de
// lecture registrée : il faut ces fronts intermédiaires pour que les lectures se posent.
static unsigned phase_ce;
static int trace_essai, dernier_cs;
static void horloge(void) {
  top->CE = (phase_ce++ % 5) == 0;
  // mémoire du son : 16 bits, prête tout de suite
  const uint32_t a = top->RAM_A & 0x3FFFF;
  top->RAM_Q = ram[a];
  top->CLK = 0; top->eval();
  if (trace_essai && top->RAM_CS && (top->RAM_WE || top->RAM_RD) && !(dernier_cs)) printf("M pas %d %s adr %05X\n", (int)R->SCSP__DOT__DSP_MPRO_STEP, top->RAM_WE ? "ecrit" : "lit", top->RAM_A);
  dernier_cs = top->RAM_CS;
  if (top->RAM_CS && top->RAM_WE) {
    uint16_t v = ram[a];
    if (top->RAM_WE & 2) v = (uint16_t)((v & 0x00FF) | (top->RAM_D & 0xFF00));
    if (top->RAM_WE & 1) v = (uint16_t)((v & 0xFF00) | (top->RAM_D & 0x00FF));
    ram[a] = v;
  }
  top->RAM_Q = ram[top->RAM_A & 0x3FFFF];
  top->CLK = 1; top->eval();
}

// Avance jusqu'à la frontière : juste après le front où se termine le pas 127 (CYCLE1 de la
// voie 31, où MDEC_CT recule, les bancs de MIXS s'échangent et EXTS est pris).
static int frontiere(void) {
  for (long garde = 0; garde < 100000; garde++) {
    const int fin = R->SCSP__DOT__DSP_MPRO_STEP == 127 && (R->SCSP__DOT__CYCLE_NUM & 1) && R->SCSP__DOT__CLK_DIV && (phase_ce % 5) == 0;
    horloge();
    if (fin) return 1;
  }
  return 0;
}

static uint32_t lire24(uint32_t mot) { return ((mot & 0xFFFF) << 8) | ((mot >> 16) & 0xFF); }      // {Q[15:0],Q[23:16]}
static uint32_t ecrire24(uint32_t v) { return ((v >> 8) & 0xFFFF) | ((v & 0xFF) << 16); }          // {8'h00,D[7:0],D[23:8]}

int main(int argc, char **argv) {
  if (argc < 3) { fprintf(stderr, "usage : dspsim <cas.bin> <resultats.bin>\n"); return 2; }
  FILE *f = fopen(argv[1], "rb"), *o = fopen(argv[2], "wb");
  if (!f || !o) { perror("dspsim"); return 2; }
  Verilated::commandArgs(argc, argv);
  uint32_t essais = 0, echantillons = 0;
  if (fread(&essais, 4, 1, f) != 1 || fread(&echantillons, 4, 1, f) != 1) return 2;
  for (uint32_t n = 0; n < essais; n++) {
    EtatDsp e; uint8_t nouvelle_ram;
    if (fread(&e, sizeof e, 1, f) != 1 || fread(&nouvelle_ram, 1, 1, f) != 1) return 2;
    if (nouvelle_ram && fread(ram0, sizeof ram0, 1, f) != 1) return 2;
    memcpy(ram, ram0, sizeof ram);
    trace_essai = getenv("TRACE_ESSAI") && atoi(getenv("TRACE_ESSAI")) == (int)n;
    top = new VSCSP;
    top->RES_N = 1; phase_ce = 0; top->CS_N = 1; top->AD_N = 1; top->DTEN_N = 1; top->REQ_N = 1;
    top->SCAS_N = 1; top->SCLDS_N = 1; top->SCUDS_N = 1; top->SCRW_N = 1; top->SCFC = 0;
    top->RAM_RDY = 1; top->SND_EN = 7;
    top->RST_N = 0; for (int i = 0; i < 16; i++) horloge();
    top->RST_N = 1;
    // remise à zéro du SCSP (RES_N) : elle efface les mémoires voie par voie
    top->RES_N = 0; for (int i = 0; i < 20000; i++) horloge();
    top->RES_N = 1;
    if (!frontiere() || !frontiere()) { fprintf(stderr, "frontiere introuvable\n"); return 3; }
    // état de départ
    for (int i = 0; i < 128; i++) {
      R->SCSP__DOT__MPRO_RAM__DOT__altsyncram_component__DOT__mem[i] = e.mpro[i];
      R->SCSP__DOT__DSP_MPRO_SET[i] = 1;
      R->SCSP__DOT__TEMP_RAM__DOT__altsyncram_component__DOT__mem[i] = ecrire24(e.temp[i]);
    }
    for (int i = 0; i < 32; i++) {
      R->SCSP__DOT__MEMS_RAM__DOT__altsyncram_component__DOT__mem[i] = ecrire24(e.mems[i]);
      R->SCSP__DOT__MADRS_RAM__DOT__altsyncram_component__DOT__mem[i] = e.madrs[i];
    }
    for (int i = 0; i < 64; i++) R->SCSP__DOT__COEF_RAM__DOT__altsyncram_component__DOT__mem[i] = (uint16_t)(e.coef[i] << 3);
    for (int i = 0; i < 16; i++) R->SCSP__DOT__EFREG_RAM__DOT__altsyncram_component__DOT__mem[i] = e.efreg[i];
    R->SCSP__DOT__CR1 = (uint16_t)((e.rbl & 3) << 7 | (e.rbp & 0x7F));
    R->SCSP__DOT__MDEC_CT = (uint16_t)e.mdec_ct;
    for (uint32_t k = 0; k < echantillons; k++) {
      uint32_t mixs[16]; uint16_t exts[2];
      if (fread(mixs, 4, 16, f) != 16 || fread(exts, 2, 2, f) != 2) return 2;
      // banc lu par le DSP pendant l'échantillon qui commence : B si MIXS_GEN = 0, A sinon
      for (int i = 0; i < 16; i++) {
        const uint32_t m = mixs[i] & 0xFFFFF, mot = ((m >> 4) & 0xFFFF) | ((m & 0xF) << 16);
        if (R->SCSP__DOT__MIXS_GEN) R->SCSP__DOT__MIXSA_RAM__DOT__altsyncram_component__DOT__mem[i] = mot;
        else R->SCSP__DOT__MIXSB_RAM__DOT__altsyncram_component__DOT__mem[i] = mot;
      }
      R->SCSP__DOT__DSP_EXTS[0] = exts[0]; R->SCSP__DOT__DSP_EXTS[1] = exts[1];
      if (!frontiere()) { fprintf(stderr, "frontiere introuvable\n"); return 3; }
      uint16_t efreg[16]; uint32_t temp[128], mems[32], mdec;
      for (int i = 0; i < 16; i++) efreg[i] = (uint16_t)R->SCSP__DOT__EFREG_RAM__DOT__altsyncram_component__DOT__mem[i];
      for (int i = 0; i < 128; i++) temp[i] = lire24(R->SCSP__DOT__TEMP_RAM__DOT__altsyncram_component__DOT__mem[i]);
      for (int i = 0; i < 32; i++) mems[i] = lire24(R->SCSP__DOT__MEMS_RAM__DOT__altsyncram_component__DOT__mem[i]);
      mdec = R->SCSP__DOT__MDEC_CT;
      fwrite(efreg, 2, 16, o); fwrite(temp, 4, 128, o); fwrite(mems, 4, 32, o); fwrite(&mdec, 4, 1, o);
    }
    // une écriture lancée au pas 127 se fait juste après la frontière : on la laisse passer
    // (le pas 0, pair, n'en lance aucune)
    for (int i = 0; i < 40; i++) horloge();
    // RAM du son : les mots changés (adresse, valeur)
    {
      std::vector<uint32_t> chg;
      for (uint32_t a = 0; a < 262144; a++) if (ram[a] != ram0[a]) { chg.push_back(a); chg.push_back(ram[a]); }
      const uint32_t nc = (uint32_t)chg.size() / 2;
      fwrite(&nc, 4, 1, o); if (nc) fwrite(chg.data(), 8, nc, o);
    }
    delete top;
  }
  fclose(o);
  return 0;
}
