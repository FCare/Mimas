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
#define CMOK   0x0001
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
  for (i = 0; i < 30; i++) attente_vblank();
  bm_fin();
}
