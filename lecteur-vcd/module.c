// Lecteur Video CD de Kronos : module appelé par le lecteur CD du BIOS.
//
// Le BIOS lit les pages 0 et 1 de la ROM de la carte (en-tête comme celui d'un disque, bloc de
// sécurité et codes de zone), puis les pages 2 et 3 en 0x00200000, et appelle ce module à son
// début : module(fonction, argument).
//   fonction 0 : reconnaître le disque du lecteur ; rend 5 pour un Video CD, 4 pour un Photo CD (0 sinon) ;
//   fonction 1 : lancer le programme pour le type rendu (5 ou 4) ; ne revient pas.
// Interface relevée sur le BIOS v1.01 (appels du lecteur CD du BIOS, docs/modernisation/LECTEUR_VCD.md).
//
// Le lancement charge le lecteur (pages 4 et suivantes de la ROM, commande E2H de la carte) en
// 0x06040000 et y saute, interruptions masquées : le lecteur prend toute la console.
#include "socle.h"

#ifndef PAGES_LECTEUR
#error "PAGES_LECTEUR : nombre de pages de 2048 octets du lecteur (construire.sh)"
#endif
#define LECTEUR 0x06040000u

u16 rep[4];
static u32 secteur[512];

// Une image (retour de trame du VDP2) : sert de mesure du temps pendant les attentes du disque.
static void attente_vblank(void) {
  while (REG16(0x25F80004) & 8) {}
  while (!(REG16(0x25F80004) & 8)) {}
}

// Lit un secteur de données (2048 octets) au FAD donné dans secteur[] ; rend 0 en cas d'échec.
static int lit_secteur(u32 fad) {
  u32 i;
  commande(0x48FC, 0, 0, 0);                    // filtres et partitions remis à zéro
  commande(0x3000, 0, 0x0000, 0);               // lecteur vers le filtre 0
  commande(0x4603, 0x00FF, 0x0000, 0);          // filtre 0 : tout vers la partition 0
  commande(0x6000, 0, 0, 0);                    // secteurs de 2048 octets
  commande((u16)(0x1080 | ((fad >> 16) & 0x7F)), (u16)fad, 0x0080, 0x0001);
  for (i = 0; i < 300; i++) {                   // 5 secondes au plus
    commande(0x5100, 0, 0x0000, 0);
    if (rep[3] >= 1) break;
    attente_vblank();
  }
  if (i >= 300) return 0;
  return prend_secteurs(0, 1, secteur);
}

static int egal(const u8 *a, const char *b, u32 n) {
  u32 i;
  for (i = 0; i < n; i++) if (a[i] != (u8)b[i]) return 0;
  return 1;
}

// INFO.VCD est au secteur 150 de la piste 1 (norme Video CD 2.0 : 00:04:00), FAD 300.
static int reconnait(void) {
  const u8 *d = (const u8 *)secteur;
  u32 sr, ok;
  // interruptions masquées pendant les commandes : le lecteur du BIOS interroge le bloc CD depuis
  // ses interruptions (Get Status), ce qui changerait les registres entre une commande et sa réponse
  __asm__ volatile("stc sr, %0" : "=r"(sr));
  __asm__ volatile("ldc %0, sr" :: "r"(sr | 0xF0u));
  ok = lit_secteur(300);
  __asm__ volatile("ldc %0, sr" :: "r"(sr));
  if (ok && (egal(d, "VIDEO_CD", 8) || egal(d, "SUPERVCD", 8) || egal(d, "HQ-VCD  ", 8))) {
    // octet 2 de la zone du lecteur du BIOS (registre GBR) : type de disque reconnu, comme le module
    // de la carte d'origine (45H : vidéo, 44H : photo)
    __asm__ volatile("mov #0x45, r0\n\tmov.b r0, @(2, gbr)" ::: "r0");
    return 5;
  }
  // Photo CD : signature à l'octet 64 du secteur 0 (FAD 150)
  __asm__ volatile("ldc %0, sr" :: "r"(sr | 0xF0u));
  ok = lit_secteur(150);
  __asm__ volatile("ldc %0, sr" :: "r"(sr));
  if (ok && egal(d + 64, "PPPPHHHHOOOOTTTTOOOO____CCCCDDDD", 32)) {
    __asm__ volatile("mov #0x44, r0\n\tmov.b r0, @(2, gbr)" ::: "r0");
    return 4;
  }
  return 0;
}

static void lance(void) {
  u32 fait = 0, i, n;
  u32 *dst = (u32 *)LECTEUR;
  __asm__ volatile("ldc %0, sr" :: "r"(0xF0u));  // interruptions masquées
  REG32(0x25FE00A0) = 0xFFFFFFFF;               // SCU : toutes masquées
  commande(0xE000, 0x0001, 0, 0);               // carte en service (E0H, sous-code 1)
  attend_hirq(MPED, 4000000);
  commande(0x48FC, 0, 0, 0);
  commande(0x4603, 0x00FF, 0x0000, 0);
  commande(0x6000, 0, 0, 0);
  while (fait < PAGES_LECTEUR) {
    n = PAGES_LECTEUR - fait;
    if (n > 32) n = 32;
    HIRQ = (u16)~MPED;
    commande(0xE200, (u16)(4 + fait), 0x0000, (u16)n);   // pages de la ROM vers le filtre 0
    attend_hirq(MPED, 4000000);
    for (i = 0; i < 300; i++) {
      commande(0x5100, 0, 0x0000, 0);
      if (rep[3] >= n) break;
      attente_vblank();
    }
    if (!prend_secteurs(0, n, dst)) for (;;) {}
    dst += n * 512;
    fait += n;
  }
  ((void (*)(void))LECTEUR)();
  for (;;) {}
}

__attribute__((section(".entree"))) int module(int fonction, int argument) {
  if (fonction == 0) return reconnait();
  if (fonction == 1 && (argument == 5 || argument == 4)) lance();
  return 0;
}
