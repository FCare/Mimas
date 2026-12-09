// SMPC du cœur MiSTer (HMCS400 et son programme) simulé par Verilator, piloté comme un jeu : INTBACK
// lancé à une ligne donnée de l'image, suite et arrêt écrits aussitôt l'interruption reçue, journal des
// interruptions (MIRQ_N), de SR et de SF avec la ligne de l'image. Sert à étudier la chronologie d'un
// INTBACK (collecte des manettes à V-BLANK-OUT, optimisation du temps de collecte, arrêt) que les scripts
// de smpcsim ne voient pas.
//   smpcjeu duree <commande hex>...    durée (cycles du SMPC, 4 MHz) de chaque commande jusqu'à SF = 0
//   smpcjeu suite <c1> <c2> [pause]     c2 écrite dès que SF de c1 retombe (plus pause cycles) : durée de c2
//   smpcjeu [ligne de l'INTBACK] [IREG1] [images] [arrêt]       (défauts : 0, 08H, 6, 1 ; arrêt 0 : rien n'est écrit
//   après les données des manettes)
// Construit par jeu.sh (même image Docker que construire.sh).
#include "VSMPC.h"
#include "verilated.h"
#include <cstdio>
#include <cstdlib>
#include <string>

static VSMPC *t;
static unsigned long long cycles;
static unsigned div32k, image_pos, image_no;
static const unsigned IMAGE = 66667, LIGNES = 263, VBI = 224;   // NTSC : 263 lignes, retour vertical de 224 à 262
static int mirq_prec = 1;

static unsigned ligne() { return image_pos * LIGNES / IMAGE; }

static void tic() {
  t->PIOA_I = 0x7F; t->PIOB_I = 0x7F;   // ports vides : le programme du SMPC n'y voit aucune manette
  t->R01_INT2 = ligne() < VBI ? 1 : 0;
  if (++image_pos == IMAGE) { image_pos = 0; image_no++; }
  t->CE = 1;
  t->CE32K = (++div32k == 122);
  if (div32k == 122) div32k = 0;
  t->CLK = 0; t->eval();
  t->CLK = 1; t->eval();
  cycles++;
  if (t->D0 != mirq_prec) {
    if (!t->D0) std::printf("image %u ligne %3u : interruption SMPC\n", image_no, ligne());
    mirq_prec = t->D0;
  }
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

static void etat(const char *quoi) {
  std::printf("image %u ligne %3u : %-28s SR %02X SF %u OREG0 %02X\n", image_no, ligne(), quoi, lit(0x61), lit(0x63) & 1, lit(0x21));
}

// attend la prochaine interruption (front descendant de MIRQ_N), au plus n cycles ; 1 si reçue
static int attend_irq(unsigned long long n) {
  for (unsigned long long i = 0; i < n; i++) {
    const int avant = t->D0;
    tic();
    if (avant && !t->D0) return 1;
  }
  return 0;
}

int main(int argc, char **argv) {
  Verilated::commandArgs(argc, argv);
  const unsigned ligne_cmd = argc > 1 ? std::atoi(argv[1]) : 0;
  const unsigned ireg1 = argc > 2 ? std::strtoul(argv[2], 0, 16) : 0x08;
  const unsigned images = argc > 3 ? std::atoi(argv[3]) : 6;
  const int arret = argc > 4 ? std::atoi(argv[4]) : 1;
  t = new VSMPC;
  t->EN = 1; t->CS_N = 1; t->RW_N = 1; t->A = 0; t->DBI = 0;
  t->D1 = 1; t->D2 = 0; t->D3 = 1; t->D13_INT0 = 1; t->R01_INT2 = 1;
  t->R5 = 1;
  t->R60_I = 0; t->R61_I = 1; t->R62_I = 0; t->R63_I = 0; t->R70_I = 0; t->R71_I = 0;
  t->DBG_EXT = 0;
  t->RST_N = 0; t->RESET_N = 0;
  for (int i = 0; i < 20; i++) tic();
  t->RST_N = 1;
  for (int i = 0; i < 20; i++) tic();
  t->RESET_N = 1;
  for (long i = 0; i < 4000000; i++) tic();   // démarrage du programme du SMPC (voir smpcsim.cpp)
  if (argc > 1 && std::string(argv[1]) == "duree") {
    for (int a = 2; a < argc; a++) {
      const unsigned c = std::strtoul(argv[a], 0, 16);
      for (int r = 0; r < 3; r++) {
        while (lit(0x63) & 1) {}
        for (int i = 0; i < 20000; i++) tic();
        ecrit(0x63, 1);
        const unsigned long long d = cycles;
        ecrit(0x1F, c);
        while (lit(0x63) & 1) {}
        std::printf("commande %02X : SF retombe %llu cycles après l'écriture de COMREG\n", c, cycles - d);
      }
    }
    delete t;
    return 0;
  }
  if (argc > 3 && std::string(argv[1]) == "peri") {   // peri <ligne> <IREG1> [images] [arrêt aussitôt] : INTBACK des périphériques seuls
    const unsigned lc = std::atoi(argv[2]), i1 = std::strtoul(argv[3], 0, 16), n = argc > 4 ? std::atoi(argv[4]) : 3;
    const int arret_tot = argc > 5 ? std::atoi(argv[5]) : 0;   // IREG0 = 40H juste après COMREG (Rayman)
    for (unsigned k = 0; k < n; k++) {
      while (lit(0x63) & 1) {}
      while (ligne() != lc) tic();
      ecrit(0x63, 1); ecrit(0x01, 0x00); ecrit(0x03, i1); ecrit(0x05, 0xF0); ecrit(0x1F, 0x10);
      if (arret_tot) ecrit(0x01, 0x40);
      etat("INTBACK périphériques écrit");
      if (std::getenv("SMPCJEU_SF")) {   // SF relu toutes les 25 lignes jusqu'à l'interruption
        unsigned dl = ligne();
        for (int i = 0; i < 9; i++) { while (ligne() != (dl + 25) % LIGNES && t->D0) tic(); if (!t->D0) break; dl = ligne(); etat("pendant l'attente"); }
      }
      if (!attend_irq(2 * IMAGE)) { etat("pas d'interruption"); continue; }
      etat("interruption des manettes");
      ecrit(0x01, 0x40);
      for (int i = 0; i < 4000; i++) tic();
    }
    delete t;
    return 0;
  }
  if (argc > 3 && std::string(argv[1]) == "suite") {
    const unsigned c1 = std::strtoul(argv[2], 0, 16), c2 = std::strtoul(argv[3], 0, 16);
    const int pause = argc > 4 ? std::atoi(argv[4]) : 0;
    for (int r = 0; r < 6; r++) {
      while (lit(0x63) & 1) {}
      for (int i = 0; i < 20000 + r * 37; i++) tic();
      ecrit(0x63, 1); ecrit(0x1F, c1);
      while (lit(0x63) & 1) {}
      for (int i = 0; i < pause; i++) tic();
      ecrit(0x63, 1);
      const unsigned long long d = cycles;
      const int res0 = t->D8;
      unsigned long long tres = 0;
      ecrit(0x1F, c2);
      while (lit(0x63) & 1) { if (!tres && t->D8 != res0) tres = cycles - d; }
      for (int i = 0; i < 2000 && !tres; i++) { tic(); if (t->D8 != res0) tres = cycles - d; }
      std::printf("%02X puis %02X (pause %d) : SF de %02X retombe %llu cycles après COMREG ; SSHRES_N %d -> %d à %llu\n", c1, c2, pause, c2, cycles - d, res0, t->D8, tres);
    }
    delete t;
    return 0;
  }
  const unsigned premiere = image_no + 1;
  while (image_no < premiere + images) {
    while (ligne() != ligne_cmd) tic();
    // INTBACK : état puis manettes (IREG0 = 01H, IREG1 donné, IREG2 = F0H)
    ecrit(0x63, 1); ecrit(0x01, 0x01); ecrit(0x03, ireg1); ecrit(0x05, 0xF0); ecrit(0x1F, 0x10);
    etat("INTBACK écrit");
    if (!attend_irq(IMAGE)) { etat("pas d'interruption d'état"); continue; }
    etat("interruption d'état");
    ecrit(0x01, 0x80);   // suite
    etat("suite écrite");
    if (!attend_irq(IMAGE)) { etat("pas d'interruption des manettes"); continue; }
    etat("interruption des manettes");
    if (arret) { ecrit(0x01, 0xC0); etat("arrêt écrit"); }   // arrêt, comme Jissen Mahjong
    for (int i = 0; i < 2000; i++) tic();
    etat("+ 2000 cycles");
    while (ligne() != (ligne_cmd + LIGNES - 2) % LIGNES) tic();
    etat("fin d'image");
  }
  delete t;
  return 0;
}
