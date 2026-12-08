// Scripts de commandes du SMPC, joués à l'identique par le disque de test (rom/smpc.c) et par le SMPC
// du cœur MiSTer simulé (modele/smpc_mister/smpcsim.cpp), dont les résultats deviennent les attendus
// (smpc_attendus.h, produit à la construction). Registres : adresse d'octet impaire du SMPC (IREG0 = 01H,
// COMREG = 1FH, OREG0 = 21H, SR = 61H, SF = 63H, PDR1 = 75H, DDR1 = 79H, IOSEL = 7DH, EXLE = 7FH).
#ifndef SMPC_SCRIPTS_H
#define SMPC_SCRIPTS_H

enum { S_FIN, S_ECRIT, S_LIT, S_SF, S_ATTEND, S_PAUSE };
// S_ECRIT : écrit val dans reg ; S_LIT : lit reg (un résultat) ; S_SF : attend SF = 0 (un résultat :
// durée en cycles du SMPC à 4 MHz, comparée à 25 % près) ; S_ATTEND : attend val x 100 cycles du SMPC ;
// S_PAUSE : sur le disque, la suite n'est jouée qu'à la fin du banc (après le CD et le SCSP), la
// simulation enchaîne.
struct smpc_op { unsigned char op, reg, val; const char *nom; };

#define COM(c) {S_ECRIT, 0x63, 1, 0}, {S_ECRIT, 0x1F, c, 0}
#define FIN_COM(n) {S_SF, 0, 0, n}

static const struct smpc_op smpc_script[] = {
  // état de départ indépendant de ce qu'a fait le programme de démarrage : reset permis, esclave et son arrêtés
  COM(0x19), FIN_COM(0), COM(0x03), FIN_COM(0), COM(0x07), FIN_COM("SNDOFF DUREE"),
  {S_LIT, 0x5F, 0, "SNDOFF OREG31"},
  // SETSMEM (17H) : quatre octets de mémoire sauvegardée, relus par INTBACK
  {S_ECRIT, 0x01, 0x12, 0}, {S_ECRIT, 0x03, 0x34, 0}, {S_ECRIT, 0x05, 0x56, 0}, {S_ECRIT, 0x07, 0x78, 0},
  COM(0x17), FIN_COM("SETSMEM DUREE"),
  {S_LIT, 0x5F, 0, "SETSMEM OREG31"},
  // SETTIME (16H) : 2001-02-03, samedi (6), 04:05:06
  {S_ECRIT, 0x01, 0x20, 0}, {S_ECRIT, 0x03, 0x01, 0}, {S_ECRIT, 0x05, 0x62, 0}, {S_ECRIT, 0x07, 0x03, 0},
  {S_ECRIT, 0x09, 0x04, 0}, {S_ECRIT, 0x0B, 0x05, 0}, {S_ECRIT, 0x0D, 0x06, 0},
  COM(0x16), FIN_COM("SETTIME DUREE"),
  {S_LIT, 0x5F, 0, "SETTIME OREG31"},
  // INTBACK (10H) état seul : IREG0 = 1, IREG1 = 0 (pas de périphériques), IREG2 = F0H
  {S_ECRIT, 0x01, 0x01, 0}, {S_ECRIT, 0x03, 0x00, 0}, {S_ECRIT, 0x05, 0xF0, 0},
  COM(0x10), FIN_COM("INTBACK ETAT DUREE"),
  {S_LIT, 0x61, 0, "INTBACK ETAT SR"},
  {S_LIT, 0x21, 0, "INTBACK OREG0 STE RESD"},     // STE à 1 (heure réglée), RESD à 0 (RESENAB)
  {S_LIT, 0x23, 0, "INTBACK OREG1 AN"}, {S_LIT, 0x25, 0, "INTBACK OREG2 AN"},
  {S_LIT, 0x27, 0, "INTBACK OREG3 JOUR MOIS"}, {S_LIT, 0x29, 0, "INTBACK OREG4 JOUR"},
  {S_LIT, 0x2B, 0, "INTBACK OREG5 HEURE"}, {S_LIT, 0x2D, 0, "INTBACK OREG6 MINUTE"},
  {S_LIT, 0x31, 0, "INTBACK OREG8 CARTOUCHE"},
  {S_LIT, 0x35, 0, "INTBACK OREG10 ETAT 1"}, {S_LIT, 0x37, 0, "INTBACK OREG11 ETAT 2"},
  {S_LIT, 0x39, 0, "INTBACK OREG12 SMEM"}, {S_LIT, 0x3B, 0, "INTBACK OREG13 SMEM"},
  {S_LIT, 0x3D, 0, "INTBACK OREG14 SMEM"}, {S_LIT, 0x3F, 0, "INTBACK OREG15 SMEM"},
  {S_LIT, 0x5F, 0, "INTBACK OREG31"},
  // RESDISA (1AH) puis RESENAB (19H) : bit RESD de OREG0
  COM(0x1A), FIN_COM("RESDISA DUREE"),
  {S_ECRIT, 0x01, 0x01, 0}, {S_ECRIT, 0x03, 0x00, 0}, {S_ECRIT, 0x05, 0xF0, 0},
  COM(0x10), FIN_COM(0),
  {S_LIT, 0x21, 0, "RESDISA OREG0"},
  COM(0x19), FIN_COM("RESENAB DUREE"),
  {S_ECRIT, 0x01, 0x01, 0}, {S_ECRIT, 0x03, 0x00, 0}, {S_ECRIT, 0x05, 0xF0, 0},
  COM(0x10), FIN_COM(0),
  {S_LIT, 0x21, 0, "RESENAB OREG0"},
  // SSHOFF (03H) : arrête l'esclave ; OREG31 = numéro de commande
  COM(0x03), FIN_COM("SSHOFF DUREE"),
  {S_LIT, 0x5F, 0, "SSHOFF OREG31"},
  // SSHON (02H) puis SSHOFF : l'esclave démarre (programme du BIOS) puis s'arrête
  COM(0x02), FIN_COM("SSHON DUREE"),
  {S_LIT, 0x5F, 0, "SSHON OREG31"},
  COM(0x03), FIN_COM(0),
  {S_LIT, 0x5F, 0, "SSHOFF APRES SSHON OREG31"},
  // SNDON (06H) : relance le 68000 ; état 1 relu ensuite
  COM(0x06), FIN_COM("SNDON DUREE"),
  {S_LIT, 0x5F, 0, "SNDON OREG31"},
  {S_ECRIT, 0x01, 0x01, 0}, {S_ECRIT, 0x03, 0x00, 0}, {S_ECRIT, 0x05, 0xF0, 0},
  COM(0x10), FIN_COM(0),
  {S_LIT, 0x35, 0, "SNDON OREG10 ETAT 1"},
  // fin du banc : CDOFF (09H) puis CDON (08H), une fois le bloc CD essayé
  {S_PAUSE, 0, 0, 0},
  COM(0x09), FIN_COM("CDOFF DUREE"),
  {S_LIT, 0x5F, 0, "CDOFF OREG31"},
  COM(0x08), FIN_COM("CDON DUREE"),
  {S_LIT, 0x5F, 0, "CDON OREG31"},
  {S_ECRIT, 0x01, 0x01, 0}, {S_ECRIT, 0x03, 0x00, 0}, {S_ECRIT, 0x05, 0xF0, 0},
  COM(0x10), FIN_COM(0),
  {S_LIT, 0x37, 0, "CDON OREG11 ETAT 2"},
  // INTBACK : l'état n'est rendu que si l'un des bits 3-0 de IREG0 est à 1 (le manuel ne donne que 00H et
  // 01H). Rayman écrit IREG0 = 40H juste après COMREG : manettes seules (SR bit 7 à 1). IREG0 = 02H : état.
  {S_ECRIT, 0x01, 0x00, 0}, {S_ECRIT, 0x03, 0x08, 0}, {S_ECRIT, 0x05, 0xF0, 0},
  COM(0x10), {S_ECRIT, 0x01, 0x40, 0}, FIN_COM(0),
  {S_LIT, 0x61, 0, "INTBACK IREG0 40H APRES COMREG SR"},
  {S_ATTEND, 0, 200, 0},
  {S_ECRIT, 0x01, 0x02, 0}, {S_ECRIT, 0x03, 0x00, 0}, {S_ECRIT, 0x05, 0xF0, 0},
  COM(0x10), FIN_COM(0),
  {S_LIT, 0x61, 0, "INTBACK IREG0 02H SR"},
  // NMIREQ (18H) : NMI vers le maître (gestionnaire posé par rom/smpc.c)
  COM(0x18), FIN_COM("NMIREQ DUREE"),
  {S_LIT, 0x5F, 0, "NMIREQ OREG31"},
  // CKCHG352 (0EH) puis CKCHG320 (0FH), en tout dernier : l'horloge du système change (le manuel en
  // réserve l'usage au BIOS) ; attendre 300 µs avant la commande suivante (figure 2.6)
  COM(0x0E), FIN_COM("CKCHG352 DUREE"),
  {S_LIT, 0x5F, 0, "CKCHG352 OREG31"},
  {S_ATTEND, 0, 20, 0},
  {S_ECRIT, 0x01, 0x01, 0}, {S_ECRIT, 0x03, 0x00, 0}, {S_ECRIT, 0x05, 0xF0, 0},
  COM(0x10), FIN_COM(0),
  {S_LIT, 0x35, 0, "CKCHG352 OREG10 DOTSEL"},
  COM(0x0F), FIN_COM("CKCHG320 DUREE"),
  {S_LIT, 0x5F, 0, "CKCHG320 OREG31"},
  {S_ATTEND, 0, 20, 0},
  {S_ECRIT, 0x01, 0x01, 0}, {S_ECRIT, 0x03, 0x00, 0}, {S_ECRIT, 0x05, 0xF0, 0},
  COM(0x10), FIN_COM(0),
  {S_LIT, 0x35, 0, "CKCHG320 OREG10 DOTSEL"},
  {S_FIN, 0, 0, 0},
};

#endif
