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
#define MPED   0x0800
#define MPCM   0x1000
#define MPST   0x2000
#define PISTE2 (150u + 4096u)   // construire.sh : piste 2 juste après les 4096 secteurs de la piste 1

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

static int commande(u16 c1, u16 c2, u16 c3, u16 c4) {
  u32 i;
  HIRQ = (u16)~CMOK;
  CR1 = c1; CR2 = c2; CR3 = c3; CR4 = c4;
  for (i = 0; i < 4000000; i++) if (HIRQ & CMOK) break;
  r[0] = CR1; r[1] = CR2; r[2] = CR3; r[3] = CR4;
  return i < 4000000;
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

// Put Sector Data (64H) : un secteur de 2048 octets dans la partition, mot k = base + k × pas
static void depose(u8 part, u16 base, u16 pas) {
  u32 i, k;
  HIRQ = (u16)~DRDY;
  commande(0x6400, 0, (u16)(part << 8), 1);
  for (i = 0; i < 4000000; i++) if (HIRQ & DRDY) break;
  for (k = 0; k < 1024; k++) DONNEE16 = (u16)(base + k * pas);
  commande(0x0600, 0, 0, 0);
}

// Get Then Delete Sector Data (63H) du premier secteur de la partition : mots égaux à base + k × pas
// pour k < n, à 0 ensuite ; rend le nombre de mots conformes (1024 : tout le secteur)
static u32 reprend(u8 part, u16 base, u16 pas, u32 n) {
  u32 i, k, egaux = 0;
  HIRQ = (u16)~DRDY;
  commande(0x6300, 0, (u16)(part << 8), 1);
  for (i = 0; i < 4000000; i++) if (HIRQ & DRDY) break;
  for (k = 0; k < 1024; k++) egaux += DONNEE16 == (k < n ? (u16)(base + k * pas) : 0);
  commande(0x0600, 0, 0, 0);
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
  // A8H : Y, Cr et Cb depuis les partitions 10, 11 et 12, mode d'effacement 1 (secteurs retirés)
  depose(10, 0x1100, 3); depose(11, 0x2200, 5); depose(12, 0x3300, 7);
  st = travail(0xA80A, 0x0B0C, 0x0301, 0);
  bm_verifie("A8 ECRIRE IMAGE : FIN", 0, st);
  bm_verifie("A8 SECTEURS RETIRES", 0, secteurs(10) + secteurs(11) + secteurs(12));
  // A7H : la même fenêtre relue par les filtres 13 (Y), 14 (Cr), 15 (Cb), un secteur par plan
  st = travail(0xA70D, 0x0E0F, 0x0300, 0);
  bm_verifie("A7 LIRE IMAGE : FIN", 0, st);
  bm_verifie("A7 SECTEURS PAR PLAN", 0x010101, (secteurs(13) << 16) | (secteurs(14) << 8) | secteurs(15));
  bm_verifie("A7 PLAN Y RELU", 1024, reprend(13, 0x1100, 3, 1024));
  bm_verifie("A7 PLAN CR RELU, FIN A ZERO", 1024, reprend(14, 0x2200, 5, 256));
  bm_verifie("A7 PLAN CB RELU, FIN A ZERO", 1024, reprend(15, 0x3300, 7, 256));
  // mode 0 : les secteurs restent dans les partitions
  depose(10, 0x4400, 1); depose(11, 0x5500, 1); depose(12, 0x6600, 1);
  bm_verifie("A8 MODE 0 : FIN", 0, travail(0xA80A, 0x0B0C, 0x0300, 0));
  bm_verifie("A8 MODE 0 : SECTEURS GARDES", 3, secteurs(10) + secteurs(11) + secteurs(12));
  for (i = 10; i < 13; i++) commande(0x4800, 0, (u16)(i << 8), 0);

  bm_ref("CDMP 6.3");
  bm_verifie("A9 HORS TAMPON DE SECTEURS : REJET", 0xFF, travail(0xA90D, 0, 0, 1));
  commande(0x9404, 0x8080, 0x8000, 0);            // tampon de secteurs MPEG
  bm_verifie("A7 EN TAMPON DE SECTEURS : REJET", 0xFF, travail(0xA70D, 0x0E0F, 0x0300, 0));
  bm_verifie("A9 AU DELA DE 256 : REJET", 0xFF, travail(0xA90D, 0, 250, 10));
  // AAH : deux secteurs de la partition 10 (depuis la position 0) vers les secteurs MPEG 5 et 6
  depose(10, 0x7000, 11); depose(10, 0x7800, 13);
  bm_verifie("AA ECRIRE SECTEURS : FIN", 0, travail(0xAA0A, 0x0000, 5, 2));
  bm_verifie("AA SECTEURS RETIRES", 0, secteurs(10));
  // A9H : relus dans l'ordre par le filtre 13
  bm_verifie("A9 LIRE SECTEURS : FIN", 0, travail(0xA90D, 0, 5, 2));
  bm_verifie("A9 SECTEURS RANGES", 2, secteurs(13));
  bm_verifie("A9 SECTEUR 5 RELU", 1024, reprend(13, 0x7000, 11, 1024));
  bm_verifie("A9 SECTEUR 6 RELU", 1024, reprend(13, 0x7800, 13, 1024));
  // position FFFFH (le dernier) et nombre FFFFH (jusqu'à vider la partition) : ordre inversé
  depose(10, 0x1000, 1); depose(10, 0x2000, 2); depose(10, 0x3000, 3);
  bm_verifie("AA DERNIER, JUSQU AU BOUT : FIN", 0, travail(0xAA0A, 0xFFFF, 20, 0xFFFF));
  bm_verifie("A9 TROIS SECTEURS : FIN", 0, travail(0xA90D, 0, 20, 3));
  bm_verifie("AA DERNIER : ORDRE INVERSE", 3 * 1024,
             reprend(13, 0x3000, 3, 1024) + reprend(13, 0x2000, 2, 1024) + reprend(13, 0x1000, 1, 1024));
  commande(0x9401, 0x8080, 0x8000, 0);
}

void principal(void) {
  u32 drapeaux = 0, images, vcnt0 = 0, vcnt1 = 0, im_premiere = 0, im_fin = 0, etat_max = 0;
  u32 nsect = NB_SECTEURS;   // construire.sh : secteurs de la piste 2
  int i;

  bm_init();
  bm_section("CARTE MPEG");
  bm_ref("CDMP 7.2");
  ecrit(1, 1, 0, "CARTE MPEG : DEMONSTRATION");

  // présence : bit 1 de l'indicateur matériel (Get Hardware Info, CR2 octet haut)
  commande(0x0100, 0, 0, 0);
  bm_verifie("CARTE PRESENTE", 0x02, (r[1] >> 8) & 0x02);
  // contrôle de la carte (E0H sous-code 1) puis son état (E1H)
  commande(0xE000, 0x0001, 0, 0);
  bm_provisoire();
  bm_verifie("E0 MPED (IMAGES)", 0, attend_hirq(MPED, 120) > 120 ? 1 : 0);
  commande(0xE100, 0x0001, 0, 0);
  bm_verifie("E1 ETAT CARTE", 0x0002, r[1]);
  commande(0x0100, 0, 0, 0);
  bm_provisoire();
  bm_verifie("VERSION MPEG", 0x01, r[2] & 0xFF);

  // mise en route (93H) : état initial 19H (guide 7.2.2, actst)
  commande(0x9300, 0x0001, 0, 0);
  attend_hirq(MPED, 120);
  commande(0x9000, 0, 0, 0);
  bm_verifie("ETAT INITIAL", 0x19, r[0] & 0xFF);
  commande(0x92FF, 0xFFFF, 0, 0);                 // tous les drapeaux d'interruption démasqués
  commande(0x9100, 0, 0, 0);                      // drapeaux remis à zéro

  // film, décodage au VSYNC, sortie vers le VDP2, balayage non entrelacé (94H)
  commande(0x9400, 0x0000, 0x0100, 0);
  // fenêtres (A1H) : image à l'origine, rapport 1, affichage plein écran (rangées 8 à 231 de la carte)
  commande(0xA100, 0x0001, 0, 0);
  commande(0xA101, 0x0001, 1, 1);
  commande(0xA102, 0x0001, 16, 8);
  commande(0xA103, 0x0001, 320, 224);
  commande(0xA200, 0x0000, 0, 0);                 // bord transparent : le fond se voit autour
  commande(0x9604, 0x0001, 0, 0x0001);            // son non coupé, pause et gel levés
  commande(0x9500, 0x0000, 0, 0x00FF);            // lecture synchronisée, transferts automatiques
  commande(0x9D00, 0x0000, 0x0000, 0x0000);       // flux : aucun filtre de numéro ni de canal

  // bloc CD : filtre 0 = secteurs vidéo (sous-mode bit 1) vers la partition 0, sinon filtre 1 ;
  // filtre 1 = secteurs son (bit 2) vers la partition 1, sinon rien
  commande(0x48FC, 0, 0, 0);
  commande(0x3000, 0, 0x0000, 0);
  commande(0x4200, 0x0200, 0x0000, 0x0200);
  commande(0x4404, 0, 0x0000, 0);
  commande(0x4603, 0x0001, 0x0000, 0);
  commande(0x4200, 0x0400, 0x0100, 0x0400);
  commande(0x4404, 0, 0x0100, 0);
  commande(0x4603, 0x01FF, 0x0100, 0);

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

  // VDP2 : écran externe à la place de NBG1, sous le texte (NBG0 en priorité 7, NBG1 en 5)
  v2w(0x02, 0x0001);
  v2w(0x20, v2r(0x20) | 0x0002);
  v2w(0xF8, 0x0507);

  // lecture de la piste 2
  commande((u16)(0x1080 | ((PISTE2 >> 16) & 0x7F)), (u16)PISTE2, (u16)(0x0080 | ((nsect >> 16) & 0x7F)), (u16)nsect);

  for (images = 0; images < 60 * 30; images++) {
    u32 a;
    attente_vblank();
    commande(0x9100, 0, 0, 0);
    drapeaux |= ((u32)(r[0] & 0xFF) << 16) | r[1];
    commande(0x9000, 0, 0, 0);
    a = r[0] & 0xFF;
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
  commande(0x9F00, 0, 0, 0);
  bm_verifie("TAILLE H (9F)", 352, r[2]);
  bm_verifie("TAILLE V (9F)", 240, r[3]);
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
}
