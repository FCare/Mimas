// Durées du multiplieur (MUL.L, MULS.W, DMULS.L, DMULU.L, MAC.L, MAC.W, STS après une
// multiplication) et des accès au diviseur (DIVU : 39 cycles, lecture retenue jusqu'à la fin de la
// division), cache allumé, mesurées au FRT (φ/8).
//
// Les suites sont dans sh2_durees.inc, boucles dans sh2_durees.S. Le manuel de programmation
// (section 7, figures 7.29 à 7.73) donne la forme des attentes mais ses chronogrammes, une fois
// en texte, ne disent pas assez nettement le nombre de cycles de chaque suite (recouvrement des
// étages MA et IF) : les attendus sont ceux du SH7604 de MiSTer simulé, relevés par
// outils/temps-sh7604/lancer.sh (PROG=prog_durees.S), sur la même boucle. Une exception, réglée
// par le manuel : MiSTer ne fait pas attendre une multiplication qui suit de près une autre
// multiplication (MULT.sv remet MM_DONE à 1 dès le premier opérande) ; le manuel (« the MA is
// extended until the mm ends », figures 7.29, 7.39, 7.66) et Mednafen la font attendre. lancer.sh
// retire cette ligne de MULT.sv (MULT_MISTER=1 la garde) : essais 2, 5, 9, 10 et 11. Le manuel du SH7604
// (section 10.4.1) est net pour le diviseur : 39 cycles, et tout accès au diviseur pendant la
// division attend sa fin ; MiSTer s'y tient (essais 13, 18 et 19).
//
// Grandeur vérifiée : cycles d'un tour de boucle de l'essai, moins ceux de l'essai 1 (16 NOP),
// plus 16 ; la boucle elle-même s'annule. Tolérance : un cycle.
#include "banc.h"

#define CCR    REG8(0xFFFFFE92)
#define TCR_   REG8(0xFFFFFE16)
#define FRC_H  REG8(0xFFFFFE12)
#define FRC_L  REG8(0xFFFFFE13)
#define TOURS  512

typedef void (*essai_t)(u32 tours, const u32 *regs);
#define E(k) void duree_##k(u32, const u32 *);
E(1) E(2) E(3) E(4) E(5) E(6) E(7) E(8) E(9) E(10) E(11) E(12) E(13) E(14) E(15) E(16) E(17) E(18) E(19) E(20)
#undef E

static const struct { essai_t f; const char *nom; u32 attendu; } essais[] = {
  // attendus : SH7604 de MiSTer (outils/temps-sh7604, PROG=prog_durees.S, multiplieur corrigé selon le
  // manuel : voir lancer.sh), arrondis au cycle
  { duree_2,  "16 DMULS.L",                 79 },
  { duree_3,  "8 FIX16_MUL (DMULS STS STS)", 96 },
  { duree_4,  "8 DMULS.L + 5 NOP",          64 },
  { duree_5,  "16 MUL.L",                   79 },
  { duree_6,  "8 MUL.L + STS MACL",         65 },
  { duree_7,  "16 MULS.W",                  32 },
  { duree_8,  "8 MULS.W + STS MACL",        32 },
  { duree_9,  "16 DMULU.L",                 79 },
  { duree_10, "16 MAC.L",                   81 },
  { duree_11, "16 MAC.W",                   51 },
  { duree_12, "8 MAC.L + STS MACL",         67 },
  { duree_13, "8 DIVU 32 PUIS LECTURE",    344 },
  { duree_14, "8 DIVU 64 PUIS LECTURE",    356 },
  { duree_15, "16 LECTURES DVDNTL",         40 },
  { duree_16, "16 ECRITURES DVSR",          32 },
  { duree_17, "8 FIX16_DIV (LIBYAUL)",     376 },
  { duree_18, "4 DIVU 32 + 40 NOP",        176 },
  { duree_19, "4 DIVU 32 + 20 NOP",        172 },
  { duree_20, "8 DIVU 32 + 2 LECTURES",    360 },
};

static u16 frc(void) { u16 h = FRC_H; return (u16)((h << 8) | FRC_L); }
static u32 lit_sr(void) { u32 v; __asm__ volatile("stc sr,%0" : "=r"(v)); return v; }
static void ecrit_sr(u32 v) { __asm__ volatile("ldc %0,sr" : : "r"(v)); }

// tics du FRT pour TOURS tours de l'essai (après deux tours de chauffe : code et données en cache)
static u32 mesure(essai_t f, const u32 *regs) {
  u16 t0, t1;
  f(2, regs);
  t0 = frc();
  f(TOURS, regs);
  t1 = frc();
  return (u16)(t1 - t0);
}

static u32 tampons[2][64] __attribute__((aligned(16)));

void tests_sh2_durees(void) {
  const u32 regs[7] = { 0x12345678, 1000, 0, 7, (u32)tampons[0], (u32)tampons[1], 0xFFFFFF00 };
  u32 sr = lit_sr(), tcr = TCR_, base, t[sizeof essais / sizeof essais[0]], i, k;
  u8 ccr = CCR;
  bm_section("SH7604 DUREES MULT DIVU");
  for (i = 0; i < 64; i++) { tampons[0][i] = 0x00010003u * (i + 1); tampons[1][i] = 0x00050007u * (i + 2); }
  REG32(0xFFFFFF00) = 7;                         // DVSR
  TCR_ = 0;                                      // FRT à φ/8
  ecrit_sr(sr | 0xF0);                           // interruptions masquées pendant les mesures
  CCR = 0x10; CCR = 0x01;                        // purge, cache allumé
  base = mesure(duree_1, regs);
  for (k = 0; k < sizeof essais / sizeof essais[0]; k++) t[k] = mesure(essais[k].f, regs);
  CCR = 0x10; CCR = ccr;                         // purge, cache rendu dans son état
  ecrit_sr(sr);
  TCR_ = (u8)tcr;
  bm_ref("SH7604 7/10");   // manuel de programmation section 7, manuel matériel 10.4
  for (k = 0; k < sizeof essais / sizeof essais[0]; k++) {
    s32 d = (s32)(t[k] - base) * 8;
    u32 cycles = (u32)((d + TOURS / 2) / TOURS + 16), a = essais[k].attendu;
    bm_verifie(essais[k].nom, a, (cycles + 1 >= a && cycles <= a + 1) ? a : cycles);
  }
}
