// Tranche V2-11 : registres du VDP2 que le programme lit (manuel VDP2, chapitre 2 : TVSTAT, HCNT,
// VCNT, VRSIZE). Le manuel dit ce que montrent les drapeaux mais pas toujours les valeurs exactes des
// compteurs : ils viennent du cœur MiSTer (référence prioritaire) ; ce qu'aucune source ne fixe est relevé
// sans verdict.
#include "banc.h"

#define R_EXTEN REG16(0x25F80002)
#define R_TVSTAT REG16(0x25F80004)
#define R_VRSIZE REG16(0x25F80006)
#define R_HCNT REG16(0x25F80008)
#define R_VCNT REG16(0x25F8000A)

// Lit les compteurs : la lecture d'EXTEN les verrouille quand EXLTEN vaut 0 (chapitre 2, EXTEN).
static u16 vcnt(void) { (void)R_EXTEN; return R_VCNT & 0x3FF; }
static u16 hcnt(void) { (void)R_EXTEN; return R_HCNT & 0x3FF; }

// Nombre de débuts de retour horizontal (HBLANK de 0 à 1) entre la fin du retour vertical et le
// suivant (lignes affichées), ou d'un début de retour vertical au suivant (lignes de l'image).
static u32 lignes(int image) {
  u32 n = 0;
  u16 avant, s;
  if (image) {
    while (R_TVSTAT & 8) {}
    while (!(R_TVSTAT & 8)) {}                    // entrée dans le retour vertical
    avant = R_TVSTAT & 4;
    while (R_TVSTAT & 8) { s = R_TVSTAT; if ((s & 4) && !avant) n++; avant = s & 4; }
    while (!(R_TVSTAT & 8)) { s = R_TVSTAT; if ((s & 4) && !avant) n++; avant = s & 4; }
  } else {
    while (!(R_TVSTAT & 8)) {}
    while (R_TVSTAT & 8) {}                       // sortie du retour vertical
    avant = R_TVSTAT & 4;
    while (!(R_TVSTAT & 8)) { s = R_TVSTAT; if ((s & 4) && !avant) n++; avant = s & 4; }
  }
  return n;
}

static void compteurs(const char *suffixe_ligne, u16 lignes_affichees, u16 total) {
  char nom[28];
  int i, j;
  u16 v, vmax = 0, dmax = 0;
  static const char *noms[5] = {"LIGNES AFFICHEES ", "LIGNES PAR IMAGE ", "VCNT ENTREE VBLANK ", "VCNT SORTIE VBLANK ", "VCNT MAX AFFICHAGE "};
  u32 val[5], att[5];
  val[0] = lignes(0); att[0] = lignes_affichees;
  val[1] = lignes(1); att[1] = total;
  {
    // débuts de HBLANK pendant le retour vertical seul
    u32 n = 0;
    u16 avant, t;
    while (R_TVSTAT & 8) {}
    while (!(R_TVSTAT & 8)) {}
    avant = R_TVSTAT & 4;
    while (R_TVSTAT & 8) { t = R_TVSTAT; if ((t & 4) && !avant) n++; avant = t & 4; }
    for (j = 0; "HBLANK DANS VBLANK "[j]; j++) nom[j] = "HBLANK DANS VBLANK "[j];
    { int k; for (k = 0; suffixe_ligne[k] && j < 27; k++) nom[j++] = suffixe_ligne[k]; }
    nom[j] = 0;
    // le retour horizontal continue pendant le retour vertical (2, HBLANK) ; 263 lignes selon MiSTer
    bm_verifie(nom, (u32)(total - lignes_affichees), n);
  }
  while (R_TVSTAT & 8) {}
  while (!(R_TVSTAT & 8)) {}
  val[2] = vcnt(); att[2] = lignes_affichees;
  while (R_TVSTAT & 8) { v = vcnt(); if (v > vmax) vmax = v; }
  val[3] = vcnt(); att[3] = 0;
  while (!(R_TVSTAT & 8)) { v = vcnt(); if (v > dmax && !(R_TVSTAT & 8)) dmax = v; }
  val[4] = dmax; att[4] = (u32)(lignes_affichees - 1);
  for (i = 0; i < 5; i++) {
    for (j = 0; noms[i][j]; j++) nom[j] = noms[i][j];
    { int k; for (k = 0; suffixe_ligne[k] && j < 27; k++) nom[j++] = suffixe_ligne[k]; }
    nom[j] = 0;
    // valeurs du cœur MiSTer : 263 lignes, compteur V égal au numéro de ligne, bords des drapeaux
    bm_verifie(nom, att[i], val[i]);
  }
  for (j = 0; "VCNT MAX VBLANK "[j]; j++) nom[j] = "VCNT MAX VBLANK "[j];
  { int k; for (k = 0; suffixe_ligne[k] && j < 27; k++) nom[j++] = suffixe_ligne[k]; }
  nom[j] = 0;
  bm_releve(nom, vmax);                           // MiSTer : le compteur saute de ECH à 1E6H et finit à 1FFH
}

void tests_registres(void) {
  u16 s, h, hmax = 0;
  int i;
  bm_section("REGISTRES LUS");
  bm_ref("VDP2 2 TVSTAT");
  attente_vblank();
  bm_verifie("TVSTAT VBLANK DEDANS", 8, R_TVSTAT & 8);
  while (R_TVSTAT & 8) {}
  bm_verifie("TVSTAT VBLANK DEHORS", 0, R_TVSTAT & 8);
  bm_verifie("TVSTAT ODD NON ENTRELACE", 2, R_TVSTAT & 2);
  while (!(R_TVSTAT & 4)) {}
  bm_verifie("TVSTAT HBLANK DEDANS", 4, R_TVSTAT & 4);
  while (R_TVSTAT & 4) {}
  bm_verifie("TVSTAT HBLANK DEHORS", 0, R_TVSTAT & 4);
  bm_releve("TVSTAT PAL", R_TVSTAT & 1);
  bm_releve("VRSIZE VERSION", R_VRSIZE & 15);
  // EXLTFG : le cœur MiSTer le met à 1 quand une lecture d'EXTEN verrouille les compteurs ;
  // le manuel dit seulement qu'une lecture de TVSTAT le remet à 0
  (void)R_TVSTAT;
  (void)R_EXTEN;
  s = R_TVSTAT;
  bm_verifie("EXLTFG APRES LECTURE EXTEN", 0x200, s & 0x200);
  bm_verifie("EXLTFG APRES LECTURE TVSTAT", 0, R_TVSTAT & 0x200);

  bm_ref("VDP2 2 HCNT VCNT");
  {
    u16 total = (R_TVSTAT & 1) ? 313 : 263;       // PAL : 313 lignes par image (cœur MiSTer)
    compteurs("224", 224, total);
    v2w(0x00, 0x8010);
    attente_vblank(); attente_vblank();
    compteurs("240", 240, total);
    if (R_TVSTAT & 1) {
      v2w(0x00, 0x8020);
      attente_vblank(); attente_vblank();
      compteurs("256", 256, total);
    }
  }
  v2w(0x00, 0x8000);
  attente_vblank(); attente_vblank();
  // compteur H : valeur au début du retour horizontal (relevé) et plus grande valeur
  while (R_TVSTAT & 8) {}
  while (R_TVSTAT & 4) {}
  while (!(R_TVSTAT & 4)) {}
  bm_releve("HCNT DEBUT HBLANK", hcnt());
  for (i = 0; i < 2000; i++) { h = hcnt(); if (h > hmax) hmax = h; }
  // MiSTer : 9 bits de compteur décalés d'un rang en 320 points, qui finit à 1FFH
  bm_verifie("HCNT MAX", 0x3FE, hmax);
  // durées d'une ligne (VDP2.sv de MiSTer : 427 points de 4 cycles en 320 points ; HBLANK du point 323,
  // HCT 143H, au point 2 de la ligne suivante : 106 points) : HBLANK compté au FRT (φ/8, 2 points par tic
  // en 320 points, horloge relevée par bm_tics_nominaux) ; HCNT au début et à la fin de HBLANK
  {
    u32 k, dans = 0, tour = 0, j;
    u16 a, b, f, hdeb, hfin;
    REG8(0xFFFFFE16) = 0;
    for (k = 0; k < 8; k++) {
      while (R_TVSTAT & 8) {}
      while (R_TVSTAT & 4) {}
      while (!(R_TVSTAT & 4)) {}
      a = (u16)((REG8(0xFFFFFE12) << 8) | REG8(0xFFFFFE13));
      while (R_TVSTAT & 4) {}
      b = (u16)((REG8(0xFFFFFE12) << 8) | REG8(0xFFFFFE13));
      while (!(R_TVSTAT & 4)) {}
      f = (u16)((REG8(0xFFFFFE12) << 8) | REG8(0xFFFFFE13));
      dans += (u16)(b - a); tour += (u16)(f - a);
    }
    dans = bm_tics_vers_reels(dans) / 8; tour = bm_tics_vers_reels(tour) / 8;
    j = bm_tics_nominaux() / ((R_TVSTAT & 1) ? 313u : 263u);     // tics nominaux par ligne
    bm_verifie("LIGNE : DUREE AU FRT", j, (tour + 2 >= j && tour <= j + 2) ? j : tour);
    bm_verifie("HBLANK : DUREE 106 POINTS", j * 106 / 427, (dans + 3 >= j * 106 / 427 && dans <= j * 106 / 427 + 3) ? j * 106 / 427 : dans);
    while (R_TVSTAT & 8) {}
    while (R_TVSTAT & 4) {}
    while (!(R_TVSTAT & 4)) {}
    hdeb = hcnt();
    while (R_TVSTAT & 4) {}
    hfin = hcnt();
    // à 24 points près (le temps de voir le drapeau puis de verrouiller le compteur)
    bm_verifie("HCNT AU DEBUT DE HBLANK", 0x286, (hdeb >= 0x286 && hdeb <= 0x286 + 48) ? 0x286 : hdeb);
    bm_verifie("HCNT A LA FIN DE HBLANK", 0x004, (hfin >= 0x004 && hfin <= 0x004 + 48) ? 0x004 : hfin);
  }
}
