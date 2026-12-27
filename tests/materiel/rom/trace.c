// Tranche V1-2 : tracé du VDP1 avec des figures quelconques (obliques, polygones et sprites déformés
// de forme libre, agrandis et réduits texturés, Gouraud interpolé, HSS, maillage, découpes).
//
// Le manuel donne le principe de ces tracés mais pas leurs arrondis. L'attendu vient donc du VDP1 du
// cœur MiSTer Saturn simulé sur l'hôte (modele/vdp1_mister), référence prioritaire (décision de
// Francois du 5 décembre 2026).
//
// Chaque scène : une liste de commandes tirée au hasard (suite fixe) dans la VRAM du VDP1, sur un fond
// de bandes tracé par la même liste ; l'état « KBV1 » (VRAM du VDP1, tampon avant et après le tracé)
// est rangé en mémoire basse pour l'hôte, qui rejoue la liste dans le simulateur et compare les
// tampons mot à mot sur la zone de 320 x 224.
#include "banc.h"

#define VRAM1 0x25C00000
#define TAMPON 0x25C80000
#define TVMR_ REG16(0x25D00000)
#define FBCR_ REG16(0x25D00002)
#define PTMR_ REG16(0x25D00004)
#define EDSR_ REG16(0x25D00010)
#define TEXTURES 0x10000          // 64 Ko de textures au hasard
#define TABLES 0x20000            // tables de couleurs (mode 1) et de Gouraud

static u32 graine = 0x51D3A7C9;
static u32 hasard(void) {
  graine ^= graine << 13;
  graine ^= graine >> 17;
  graine ^= graine << 5;
  return graine;
}
static int entre(int a, int b) { return a + (int)(hasard() % (u32)(b - a + 1)); }

static int n_cmd;
static volatile u16 *commande(u16 ctrl) {
  volatile u16 *c = (volatile u16 *)(VRAM1 + n_cmd * 32);
  int i;
  for (i = 0; i < 16; i++) c[i] = 0;
  c[0] = ctrl;
  n_cmd++;
  return c;
}

// Début de liste : découpes, origine locale, fond de 16 bandes (bit 15 à 1 ou à 0, pour les calculs
// qui dépendent du fond).
static u16 fbcr_entrelace;                                // DIE et DIL (double entrelacement), 0 d'habitude
static u16 tvmr_mode;                                     // TVMR (8 bits, rotation), 0 d'habitude
static void debut_liste(int ux0, int uy0, int ux1, int uy1, int ox, int oy) {
  volatile u16 *c;
  int i;
  n_cmd = 0;
  c = commande(9); c[10] = (u16)(tvmr_mode ? 511 : 319); c[11] = (u16)(tvmr_mode == 3 ? 511 : tvmr_mode ? 255 : 223);
  c = commande(8); c[6] = (u16)ux0; c[7] = (u16)uy0; c[10] = (u16)ux1; c[11] = (u16)uy1;
  c = commande(10); c[6] = 0; c[7] = 0;
  for (i = 0; i < 16; i++) {
    c = commande(4);
    c[2] = 0x00C0;
    c[3] = (u16)((hasard() & 0x7FFF) | ((i & 1) ? 0x8000 : 0));
    c[6] = 0; c[7] = (u16)(i * 14); c[8] = 319; c[9] = (u16)(i * 14);
    c[10] = 319; c[11] = (u16)(i * 14 + 13); c[12] = 0; c[13] = (u16)(i * 14 + 13);
  }
  c = commande(10); c[6] = (u16)ox; c[7] = (u16)oy;
}

// Remplit textures et tables au hasard ; les codes de fin (tout à 1) sont rendus plus rares pour
// que les lignes de texture ne s'arrêtent pas toutes au bout de quelques points.
static void textures(void) {
  u32 i;
  for (i = 0; i < 0x10000; i += 2) {
    u16 v = (u16)hasard();
    if ((v & 0xF) == 0xF && (hasard() & 3)) v ^= 1;
    if ((v & 0xF0) == 0xF0 && (hasard() & 3)) v ^= 0x10;
    if ((v & 0xF00) == 0xF00 && (hasard() & 3)) v ^= 0x100;
    if ((v & 0xF000) == 0xF000 && (hasard() & 3)) v ^= 0x1000;
    if (v == 0x7FFF || v == 0xFFFF) v ^= 2;
    REG16(VRAM1 + TEXTURES + i) = v;
  }
  for (i = 0; i < 0x1000; i += 2) REG16(VRAM1 + TABLES + i) = (u16)hasard();
}

// Une figure au hasard du genre demandé. genre : 0 ligne, 1 polyligne, 2 polygone, 3 déformé,
// 4 agrandi (sommet C), 5 agrandi (point de zoom), 6 normal.
static void figure(int genre, u16 pmod, int x0, int y0, int x1, int y1) {
  static const u16 comm[7] = {6, 5, 4, 2, 1, 1, 0};
  volatile u16 *c = commande(comm[genre]);
  int cm = (pmod >> 3) & 7, l = 8 * entre(1, 8), h = entre(1, 64), k;
  u32 octets = cm == 5 ? (u32)(l * h * 2) : cm >= 2 ? (u32)(l * h) : (u32)(l * h / 2);
  c[2] = pmod;
  if (genre <= 2) c[3] = (u16)(hasard() | 0x8000);
  else if (cm == 1) c[3] = (u16)((TABLES + 0x100 + (hasard() & 0x1F) * 32) / 8);
  else c[3] = (u16)hasard();
  if (genre >= 3) {
    c[0] |= (u16)(hasard() & 0x30);                       // retournements
    c[4] = (u16)((TEXTURES + ((hasard() % (0x10000 - octets)) & ~31u)) / 8);   // motifs sur 20H octets (manuel VDP1)
    c[5] = (u16)(((l / 8) << 8) | h);
  }
  c[14] = (u16)((TABLES + (hasard() & 0xFF) * 8) / 8);    // table de Gouraud
  for (k = 0; k < 4; k++) { c[6 + k * 2] = (u16)entre(x0, x1); c[7 + k * 2] = (u16)entre(y0, y1); }
  if (genre == 5) {
    c[0] |= (u16)((entre(1, 3) << 8) | (entre(1, 3) << 10)); // point de zoom (ni 00 ni interdit)
    c[8] = (u16)entre(1, 120); c[9] = (u16)entre(1, 90);     // largeur et hauteur à l'écran
  }
}

// Range l'état, trace, range le tampon d'après, annonce la scène.
static void scene(const char *nom) {
  u32 i;
  commande(0x8000);
  REG32(BM_ETAT) = 0;
  REG16(BM_ETAT + 4) = tvmr_mode;                         // TVMR
  REG16(BM_ETAT + 6) = (u16)(3 | fbcr_entrelace);         // FBCR
  // Le VDP1 reste en mode manuel (FCM = 1) : avec FCM = 0 le tampon changerait à chaque image, donc
  // pendant la relecture. DIE et DIL s'écrivent avec FCM = FCT = 1 : un changement manuel, attendu
  // (deux retours verticaux) avant de ranger le tampon « avant ».
  if (fbcr_entrelace) { attente_vblank(); FBCR_ = (u16)(3 | fbcr_entrelace); attente_vblank(); attente_vblank(); }
  TVMR_ = tvmr_mode;
  for (i = 0; i < 0x40000; i += 4) REG32(BM_ETAT + 0x2000 + i) = REG32(VRAM1 + i);
  for (i = 0; i < 0x40000; i += 4) REG32(BM_ETAT + 0x42000 + i) = REG32(TAMPON + i);
  PTMR_ = 1;
  for (i = 0; i < 8000000; i++) if (EDSR_ & 2) break;
  for (i = 0; i < 0x40000; i += 4) REG32(BM_ETAT + 0x82000 + i) = REG32(TAMPON + i);
  REG32(BM_ETAT) = 0x4B425631;                            // "KBV1"
  if (fbcr_entrelace) { attente_vblank(); FBCR_ = 3; attente_vblank(); attente_vblank(); }
  if (tvmr_mode) TVMR_ = 0;
  sc_modele_vdp1(nom, "VDP1 6");
  REG32(BM_ETAT) = 0;
}

// Durée d'un tracé (V1-5), mesurée au compteur libre du SH-2 maître (FRT, φ/8) entre l'ordre de tracé et
// CEF ; le compteur de 16 bits est relu en boucle pour cumuler ses tours, et la durée est rapportée au
// nombre de tics d'une image mesuré à côté (le rythme du FRT est vérifié à part). L'attendu est la durée
// que donne le VDP1 du cœur MiSTer simulé, en images (898 408 cycles de l'horloge du système par image).
#define FRC_H REG8(0xFFFFFE12)
#define FRC_L REG8(0xFFFFFE13)
#define TCR_ REG8(0xFFFFFE16)
static u16 frc(void) { u16 h = FRC_H; return (u16)((h << 8) | FRC_L); }
static u32 tics_image;                                    // tics du FRT par image, mesurés : les durées sont rapportées à l'image
static void scene_duree(const char *nom) {
  u32 i, total = 0;
  u16 avant, t;
  commande(0x8000);
  REG32(BM_ETAT) = 0;
  REG16(BM_ETAT + 4) = tvmr_mode;
  REG16(BM_ETAT + 6) = (u16)(3 | fbcr_entrelace);
  if (fbcr_entrelace) { attente_vblank(); FBCR_ = (u16)(3 | fbcr_entrelace); attente_vblank(); attente_vblank(); }
  TVMR_ = tvmr_mode;
  for (i = 0; i < 0x40000; i += 4) REG32(BM_ETAT + 0x2000 + i) = REG32(VRAM1 + i);
  for (i = 0; i < 0x40000; i += 4) REG32(BM_ETAT + 0x42000 + i) = REG32(TAMPON + i);
  TCR_ = 0;                                               // φ/8
  // COPR (adresse / 8 de la commande en cours) relu à chaque tour : chaque changement est rangé avec son
  // instant (en 20H : nombre, puis paires instant, COPR), pour comparer l'avancée de la liste au VDP1 de
  // MiSTer (outils/rapport.py)
  {
    u32 n = 0;
    u16 copr, copr_av = 0xFFFF;
    avant = frc();
    PTMR_ = 1;
    for (i = 0; i < 8000000; i++) {
      t = frc();
      total += (u16)(t - avant);
      avant = t;
      copr = REG16(0x25D00014);
      if (copr != copr_av && n < 64) { REG32(BM_ETAT + 0x24 + n * 8) = total; REG32(BM_ETAT + 0x28 + n * 8) = copr; n++; copr_av = copr; }
      if (EDSR_ & 2) break;
    }
    REG32(BM_ETAT + 0x20) = n;
  }
  for (i = 0; i < 0x40000; i += 4) REG32(BM_ETAT + 0x82000 + i) = REG32(TAMPON + i);
  if (fbcr_entrelace) { attente_vblank(); FBCR_ = 3; attente_vblank(); attente_vblank(); }
  if (tvmr_mode) TVMR_ = 0;
  REG32(BM_ETAT + 0x10) = 0x44555231;                     // "DUR1" : scène de durée
  REG32(BM_ETAT + 0x14) = total;
  REG32(BM_ETAT + 0x18) = tics_image;
  REG32(BM_ETAT + 0x1C) = bm_tics_nominaux() * 16;        // cycles du VDP1 (2 φ) par image : norme et horloge
  REG32(BM_ETAT) = 0x4B425631;
  // PROVISOIRE : le banc de simulation sert la VRAM et le tampon sans attente, la durée du cœur réel peut
  // être plus longue ; et la mesure dépend du FRT de l'émulateur, dont le rythme est vérifié à part
  sc_provisoire();
  sc_modele_vdp1(nom, "VDP1 DUREE");
  REG32(BM_ETAT) = 0;
  REG32(BM_ETAT + 0x10) = 0;
}

// Effacement pendant le retour vertical (VBE, « erase & change », manuel VDP1 4.3) : le manuel annonce un
// budget de (points par ligne - 200) x (lignes de l'image - lignes affichées) points (tables 4.4 et 4.5,
// 58 812 en NTSC 320 x 224) ; la console efface pourtant les lignes 0 à 190 de l'écran titre de Guardian
// Heroes, 320 de large (capture de Francois, 7 décembre 2026 ; MiSTer, qui n'efface pas dans ce cas, est en
// erreur). Attendu : la formule du manuel avec 140 points retirés par ligne au lieu de 200 (le plus grand
// retrait qui efface ce cas, réparti sur chaque ligne ; décision de Francois), PROVISOIRE. L'effacement va ligne après ligne depuis le coin haut
// gauche. Les deux tampons sont d'abord remplis de 0AAAAH par le processeur, puis les points effacés sont
// comptés dans le tampon rendu au tracé après le changement.
static void effacement_vblank(void) {
  u32 i, k, n, zone, budget, lignes = bm_tics_nominaux() > 62000 ? 313 : 263;
  u32 large = (REG16(0x25F80000) & 1) ? 352 : 320, affiche = 224;   // TVMD HRESO0 : 352 points
  budget = ((large == 352 ? 1820u : 1708u) - 140) * (lignes - affiche);
  bm_section("VDP1 EFFACEMENT");
  bm_ref("VDP1 4.3");
  REG16(0x25D00006) = 0x1234;                          // EWDR
  REG16(0x25D00008) = 0;                               // EWLR : (0, 0)
  REG16(0x25D0000A) = (u16)((63u << 9) | 255u);        // EWRR : X3 = 63 (x 8), Y3 = 255
  // manuel seul (VBE = 0, FCM = 1, FCT = 0) : effacement pendant l'affichage de l'image suivante, toute la
  // zone ; puis changement manuel pour relire le tampon effacé. Le nombre de points effacés donne la zone.
  for (i = 0; i < 0x40000; i += 4) REG32(TAMPON + i) = 0xAAAAAAAAu;
  attente_vblank(); FBCR_ = 2;                         // effacement à l'image suivante
  attente_vblank(); attente_vblank();
  FBCR_ = 3; attente_vblank(); attente_vblank();       // changement : le tampon effacé devient celui du tracé
  for (zone = 0, i = 0; i < 512 * 256; i++) zone += REG16(TAMPON + i * 2) == 0x1234;
  bm_releve("EFFACEMENT MANUEL POINTS", zone);
  bm_verifie("EFFACEMENT MANUEL ENTIER", 1, (u32)(zone >= 320 * 224));
  for (k = 0; k < 2; k++) {
    // les deux tampons à 0AAAAH
    for (n = 0; n < 2; n++) {
      attente_vblank(); FBCR_ = 3; attente_vblank();
      for (i = 0; i < 0x40000; i += 4) REG32(TAMPON + i) = 0xAAAAAAAAu;
    }
    REG16(0x25D0000A) = k ? (u16)((40u << 9) | 223u) : (u16)((63u << 9) | 255u);   // 320 x 224 puis 512 x 256
    attente_vblank();
    TVMR_ = 0x0008;                                    // VBE
    FBCR_ = 3;                                         // effacement puis changement (juste après VBLANK-IN)
    while (REG16(0x25F80004) & 8) {}                   // changement fait à la fin de ce retour vertical
    TVMR_ = 0;                                         // VBE remis à 0 après VBLANK-OUT
    do { (void)REG16(0x25F80002); } while ((REG16(0x25F8000A) & 0x3FF) < 16);   // EXTEN fige VCNT : quelques lignes après le changement
    // premier mot relu par le processeur après le changement : déjà effacé
    { u16 m0 = REG16(TAMPON); if (k) bm_verifie("EFFACEMENT VBE PREMIER MOT LU", 0x1234, m0); }
    for (n = 0, i = 0; i < 512 * 256; i++) n += REG16(TAMPON + i * 2) == 0x1234;
    {
      const u32 att = budget < (k ? 320u * 224u : zone) ? budget : (k ? 320u * 224u : zone);
      bm_provisoire();
      bm_verifie(k ? "EFFACEMENT VBE 320 X 224" : "EFFACEMENT VBE 512 X 256", att, (n + 64 >= att && n <= att + 64) ? att : n);
    }
  }
}

// Lecture du tampon par le processeur pendant un tracé : 40 polygones plein écran puis un petit polygone
// en (300, 200). Juste après l'ordre de tracé, ce point n'est pas encore tracé (le VDP1 du cœur MiSTer met
// plus d'une image à faire les 40 premiers) ; après CEF, il l'est.
static void lecture_pendant_trace(void) {
  volatile u16 *c;
  u32 i;
  u16 avant, apres, couleur = 0x8000 | 0x1234;
  bm_ref("VDP1 TRACE LECTURE");
  debut_liste(0, 0, 319, 223, 0, 0);
  for (i = 0; i < 40; i++) {
    c = commande(4);
    c[2] = 0x00C0; c[3] = (u16)(hasard() | 0x8000);
    c[6] = 0; c[7] = 0; c[8] = 319; c[9] = 0; c[10] = 319; c[11] = 223; c[12] = 0; c[13] = 223;
  }
  c = commande(4);
  c[2] = 0x00C0; c[3] = couleur;
  c[6] = 298; c[7] = 198; c[8] = 302; c[9] = 198; c[10] = 302; c[11] = 202; c[12] = 298; c[13] = 202;
  commande(0x8000);
  REG16(TAMPON + (200 * 512 + 300) * 2) = 0;
  PTMR_ = 1;
  avant = REG16(TAMPON + (200 * 512 + 300) * 2);
  for (i = 0; i < 8000000; i++) if (EDSR_ & 2) break;
  apres = REG16(TAMPON + (200 * 512 + 300) * 2);
  bm_verifie("POINT PAS ENCORE TRACE", 0, avant);
  bm_verifie("POINT TRACE APRES CEF", couleur, apres);
}

void tests_trace(void) {
  // genre, mode de tracé (CMDPMOD), nombre de figures, zone des sommets
  static const struct { const char *nom; u8 genre, n; u16 pmod; s16 x0, y0, x1, y1; } s[] = {
    {"V1 LIGNES", 0, 16, 0x00C0, 0, 0, 319, 223},
    {"V1 LIGNES GOURAUD", 0, 16, 0x00C4, 0, 0, 319, 223},
    {"V1 POLYLIGNES", 1, 6, 0x00C0, 0, 0, 319, 223},
    {"V1 POLYGONES", 2, 6, 0x00C0, 0, 0, 319, 223},
    {"V1 POLYGONES GOURAUD", 2, 6, 0x00C4, 0, 0, 319, 223},
    {"V1 POLYGONES DEMI TRANSP", 2, 6, 0x00C3, 0, 0, 319, 223},
    {"V1 POLYGONES OMBRE", 2, 6, 0x00C1, 0, 0, 319, 223},
    {"V1 POLYGONES DEBORDANTS", 2, 6, 0x00C0, -200, -150, 520, 380},
    {"V1 POLYGONES MAILLAGE", 2, 6, 0x01C0, 0, 0, 319, 223},
    {"V1 DEFORMES MODE 0", 3, 5, 0x0000, 0, 0, 319, 223},
    {"V1 DEFORMES MODE 1", 3, 5, 0x0008, 0, 0, 319, 223},
    {"V1 DEFORMES MODE 2", 3, 5, 0x0010, 0, 0, 319, 223},
    {"V1 DEFORMES MODE 3", 3, 5, 0x0018, 0, 0, 319, 223},
    {"V1 DEFORMES MODE 4", 3, 5, 0x0020, 0, 0, 319, 223},
    {"V1 DEFORMES MODE 5", 3, 5, 0x0028, 0, 0, 319, 223},
    {"V1 DEFORMES SPD ECD", 3, 5, 0x00E8, 0, 0, 319, 223},
    {"V1 DEFORMES GOURAUD", 3, 5, 0x002C, 0, 0, 319, 223},
    {"V1 DEFORMES DEMI LUMIN", 3, 5, 0x002A, 0, 0, 319, 223},
    {"V1 DEFORMES DEMI TRANSP", 3, 5, 0x002B, 0, 0, 319, 223},
    {"V1 DEFORMES GOURAUD TRANSP", 3, 5, 0x002F, 0, 0, 319, 223},
    {"V1 DEFORMES HSS", 3, 5, 0x1028, 0, 0, 319, 223},
    {"V1 DEFORMES PETITS", 3, 8, 0x0028, 100, 60, 180, 140},
    {"V1 DEFORMES DEBORDANTS", 3, 5, 0x0028, -200, -150, 520, 380},
    {"V1 DEFORMES SANS PRECLIP", 3, 5, 0x0828, -200, -150, 520, 380},
    {"V1 DEFORMES MAILLAGE", 3, 5, 0x0128, 0, 0, 319, 223},
    {"V1 DEFORMES DECOUPE INT", 3, 5, 0x0428, 0, 0, 319, 223},
    {"V1 DEFORMES DECOUPE EXT", 3, 5, 0x0628, 0, 0, 319, 223},
    {"V1 DEFORMES MSB ON", 3, 5, 0x8028, 0, 0, 319, 223},
    {"V1 AGRANDIS SOMMET C", 4, 5, 0x0028, 0, 0, 319, 223},
    {"V1 AGRANDIS MODE 0", 4, 5, 0x0000, 0, 0, 319, 223},
    {"V1 AGRANDIS ZOOM", 5, 5, 0x0028, 20, 20, 300, 200},
    {"V1 AGRANDIS ZOOM HSS", 5, 5, 0x1028, 20, 20, 300, 200},
    {"V1 AGRANDIS GOURAUD", 4, 5, 0x002C, 0, 0, 319, 223},
    {"V1 NORMAUX", 6, 8, 0x0028, -20, -20, 300, 200},
    {"V1 NORMAUX MODE 1", 6, 8, 0x0008, -20, -20, 300, 200},
  };
  unsigned k;
  int i;
  bm_section("VDP1 TRACE QUELCONQUE");
  textures();
  for (k = 0; k < sizeof s / sizeof s[0]; k++) {
    // découpe utilisateur au milieu de l'écran pour les scènes qui la demandent, plein écran sinon
    if (s[k].pmod & 0x0400) debut_liste(60, 40, 259, 183, 0, 0);
    else debut_liste(0, 0, 319, 223, 0, 0);
    for (i = 0; i < s[k].n; i++) figure(s[k].genre, s[k].pmod, s[k].x0, s[k].y0, s[k].x1, s[k].y1);
    scene(s[k].nom);
  }
  // double entrelacement (FBCR : DIE, DIL) : le VDP1 ne trace que les lignes paires ou impaires
  {
    static const struct { const char *nom; u8 genre, n; u16 pmod, fbcr; } e[] = {
      {"V1 ENTRELACE POLYGONES DIL0", 2, 6, 0x00C0, 0x08}, {"V1 ENTRELACE POLYGONES DIL1", 2, 6, 0x00C0, 0x0C},
      {"V1 ENTRELACE DEFORMES DIL0", 3, 5, 0x0028, 0x08}, {"V1 ENTRELACE DEFORMES DIL1", 3, 5, 0x0028, 0x0C},
      {"V1 ENTRELACE LIGNES DIL1", 0, 16, 0x00C0, 0x0C},
    };
    for (k = 0; k < sizeof e / sizeof e[0]; k++) {
      debut_liste(0, 0, 319, 223, 0, 0);
      for (i = 0; i < e[k].n; i++) figure(e[k].genre, e[k].pmod, 0, 0, 319, 223);
      fbcr_entrelace = e[k].fbcr;
      scene(e[k].nom);
      fbcr_entrelace = 0;
    }
  }
  // mode rotation (TVMR = 3 : tampon de 512 x 512 points de 8 bits) et 8 bits seul (TVMR = 1) ; la
  // comparaison porte sur les mots bruts du tampon
  {
    static const struct { const char *nom; u8 genre, n; u16 pmod, tvmr; } r[] = {
      {"V1 ROTATION POLYGONES", 2, 6, 0x00C0, 3}, {"V1 ROTATION DEFORMES 256C", 3, 5, 0x0020, 3},
      {"V1 ROTATION LIGNES", 0, 16, 0x00C0, 3}, {"V1 8 BITS DEFORMES 256C", 3, 5, 0x0020, 1},
      // TVM = 2 : rotation en 16 bits (512 x 256) ; TVM = 4 : HDTV (16 bits, 512 x 256)
      {"V1 ROTATION16 POLYGONES", 2, 6, 0x00C0, 2}, {"V1 ROTATION16 DEFORMES", 3, 5, 0x0028, 2},
      {"V1 HDTV POLYGONES", 2, 6, 0x00C0, 4}, {"V1 HDTV DEFORMES", 3, 5, 0x0028, 4},
    };
    for (k = 0; k < sizeof r / sizeof r[0]; k++) {
      tvmr_mode = r[k].tvmr;
      debut_liste(0, 0, 511, r[k].tvmr == 3 ? 511 : 255, 0, 0);   // HDTV : 512 x 256 aussi
      for (i = 0; i < r[k].n; i++) figure(r[k].genre, r[k].pmod, 0, 0, 500, r[k].tvmr == 3 ? 500 : 250);
      scene(r[k].nom);
      tvmr_mode = 0;
    }
  }

  lecture_pendant_trace();

  // durées de tracé (V1-5)
  {
    // genre : comme figure(), 9 polygone plein écran ; 10 commandes sautées (JP = 100 : lues, pas tracées) ;
    // 11 sauts (JP = 101, saut à l'adresse de CMDLINK) ; 12 appels (JP = 110) d'un sous-programme qui
    // trace un petit polygone et revient (JP = 011) ; 13 sprite normal de 8 x 8, 14 polygone de 8 x 8,
    // 15 ligne de 8 points, 16 sprite déformé de 8 x 8, en quadrillage
    static const struct { const char *nom; u8 genre; u16 n; u16 pmod; s16 x0, y0, x1, y1; u16 tvmr, fbcr; } d[] = {
      {"D POLYGONES PLEIN ECRAN", 9, 4, 0x00C0, 0, 0, 0, 0}, {"D PETITS POLYGONES", 2, 60, 0x00C0, 100, 60, 140, 90},
      {"D POLYGONES DEMI TRANSP", 9, 4, 0x00C3, 0, 0, 0, 0}, {"D POLYGONES GOURAUD", 9, 4, 0x00C4, 0, 0, 0, 0},
      {"D LIGNES", 0, 60, 0x00C0, 0, 0, 319, 223}, {"D SPRITES NORMAUX", 6, 30, 0x0028, 0, 0, 250, 160},
      {"D AGRANDIS", 4, 10, 0x0028, 0, 0, 319, 223}, {"D DEFORMES", 3, 10, 0x0028, 0, 0, 319, 223},
      {"D DEFORMES 16 COULEURS", 3, 10, 0x0000, 0, 0, 319, 223},
      // modes de couleur, calculs de couleur (lecture du tampon), maillage, HSS, MSB, découpes
      {"D SPRITES TABLE 16 COUL", 6, 30, 0x0008, 0, 0, 250, 160}, {"D SPRITES 64 COULEURS", 6, 30, 0x0010, 0, 0, 250, 160},
      {"D SPRITES 256 COULEURS", 6, 30, 0x0020, 0, 0, 250, 160}, {"D SPRITES MAILLAGE", 6, 30, 0x0128, 0, 0, 250, 160},
      {"D SPRITES OMBRE", 6, 30, 0x0029, 0, 0, 250, 160}, {"D SPRITES DEMI LUMINANCE", 6, 30, 0x002A, 0, 0, 250, 160},
      {"D SPRITES DEMI TRANSP", 6, 30, 0x002B, 0, 0, 250, 160}, {"D SPRITES MSB", 6, 30, 0x8028, 0, 0, 250, 160},
      {"D DEFORMES HSS", 3, 10, 0x1028, 0, 0, 319, 223}, {"D AGRANDIS POINT DE ZOOM", 5, 20, 0x0028, 0, 0, 250, 160},
      {"D POLYLIGNES", 1, 40, 0x00C0, 0, 0, 319, 223}, {"D DEFORMES DEBORDANTS", 3, 10, 0x0028, -300, -200, 600, 400},
      {"D DEFORMES SANS PRE-DECOUPE", 3, 10, 0x0828, -300, -200, 600, 400}, {"D DEFORMES HORS ECRAN", 3, 40, 0x0028, 400, 300, 700, 500},
      {"D SPRITES FENETRE UTIL", 6, 30, 0x0428, 0, 0, 250, 160},
      // parcours de la liste
      {"D COMMANDES SAUTEES", 10, 400, 0x00C0, 0, 0, 0, 0}, {"D SAUTS", 11, 400, 0x00C0, 0, 0, 0, 0},
      {"D APPELS ET RETOURS", 12, 200, 0x00C0, 0, 0, 0, 0},
      // modes du tampon : 8 bits, rotation (8 et 16 bits), HDTV, double entrelacement
      {"D 8 BITS POLYGONES", 9, 4, 0x00C0, 0, 0, 0, 0, 1, 0}, {"D 8 BITS SPRITES 256C", 6, 30, 0x0020, 0, 0, 450, 200, 1, 0},
      {"D ROTATION POLYGONES", 9, 4, 0x00C0, 0, 0, 0, 0, 3, 0}, {"D ROTATION DEFORMES 256C", 3, 10, 0x0020, 0, 0, 500, 500, 3, 0},
      {"D ROTATION16 DEFORMES", 3, 10, 0x0028, 0, 0, 500, 250, 2, 0}, {"D HDTV DEFORMES", 3, 10, 0x0028, 0, 0, 500, 250, 4, 0},
      {"D ENTRELACE POLYGONES", 9, 4, 0x00C0, 0, 0, 0, 0, 0, 0x08}, {"D ENTRELACE DEFORMES", 3, 10, 0x0028, 0, 0, 319, 223, 0, 0x0C},
      // coût fixe d'une commande, Gouraud compris : 1000 très petites figures, sans puis avec Gouraud
      {"D 1000 SPRITES 8X8", 13, 1000, 0x00E8, 0, 0, 0, 0}, {"D 1000 SPRITES 8X8 GOURAUD", 13, 1000, 0x00EC, 0, 0, 0, 0},
      {"D 1000 POLYGONES 8X8", 14, 1000, 0x00C0, 0, 0, 0, 0}, {"D 1000 POLYGONES 8X8 GOURAUD", 14, 1000, 0x00C4, 0, 0, 0, 0},
      {"D 1000 DEFORMES 8X8", 16, 1000, 0x00E8, 0, 0, 0, 0}, {"D 1000 DEFORMES 8X8 GOURAUD", 16, 1000, 0x00EC, 0, 0, 0, 0},
      {"D SPRITES GOURAUD", 6, 30, 0x002C, 0, 0, 250, 160}, {"D DEFORMES GOURAUD", 3, 10, 0x002C, 0, 0, 319, 223},
      {"D 1000 LIGNES DE 8", 15, 1000, 0x00C0, 0, 0, 0, 0}, {"D 1000 LIGNES DE 8 GOURAUD", 15, 1000, 0x00C4, 0, 0, 0, 0},
    };
    unsigned k2;
    bm_section("VDP1 DUREES");
    {
      // relevé : tics du compteur libre par image (attendu vers 56 000 à φ = 26,87 MHz)
      u32 tot = 0, j;
      u16 av, tt;
      TCR_ = 0;
      while (!(REG16(0x25F80004) & 8)) {}
      while (REG16(0x25F80004) & 8) {}
      av = frc();
      for (j = 0; j < 2; j++) {
        while (!(REG16(0x25F80004) & 8)) { tt = frc(); tot += (u16)(tt - av); av = tt; }
        while (REG16(0x25F80004) & 8) { tt = frc(); tot += (u16)(tt - av); av = tt; }
      }
      // une image NTSC = 263 lignes de 427 points de 4 φ (449 204 φ, 56 150 tics à φ/8) ; 313 lignes en PAL,
      // 455 points en horloge 352 (bm_tics_nominaux)
      bm_ref("SH2 FRT");
      { u32 nom_ = bm_tics_nominaux();
        bm_verifie("FRT TICS PAR IMAGE A 1 %", 1, (u32)(tot / 2 >= nom_ - nom_ / 100 && tot / 2 <= nom_ + nom_ / 100)); }
      bm_releve("FRT TICS PAR IMAGE", tot / 2);
      tics_image = tot / 2;
    }
    for (k2 = 0; k2 < sizeof d / sizeof d[0]; k2++) {
      const int lx = d[k2].tvmr ? 511 : 319, ly = d[k2].tvmr == 3 ? 511 : d[k2].tvmr ? 255 : 223;
      tvmr_mode = d[k2].tvmr;
      fbcr_entrelace = d[k2].fbcr;
      debut_liste(0, 0, lx, ly, 0, 0);
      if (d[k2].genre == 12) {                            // sous-programme en 0F000H : petit polygone, retour
        volatile u16 *c = (volatile u16 *)(VRAM1 + 0xF000);
        for (i = 0; i < 16; i++) c[i] = 0;
        c[0] = 0x3004; c[2] = 0x00C0; c[3] = 0x8421;
        c[6] = 10; c[7] = 10; c[8] = 20; c[9] = 10; c[10] = 20; c[11] = 20; c[12] = 10; c[13] = 20;
      }
      for (i = 0; i < d[k2].n; i++) {
        volatile u16 *c;
        if (d[k2].genre == 9) {                           // polygone plein écran
          c = commande(4);
          c[2] = d[k2].pmod; c[3] = (u16)(hasard() | 0x8000);
          c[6] = 0; c[7] = 0; c[8] = (u16)lx; c[9] = 0; c[10] = (u16)lx; c[11] = (u16)ly; c[12] = 0; c[13] = (u16)ly;
          c[14] = (u16)((TABLES + (hasard() & 0xFF) * 8) / 8);
        } else if (d[k2].genre >= 13) {
          static const u16 comm[4] = {0, 4, 6, 2};
          const u16 x = (u16)((i % 40) * 8), y = (u16)((i / 40) * 8);
          c = commande(comm[d[k2].genre - 13]);
          c[2] = d[k2].pmod; c[3] = (u16)(hasard() | 0x8000);
          c[4] = TEXTURES / 8; c[5] = 0x0108;             // 8 x 8 points (sprite)
          c[6] = x; c[7] = y; c[8] = (u16)(x + 7); c[9] = y;
          c[10] = (u16)(x + 7); c[11] = (u16)(y + 7); c[12] = x; c[13] = (u16)(y + 7);
          c[14] = (u16)((TABLES + (hasard() & 0xFF) * 8) / 8);
        } else if (d[k2].genre >= 10) {
          // 10 : polygone plein écran sauté ; 11 : sauté avec saut vers la commande suivante ; 12 : appel
          static const u16 ctrl[3] = {0x4004, 0x5004, 0x6004};
          c = commande(ctrl[d[k2].genre - 10]);
          c[2] = d[k2].pmod; c[3] = 0x801F;
          c[6] = 0; c[7] = 0; c[8] = 319; c[9] = 0; c[10] = 319; c[11] = 223; c[12] = 0; c[13] = 223;
          c[1] = (u16)(d[k2].genre == 12 ? 0xF000 / 8 : (n_cmd * 32) / 8);   // CMDLINK : adresse / 8
        } else figure(d[k2].genre, d[k2].pmod, d[k2].x0, d[k2].y0, d[k2].x1, d[k2].y1);
      }
      scene_duree(d[k2].nom);
      tvmr_mode = 0;
      fbcr_entrelace = 0;
    }
    effacement_vblank();
  }
}
