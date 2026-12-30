// Bloc CD (ST-038-R1, interface CD) vu du SH-2 : commandes et réponses. Attendus du manuel, valeurs
// précises de Mednafen (cdb.cpp) quand le manuel ne les donne pas ; le bloc CD de MiSTer est un SH-1 qui
// exécute son propre programme, pas encore simulé ici. Le disque de test est porté à 4096 secteurs
// (construire.sh) et suivi d'une piste 2 de 8 secteurs en mode 2 : fin de disque au FAD 150 + 4104.
#include "banc.h"

#define FRC_H REG8(0xFFFFFE12)
#define FRC_L REG8(0xFFFFFE13)
#define TCR_  REG8(0xFFFFFE16)
static u16 frc(void) { u16 h = FRC_H; return (u16)((h << 8) | FRC_L); }

#define HIRQ   REG16(0x25890008)
#define HIRQM  REG16(0x2589000C)
#define CR1    REG16(0x25890018)
#define CR2    REG16(0x2589001C)
#define CR3    REG16(0x25890020)
#define CR4    REG16(0x25890024)
#define DONNEE REG32(0x25818000)   // registre de données en 32 bits
#define DONNEE16 REG16(0x25890000)  // le même en 16 bits
#define CMOK   0x0001
#define DRDY   0x0002
#define PISTE2 (150u + 4096u)          // piste 2 : 8 secteurs en mode 2 (construire.sh)
#define PISTE3 (PISTE2 + 8u)           // piste 3 : 150 secteurs audio (construire.sh)
#define FIN_DISQUE (PISTE3 + 150u)

#define ESEL   0x0040
#define EHST   0x0080
static u16 r[4];

// Envoie une commande et attend CMOK, sans rien d'autre ; rend 0 si le bloc CD ne répond pas
static int envoie(u16 c1, u16 c2, u16 c3, u16 c4) {
  u32 i;
  HIRQ = (u16)~(CMOK | DRDY | ESEL);
  CR1 = c1; CR2 = c2; CR3 = c3; CR4 = c4;
  for (i = 0; i < 4000000; i++) if (HIRQ & CMOK) break;
  r[0] = CR1; r[1] = CR2; r[2] = CR3; r[3] = CR4;
  return i < 4000000;
}

// Réglages du tampon de secteurs (30H, 40H-48H, 52H, 55H) : le firmware les passe à une tâche (4, ou 5
// pour 30H) qui les exécute après la réponse et lève ESEL ; une demande pas encore prise fait répondre
// WAIT à la suivante, qui n'est pas exécutée (RE sector-buffer.md, « Settings » et « Task 4 » ; relevés
// de la carte MPEG sur console, docs/modernisation/MPEG_LOGICIELS.md). Comme la bibliothèque Sega (GFS),
// on renvoie sur WAIT et on attend ESEL.
static int est_reglage(u16 c1) {
  const u16 c = c1 >> 8;
  return c == 0x30 || c == 0x40 || c == 0x42 || c == 0x44 || c == 0x46 || c == 0x48 || c == 0x52 || c == 0x55;
}

// Envoie une commande et attend CMOK (et ESEL pour un réglage accepté) ; rend 0 si le bloc CD ne répond pas
static int commande(u16 c1, u16 c2, u16 c3, u16 c4) {
  u32 i, essais;
  for (essais = 0; essais < 1000; essais++) {
    if (!envoie(c1, c2, c3, c4)) return 0;
    if (!est_reglage(c1) || (r[0] >> 8) == 0xFF) return 1;
    if (!((r[0] >> 8) & 0x80)) break;
  }
  for (i = 0; i < 4000000; i++) if (HIRQ & ESEL) break;
  return i < 4000000;
}

// Lit un secteur de 2048 octets au FAD donné dans la partition 0 (filtre 0 sans condition) ; rend 0 en
// cas d'échec. Commandes : Reset Selector (48H), Set CD Device Connection (30H), Set Filter Connection
// (46H), Play (10H, FAD et nombre de secteurs), Get Sector Number (51H), Get Then Delete Sector Data (63H),
// End Data Transfer (06H). Formats des arguments : ceux de Mednafen (cdb.cpp).
static u16 secteur[1024];
static int lit_secteur(u32 fad) {
  u32 i;
  commande(0x48FC, 0, 0, 0);
  commande(0x3000, 0, 0x0000, 0);
  commande(0x4603, 0x00FF, 0x0000, 0);
  commande((u16)(0x1080 | ((fad >> 16) & 0x7F)), (u16)fad, 0x0080, 0x0001);
  for (i = 0; i < 2000; i++) {
    commande(0x5100, 0, 0x0000, 0);
    if (r[3] >= 1) break;
    attente_vblank();
  }
  if (i >= 2000) return 0;
  commande(0x6300, 0, 0x0000, 1);
  for (i = 0; i < 4000000; i++) if (HIRQ & DRDY) break;
  if (i >= 4000000) return 0;
  for (i = 0; i < 1024; i++) secteur[i] = DONNEE16;
  commande(0x0600, 0, 0, 0);
  return 1;
}

// Temps de recherche : Seek (11H) vers un FAD, mesuré jusqu'à ce que Get Status rende l'état PAUSE (01H).
// Attendu : modèle de Mednafen (cdb.cpp, DRIVEPHASE_SEEK_START2/3, SEEK), en unités de 44 100 x 256 par
// seconde : 255 500 de démarrage, 12 secteurs (12 x 75 264), |delta| x 26 (vers l'avant) ou x 28 (vers
// l'arrière), un secteur de plus si le saut est vers l'arrière ou de 150 secteurs et plus, puis un secteur
// pour relire le sous-code. Spécification de Sega : temps d'accès moyen sur un tiers de course de 500 ms
// au plus pour le lecteur double vitesse (manuel matériel de la Saturn) : bornée ici à 500 ms.
// sondage à chaque image (le FRT, qui fait le tour en peu de temps, ne mesure pas bien à travers les
// commandes qui attendent CMOK) : durée en images entières, convertie en µs (16 683 µs par image NTSC)
static u32 attend_pause_us(void) {
  u32 n;
  for (n = 1; n < 120; n++) {
    attente_vblank();
    commande(0x0000, 0, 0, 0);
    if (((r[0] >> 8) & 0x0F) == 0x01) break;
  }
  return n * ((REG16(0x25F80004) & 1) ? 20000u : 16683u);
}
static u32 recherche_us(u32 fad) {
  commande((u16)(0x1180 | ((fad >> 16) & 0x7F)), (u16)fad, 0, 0);
  return attend_pause_us();
}
static u32 mednafen_us(int delta) {
  unsigned long long u = 255500ull + 12ull * 75264ull + (unsigned long long)(delta < 0 ? -delta : delta) * (delta < 0 ? 28u : 26u)
                         + ((delta < 0 || delta >= 150) ? 75264ull : 0) + 75264ull;
  return (u32)(u * 1000000ull / 11289600ull);
}

// Commandes restantes (ST-038), formats de réponse de Mednafen (cdb.cpp)
static void autres_commandes(void) {
  u32 i, k, egaux;
  // piste audio (03) vers le SCSP : pendant la lecture, l'entrée externe EXTS0/EXTS1 du SCSP (100EE0H, relue
  // par le SH-2 comme dans Mednafen) porte les échantillons du disque, gauche 1234H, droite 5678H
  bm_ref("CD AUDIO EXTS");
  commande((u16)(0x1080 | (PISTE3 >> 16)), (u16)PISTE3, 0x0080, 0x0096);
  for (i = 0; i < 20; i++) attente_vblank();
  { u32 g = REG16(0x25B00EE0), d = REG16(0x25B00EE2);
    bm_verifie("CD AUDIO : EXTS GAUCHE", 0x1234, g);
    bm_verifie("CD AUDIO : EXTS DROITE", 0x5678, d); }
  commande(0x0000, 0, 0, 0);
  bm_verifie("CD AUDIO : ETAT LECTURE", 0x03, (r[0] >> 8) & 0x0F);
  commande(0x11FF, 0xFFFF, 0xFFFF, 0xFFFF);
  // Get Subcode Q/RW (20H) : 5 mots pour Q, 12 pour RW, transfert ouvert ; Q commence par CTRL/ADR et le
  // numéro de piste (la tête est restée sur la piste audio 3 après sa lecture : 01H, 03H)
  bm_ref("CD ST-038 20");
  commande(0x2000, 0, 0, 0);
  bm_verifie("CD SOUS-CODE Q : MOTS", 5, r[1]);
  for (i = 0; i < 4000000; i++) if (HIRQ & DRDY) break;
  { u16 q0 = DONNEE16; for (k = 1; k < 5; k++) (void)DONNEE16; bm_verifie("CD SOUS-CODE Q : CTRL ET PISTE", 0x0103, q0); }
  commande(0x0600, 0, 0, 0);
  commande(0x2001, 0, 0, 0);
  bm_verifie("CD SOUS-CODE RW : MOTS", 12, r[1]);
  for (i = 0; i < 4000000; i++) if (HIRQ & DRDY) break;
  for (k = 0; k < 12; k++) (void)DONNEE16;
  commande(0x0600, 0, 0, 0);
  // Put Sector Data (64H) : un secteur de 2048 octets écrit par le port de données dans la partition 5,
  // relu à l'identique par Get Then Delete Sector Data
  bm_ref("CD ST-038 64");
  commande(0x48FC, 0, 0, 0);
  commande(0x6400, 0, 0x0500, 1);
  for (i = 0; i < 4000000; i++) if (HIRQ & DRDY) break;
  for (k = 0; k < 1024; k++) DONNEE16 = (u16)(0xA500 + k * 7);
  commande(0x0600, 0, 0, 0);
  commande(0x5100, 0, 0x0500, 0);
  bm_verifie("CD ECRITURE : 1 SECTEUR", 1, r[3]);
  commande(0x6300, 0, 0x0500, 1);
  for (i = 0; i < 4000000; i++) if (HIRQ & DRDY) break;
  for (egaux = 0, k = 0; k < 1024; k++) egaux += DONNEE16 == (u16)(0xA500 + k * 7);
  commande(0x0600, 0, 0, 0);
  bm_verifie("CD ECRITURE : RELU", 1024, egaux);
  // Read Directory (71H) vers le filtre 17H, puis Get File System Scope : les mêmes 4 fichiers
  bm_ref("CD ST-038 71");
  HIRQ = (u16)~0x0200;
  commande(0x7100, 0, 0x1700, 0x0002);
  for (i = 0; i < 2000; i++) { if (HIRQ & 0x0200) break; attente_vblank(); }
  bm_verifie("CD LIRE REPERTOIRE : FIN", 0x0200, HIRQ & 0x0200);
  commande(0x7200, 0, 0, 0);
  bm_verifie("CD LIRE REPERTOIRE : FICHIERS", 4, r[1]);
  // Scan (12H) vers l'avant : état SCAN (05H), puis pause par Seek vers FFFFFFH
  bm_ref("CD ST-038 12");
  commande(0x1200, 0, 0, 0);
  for (k = 0, i = 0; i < 60; i++) { attente_vblank(); commande(0x0000, 0, 0, 0); if (((r[0] >> 8) & 0x0F) == 0x05) { k = 1; break; } }
  bm_verifie("CD BALAYAGE : ETAT SCAN", 1, k);
  commande(0x11FF, 0xFFFF, 0xFFFF, 0xFFFF);
  // Is Device Authenticated (E1H) : type du disque d'après le BIOS, relevé (disque gravé)
  bm_ref("CD ST-038 E1");
  commande(0xE100, 0, 0, 0);
  bm_releve("CD AUTHENTIFICATION : TYPE", r[1]);
  // Initialize CD System (04H) avec remise à zéro logicielle : tampons libérés, filtres remis
  bm_ref("CD ST-038 04");
  commande(0x6400, 0, 0x0600, 1);                            // un secteur occupé avant
  for (i = 0; i < 4000000; i++) if (HIRQ & DRDY) break;
  for (k = 0; k < 1024; k++) DONNEE16 = 0;
  commande(0x0600, 0, 0, 0);
  commande(0x0401, 0, 0, 0);
  for (i = 0; i < 30; i++) attente_vblank();
  commande(0x5000, 0, 0, 0);
  bm_verifie("CD REMISE A ZERO : TAMPONS LIBRES", 200, r[1]);
  // Get Then Delete / Get Sector Data sur une partition vide ou avec un nombre nul : WAIT (bit 7 de
  // l'état, commande reçue mais pas exécutée : ST-038 4.1 ; Mednafen, cdb.cpp), pas REJECT ni transfert
  bm_ref("CD ST-038 63");
  commande(0x6300, 0, 0x0000, 0x0001);
  bm_verifie("CD 63H VIDE : WAIT", 0x80, (u32)(r[0] >> 8) & 0xF0);
  commande(0x6300, 0, 0x0000, 0x0000);
  bm_verifie("CD 63H NOMBRE NUL : WAIT", 0x80, (u32)(r[0] >> 8) & 0xF0);
  commande(0x6100, 0, 0x0000, 0xFFFF);
  bm_verifie("CD 61H VIDE : WAIT", 0x80, (u32)(r[0] >> 8) & 0xF0);
  // Drapeaux de 61H, 62H et 63H (micrologiciel du bloc CD, RE data-transfer.md, « Task 12 » et « Transfer
  // start » ; Mednafen, cdb.cpp) : la réponse (CMOK) vient d'abord, puis la tâche 12 lève DRDY seul quand
  // les données sont prêtes (61H, 63H) ; EHST vient après 06H, ou quand 62H a rendu les secteurs. Mimas
  // levait DRDY et EHST avec CMOK, ce qui cachait un défaut du portage de Crash
  // (docs/modernisation/CRASH_LECTEUR_CD.md).
  {
    static const char *const noms[2][4] = {
      {"CD 61H : NI DRDY NI EHST AVEC CMOK", "CD 61H : DRDY SANS EHST", "CD 61H : EHST APRES 06H", "CD 61H : SECTEUR ENTIER"},
      {"CD 63H : NI DRDY NI EHST AVEC CMOK", "CD 63H : DRDY SANS EHST", "CD 63H : EHST APRES 06H", "CD 63H : SECTEUR ENTIER"},
    };
    u32 n, avec, pret, fin;
    for (n = 0; n < 2; n++) {                                  // deux secteurs écrits dans la partition 5
      commande(0x6400, 0, 0x0500, 1);
      for (i = 0; i < 4000000; i++) if (HIRQ & DRDY) break;
      for (k = 0; k < 1024; k++) DONNEE16 = (u16)(0x5A00 + n * 0x1000 + k * 7);
      HIRQ = (u16)~EHST;
      commande(0x0600, 0, 0, 0);
      for (i = 0; i < 4000000; i++) if (HIRQ & EHST) break;
    }
    bm_ref("CD RE DATA-TRANSFER TASK 12");
    for (n = 0; n < 2; n++) {
      HIRQ = (u16)~EHST;
      envoie(n ? 0x6300 : 0x6100, 0, 0x0500, 1);
      avec = HIRQ & (DRDY | EHST);
      for (i = 0; i < 4000000; i++) if (HIRQ & (DRDY | EHST)) break;
      pret = HIRQ & (DRDY | EHST);
      for (egaux = 0, k = 0; k < 1024; k++) egaux += DONNEE16 == (u16)(0x5A00 + k * 7);
      fin = HIRQ & EHST;                                       // tout lu, transfert encore ouvert
      envoie(0x0600, 0, 0, 0);
      for (i = 0; i < 4000000; i++) if (HIRQ & EHST) break;
      bm_verifie(noms[n][0], 0, avec);
      bm_verifie(noms[n][1], DRDY, pret);
      bm_verifie(noms[n][2], EHST, fin ? 0 : HIRQ & EHST);
      bm_verifie(noms[n][3], 1024, egaux);
    }
    HIRQ = (u16)~EHST;
    envoie(0x6200, 0, 0x0500, 1);                              // le second secteur
    avec = HIRQ & (DRDY | EHST);
    for (i = 0; i < 4000000; i++) if (HIRQ & EHST) break;
    bm_verifie("CD 62H : EHST APRES CMOK", 0, avec);
    bm_verifie("CD 62H : EHST SANS DRDY", EHST, HIRQ & (DRDY | EHST));
    commande(0x5100, 0, 0x0500, 0);
    bm_verifie("CD 62H : PARTITION VIDE", 0, r[3]);
    // À relever sur la console (PROVISOIRE dans Mimas) : durées en pas du FRT (8 périodes du SH-2), et mots
    // justes quand le port de données est lu dès la réponse, sans attendre DRDY
    {
      u16 t0, t1;
      for (n = 0; n < 3; n++) {
        commande(0x6400, 0, 0x0500, 1);
        for (i = 0; i < 4000000; i++) if (HIRQ & DRDY) break;
        for (k = 0; k < 1024; k++) DONNEE16 = (u16)(0x5A00 + n * 0x1000 + k * 7);
        HIRQ = (u16)~EHST;
        commande(0x0600, 0, 0, 0);
        for (i = 0; i < 4000000; i++) if (HIRQ & EHST) break;
      }
      TCR_ = 0;
      HIRQ = (u16)~EHST;
      envoie(0x6300, 0, 0x0500, 1);
      t0 = frc(); for (i = 0; i < 4000000; i++) if (HIRQ & DRDY) break; t1 = frc();
      bm_releve("CD 63H : CMOK A DRDY", (u16)(t1 - t0));
      for (k = 0; k < 1024; k++) (void)DONNEE16;
      HIRQ = (u16)~EHST;
      envoie(0x0600, 0, 0, 0);
      t0 = frc(); for (i = 0; i < 4000000; i++) if (HIRQ & EHST) break; t1 = frc();
      bm_releve("CD 06H : CMOK A EHST", (u16)(t1 - t0));
      HIRQ = (u16)~EHST;
      envoie(0x6300, 0, 0x0500, 1);
      for (egaux = 0, k = 0; k < 1024; k++) egaux += DONNEE16 == (u16)(0x6A00 + k * 7);
      envoie(0x0600, 0, 0, 0);
      for (i = 0; i < 4000000; i++) if (HIRQ & EHST) break;
      bm_releve("CD 63H LU SANS DRDY : JUSTES", egaux);
      HIRQ = (u16)~EHST;
      envoie(0x6200, 0, 0x0500, 1);
      t0 = frc(); for (i = 0; i < 4000000; i++) if (HIRQ & EHST) break; t1 = frc();
      bm_releve("CD 62H : CMOK A EHST", (u16)(t1 - t0));
    }
    HIRQ = (u16)~EHST;
    envoie(0x6300, 0, 0x1800, 1);                              // partition 24 : rejet, aucun travail
    attente_vblank();
    bm_verifie("CD 63H REJET : NI DRDY NI EHST", 0, HIRQ & (DRDY | EHST));
  }
  bm_ref("CD ST-038");
}

void tests_cd(void) {
  u32 i, k, toc[102];
  bm_section("BLOC CD");
  bm_ref("CD ST-038");
  // Get Hardware Info (01H) : drapeaux matériels et versions (valeurs de Mednafen, après INIT)
  bm_verifie("CD INFO MATERIEL REPOND", 1, (u32)commande(0x0100, 0, 0, 0));
  bm_verifie("CD INFO MATERIEL CR2", 0x0002, r[1]);
  bm_verifie("CD INFO MATERIEL CR3", 0x0000, r[2]);
  bm_verifie("CD INFO MATERIEL CR4", 0x0600, r[3]);
  // Get Session Info (03H) : session 0 = nombre de sessions et FAD de fin du disque
  commande(0x0300, 0, 0, 0);
  bm_verifie("CD SESSION 0 CR3", 0x0100 | (FIN_DISQUE >> 16), r[2]);
  bm_verifie("CD SESSION 0 CR4", FIN_DISQUE & 0xFFFF, r[3]);
  commande(0x0300, 0, 0, 0);       // session 1 : commence au FAD 0
  commande(0x0301, 0, 0, 0);
  bm_verifie("CD SESSION 1 CR3", 0x0100, r[2]);
  bm_verifie("CD SESSION 1 CR4", 0, r[3]);
  // Get TOC (02H) : 0CCH mots lus en 16 bits, puis End Data Transfer (06H) qui rend le nombre de mots
  commande(0x0200, 0, 0, 0);
  bm_verifie("CD TOC TAILLE", 0x00CC, r[1]);
  for (i = 0; i < 4000000; i++) if (HIRQ & DRDY) break;
  for (i = 0; i < 102; i++) { u32 h = DONNEE16; toc[i] = (h << 16) | DONNEE16; }
  commande(0x0600, 0, 0, 0);
  bm_verifie("CD TOC PISTE 1", 0x41000096, toc[0]);
  bm_verifie("CD TOC PISTE 2", 0x41000000 | PISTE2, toc[1]);
  bm_verifie("CD TOC PISTE 3 AUDIO", 0x01000000 | PISTE3, toc[2]);
  bm_verifie("CD TOC PISTE 4 ABSENTE", 0xFFFFFFFF, toc[3]);
  bm_verifie("CD TOC PISTE 99 ABSENTE", 0xFFFFFFFF, toc[98]);
  bm_verifie("CD TOC A0 PREMIERE PISTE", 0x41010000, toc[99]);
  bm_verifie("CD TOC A1 DERNIERE PISTE", 0x01030000, toc[100]);
  bm_verifie("CD TOC A2 FIN DU DISQUE", 0x01000000 | FIN_DISQUE, toc[101]);   // contrôle de la dernière piste (audio)
  bm_verifie("CD FIN TRANSFERT MOTS", 0x00CC, ((u32)(r[0] & 0xFF) << 16) | r[1]);
  // la même table lue en 32 bits (25818000H) : Mednafen sert la même file d'attente
  commande(0x0200, 0, 0, 0);
  for (i = 0; i < 4000000; i++) if (HIRQ & DRDY) break;
  for (i = 0; i < 102; i++) toc[i] = DONNEE;
  commande(0x0600, 0, 0, 0);
  bm_verifie("CD TOC EN 32 BITS PISTE 1", 0x41000096, toc[0]);
  bm_verifie("CD TOC EN 32 BITS FIN", 0x01000000 | FIN_DISQUE, toc[101]);
  // lecture de secteurs : zone système (FAD 150, « SEGA SEGASATURN ») et descripteur de volume ISO 9660
  // (FAD 166 : type 1, « CD001 », nom du volume BANC_MATERIEL)
  {
    static const char sys[] = "SEGA SEGASATURN ", iso[] = "\001CD001\001", vol[] = "BANC_MATERIEL";
    int ok;
    const u8 *o = (const u8 *)secteur;
    ok = lit_secteur(150);
    bm_verifie("CD LECTURE FAD 150", 1, (u32)ok);
    for (i = 0; i < 16 && o[i] == (u8)sys[i]; i++) {}
    bm_verifie("CD FAD 150 SEGA SEGASATURN", 16, ok ? i : 0);
    ok = lit_secteur(166);
    bm_verifie("CD LECTURE FAD 166", 1, (u32)ok);
    for (i = 0; i < 7 && o[i] == (u8)iso[i]; i++) {}
    bm_verifie("CD FAD 166 CD001", 7, ok ? i : 0);
    for (i = 0; i < 13 && o[40 + i] == (u8)vol[i]; i++) {}
    bm_verifie("CD FAD 166 NOM DU VOLUME", 13, ok ? i : 0);
  }
  // tampons (Get Buffer Size, 50H) après Reset Selector : 200 blocs libres sur 200, 24 filtres
  commande(0x48FC, 0, 0, 0);
  commande(0x5000, 0, 0, 0);
  bm_verifie("CD TAMPONS LIBRES", 200, r[1]);
  bm_verifie("CD TAMPONS FILTRES", 0x1800, r[2]);
  bm_verifie("CD TAMPONS TOTAL", 200, r[3]);
  // filtre 5 : chaque réglage relu à l'identique (formats de Mednafen)
  commande(0x4012, 0x3456, 0x0500 | 0x00, 0x0078);            // Set Filter Range : FAD 123456H, 78H secteurs
  commande(0x4100, 0, 0x0500, 0);                             // Get Filter Range
  bm_verifie("CD FILTRE PLAGE FAD", 0x123456, ((u32)(r[0] & 0xFF) << 16) | r[1]);
  bm_verifie("CD FILTRE PLAGE CR3", 0x0500, r[2]);
  bm_verifie("CD FILTRE PLAGE NOMBRE", 0x0078, r[3]);
  commande(0x4203, 0x7F0F, 0x0502, 0x4408);                   // Set Filter Subheader Conditions
  commande(0x4300, 0, 0x0500, 0);
  bm_verifie("CD SOUS-EN-TETE CANAL", 3, r[0] & 0xFF);
  bm_verifie("CD SOUS-EN-TETE MASQUES", 0x7F0F, r[1]);
  bm_verifie("CD SOUS-EN-TETE FICHIER", 0x0502, r[2]);
  bm_verifie("CD SOUS-EN-TETE VALEURS", 0x4408, r[3]);
  commande(0x4412, 0, 0x0500, 0);                             // Set Filter Mode 12H
  commande(0x4500, 0, 0x0500, 0);
  bm_verifie("CD FILTRE MODE", 0x12, r[0] & 0xFF);
  commande(0x4603, 0x0407, 0x0500, 0);                        // Set Filter Connection : vrai 4, faux 7
  commande(0x4700, 0, 0x0500, 0);
  bm_verifie("CD FILTRE CONNEXIONS", 0x0407, r[1]);
  commande(0x48FC, 0, 0, 0);
  // Réglages exécutés par les tâches du firmware (RE sector-buffer.md, « Task 4 ») : réponse tout de
  // suite, réglage plus tard (ESEL) ; une demande que la tâche n'a pas prise fait répondre WAIT à la
  // suivante. Relevés sur console avec la carte MPEG (19 décembre 2026) : 43H/45H relus à l'ancienne
  // valeur, et un 48H dont le bit 5 passe après 30H débranche le lecteur (31H = FFH). PROVISOIRE : délais
  // des tâches non mesurés ; vérifié ici seulement l'ordre des événements.
  bm_ref("CD RE SECTOR-BUFFER TASK 4");
  {
    // les trois commandes coup sur coup, les vérifications après (l'affichage d'un verdict prend du temps)
    u32 esel, plage, etat42;
    envoie(0x4012, 0x3456, 0x0600, 0x0078);                   // 40H sans attendre ESEL
    esel = HIRQ & ESEL;
    envoie(0x4100, 0, 0x0600, 0);                             // 41H aussitôt : ancienne plage
    plage = ((u32)(r[0] & 0xFF) << 16) | r[1];
    envoie(0x4203, 0x7F0F, 0x0602, 0x4408);                   // 42H pendant que 40H attend la tâche
    etat42 = (u32)(r[0] >> 8) & 0x80;
    for (i = 0; i < 4000000; i++) if (HIRQ & ESEL) break;
    bm_verifie("CD REGLAGE : REPONSE AVANT ESEL", 0, esel);
    bm_verifie("CD REGLAGE : RELU AVANT LA TACHE", 0, plage);
    bm_verifie("CD REGLAGE : SUIVANT EN WAIT", 0x80, etat42);
  }
  envoie(0x4100, 0, 0x0600, 0);
  bm_verifie("CD REGLAGE : FAIT APRES ESEL", 0x123456, ((u32)(r[0] & 0xFF) << 16) | r[1]);
  envoie(0x4300, 0, 0x0600, 0);
  bm_verifie("CD REGLAGE : WAIT NON EXECUTE", 0, r[1]);
  commande(0x48FC, 0, 0, 0);
  envoie(0x4820, 0, 0, 0);                                    // 48H bit 5 (sources des filtres), puis 30H aussitôt
  envoie(0x3000, 0, 0x0000, 0);
  for (i = 0; i < 4000000; i++) if (HIRQ & ESEL) break;
  for (k = 0; k < 2; k++) attente_vblank();
  commande(0x3100, 0, 0, 0);
  bm_verifie("CD 48H APRES 30H : LECTEUR DEBRANCHE", 0xFF, (u32)(r[2] >> 8));
  commande(0x48FC, 0, 0, 0);
  bm_ref("CD ST-038");
  // système de fichiers : Change Directory (70H) vers la racine, Get File Information (73H) du fichier 2,
  // le premier après « . » et « .. » : 0BANC.BIN (ordre ISO 9660), Read File (74H) de ce fichier
  {
    extern char bss_debut[] __asm__("__bss_debut");   // fin du fichier chargé (rom/lien.ld)
    u32 info[3], taille = (u32)bss_debut - 0x06004000u, egaux;
    const u16 *prog = (const u16 *)0x06004000;
    HIRQ = (u16)~0x0200;
    commande(0x7000, 0, 0x00FF, 0xFFFF);
    for (i = 0; i < 2000; i++) { if (HIRQ & 0x0200) break; attente_vblank(); }
    bm_verifie("CD REPERTOIRE RACINE", 0x0200, HIRQ & 0x0200);
    // Get File System Scope (72H) : quatre fichiers (0BANC.BIN, ABS.TXT, BIB.TXT, CPY.TXT), tous lus (bit
    // « fin » à 1), le premier au rang 2 (Mednafen, cdb.cpp, COMMAND_GET_FSSCOPE)
    commande(0x7200, 0, 0, 0);
    bm_ref("CD ST-038 72");
    bm_verifie("CD PORTEE : FICHIERS", 4, r[1]);
    bm_verifie("CD PORTEE : FIN ET PREMIER", 0x0100, r[2]);
    bm_verifie("CD PORTEE : RANG DU PREMIER", 2, r[3]);
    bm_ref("CD ST-038");
    commande(0x7300, 0, 0x0000, 0x0002);
    bm_verifie("CD INFO FICHIER MOTS", 6, r[1]);
    for (i = 0; i < 4000000; i++) if (HIRQ & DRDY) break;
    for (i = 0; i < 3; i++) { u32 h = DONNEE16; info[i] = (h << 16) | DONNEE16; }
    commande(0x0600, 0, 0, 0);
    bm_verifie("CD INFO FICHIER TAILLE", taille, info[1]);
    bm_verifie("CD INFO FICHIER ATTRIBUT", 0, info[2] & 0xFF);
    // le premier secteur du fichier, lu par Play à son FAD, est le début du programme en mémoire
    egaux = 0;
    if (lit_secteur(info[0])) for (i = 0; i < 1024; i++) egaux += secteur[i] == prog[i];
    bm_verifie("CD FICHIER PAR SON FAD", 1024, egaux);
    // Read File : le fichier passe par le filtre 0 dans la partition 0
    commande(0x48FC, 0, 0, 0);
    commande(0x4603, 0x00FF, 0x0000, 0);
    HIRQ = (u16)~0x0200;
    commande(0x7400, 0, 0x0000, 0x0002);
    for (i = 0; i < 2000; i++) { commande(0x5100, 0, 0x0000, 0); if (r[3] >= 1) break; attente_vblank(); }
    egaux = 0;
    if (i < 2000) {
      commande(0x6300, 0, 0x0000, 1);
      for (i = 0; i < 4000000; i++) if (HIRQ & DRDY) break;
      for (i = 0; i < 1024; i++) egaux += DONNEE16 == prog[i];
      commande(0x0600, 0, 0, 0);
    }
    bm_verifie("CD LECTURE DE FICHIER", 1024, egaux);
    commande(0x7500, 0, 0, 0);                                  // Abort File
    commande(0x48FC, 0, 0, 0);
  }
  // filtrage sur les sous-en-têtes (piste 2, mode 2) : filtre 0 « fichier = 1 », vrai vers la partition 0,
  // faux vers la partition 1 (sémantique de Mednafen, TestFilterCond) ; puis copie (65H) et déplacement
  // (66H) de secteurs de la partition 1 vers le filtre 2 (sans condition, vers la partition 2)
  {
    u32 p0, p1, p2;
    commande(0x48FC, 0, 0, 0);
    commande(0x3000, 0, 0x0000, 0);                            // le CD vers le filtre 0
    commande(0x4200, 0x0000, 0x0001, 0x0000);                  // filtre 0 : fichier 1 (canal, masques à 0)
    commande(0x4401, 0, 0x0000, 0);                            // mode : comparer le fichier
    commande(0x4603, 0x0001, 0x0000, 0);                       // vrai -> partition 0, faux -> partition 1
    commande(0x4601, 0x0200, 0x0200, 0);                       // filtre 2 : vrai -> partition 2
    commande((u16)(0x1080 | (PISTE2 >> 16)), (u16)PISTE2, 0x0080, 0x0008);
    for (i = 0; i < 2000; i++) { commande(0x5100, 0, 0x0000, 0); p0 = r[3]; commande(0x5100, 0, 0x0100, 0); if (p0 + r[3] >= 8) break; attente_vblank(); }
    commande(0x5100, 0, 0x0000, 0); p0 = r[3];
    commande(0x5100, 0, 0x0100, 0); p1 = r[3];
    bm_verifie("CD FILTRE FICHIER 1 : VRAI", 4, p0);
    bm_verifie("CD FILTRE FICHIER 1 : FAUX", 4, p1);
    // premier secteur de la partition 1 : celui de rang 1 (fichier 2)
    commande(0x6100, 0, 0x0100, 1);
    for (i = 0; i < 4000000; i++) if (HIRQ & DRDY) break;
    { u32 h = DONNEE16; p2 = (h << 16) | DONNEE16; for (i = 2; i < 1024; i++) (void)DONNEE16; }
    commande(0x0600, 0, 0, 0);
    bm_verifie("CD PREMIER FAUX = RANG 1", 0x4D320001, p2);
    // partitions 0 (rangs pairs, fichier 1) et 1 (rangs impairs, fichier 2) pleines de 4 secteurs chacune ;
    // formats de réponse de Mednafen (cdb.cpp)
    bm_ref("CD ST-038 54");
    commande(0x5400, 0x0000, 0x0100, 0);                       // Get Sector Info : partition 1, secteur 0
    bm_verifie("CD INFO SECTEUR FAD", PISTE2 + 1, ((u32)(r[0] & 0xFF) << 16) | r[1]);
    bm_verifie("CD INFO SECTEUR FICHIER CANAL", 0x0201, r[2]);
    bm_verifie("CD INFO SECTEUR SOUS-MODE", 0x0800, r[3]);
    bm_ref("CD ST-038 52");
    commande(0x5200, 0x0000, 0x0100, 0x0002);                  // Calculate Actual Size : 2 secteurs
    for (i = 0; i < 1000; i++) { if (HIRQ & 0x0040) break; attente_vblank(); }
    commande(0x5300, 0, 0, 0);                                 // Get Actual Size : 2 x 1024 mots
    bm_verifie("CD TAILLE REELLE 2 SECTEURS", 2048, ((u32)(r[0] & 0xFF) << 16) | r[1]);
    bm_ref("CD ST-038 55");
    commande(0x5500, 0x0000, (u16)(0x0100 | ((PISTE2 + 4) >> 16)), (u16)(PISTE2 + 4));   // Execute FAD Search
    for (i = 0; i < 1000; i++) { if (HIRQ & 0x0040) break; attente_vblank(); }
    commande(0x5600, 0, 0, 0);                                 // Get FAD Search Results
    bm_verifie("CD RECHERCHE FAD : RANG", 1, r[1]);
    bm_verifie("CD RECHERCHE FAD : PARTITION", 0x0100, r[2] & 0xFF00);
    bm_verifie("CD RECHERCHE FAD : FAD", PISTE2 + 3, ((u32)(r[2] & 0xFF) << 16) | r[3]);
    bm_ref("CD ST-038 32");
    commande(0x3200, 0, 0, 0);                                 // Get Last Buffer Destination : rang 7, partition 1
    bm_verifie("CD DERNIERE DESTINATION", 0x0100, r[2] & 0xFF00);
    bm_ref("CD ST-038 31");
    commande(0x3000, 0, 0x0200, 0);                            // connexion du CD vers le filtre 2, relue
    commande(0x3100, 0, 0, 0);
    bm_verifie("CD CONNEXION RELUE", 0x0200, r[2] & 0xFF00);
    commande(0x3000, 0, 0x0000, 0);
    // Set Sector Length (60H) : lecture en 2352 octets, le secteur commence par la synchro 00 FF FF ...
    bm_ref("CD ST-038 60");
    commande(0x6003, 0xFF00, 0, 0);
    commande(0x6100, 0, 0x0000, 1);
    for (i = 0; i < 4000000; i++) if (HIRQ & DRDY) break;
    { u32 h = DONNEE16, b = DONNEE16, k; for (k = 2; k < 1176; k++) (void)DONNEE16; p2 = (h << 16) | b; }
    commande(0x0600, 0, 0, 0);
    bm_verifie("CD SECTEUR 2352 : SYNCHRO", 0x00FFFFFF, p2);
    commande(0x6000, 0xFF00, 0, 0);
    bm_ref("CD ST-038");
    commande(0x6502, 0x0000, 0x0100, 0x0002);                  // copie de 2 secteurs vers le filtre 2
    for (i = 0; i < 100; i++) attente_vblank();
    commande(0x5100, 0, 0x0200, 0); p2 = r[3];
    commande(0x5100, 0, 0x0100, 0); p1 = r[3];
    bm_verifie("CD COPIE : PARTITION 2", 2, p2);
    bm_verifie("CD COPIE : SOURCE GARDEE", 4, p1);
    commande(0x6602, 0x0000, 0x0100, 0x0002);                  // déplacement de 2 secteurs vers le filtre 2
    for (i = 0; i < 100; i++) attente_vblank();
    commande(0x5100, 0, 0x0200, 0); p2 = r[3];
    commande(0x5100, 0, 0x0100, 0); p1 = r[3];
    bm_verifie("CD DEPLACER : PARTITION 2", 4, p2);
    bm_verifie("CD DEPLACER : SOURCE", 2, p1);
    bm_ref("CD ST-038 67");
    commande(0x6700, 0, 0, 0);                                 // Get Copy Error : aucune
    bm_verifie("CD ERREUR DE COPIE", 0, r[0] & 0xFF);
    bm_ref("CD ST-038 62");
    commande(0x6200, 0x0000, 0x0100, 0x0001);                  // Delete Sector Data : 1 secteur de la partition 1
    for (i = 0; i < 1000; i++) { if (HIRQ & 0x0040) break; attente_vblank(); }
    commande(0x5100, 0, 0x0100, 0);
    bm_verifie("CD SUPPRESSION : RESTE", 1, r[3]);
    bm_ref("CD ST-038");
    commande(0x48FC, 0, 0, 0);
  }
  // débit de lecture : en vitesse double (150 secteurs par seconde, manuel), les 8 secteurs de la piste 2
  // arrivent en 53 ms une fois la lecture partie. Sondage à chaque image : de la première image où au moins
  // un secteur est là à celle où les 8 y sont, 2 à 5 images (8 / 150 s = 3,2 images, plus le jeu du sondage)
  {
    u32 k, premier = 0, tous = 0;
    commande(0x48FC, 0, 0, 0);
    commande(0x3000, 0, 0x0000, 0);
    commande(0x4603, 0x00FF, 0x0000, 0);
    commande((u16)(0x1080 | (PISTE2 >> 16)), (u16)PISTE2, 0x0080, 0x0008);
    for (k = 1; k < 600; k++) {
      attente_vblank();
      commande(0x5100, 0, 0x0000, 0);
      if (r[3] >= 1 && !premier) premier = k;
      if (r[3] >= 8) { tous = k; break; }
    }
    bm_verifie("CD DEBIT : 8 SECTEURS", 1, (u32)(tous && tous - premier >= 2 && tous - premier <= 5));
    bm_releve("CD DEBIT : IMAGES", tous - premier);
    commande(0x48FC, 0, 0, 0);
  }
  // sortie « vrai » d'un filtre débranchée (FFH) : chaque secteur qui passe le filtre est jeté, sans
  // erreur. Manuel (ST-038, CSCT : un secteur lu « rangé dans une partition ou effacé ») ; micrologiciel
  // du bloc CD, que MiSTer exécute (sector_route : sans destination le secteur retourne au pool, dernière
  // destination FFH, CSCT écrit quand même) ; Mednafen (cdb.cpp, FilterBuf). Mimas plantait
  // (partition[0xFF]).
  {
    u32 k, p0, p1, libres;
    u16 h;
    bm_ref("CD ST-038 46");
    commande(0x48FC, 0, 0, 0);
    commande(0x3000, 0, 0x0000, 0);                            // le CD vers le filtre 0
    commande(0x4603, 0xFFFF, 0x0000, 0);                       // filtre 0 : vrai et faux débranchés
    commande(0x4700, 0, 0x0000, 0);
    bm_verifie("CD VRAI FFH : CONNEXIONS RELUES", 0xFFFF, r[1]);
    HIRQ = (u16)~(0x0004 | 0x0010);                            // CSCT et PEND effacés
    commande((u16)(0x1080 | (PISTE2 >> 16)), (u16)PISTE2, 0x0080, 0x0008);
    for (k = 0; k < 600; k++) { if (HIRQ & 0x0010) break; attente_vblank(); }
    h = HIRQ;
    bm_verifie("CD VRAI FFH : LECTURE FINIE (PEND)", 0x0010, h & 0x0010);
    bm_verifie("CD VRAI FFH : CSCT LEVE", 0x0004, h & 0x0004);
    commande(0x5100, 0, 0x0000, 0);
    bm_verifie("CD VRAI FFH : PARTITION 0 VIDE", 0, r[3]);
    commande(0x5000, 0, 0, 0);
    bm_verifie("CD VRAI FFH : 200 BLOCS LIBRES", 200, r[1]);
    commande(0x3200, 0, 0, 0);
    bm_verifie("CD VRAI FFH : DERNIERE DESTINATION FF", 0xFF00, r[2] & 0xFF00);
    commande(0x0000, 0, 0, 0);
    bm_verifie("CD VRAI FFH : ETAT PAUSE", 0x01, (r[0] >> 8) & 0x0F);
    // chaînage : filtre 0 « fichier = 1 », vrai débranché, faux vers le filtre 1 (sans condition, vers la
    // partition 1) : les 4 secteurs du fichier 1 sont jetés, les 4 du fichier 2 rangés en partition 1
    commande(0x48FC, 0, 0, 0);
    commande(0x3000, 0, 0x0000, 0);
    commande(0x4200, 0x0000, 0x0001, 0x0000);
    commande(0x4401, 0, 0x0000, 0);
    commande(0x4603, 0xFF01, 0x0000, 0);
    HIRQ = (u16)~0x0010;
    commande((u16)(0x1080 | (PISTE2 >> 16)), (u16)PISTE2, 0x0080, 0x0008);
    for (k = 0; k < 600; k++) { if (HIRQ & 0x0010) break; attente_vblank(); }
    commande(0x5100, 0, 0x0000, 0); p0 = r[3];
    commande(0x5100, 0, 0x0100, 0); p1 = r[3];
    commande(0x5000, 0, 0, 0); libres = r[1];
    bm_verifie("CD VRAI FFH CHAINE : PARTITION 0", 0, p0);
    bm_verifie("CD VRAI FFH CHAINE : FAUX EN PARTITION 1", 4, p1);
    bm_verifie("CD VRAI FFH CHAINE : BLOCS LIBRES", 196, libres);
    // numéros hors des 24 filtres ou partitions : commande rejetée (état FFH, Mednafen)
    commande(0x4601, 0x1800, 0x0000, 0);
    bm_verifie("CD CONNEXION VRAI 18H : REJET", 0xFF, (r[0] >> 8) & 0xFF);
    commande(0x4603, 0x00FF, 0x1800, 0);
    bm_verifie("CD CONNEXION FILTRE 18H : REJET", 0xFF, (r[0] >> 8) & 0xFF);
    commande(0x4700, 0, 0x1800, 0);
    bm_verifie("CD LIRE CONNEXION FILTRE 18H : REJET", 0xFF, (r[0] >> 8) & 0xFF);
    commande(0x4700, 0, 0x0000, 0);
    bm_verifie("CD CONNEXIONS GARDEES APRES REJET", 0xFF01, r[1]);
    // le bloc CD continue normalement
    bm_verifie("CD APRES VRAI FFH : LECTURE FAD 150", 1, (u32)lit_secteur(150));
    bm_ref("CD ST-038");
    commande(0x48FC, 0, 0, 0);
  }
  // temps de recherche, départ du FAD 150
  {
    static const struct { const char *nom; u32 de, vers; } c[] = {
      {"CD RECHERCHE +10", 150, 160}, {"CD RECHERCHE +4096", 150, PISTE2}, {"CD RECHERCHE -4096", PISTE2, 150},
    };
    u32 k, us, att, marge;
    TCR_ = 0;
    for (k = 0; k < 3; k++) {
      recherche_us(c[k].de);
      us = recherche_us(c[k].vers);
      att = mednafen_us((int)c[k].vers - (int)c[k].de);
      marge = 34000;                              // deux images : sondage à l'image près, des deux côtés
      bm_verifie(c[k].nom, att, (us + marge >= att && us <= att + marge) ? att : us);
      bm_verifie(k == 0 ? "CD RECHERCHE +10 SOUS 500 MS" : k == 1 ? "CD RECHERCHE +4096 SOUS 500 MS" : "CD RECHERCHE -4096 SOUS 500 MS", 1, (u32)(us <= 500000));
    }
  }
  // en pause, le rapport périodique (SCDQ, HIRQ bit 10) part toutes les 16,7 ms (manuel ST-038 : « periodic
  // response », Mednafen : PeriodicIdleCounter) : effacé, il ne remonte pas tout de suite mais avant deux
  // images. Mimas le relançait à chaque pas du bloc CD.
  {
    u16 h0;
    HIRQ = (u16)~0x0400;
    h0 = HIRQ & 0x0400;
    bm_verifie("CD PAUSE : SCDQ PAS AUSSITOT", 0, h0);
    attente_vblank(); attente_vblank();
    bm_verifie("CD PAUSE : SCDQ AVANT 2 IMAGES", 0x0400, HIRQ & 0x0400);
    // Seek pause (11H, FFFFFFH) : état BUSY jusqu'au rapport suivant (Mednafen : status BUSY à la commande,
    // PAUSE au rapport périodique) ; Shichuu Suimei Pitagraph attend de voir l'état quitter PAUSE
    bm_provisoire();
    commande(0x11FF, 0xFFFF, 0, 0);
    commande(0x0000, 0, 0, 0);
    bm_verifie("CD SEEK PAUSE : BUSY", 0x00, (r[0] >> 8) & 0x0F);
    attente_vblank(); attente_vblank();
    commande(0x0000, 0, 0, 0);
    bm_verifie("CD SEEK PAUSE : PUIS PAUSE", 0x01, (r[0] >> 8) & 0x0F);
  }
  autres_commandes();
}
