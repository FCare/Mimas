// Mémoire sauvegardée interne (32 Ko sur le bus de 16 bits, 180000H à 1FFFFFH) : un octet par mot, aux
// adresses impaires. Pas de manuel dans les sources : Mednafen (ss.cpp, Backup RAM) et le cœur MiSTer
// (Saturn.sv, SRAM : mots de 16 bits dont l'octet bas porte la donnée) s'accordent sur l'octet bas ; Mednafen
// rend FFH dans l'octet haut et ignore les écritures d'octet aux adresses paires. Un accès de 32 bits passe
// en deux accès de 16 bits (mot haut à l'adresse, mot bas à l'adresse + 2). Les octets touchés sont remis
// en place à la fin (la mémoire peut être celle d'un vrai fichier de sauvegarde).
#include "banc.h"

#define BRAM 0x20180000u                 // zone sans cache
#define ESSAI (BRAM + 0xFF00u)          // vers la fin des 32 Ko (64 Ko d'adresses)

// Bibliothèque de sauvegarde du BIOS (celle des jeux) : BUP_Init (pointeur en 06000358H), puis la table de
// fonctions (pointeur en 06000354H : sélection de partition, formatage, état, écriture, lecture, suppression,
// répertoire, vérification). Disposition de libyaul (bup.c, bup.h) et de SGL (sega_bup.h). Un fichier est
// écrit, relu, vérifié, listé puis supprimé, dans la mémoire interne (0) et dans la cartouche (1) ; une
// mémoire non formatée est formatée (elle ne contient alors rien). Les fichiers de sauvegarde de kronos-run
// sont propres au disque de test (banc.bkr, banc-ext*.ram).
struct bup_cfg { u16 device; u16 partitions; };   // SGL : BupConfig (unit_id, partition)
struct bup_rep { char nom[12]; char commentaire[11]; u8 langue; u32 date; u32 taille; u16 blocs; };
struct bup_etat { u32 total, blocs_total, bloc, libre, blocs_libres, fichiers; };
typedef s32 (*bup_sel_t)(s32, u16);
typedef s32 (*bup_fmt_t)(s32);
typedef s32 (*bup_stat_t)(s32, u32, struct bup_etat *);
typedef s32 (*bup_ecr_t)(s32, struct bup_rep *, const void *, u8);
typedef s32 (*bup_lec_t)(s32, const char *, void *);
typedef s32 (*bup_sup_t)(s32, const char *);
typedef s32 (*bup_dir_t)(s32, const char *, u16, struct bup_rep *);
typedef s32 (*bup_ver_t)(s32, const char *, const void *);
#define BUP_LIB  ((u32 *)0x002D0000u)    // 16 Ko de bibliothèque, mémoire basse (libre au-dessus des états de scène)
#define BUP_TRAV ((u32 *)0x002D4000u)    // 8 Ko de travail

static void bup_fichier(u32 *tab, s32 dev, const char *quoi) {
  static u8 donnees[256], relu[256];
  struct bup_rep rep, liste[4];
  struct bup_etat etat;
  char nom[28];
  u32 i, n, k;
  s32 st;
  for (i = 0; quoi[i]; i++) nom[i] = quoi[i];
  nom[i] = 0;
  for (k = 0; k < 256; k++) { donnees[k] = (u8)(k * 13 + 7); relu[k] = 0; }
  ((bup_sel_t)tab[1])(dev, 0);
  st = ((bup_stat_t)tab[3])(dev, 256, &etat);
  if (st == 2) { ((bup_fmt_t)tab[2])(dev); st = ((bup_stat_t)tab[3])(dev, 256, &etat); }   // non formatée
  nom[i] = 0;
  for (n = 0; n < 12; n++) rep.nom[n] = "KRONOS_BANC"[n];
  for (n = 0; n < 11; n++) rep.commentaire[n] = "BANC MATER"[n];
  rep.langue = 1; rep.date = 0; rep.taille = 256; rep.blocs = 0;
  { const char *s = " ETAT"; for (n = 0; s[n]; n++) nom[i + n] = s[n]; nom[i + n] = 0; }
  bm_verifie(nom, 0, (u32)st);
  { const char *s = " ECRITURE"; for (n = 0; s[n]; n++) nom[i + n] = s[n]; nom[i + n] = 0; }
  bm_verifie(nom, 0, (u32)((bup_ecr_t)tab[4])(dev, &rep, donnees, 0));
  { const char *s = " LECTURE"; for (n = 0; s[n]; n++) nom[i + n] = s[n]; nom[i + n] = 0; }
  st = ((bup_lec_t)tab[5])(dev, "KRONOS_BANC", relu);
  for (n = 0; n < 256; n++) if (relu[n] != donnees[n]) break;
  bm_verifie(nom, 256, st == 0 ? n : 0x1000u + (u32)st);
  { const char *s = " VERIFICATION"; for (n = 0; s[n]; n++) nom[i + n] = s[n]; nom[i + n] = 0; }
  bm_verifie(nom, 0, (u32)((bup_ver_t)tab[8])(dev, "KRONOS_BANC", donnees));
  { const char *s = " REPERTOIRE"; for (n = 0; s[n]; n++) nom[i + n] = s[n]; nom[i + n] = 0; }
  st = ((bup_dir_t)tab[7])(dev, "KRONOS_BANC", 4, liste);
  bm_verifie(nom, 1, (u32)st);
  { const char *s = " TAILLE"; for (n = 0; s[n]; n++) nom[i + n] = s[n]; nom[i + n] = 0; }
  bm_verifie(nom, 256, st >= 1 ? liste[0].taille : 0);
  { const char *s = " SUPPRESSION"; for (n = 0; s[n]; n++) nom[i + n] = s[n]; nom[i + n] = 0; }
  bm_verifie(nom, 0, (u32)((bup_sup_t)tab[6])(dev, "KRONOS_BANC"));
  { const char *s = " SUPPRIME"; for (n = 0; s[n]; n++) nom[i + n] = s[n]; nom[i + n] = 0; }
  bm_verifie(nom, 5, (u32)((bup_lec_t)tab[5])(dev, "KRONOS_BANC", relu));      // 5 : pas trouvé
}

static void bup_bios(void) {
  struct bup_cfg cfg[3];
  u32 *tab, i;
  bm_ref("BIOS BUP");
  for (i = 0; i < 3; i++) { cfg[i].device = 0; cfg[i].partitions = 0; }
  REG8(0x20100063) = 1; REG8(0x2010001F) = 0x1A;             // RESDISA, comme libyaul autour des appels
  while (REG8(0x20100063) & 1) {}
  ((void (*)(u32 *, u32 *, struct bup_cfg *))REG32(0x06000358))(BUP_LIB, BUP_TRAV, cfg);
  tab = (u32 *)REG32(0x06000354);
  bm_verifie("BUP INTERNE BRANCHE", 1, (u32)cfg[0].device);
  bup_fichier(tab, 0, "BUP INTERNE");
  if (cfg[1].device) bup_fichier(tab, 1, "BUP CARTOUCHE");
  // persistance d'un lancement à l'autre : le fichier KRONOS_PERS, laissé par le lancement précédent dans la
  // mémoire interne (fichier banc.bkr de kronos-run), doit se relire ; puis on le réécrit. Au tout premier
  // lancement il n'existe pas : relevé seulement.
  {
    static u8 pers[64], lu[64];
    struct bup_rep rep;
    u32 k;
    s32 st;
    for (k = 0; k < 64; k++) { pers[k] = (u8)(0xC0 ^ k); lu[k] = 0; }
    st = ((bup_lec_t)tab[5])(0, "KRONOS_PERS", lu);
    if (st == 0) {
      for (k = 0; k < 64; k++) if (lu[k] != pers[k]) break;
      bm_verifie("BUP PERSISTANCE ENTRE LANCEMENTS", 64, k);
    } else bm_releve("BUP PERSISTANCE : PREMIER LANCEMENT", (u32)st);
    for (k = 0; k < 12; k++) rep.nom[k] = "KRONOS_PERS"[k];
    for (k = 0; k < 11; k++) rep.commentaire[k] = "PERSISTANT"[k];
    rep.langue = 1; rep.date = 0; rep.taille = 64; rep.blocs = 0;
    bm_verifie("BUP PERSISTANCE : ECRITURE", 0, (u32)((bup_ecr_t)tab[4])(0, &rep, pers, 0));
  }
  REG8(0x20100063) = 1; REG8(0x2010001F) = 0x19;             // RESENAB
  while (REG8(0x20100063) & 1) {}
}

void tests_sauvegarde(void) {
  u8 sauve[16];
  u32 i, v;
  bm_section("MEMOIRE SAUVEGARDEE");
  bm_ref("BRAM MEDNAFEN");
  for (i = 0; i < 16; i++) sauve[i] = REG8(ESSAI + i * 2 + 1);
  // octet aux adresses impaires : écrit et relu
  REG8(ESSAI + 1) = 0x5A;
  bm_verifie("BRAM OCTET IMPAIR", 0x5A, REG8(ESSAI + 1));
  // octet pair : relu FFH, et son écriture ne change rien
  bm_verifie("BRAM OCTET PAIR RELU FF", 0xFF, REG8(ESSAI));
  REG8(ESSAI + 2) = 0x11;
  bm_verifie("BRAM ECRITURE PAIRE IGNOREE", sauve[1], REG8(ESSAI + 3));
  // mot : l'octet bas est rangé, l'octet bas relu
  REG16(ESSAI + 4) = 0x12AB;
  bm_verifie("BRAM MOT ECRIT : OCTET BAS", 0xAB, REG8(ESSAI + 5));
  bm_verifie("BRAM MOT RELU : OCTET BAS", 0xAB, REG16(ESSAI + 4) & 0xFF);
  bm_verifie("BRAM MOT RELU : OCTET HAUT FF", 0xFF00, REG16(ESSAI + 4) & 0xFF00);
  // 32 bits : deux mots
  REG32(ESSAI + 8) = 0x11223344u;
  bm_verifie("BRAM LONG ECRIT : PREMIER", 0x22, REG8(ESSAI + 9));
  bm_verifie("BRAM LONG ECRIT : SECOND", 0x44, REG8(ESSAI + 11));
  v = REG32(ESSAI + 8);
  bm_verifie("BRAM LONG RELU", 0x00220044u, v & 0x00FF00FFu);
  // le contenu reste au rang (adresse >> 1) : l'octet 1 est l'octet impair suivant
  REG8(ESSAI + 13) = 0xC3;
  bm_verifie("BRAM RANG SUIVANT", 0xC3, REG16(ESSAI + 12) & 0xFF);
  for (i = 0; i < 16; i++) REG8(ESSAI + i * 2 + 1) = sauve[i];
  bup_bios();
}
