// SH-2 esclave : démarrage et arrêt par le SMPC (SSHON 02H, SSHOFF 03H, ST-169), entrée posée par le
// BIOS (SYS_SETSINT, vecteur 94H de la table de l'esclave, comme libyaul), bit MASTER de BCR1 (manuel du
// SH7604, 7.2 : 0 maître, 1 esclave), modules internes propres à chaque processeur (diviseur), et signal
// entre processeurs par l'entrée de capture du FRT : une écriture dans MINIT (21000000H) déclenche la
// capture de l'esclave, une écriture dans SINIT (21800000H) celle du maître (manuel de la SCU, carte
// mémoire ; même sens dans Mednafen, ss.cpp, et dans MiSTer, DCC.sv).
#include "banc.h"

#define SMPC(r)  REG8(0x20100000 + (r))
#define BCR1     REG32(0xFFFFFFE0)
#define DVSR     REG32(0xFFFFFF00)
#define DVDNT    REG32(0xFFFFFF04)
#define DVCR     REG32(0xFFFFFF08)
#define FTCSR    REG8(0xFFFFFE11)
#define MINIT    REG16(0x21000000)
#define SINIT    REG16(0x21800000)

// échanges entre les deux processeurs, lus et écrits hors cache (adresse + 20000000H)
enum { E_DEPARTS, E_BCR1, E_DIVU, E_PRET, E_ICF, E_ICF_APRES, E_GO, E_ICF_SINIT, E_COMPTEUR, E_N };
static volatile u32 echanges[E_N];
#define E(i) (*(volatile u32 *)(((u32)&echanges[(i)]) | 0x20000000u))

#define ATTENTE 4000000u

// entrée de l'esclave : pile en mémoire de travail basse (haut de 00200000H-002FFFFFH, que le banc ne
// remplit pas jusqu'au bout), puis le programme en C
void esclave_principal(void);
__asm__(
  "  .text\n"
  "  .align 2\n"
  "_esclave_entree:\n"
  "  mov.l 1f, r15\n"
  "  mov.l 2f, r1\n"
  "  jmp @r1\n"
  "  nop\n"
  "  .align 2\n"
  "1: .long 0x00300000\n"
  "2: .long _esclave_principal\n");
extern char esclave_entree[];

void esclave_principal(void) {
  u32 i;
  __asm__ volatile("ldc %0,sr" : : "r"(0xF0u));        // interruptions masquées
  E(E_DEPARTS) = E(E_DEPARTS) + 1;
  E(E_BCR1) = BCR1 & 0x8000u;
  DVCR = 0; DVSR = 7; DVDNT = 100;                     // diviseur de l'esclave : 100 / 7
  for (i = 0; i < 100; i++) {}
  E(E_DIVU) = DVDNT;
  // capture par MINIT : drapeau ICF (FTCSR bit 7) effacé, puis attente de l'écriture du maître
  if (FTCSR & 0x80) FTCSR = (u8)(FTCSR & ~0x80);
  E(E_PRET) = 1;
  for (i = 0; i < ATTENTE && !(FTCSR & 0x80); i++) {}
  E(E_ICF) = FTCSR & 0x80;
  if (FTCSR & 0x80) FTCSR = (u8)(FTCSR & ~0x80);
  // SINIT vers le maître : sa propre capture ne doit pas bouger
  for (i = 0; i < ATTENTE && !E(E_GO); i++) {}
  SINIT = 0xFFFF;
  for (i = 0; i < 100; i++) {}
  E(E_ICF_SINIT) = FTCSR & 0x80;
  for (;;) E(E_COMPTEUR) = E(E_COMPTEUR) + 1;
}

static void commande(u8 c) {
  while (SMPC(0x63) & 1) {}
  SMPC(0x63) = 1;
  SMPC(0x1F) = c;
  while (SMPC(0x63) & 1) {}
}

static void attend(u32 n) { volatile u32 i; for (i = 0; i < n; i++) {} }

void tests_esclave(void) {
  u32 i, a, b, divu_maitre;
  bm_section("SH-2 ESCLAVE");
  bm_ref("SMPC SSHON");
  for (i = 0; i < E_N; i++) E(i) = 0;
  commande(0x03);                                      // SSHOFF : l'esclave part à l'arrêt
  // SYS_SETSINT (BIOS, 06000310H) : entrée de l'esclave au vecteur 94H
  ((void (*)(u32, void *))REG32(0x06000310))(0x94, esclave_entree);
  // diviseur du maître posé avant le départ de l'esclave : 100 / 3
  DVCR = 0; DVSR = 3; DVDNT = 100;
  attend(100);
  commande(0x02);                                      // SSHON
  for (i = 0; i < ATTENTE && !E(E_DEPARTS); i++) {}
  bm_verifie("ESCLAVE DEMARRE PAR SSHON", 1, E(E_DEPARTS));
  bm_ref("SH7604 7.2");
  bm_verifie("BCR1 MASTER DU MAITRE", 0, BCR1 & 0x8000u);
  bm_verifie("BCR1 MASTER DE L'ESCLAVE", 0x8000, E(E_BCR1));
  bm_ref("SH7604 DIVU");
  for (i = 0; i < ATTENTE && !E(E_PRET); i++) {}
  divu_maitre = DVDNT;
  bm_verifie("DIVU DE L'ESCLAVE 100/7", 14, E(E_DIVU));
  bm_verifie("DIVU DU MAITRE INTACT 100/3", 33, divu_maitre);
  // MINIT : capture de l'esclave, pas celle du maître
  bm_ref("SCU MINIT");
  if (FTCSR & 0x80) FTCSR = (u8)(FTCSR & ~0x80);
  MINIT = 0xFFFF;
  for (i = 0; i < ATTENTE && !E(E_ICF); i++) {}
  bm_verifie("MINIT CAPTURE DE L'ESCLAVE", 0x80, E(E_ICF));
  bm_verifie("MINIT LAISSE LE MAITRE", 0, FTCSR & 0x80);
  // SINIT : capture du maître, pas celle de l'esclave
  bm_ref("SCU SINIT");
  E(E_GO) = 1;
  for (i = 0; i < ATTENTE && !(FTCSR & 0x80); i++) {}
  bm_verifie("SINIT CAPTURE DU MAITRE", 0x80, FTCSR & 0x80);
  if (FTCSR & 0x80) FTCSR = (u8)(FTCSR & ~0x80);
  attend(10000);
  bm_verifie("SINIT LAISSE L'ESCLAVE", 0, E(E_ICF_SINIT));
  // l'esclave tourne ; SSHOFF l'arrête ; SSHON le relance depuis son entrée
  bm_ref("SMPC SSHOFF");
  a = E(E_COMPTEUR); attend(20000); b = E(E_COMPTEUR);
  bm_verifie("ESCLAVE TOURNE", 1, b != a);
  commande(0x03);
  attend(1000);
  a = E(E_COMPTEUR); attend(20000); b = E(E_COMPTEUR);
  bm_verifie("SSHOFF ARRETE L'ESCLAVE", 0, b - a);
  E(E_GO) = 1;
  commande(0x02);
  for (i = 0; i < ATTENTE && E(E_DEPARTS) < 2; i++) {}
  bm_verifie("SSHON REDEMARRE L'ESCLAVE", 2, E(E_DEPARTS));
  // remise à l'arrêt (état attendu par la suite du banc)
  attend(20000);
  commande(0x03);
}
