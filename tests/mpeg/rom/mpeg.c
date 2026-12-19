// Démonstration et vérification de la carte MPEG (Video CD) : une vidéo jouée dans un « jeu ».
//
// Le disque porte en piste 2 un flux MPEG-1 système libre (mire et compteur de ffmpeg, son à 440 Hz),
// rangé comme sur un Video CD (secteurs mode 2 forme 2, sous-mode vidéo ou son). Le programme :
// reconnaît et met en route la carte, branche les secteurs vidéo et son du bloc CD sur deux
// partitions, les connecte au décodeur, affiche la vidéo par l'écran externe du VDP2 (EXBG, à la
// place de NBG1) sous un texte sur NBG0, déplace la fenêtre, fait un fondu, puis vérifie ce que la
// carte a rapporté (drapeaux d'interruption, états, taille d'image, compteur d'intervalles).
//
// Attendus : guide Sega « CD communication I/F (MPEG part) » (formats des réponses, drapeaux, états) ;
// ce que le guide ne chiffre pas (délais) est relevé ou marqué PROVISOIRE.
// Résultats dans le bloc du banc matériel (tests/materiel/rom/banc.h), lus par kronos-run --banc.
#include "banc.h"

#define HIRQ   REG16(0x25890008)
#define CR1    REG16(0x25890018)
#define CR2    REG16(0x2589001C)
#define CR3    REG16(0x25890020)
#define CR4    REG16(0x25890024)
#define DONNEE16 REG16(0x25890000)   // port de données du bloc CD en 16 bits
#define CMOK   0x0001
#define DRDY   0x0002
#define EHST   0x0080
#define ESEL   0x0040
#define MPED   0x0800
#define MPCM   0x1000
#define MPST   0x2000
#define PISTE2 (150u + 4096u + 150u)   // piste 1 (4096 secteurs) puis prégap de 2 s (ode.py), comme sur un jeu

// construire.sh : flux et machine PAL (352 x 288, 25 images/s) ; la MK-80310 (firmware SH-1
// version 2, la seule) n'accepte que le balayage PAL à la commande 94H
#ifndef REGION_PAL
#define REGION_PAL 0
#endif

// drapeaux d'interruption MPEG (guide 7.2.3)
#define I_VSRDY  0x000001u
#define I_VORDY  0x000004u
#define I_VOSTRT 0x000008u
#define I_PSTRT  0x000100u
#define I_GSTRT  0x000200u
#define I_SQEND  0x000400u
#define I_VEOR   0x002000u
#define I_AEOR   0x008000u
#define I_SQSTRT 0x000800u
#define I_ASRDY  0x010000u
#define I_AOSTRT 0x080000u

static u16 r[4];
static u32 reessais, esel_manques;   // commandes renvoyées (WAIT), réglages sans ESEL de fin de tâche

// Le bloc CD traite les réglages des filtres (42H/44H/46H), des connexions et les commandes du
// tampon dans des tâches : tant qu'une tâche n'a pas pris sa demande, la suivante est répondue WAIT
// et **n'est pas exécutée** (rétro-ingénierie, host-commands.md « Commands 30, 31 and 32 » et
// « Buffer commands »). On la renvoie donc, une fois par image, en les comptant : sur console, une
// rafale de commandes sans contrôle laissait probablement les réglages des filtres en route.
static int commande(u16 c1, u16 c2, u16 c3, u16 c4) {
  u32 i, essai;
  for (essai = 0; essai < 60; essai++) {
    HIRQ = (u16)~CMOK;
    CR1 = c1; CR2 = c2; CR3 = c3; CR4 = c4;
    for (i = 0; i < 4000000; i++) if (HIRQ & CMOK) break;
    r[0] = CR1; r[1] = CR2; r[2] = CR3; r[3] = CR4;
    // WAIT : bit 7 du statut (80H plus l'état du lecteur), commande non exécutée ; FFH est un rejet
    if (i < 4000000 && ((r[0] >> 8) == 0xFF || !(r[0] & 0x8000))) return 1;
    reessais++;
    attente_vblank();
  }
  return 0;
}

// remise à zéro du bloc CD (04H, CDC_CdInit de la bibliothèque officielle) et attente d'ESEL
static int remise_a_zero(void) {
  u32 i;
  HIRQ = (u16)~(CMOK | ESEL);
  CR1 = 0x0401; CR2 = 0x00FF; CR3 = 0x00FF; CR4 = 0x00FF;
  for (i = 0; i < 4000000; i++) if (HIRQ & CMOK) break;
  if (i == 4000000) return -1;
  for (i = 0; i < 4000000; i++) if (HIRQ & ESEL) break;
  return i == 4000000 ? -2 : 0;
}

// service BIOS de contrôle de la carte (SYS_CHKMPEG, 0x06000274) : le pointeur de la table est
// celui qu'appelle la bibliothèque officielle et l'exemple JoEngine qui fonctionne sur console
static int controle_bios(void) {
  int (*f)(int) = *(int (**)(int))0x06000274;
  return f(0);
}

// Voie du BIOS (mpeg-cards.md « The BIOS and the card », host-commands.md « Group E ») :
//   SYS_GETMPEGROM (0x06000298, routine 0x31F4) émet E2H filtre 0 puis E1H et copie les pages de
//     2048 octets de la ROM à l'adresse demandée ; signature (première page, nombre de pages,
//     destination), rend le nombre d'octets lus ou un code négatif ;
//   le BIOS pose les pages 0 et 1 (l'en-tête) en 0x06002000, les vérifie comme une zone d'amorçage,
//     charge les pages 2 et 3 (le module) en 0x00200000 et appelle le module quand le disque ne
//     démarre pas (même produit SEGAPLAYER, ou zone d'amorçage refusée).
// Le module n'est pas autonome : sa fonction 0 (ROM 0x6014) appelle les routines 0x0602603C,
// 0x06026000... du lecteur CD du BIOS, chargé en 0x06002000 et suivantes quand le lecteur tourne
// (SYS_EXECDMP). Appelé au démarrage d'un jeu, il saute dans une zone vide et plante ; la voie
// complète ne se vérifie donc qu'avec un disque que le BIOS ne démarre pas, c'est-à-dire le Video
// CD lui-même. Le banc se contente de lire les pages et de vérifier l'en-tête.
static u8 pages_rom[8192] __attribute__((aligned(4)));

static int charge_module_carte(int *lus) {
  int (*getrom)(int, int, void *) = *(int (**)(int, int, void *))0x06000298;
  u8 *entete = (u8 *)0x06002000, *module = (u8 *)0x00200000;
  u32 i;
  int n = getrom(0, 4, pages_rom);
  *lus = n;
  if (n != 8192) return -1;
  for (i = 0; i < 4096; i++) entete[i] = pages_rom[i];
  for (i = 0; i < 4096; i++) module[i] = pages_rom[4096 + i];
  return 0;
}

// attend un drapeau de HIRQ, au plus n images ; rend le nombre d'images attendues (n + 1 : jamais venu)
static u32 attend_hirq(u16 bit, u32 n) {
  u32 k;
  for (k = 0; k <= n; k++) {
    if (HIRQ & bit) { HIRQ = (u16)~bit; return k; }
    attente_vblank();
  }
  return n + 1;
}

// réglage du bloc CD (30H, 42H à 48H) : la réponse est mise en cache tout de suite (CMOK), la tâche
// qui l'applique (4 pour les filtres, 5 pour 30H) le signale ensuite par ESEL ; on garde le statut
// de la réponse et on compte les réglages dont ESEL n'est pas venu en 30 images
static u32 reglage(u16 c1, u16 c2, u16 c3, u16 c4) {
  u32 st;
  HIRQ = (u16)~ESEL;
  commande(c1, c2, c3, c4);
  st = r[0] >> 8;
  if (attend_hirq(ESEL, 30) > 30) esel_manques++;
  return st;
}

// fin d'un transfert de données (06H) : la tâche 12 du bloc CD le finit ensuite et lève EHST ; jusque-là
// 61H, 63H et 64H répondent WAIT (RE cdblock data-transfer.md ; console, ECARTS_A_LA_DOC point 11)
static void ferme_transfert(void) {
  u32 i;
  HIRQ = (u16)~EHST;
  commande(0x0600, 0, 0, 0);
  for (i = 0; i < 4000000; i++) if (HIRQ & EHST) break;
}

// Put Sector Data (64H) : un secteur de 2048 octets dans la partition, mot k = base + k × pas
static void depose(u8 part, u16 base, u16 pas) {
  u32 i, k;
  HIRQ = (u16)~DRDY;
  commande(0x6400, 0, (u16)(part << 8), 1);
  for (i = 0; i < 4000000; i++) if (HIRQ & DRDY) break;
  for (k = 0; k < 1024; k++) DONNEE16 = (u16)(base + k * pas);
  ferme_transfert();
}

// Get Then Delete Sector Data (63H) du premier secteur de la partition : mots égaux à base + k × pas
// pour k < n, à 0 ensuite ; rend le nombre de mots conformes (1024 : tout le secteur)
static u32 reprend(u8 part, u16 base, u16 pas, u32 n) {
  u32 i, k, egaux = 0;
  HIRQ = (u16)~DRDY;
  commande(0x6300, 0, (u16)(part << 8), 1);
  for (i = 0; i < 4000000; i++) if (HIRQ & DRDY) break;
  for (k = 0; k < 1024; k++) egaux += DONNEE16 == (k < n ? (u16)(base + k * pas) : 0);
  ferme_transfert();
  return egaux;
}

static u32 secteurs(u8 part) { commande(0x5100, 0, (u16)(part << 8), 0); return r[3]; }

// commande d'un travail de copie (A7H à AAH) puis sa fin (MPED) ; rend 0 si MPED est venu, FFH si la
// commande est rejetée, 1FFH si MPED n'est pas venu
static u32 travail(u16 c1, u16 c2, u16 c3, u16 c4) {
  u32 statut;
  HIRQ = (u16)~MPED;
  commande(c1, c2, c3, c4);
  statut = r[0] >> 8;
  if (statut == 0xFF) return statut;
  return attend_hirq(MPED, 60) > 60 ? 0x1FF : 0;
}

// Copies d'images (A7H, A8H) et tampon de secteurs MPEG (A9H, AAH) : guide 6.2.2 et 6.3, formats des
// registres pris dans les fonctions du SBL (CDC_MpReadImg, CDC_MpWriteImg, CDC_MpReadSct,
// CDC_MpWriteSct), déroulement d'après la rétro-ingénierie de la carte (task-9.md « Jobs »).
// carte arrêtée puis remise en route (efface un travail resté en cours), comme formats.c sur console :
// 93H 0, 93H 1 et MPED, trois VSYNC, balayage, puis le mode (image fixe ou tampon de secteurs) et la
// fenêtre d'image du banc 3
static void relance_carte(u16 mode) {
  commande(0x9300, 0x0000, 0, 0);
  attend_hirq(MPED, 60);
  HIRQ = (u16)~MPED;
  commande(0x9300, 0x0001, 0, 0);
  attend_hirq(MPED, 120);
  attente_vblank(); attente_vblank(); attente_vblank();
  commande(0x94FF, 0xFFFF, REGION_PAL ? 0x0200 : 0x0100, 0);
  commande(mode, 0x8080, 0x8000, 0);
  commande(0xA600, 0x0003, 16, 8);
  commande(0xA601, 0x0003, 64, 32);
}

static void copies(void) {
  u32 st;
  int i;
  bm_section("CARTE MPEG : COPIES");
  bm_ref("CDMP 6.2.2");
  // filtres 13 à 15 sans condition vers les partitions 13 à 15 ; partitions 10 à 15 vidées
  for (i = 10; i < 16; i++) commande(0x4800, 0, (u16)(i << 8), 0);   // Reset Selector : partition i vidée
  for (i = 13; i < 16; i++) { commande(0x4400, 0, (u16)(i << 8), 0); commande(0x4603, (u16)((i << 8) | 0xFF), (u16)(i << 8), 0); }

  // fenêtre d'image du banc 3 : 64 × 32 points en (16, 8) ; Y 2048 octets, Cr et Cb 512
  commande(0xA600, 0x0003, 16, 8);
  commande(0xA601, 0x0003, 64, 32);
  // en mode film : rejet (guide tableau 6.1)
  bm_verifie("A7 EN MODE FILM : REJET", 0xFF, travail(0xA70D, 0x0E0F, 0x0300, 0));
  commande(0x9401, 0x8080, 0x8000, 0);            // image fixe
  commande(0x9000, 0, 0, 0);
  bm_releve("ETAT APRES 94H IMAGE FIXE", r[0] & 0xFF);
  // A8H : Y, Cr et Cb depuis les partitions 10, 11 et 12, mode d'effacement 1 (secteurs retirés).
  // Console (MK-80310, 19 décembre, ECARTS_A_LA_DOC point 8) : A8H ne finit que si chaque partition
  // contient un secteur de plus que nécessaire ; il en retire alors un par plan (mesuré en mode 0 ; le
  // mode 1 n'a pas été mesuré, PROVISOIRE : même chose). Avec le compte exact,
  // il reste en cours sans MPED et fait rejeter les commandes A7H-AAH suivantes.
  depose(10, 0x1100, 3); depose(11, 0x2200, 5); depose(12, 0x3300, 7);
  st = travail(0xA80A, 0x0B0C, 0x0301, 0);
  bm_verifie("A8 SANS MARGE : RESTE EN COURS", 0x1FF, st);
  bm_verifie("A7 APRES A8 EN COURS : REJET", 0xFF, travail(0xA70D, 0x0E0F, 0x0300, 0));
  relance_carte(0x9401);                          // efface le travail resté en cours
  for (i = 10; i < 13; i++) commande(0x4800, 0, (u16)(i << 8), 0);
  depose(10, 0x1100, 3); depose(11, 0x2200, 5); depose(12, 0x3300, 7);
  depose(10, 0, 0); depose(11, 0, 0); depose(12, 0, 0);   // un secteur de marge par plan
  bm_releve("SECTEURS DEPOSES 10 11 12", secteurs(10) + secteurs(11) + secteurs(12));
  st = travail(0xA80A, 0x0B0C, 0x0301, 0);
  bm_verifie("A8 ECRIRE IMAGE : FIN", 0, st);
  bm_verifie("A8 UN SECTEUR RETIRE PAR PLAN", 0x010101, (secteurs(10) << 16) | (secteurs(11) << 8) | secteurs(12));
  for (i = 10; i < 13; i++) commande(0x4800, 0, (u16)(i << 8), 0);
  // A7H : la même fenêtre relue par les filtres 13 (Y), 14 (Cr), 15 (Cb), un secteur par plan
  st = travail(0xA70D, 0x0E0F, 0x0300, 0);
  bm_verifie("A7 LIRE IMAGE : FIN", 0, st);
  bm_verifie("A7 SECTEURS PAR PLAN", 0x010101, (secteurs(13) << 16) | (secteurs(14) << 8) | secteurs(15));
  bm_verifie("A7 PLAN Y RELU", 1024, reprend(13, 0x1100, 3, 1024));
  bm_verifie("A7 PLAN CR RELU, FIN A ZERO", 1024, reprend(14, 0x2200, 5, 256));
  bm_verifie("A7 PLAN CB RELU, FIN A ZERO", 1024, reprend(15, 0x3300, 7, 256));
  // mode 0 : les secteurs restent dans les partitions
  depose(10, 0x4400, 1); depose(11, 0x5500, 1); depose(12, 0x6600, 1);
  depose(10, 0, 0); depose(11, 0, 0); depose(12, 0, 0);
  bm_verifie("A8 MODE 0 : FIN", 0, travail(0xA80A, 0x0B0C, 0x0300, 0));
  // console (formats.c, mesure 3, mode 0) : deux secteurs par plan, un retiré par plan malgré le mode 0
  bm_verifie("A8 MODE 0 : UN SECTEUR RETIRE PAR PLAN", 0x010101, (secteurs(10) << 16) | (secteurs(11) << 8) | secteurs(12));
  for (i = 10; i < 13; i++) commande(0x4800, 0, (u16)(i << 8), 0);

  bm_ref("CDMP 6.3");
  bm_verifie("A9 HORS TAMPON DE SECTEURS : REJET", 0xFF, travail(0xA90D, 0, 0, 1));
  commande(0x9404, 0x8080, 0x8000, 0);            // tampon de secteurs MPEG
  commande(0x9000, 0, 0, 0);
  bm_releve("ETAT APRES 94H TAMPON SECTEURS", r[0] & 0xFF);
  bm_verifie("A7 EN TAMPON DE SECTEURS : REJET", 0xFF, travail(0xA70D, 0x0E0F, 0x0300, 0));
  bm_verifie("A9 AU DELA DE 256 : REJET", 0xFF, travail(0xA90D, 0, 250, 10));
  // AAH : console (ECARTS_A_LA_DOC point 9), n'aboutit qu'avec un secteur ; on copie donc secteur par
  // secteur : la partition 10 (position 0) vers les secteurs MPEG 5 puis 6
  depose(10, 0x7000, 11); depose(10, 0x7800, 13);
  bm_verifie("AA ECRIRE UN SECTEUR : FIN", 0, travail(0xAA0A, 0x0000, 5, 1));
  bm_verifie("AA SECOND SECTEUR : FIN", 0, travail(0xAA0A, 0x0000, 6, 1));
  bm_verifie("AA SECTEURS RETIRES", 0, secteurs(10));
  // A9H : relus un par un par le filtre 13
  bm_verifie("A9 LIRE SECTEUR 5 : FIN", 0, travail(0xA90D, 0, 5, 1));
  bm_verifie("A9 LIRE SECTEUR 6 : FIN", 0, travail(0xA90D, 0, 6, 1));
  bm_verifie("A9 SECTEURS RANGES", 2, secteurs(13));
  bm_verifie("A9 SECTEUR 5 RELU", 1024, reprend(13, 0x7000, 11, 1024));
  bm_verifie("A9 SECTEUR 6 RELU", 1024, reprend(13, 0x7800, 13, 1024));
  // position FFFFH : le dernier secteur de la partition ; trois copies donnent l'ordre inversé
  depose(10, 0x1000, 1); depose(10, 0x2000, 2); depose(10, 0x3000, 3);
  for (i = 0; i < 3; i++) bm_verifie("AA DERNIER : FIN", 0, travail(0xAA0A, 0xFFFF, (u16)(20 + i), 1));
  for (i = 0; i < 3; i++) bm_verifie("A9 UN SECTEUR : FIN", 0, travail(0xA90D, 0, (u16)(20 + i), 1));
  bm_verifie("AA DERNIER : ORDRE INVERSE", 3 * 1024,
             reprend(13, 0x3000, 3, 1024) + reprend(13, 0x2000, 2, 1024) + reprend(13, 0x1000, 1, 1024));
  // AAH de deux secteurs : consomme tout puis reste en cours (console) ; A9H suivant rejeté
  depose(10, 0x4000, 1); depose(10, 0x5000, 1);
  bm_verifie("AA DEUX SECTEURS : RESTE EN COURS", 0x1FF, travail(0xAA0A, 0x0000, 30, 2));
  bm_verifie("A9 APRES AA EN COURS : REJET", 0xFF, travail(0xA90D, 0, 30, 1));

  // porte des commandes de données (RE cdblock data-transfer.md ; console, ECARTS_A_LA_DOC point 11) :
  // 64H envoyé juste après 06H, sans attendre EHST, n'est pas exécuté (WAIT) ; puis accepté après EHST
  bm_ref("CDB 06H");
  {
    u32 j, k;
    for (i = 10; i < 14; i++) commande(0x4800, 0, (u16)(i << 8), 0);
    HIRQ = (u16)~DRDY;
    commande(0x6400, 0, 10 << 8, 42);
    for (j = 0; j < 4000000; j++) if (HIRQ & DRDY) break;
    for (k = 0; k < 42 * 1024; k++) DONNEE16 = (u16)k;
    HIRQ = (u16)~(CMOK | EHST);
    CR1 = 0x0600; CR2 = 0; CR3 = 0; CR4 = 0;
    for (j = 0; j < 4000000; j++) if (HIRQ & CMOK) break;
    HIRQ = (u16)~CMOK;
    CR1 = 0x6400; CR2 = 0; CR3 = 11 << 8; CR4 = 1;
    for (j = 0; j < 4000000; j++) if (HIRQ & CMOK) break;
    bm_verifie("64H JUSTE APRES 06H : WAIT", 1, (CR1 & 0x8000) && (CR1 >> 8) != 0xFF);
    for (j = 0; j < 4000000; j++) if (HIRQ & EHST) break;
    bm_verifie("EHST APRES LA FIN DU TRANSFERT", 1, j < 4000000);
    bm_verifie("SECTEURS LIVRES (42)", 42, secteurs(10));
    HIRQ = (u16)~DRDY;
    commande(0x6400, 0, 11 << 8, 1);
    bm_verifie("64H APRES EHST : ACCEPTE", 1, (r[0] >> 8) != 0xFF && !(r[0] & 0x8000));
    for (j = 0; j < 4000000; j++) if (HIRQ & DRDY) break;
    for (k = 0; k < 1024; k++) DONNEE16 = 0;
    ferme_transfert();
    for (i = 10; i < 14; i++) commande(0x4800, 0, (u16)(i << 8), 0);
  }
  relance_carte(0x9401);                          // efface l'AAH resté en cours
}

// Phase « lecteur officiel » : la configuration relevée dans la ROM du lecteur Video CD
// (docs/modernisation/CARTE_MPEG.md, trace de la ROM) — un seul filtre, sans condition de
// sous-mode (42H à zéro), tous les secteurs dans la partition 0, les deux décodeurs sur cette
// partition. C'est la configuration qui lit les vrais Video CD sur la console ; elle sert de
// témoin : si la vidéo démarre ici mais pas dans la phase détaillée, ce sont les conditions du
// filtre (sous-mode) ou le partage en deux partitions qui sont en cause sur la carte PAL.
static void phase_lecteur(void) {
  u32 images, smax = 0, etat_max = 0, drapeaux = 0, a;

  commande(0x9300, 0x0000, 0, 0);                 // arrêt (remet l'état initial)
  attend_hirq(MPED, 120);
  commande(0x9300, 0x0001, 0, 0);                 // mise en route
  attend_hirq(MPED, 120);
  commande(0x92FF, 0xFFFF, 0, 0);                 // tous les drapeaux démasqués
  commande(0x9100, 0, 0, 0);
  commande(0x9400, 0x0000, REGION_PAL ? 0x0200 : 0x0100, 0);   // film, VSYNC, VDP2, balayage
  commande(0x9604, 0x0001, 0, 0x0001);
  // transfert automatique de la vidéo seulement (CR2 octet haut = 1 : son automatique coupé, il
  // est débranché) : le décodeur attend que le tampon STD soit rempli avant de partir
  commande(0x9500, 0x0100, 0, 0x00FF);
  // son débranché (partition FF), vidéo sur la partition 0 : les filtres envoient tous les
  // secteurs à la partition 0, et deux décodeurs sur une même partition se voleraient les
  // secteurs (l'effacement du mode 04H les retire au premier qui les prend)
  commande(0x9A07, 0x00FF, 0x0027, 0x0000);
  commande(0xA100, 0x0001, 0, 0);                 // fenêtres : image à l'origine
  commande(0xA101, 0x0001, 1, 1);                 // rapport 1
  commande(0xA102, 0x0001, 16, 8);                // plein écran dans la carte
  commande(0xA103, 0x0001, 320, 224);
  commande(0xA200, 0x0000, 0, 0);                 // bord transparent
  commande(0xA000, 0x0100, 0, 0);                 // affichage allumé

  // bloc CD, comme le lecteur : aucun sous-mode, tout vers la partition 0. Le lecteur pose en plus
  // le contrôle du numéro de fichier (44H 4401, fid 0) ; on ne le reprend pas ici : le contrôle
  // compare au numéro du secteur (fichier 1 sur la piste 2), donc fid 0 ferait tout jeter (carte
  // émulée), et le lecteur officiel ne peut pas être strict non plus sur un vrai Video CD.
  reglage(0x4800, 0, 0, 0);
  reglage(0x4400, 0, 0, 0);
  reglage(0x4200, 0, 0, 0);
  reglage(0x4603, 0x00FF, 0, 0);
  reglage(0x3000, 0, 0, 0);
  commande((u16)(0x1080 | ((PISTE2 >> 16) & 0x7F)), (u16)PISTE2,
           (u16)(0x0080 | ((NB_SECTEURS >> 16) & 0x7F)), (u16)NB_SECTEURS);

  for (images = 0; images < 600; images++) {
    attente_vblank();
    a = secteurs(0);
    if (a > smax) smax = a;
    commande(0x9100, 0, 0, 0);
    drapeaux |= ((u32)(r[0] & 0xFF) << 16) | r[1];
    commande(0x9000, 0, 0, 0);
    a = r[0] & 0xFF;
    if ((a & 7) > etat_max) etat_max = a & 7;
  }
  bm_releve("LECTEUR : SECTEURS PART 0 MAX", smax);
  bm_releve("LECTEUR : ETAT MAX", etat_max);
  bm_verifie("LECTEUR : VIDEO DEMARREE", 1, (drapeaux & I_VOSTRT) ? 1 : 0);

  commande(0x9300, 0x0000, 0, 0);                 // la phase détaillée repart de l'état initial
  attend_hirq(MPED, 120);
  remise_a_zero();                                // arrête aussi la lecture du bloc CD
}

void principal(void) {
  u32 drapeaux = 0, drapeaux_cr3 = 0, drapeaux_cr4 = 0, taille_h = 0, taille_v = 0;
  u32 hirq_vu = 0, s0_60 = 0, s1_60 = 0, s0_120 = 0, s1_120 = 0;
  u32 s0_max = 0, s1_max = 0, conn_cd = 0xFF, part_atteinte = 0xFF;
  u32 images, vcnt0 = 0, vcnt1 = 0, im_premiere = 0, im_fin = 0, etat_max = 0;
  u32 nsect = NB_SECTEURS;   // construire.sh : secteurs de la piste 2
  u32 st;
  int i, lus_rom = 0;

  bm_init();
  bm_section("CARTE MPEG");
  bm_ref("CDMP 7.2");
  ecrit(1, 1, 0, "CARTE MPEG : DEMONSTRATION");

  // Mise en route : la bibliothèque officielle (MPG_Init) remet le bloc CD à zéro (04H), lit
  // l'indicateur matériel (01H), puis appelle le service BIOS SYS_CHKMPEG, qui enchaîne lui-même
  // Abort File (75H), E0H sous-code 1 et E1H. L'exemple JoEngine, qui marche sur vraie console,
  // passe aussi par ce pointeur (0x06000274) au lieu de rejouer E0H à la main.
  bm_verifie("BLOC CD REMIS A ZERO (04H)", 0, remise_a_zero());
  // présence : bit 1 de l'indicateur matériel (Get Hardware Info, CR2 octet haut)
  commande(0x0100, 0, 0, 0);
  bm_verifie("CARTE PRESENTE", 0x02, (r[1] >> 8) & 0x02);
  bm_releve("VERSION MPEG AVANT CONTROLE", r[2] & 0xFF);
  bm_verifie("CONTROLE BIOS SYS_CHKMPEG", 0, controle_bios());
  commande(0xE100, 0x0001, 0, 0);
  bm_verifie("E1 ETAT CARTE", 0x0002, r[1] & 0xFF);
  commande(0x0100, 0, 0, 0);
  // version 1 sur les cartes de référence ; la carte PAL de Francois répond 2 (relevé sur console)
  bm_releve("VERSION MPEG APRES CONTROLE", r[2] & 0xFF);
  bm_verifie("VERSION MPEG CONNUE (1 OU 2)", 0, (r[2] & 0xFF) == 1 || (r[2] & 0xFF) == 2 ? 0 : 1);

  // Voie du BIOS, avant toute mise en route de la carte (E2H exige la carte arrêtée) : lecture des
  // quatre premières pages de la ROM par SYS_GETMPEGROM (pages 0-1 en 0x06002000, pages 2-3 en
  // 0x00200000). Le module n'est pas appelé : il dépend du lecteur CD du BIOS (voir plus haut).
  bm_section("CARTE MPEG : LECTEUR DE LA ROM (SYS_GETMPEGROM)");
  bm_ref("mpeg-cards.md The BIOS and the card");
  bm_verifie("SYS_GETMPEGROM LIT 4 PAGES", 8192, charge_module_carte(&lus_rom) == 0 ? (u32)lus_rom : 0);
  {
    static const char marque[] = "SEGA SEGASATURN ";
    const u8 *e = (const u8 *)0x06002000;
    u32 k, egaux = 0;
    for (k = 0; k < 16; k++) egaux += e[k] == (u8)marque[k];
    bm_verifie("PAGE 0 : ENTETE SEGA SEGASATURN", 16, egaux);
  }

  // mise en route (93H) : état initial 19H (guide 7.2.2, actst)
  commande(0x9300, 0x0001, 0, 0);
  attend_hirq(MPED, 120);
  commande(0x9000, 0, 0, 0);
  bm_verifie("ETAT INITIAL", 0x19, r[0] & 0xFF);
  commande(0x92FF, 0xFFFF, 0, 0);                 // tous les drapeaux d'interruption démasqués
  commande(0x9100, 0, 0, 0);                      // drapeaux remis à zéro

  // VDP2 : écran externe à la place de NBG1, sous le texte (NBG0 en priorité 7, NBG1 en 5)
  v2w(0x02, 0x0001);
  v2w(0x20, v2r(0x20) | 0x0002);
  v2w(0xF8, 0x0507);

  // phase témoin : la configuration du lecteur officiel ; si la carte et le disque sont bons,
  // la vidéo s'affiche ici dans l'écran externe du VDP2
  phase_lecteur();

  // la phase détaillée repart : mise en route (93H) puis drapeaux remis à zéro
  commande(0x9300, 0x0001, 0, 0);
  attend_hirq(MPED, 120);
  commande(0x92FF, 0xFFFF, 0, 0);
  commande(0x9100, 0, 0, 0);

  // film, décodage au VSYNC, sortie vers le VDP2, balayage non entrelacé (94H) ; la MK-80310
  // (firmware SH-1 version 2) rejette le mode NTSC (bit 1 de CR3 haut clair) : elle n'accepte que PAL
  commande(0x9400, 0x0000, REGION_PAL ? 0x0200 : 0x0100, 0);
  // fenêtres (A1H) : image à l'origine, rapport 1, affichage plein écran (rangées 8 à 231 de la carte)
  commande(0xA100, 0x0001, 0, 0);
  commande(0xA101, 0x0001, 1, 1);
  commande(0xA102, 0x0001, 16, 8);
  commande(0xA103, 0x0001, 320, 224);
  commande(0xA200, 0x0000, 0, 0);                 // bord transparent : le fond se voit autour
  commande(0x9604, 0x0001, 0, 0x0001);            // son non coupé, pause et gel levés
  commande(0x9500, 0x0000, 0, 0x00FF);            // lecture synchronisée, transferts automatiques
  commande(0x9D00, 0x0000, 0x0000, 0x0000);       // flux : aucun filtre de numéro ni de canal

  // résultat du contrôle du disque laissé par le BIOS (E1 sous-code 0, CR2) : la porte de
  // distribution (0x0f000788, ouverte par le contrôle) laisse passer les secteurs vers les filtres ;
  // fermée, un secteur n'a pas de route et 31H rend FF (rétro-ingénierie, disc-authentication.md)
  commande(0xE100, 0x0000, 0, 0);
  bm_releve("CONTROLE DU DISQUE (E1 SOUS-CODE 0)", r[1]);

  // bloc CD, dans l'ordre du lecteur officiel : sélecteur remis à zéro, filtres, puis liaison du
  // lecteur (30H) ; filtre 0 = secteurs vidéo (sous-mode bit 1) vers la partition 0, sinon filtre 1 ;
  // filtre 1 = secteurs son (bit 2) vers la partition 1, sinon rien
  reglage(0x48FC, 0, 0, 0);
  st = reglage(0x4200, 0x0200, 0x0000, 0x0200);
  st |= reglage(0x4404, 0, 0x0000, 0) << 8;
  st |= reglage(0x4603, 0x0001, 0x0000, 0) << 16;
  bm_releve("STATUTS 42 44 46 FILTRE 0", st);
  st = reglage(0x4200, 0x0400, 0x0100, 0x0400);
  st |= reglage(0x4404, 0, 0x0100, 0) << 8;
  st |= reglage(0x4603, 0x01FF, 0x0100, 0) << 16;
  bm_releve("STATUTS 42 44 46 FILTRE 1", st);
  bm_releve("STATUT 30H", reglage(0x3000, 0, 0x0000, 0));
  bm_releve("ESEL MANQUANTS (REGLAGES)", esel_manques);
  commande(0x3100, 0, 0, 0);
  bm_verifie("LECTEUR RELIE AU FILTRE 0 (31H)", 0, r[2] >> 8);

  // relecture de la configuration des filtres (43H conditions, 45H mode, 47H sorties) : elle dit si
  // les commandes ci-dessus ont bien été exécutées sur la carte, ce que 9BH ne montre pas (9BH lit
  // les connexions de la carte, pas les filtres du bloc CD)
  commande(0x4300, 0, 0x0000, 0);
  bm_verifie("FILTRE 0 CANAL RELU (43H)", 0, r[0] & 0xFF);
  bm_verifie("FILTRE 0 MASQUES RELUS (43H)", 0x0200, r[1]);
  bm_verifie("FILTRE 0 VALEURS RELUES (43H)", 0x0200, r[3]);
  commande(0x4500, 0, 0x0000, 0);
  bm_verifie("FILTRE 0 MODE RELU (45H)", 4, r[0] & 0xFF);
  commande(0x4700, 0, 0x0000, 0);
  bm_verifie("FILTRE 0 SORTIES RELUES (47H)", 0x0001, r[1]);
  commande(0x4300, 0, 0x0100, 0);
  bm_verifie("FILTRE 1 MASQUES RELUS (43H)", 0x0400, r[1]);
  bm_verifie("FILTRE 1 VALEURS RELUES (43H)", 0x0400, r[3]);
  commande(0x4500, 0, 0x0100, 0);
  bm_verifie("FILTRE 1 MODE RELU (45H)", 4, r[0] & 0xFF);
  commande(0x4700, 0, 0x0100, 0);
  bm_verifie("FILTRE 1 SORTIES RELUES (47H)", 0x01FF, r[1]);

  // connexions (9AH) : son sur la partition 1, vidéo sur la partition 0 ; fin au bit EOR du
  // sous-en-tête ou au code de fin du système, secteurs effacés une fois pris, VBV et images vidés
  // au départ
  commande(0x9A07, 0x0001, 0x0027, 0x0000);
  // relecture (9BH, connexion en cours) et du flux (9EH) : mêmes champs que réglés (guide 8.2.2, CDC_MpGetCon
  // et CDC_MpGetStm rendent ce que CDC_MpSetCon et CDC_MpSetStm ont posé)
  commande(0x9B00, 0, 0, 0);
  bm_verifie("CONNEXION RELUE (9B) SON", 0x07, r[0] & 0xFF);
  bm_verifie("CONNEXION RELUE (9B) PART SON", 0x0001, r[1]);
  bm_verifie("CONNEXION RELUE (9B) VIDEO", 0x27, r[2] & 0xFF);
  bm_verifie("CONNEXION RELUE (9B) PART VID", 0x0000, r[3]);
  commande(0x9E00, 0, 0, 0);
  bm_verifie("FLUX RELU (9E)", 0, (u32)((r[0] & 0xFF) | r[1] | (r[2] & 0xFF) | r[3]));
  commande(0xA000, 0x0100, 0, 0);                 // affichage allumé

  // lecture de la piste 2
  commande((u16)(0x1080 | ((PISTE2 >> 16) & 0x7F)), (u16)PISTE2, (u16)(0x0080 | ((nsect >> 16) & 0x7F)), (u16)nsect);
  bm_releve("CD APRES PLAY DISK", r[0] >> 8);

  for (images = 0; images < 60 * 30; images++) {
    u32 a;
    attente_vblank();
    hirq_vu |= HIRQ;                               // bits levés par la carte et le bloc CD
    // les partitions sont vidées par la carte au fur et à mesure : on sonde à chaque image et on
    // garde le maximum (les points fixes de 60 et 120 images ne disaient rien)
    {
      u32 s0 = secteurs(0), s1 = secteurs(1);
      if (s0 > s0_max) s0_max = s0;
      if (s1 > s1_max) s1_max = s1;
    }
    if (images == 30) { commande(0x3100, 0, 0, 0); conn_cd = r[2] >> 8; }
    if (images == 120) { commande(0x3200, 0, 0, 0); part_atteinte = r[2] >> 8; }
    if (images == 60) { s0_60 = secteurs(0); s1_60 = secteurs(1); }
    if (images == 120) { s0_120 = secteurs(0); s1_120 = secteurs(1); }
    commande(0x9100, 0, 0, 0);
    drapeaux |= ((u32)(r[0] & 0xFF) << 16) | r[1];
    // la carte PAL ne montre aucun drapeau dans CR1 bas et CR2 : on cumule aussi CR3 et CR4
    drapeaux_cr3 |= r[2];
    drapeaux_cr4 |= r[3];
    commande(0x9000, 0, 0, 0);
    a = r[0] & 0xFF;
    // taille d'image (9F) lue en pleine lecture : après la fin, la carte PAL rend 0
    if (im_premiere && images == im_premiere + 30) { commande(0x9F00, 0, 0, 0); taille_h = r[2]; taille_v = r[3]; }
    if ((a & 7) > etat_max) etat_max = a & 7;
    if (!im_premiere && (drapeaux & I_VOSTRT)) { im_premiere = images; vcnt0 = r[1]; }
    ecrit(1, 3, 0, "ETAT");
    ecrit_hex(7, 3, 0, a, 2);
    ecrit(10, 3, 0, "VCNT");
    ecrit_hex(15, 3, 0, r[1], 4);
    ecrit(20, 3, 0, "DRAPEAUX");
    ecrit_hex(29, 3, 0, drapeaux, 6);
    // démonstration : la fenêtre glisse, puis se réduit, puis l'image s'éteint en fondu
    if (im_premiere) {
      u32 t = images - im_premiere;
      if (t >= 60 && t < 120) commande(0xA102, 0x0001, (u16)(16 + (t - 60)), 8);
      if (t == 120) { commande(0xA103, 0x0001, 160, 112); commande(0xA102, 0x0001, 96, 64); }
      if (t == 180) { commande(0xA103, 0x0001, 320, 224); commande(0xA102, 0x0001, 16, 8); }
      if (t >= 240 && t < 256) commande(0xA300, (u16)(((u32)(-(int)((t - 240) / 2)) & 0xFF) << 8 | ((u32)(-(int)((t - 240) / 2)) & 0xFF)), 0, 0);
    }
    // fin : la partie vidéo revient à l'arrêt (état 1) après le dernier secteur
    if (etat_max >= 4 && (a & 7) == 1 && !im_fin) im_fin = images;
    if (im_fin && images > im_fin + 30) break;
  }
  vcnt1 = r[1];

  bm_verifie("VSRDY", I_VSRDY, drapeaux & I_VSRDY);
  bm_verifie("VORDY", I_VORDY, drapeaux & I_VORDY);
  bm_verifie("VOSTRT", I_VOSTRT, drapeaux & I_VOSTRT);
  bm_verifie("PSTRT", I_PSTRT, drapeaux & I_PSTRT);
  bm_verifie("GSTRT", I_GSTRT, drapeaux & I_GSTRT);
  bm_verifie("SQSTRT", I_SQSTRT, drapeaux & I_SQSTRT);
  bm_verifie("VEOR", I_VEOR, drapeaux & I_VEOR);
  bm_verifie("AEOR", I_AEOR, drapeaux & I_AEOR);
  bm_verifie("ARRET APRES LA FIN", 1, im_fin ? 1 : 0);
  bm_verifie("ASRDY", I_ASRDY, drapeaux & I_ASRDY);
  bm_verifie("AOSTRT", I_AOSTRT, drapeaux & I_AOSTRT);
  bm_verifie("ETAT TRANSFERT ATTEINT", 4, etat_max);
  bm_releve("91H CR3 CUMULE", drapeaux_cr3);
  bm_releve("91H CR4 CUMULE", drapeaux_cr4);
  bm_verifie("TAILLE H (9F PENDANT LA LECTURE)", 352, taille_h);
  bm_verifie("TAILLE V (9F PENDANT LA LECTURE)", REGION_PAL ? 288 : 240, taille_v);
  commande(0x9F00, 0, 0, 0);
  bm_releve("TAILLE H (9F APRES LA LECTURE)", r[2]);
  bm_releve("TAILLE V (9F APRES LA LECTURE)", r[3]);
  // chaîne de lecture : bits d'interruption vus, secteurs en attente dans les partitions 0 et 1
  bm_releve("HIRQ VU PENDANT LA LECTURE", hirq_vu);
  bm_releve("SECTEURS PART 0 A 60 IMAGES", s0_60);
  bm_releve("SECTEURS PART 1 A 60 IMAGES", s1_60);
  bm_releve("SECTEURS PART 0 A 120 IMAGES", s0_120);
  bm_releve("SECTEURS PART 1 A 120 IMAGES", s1_120);
  bm_releve("SECTEURS PART 0 MAXIMUM", s0_max);
  bm_releve("SECTEURS PART 1 MAXIMUM", s1_max);
  // 31H : filtre relié au lecteur CD 0 ; FFH veut dire aucun, soit que 30H a été perdue, soit que
  // la porte de distribution est fermée (échec du contrôle du disque)
  bm_verifie("LECTEUR CD RELIE AU FILTRE 0 (31H)", 0, conn_cd);
  // 32H : partition que le dernier secteur terminé a atteinte ; FFH : aucune
  bm_releve("PARTITION DU DERNIER SECTEUR (32H)", part_atteinte);
  bm_releve("REESSAIS SUR WAIT (TOTAL)", reessais);
  // compteur d'intervalles : un par VSYNC (guide 7.2.2, vcnt) ; on lit à chaque image
  // compteur d'intervalles (un par VSYNC, guide 7.2.2) : relevé, avec le nombre d'images de la boucle
  bm_releve("VCNT ECOULES", (vcnt1 - vcnt0) & 0xFFFF);
  bm_releve("IMAGES DE LA BOUCLE", images - im_premiere);
  bm_releve("IMAGE PREMIERE IMAGE", im_premiere);
  bm_releve("IMAGE DE L ARRET", im_fin);
  commande(0x9800, 0, 0, 0);
  bm_releve("CODE TEMPOREL FIN", ((u32)r[2] << 16) | r[3]);
  commande(0x9900, 0, 0, 0);
  bm_releve("PTS SON", ((u32)r[2] << 16) | r[3]);
  // connexion et flux « suivants » (CR3 bit 8 : 1) : réglés puis relus, à la fin (ils serviraient au
  // changement de flux)
  commande(0x9A03, 0x0102, 0x0105, 0x0304);
  commande(0x9B00, 0, 0x0100, 0);
  bm_verifie("CONNEXION SUIVANTE RELUE", 0x03010205u,
             ((u32)(r[0] & 0xFF) << 24) | ((u32)r[1] << 8) | (r[2] & 0xFF));
  bm_verifie("CONNEXION SUIVANTE PART VID", 0x0304, r[3]);
  // flux : mode 11H (numéro de flux et canal pris), numéro au plus 31 pour le son, 15 pour la vidéo ;
  // relus : numéro et canal (le mode relu ne garde que ses bits d'état)
  commande(0x9D11, 0x0506, 0x0111, 0x0304);
  commande(0x9E00, 0, 0x0100, 0);
  bm_verifie("FLUX SUIVANT SON RELU", 0x0506, r[1]);
  bm_verifie("FLUX SUIVANT VIDEO RELU", 0x0304, r[3]);
  commande(0x9B00, 0, 0, 0);
  bm_verifie("CONNEXION EN COURS INTACTE", 0x07, r[0] & 0xFF);
  copies();
  for (i = 0; i < 30; i++) attente_vblank();
  bm_fin();
  // sur console, écarts et relevés défilent par pages de dix, toutes les 300 images
  bm_ecarts();
}
