// Manettes de tous types (ST-169, chapitre 3) : INTBACK des périphériques en mode 15 octets sur les deux
// ports, puis lecture des données selon le format du manuel, quel que soit ce qui est branché (kronos-run
// --manette1 / --manette2, multitap par option ; tests/materiel/manettes.sh joue chaque branchement).
// État de port (figures 3.11 à 3.20) : F0H rien, F1H un périphérique direct, 1nH multitap à n connecteurs ;
// identifiant de périphérique : type dans le quartet haut, taille des données dans le bas (FFH : connecteur
// vide). Au repos, d'après les tables du manuel : manette numérique (02H) 2 octets à FFH (bouton enfoncé =
// 0) ; périphérique analogique (1nH, manette 3D 16H, volant 13H) : 2 octets de boutons à FFH puis les axes
// (absolus, relevés) ; souris (E3H) : boutons à 0 (1 = enfoncé), déplacements et signes à 0.
#include "banc.h"

#define SMPC(r) REG8(0x20100000 + (r))

static u8 oreg[32 * 12];
static u32 oreg_lg = 32;
static const char *prefixe = "MANETTE P";

static u32 connecteur;   // rang dans l'adaptateur 6 joueurs (0 : branchement direct)
static void nom_fmt(char *d, const char *pre, u32 port, const char *suf, u32 id) {
  static const char hex[] = "0123456789ABCDEF";
  u32 i = 0, k;
  if (pre[0] == 'M' && pre[1] == 'A') pre = prefixe;
  for (k = 0; pre[k]; k++) d[i++] = pre[k];
  d[i++] = (char)('1' + port);
  if (connecteur) d[i++] = (char)('A' + connecteur - 1);
  d[i++] = ' ';
  d[i++] = hex[(id >> 4) & 15]; d[i++] = hex[id & 15];
  d[i++] = ' ';
  for (k = 0; suf[k] && i < 27; k++) d[i++] = suf[k];
  d[i] = 0;
}

// vérifie un périphérique dont l'identifiant est en oreg[p] ; rend la position suivante
static u32 peripherique(u32 port, u32 p) {
  char nom[28];
  u32 id = oreg[p], n = id & 15, k, ok;
  if (id == 0xFF) return p + 1;                  // connecteur vide
  nom_fmt(nom, "MANETTE P", port, "TAILLE", id);
  bm_verifie(nom, 1, (u32)(p + 1 + n <= oreg_lg));
  switch (id >> 4) {
    case 0x0:                                     // numérique
      for (ok = 1, k = 0; k < n; k++) ok &= oreg[p + 1 + k] == 0xFF;
      nom_fmt(nom, "MANETTE P", port, "REPOS", id);
      bm_verifie(nom, 1, ok);
      break;
    case 0x1:                                     // analogique : boutons, puis axes absolus
      nom_fmt(nom, "MANETTE P", port, "BOUTONS REPOS", id);
      bm_verifie(nom, 0xFFFF, (u32)((oreg[p + 1] << 8) | oreg[p + 2]));
      for (k = 2; k < n; k++) {
        char suf[6] = "AXE 0";
        suf[4] = (char)('0' + k - 2);
        nom_fmt(nom, "MANETTE P", port, suf, id);
        bm_releve(nom, oreg[p + 1 + k]);
      }
      break;
    case 0xE:                                     // souris
      for (ok = 1, k = 0; k < n; k++) ok &= oreg[p + 1 + k] == 0x00;
      nom_fmt(nom, "MANETTE P", port, "SOURIS REPOS", id);
      bm_verifie(nom, 1, ok);
      break;
    default:
      nom_fmt(nom, "MANETTE P", port, "TYPE INCONNU", id);
      bm_verifie(nom, 0, 1);
  }
  return p + 1 + n;
}

static void decode(void) {
  char nom[28];
  u32 p, k, port;
  connecteur = 0;
  for (p = 0, port = 0; port < 2 && p < oreg_lg; port++) {
    u32 st = oreg[p++];
    nom_fmt(nom, "MANETTE P", port, "ETAT DE PORT", st);
    bm_verifie(nom, 1, (u32)(st == 0xF0 || st == 0xF1 || (st >> 4) == 1));
    if (st == 0xF0) continue;
    if (st == 0xF1) { p = peripherique(port, p); continue; }
    if ((st >> 4) == 1)                                       // multitap : n connecteurs
      for (k = 0; k < (st & 15) && p < oreg_lg; k++) { connecteur = k + 1; p = peripherique(port, p); }
    connecteur = 0;
  }
}

// longueur des données d'un port à partir de p (état de port, puis périphériques) ; 0 si illisible
static u32 longueur_port(const u8 *f, u32 p, u32 lg) {
  u32 st, k, d = p;
  if (d >= lg) return 0;
  st = f[d++];
  if (st == 0xF0) return 1;
  if (st == 0xF1 || (st >> 4) == 1) {
    u32 n = st == 0xF1 ? 1 : (st & 15);
    for (k = 0; k < n; k++) {
      if (d >= lg) return 0;
      d += 1 + (f[d] == 0xFF ? 0 : (f[d] & 15));
    }
    return d <= lg ? d - p : 0;
  }
  return 0;
}

// INTBACK des périphériques seuls (ST-169, figures 3.3 et 3.4) : chaque paquet de 32 OREG est signalé par
// l'interruption du SMPC (IST bit 7 de la SCU) ; SR bit 6 (PDL) = premier paquet, bit 5 (NPE) = il reste
// des données. Suite : bit 7 de IREG0 inversé à chaque demande (manuel, « reversing », et Mednafen : 1 la
// première fois) ; arrêt : IREG0 bit 6 à 1 (casser = numéro du paquet après lequel on arrête, 0 : jamais).
#define IST REG32(0x25FE00A4)
static u8 flux[32 * 12];
static u8 sr_paq[12];
static u32 n_paq, fin_ok, apres_arret;
static u32 intback_paquets(u8 ireg1, u32 casser) {
  u32 lg = 0, i, t, cont = 0x80;
  n_paq = 0; fin_ok = 0; apres_arret = 0;
  while (SMPC(0x63) & 1) {}
  IST = ~0x80u;
  SMPC(0x01) = 0x00; SMPC(0x03) = ireg1; SMPC(0x05) = 0xF0;
  SMPC(0x63) = 1; SMPC(0x1F) = 0x10;
  for (;;) {
    for (t = 0; t < 4000000 && !(IST & 0x80); t++) {}
    if (!(IST & 0x80)) break;                               // plus de paquet
    IST = ~0x80u;
    sr_paq[n_paq] = SMPC(0x61);
    for (i = 0; i < 32; i++) flux[lg++] = SMPC(0x21 + i * 2);
    n_paq++;
    if (!(sr_paq[n_paq - 1] & 0x20) || n_paq == 12) break;
    if (casser && n_paq == casser) {
      SMPC(0x01) = 0x40;
      for (t = 0; t < 4000000 && (SMPC(0x63) & 1); t++) {}
      fin_ok = !(SMPC(0x63) & 1);
      for (t = 0; t < 2; t++) attente_vblank();
      apres_arret = (IST & 0x80) != 0;                      // aucun paquet après l'arrêt
      IST = ~0x80u;
      return lg;
    }
    SMPC(0x01) = (u8)cont;
    cont ^= 0x80;
  }
  for (t = 0; t < 4000000 && (SMPC(0x63) & 1); t++) {}
  fin_ok = !(SMPC(0x63) & 1);                                // SF retombe à la fin de la commande
  return lg;
}

// INTBACK en plusieurs paquets, mode 255 octets sur les deux ports (IREG1 5AH), puis arrêt après le premier
// paquet, puis mode 15 octets.
static void intback_multi(void) {
  u32 lg, l1, l2, total, attendu, k, ok, n_complet;
  static u8 copie[32 * 12];
  lg = intback_paquets(0x5A, 0);
  l1 = longueur_port(flux, 0, lg);
  l2 = l1 ? longueur_port(flux, l1, lg) : 0;
  total = l1 + l2;
  bm_verifie("INTBACK 255 FLUX LISIBLE", 1, (u32)(l1 != 0 && l2 != 0));
  attendu = total ? (total + 31) / 32 : 1;
  bm_releve("INTBACK 255 OCTETS", total);
  bm_verifie("INTBACK 255 PAQUETS", attendu, n_paq);
  for (ok = 1, k = 0; k < n_paq; k++)
    ok &= sr_paq[k] == (u8)(0x80 | (k == 0 ? 0x40 : 0) | (k + 1 < attendu ? 0x20 : 0) | 0x05);
  bm_verifie("INTBACK 255 SR PDL NPE", 1, ok);
  bm_verifie("INTBACK 255 SF A LA FIN", 1, fin_ok);
  for (k = 0; k < total; k++) copie[k] = flux[k];
  n_complet = n_paq;
  if (n_complet > 1) {
    intback_paquets(0x5A, 1);
    bm_verifie("INTBACK ARRET UN PAQUET", 1, n_paq);
    bm_verifie("INTBACK ARRET SF RETOMBE", 1, fin_ok);
    bm_verifie("INTBACK ARRET PLUS RIEN", 0, apres_arret);
    lg = intback_paquets(0x5A, 0);
    for (ok = lg >= total, k = 0; ok && k < total; k++) ok &= flux[k] == copie[k];
    bm_verifie("INTBACK APRES ARRET", 1, (u32)(ok && n_paq == n_complet));
  }
  // contenu du flux complet, périphérique par périphérique (noms « MULTI P... »)
  if (l1 && l2) {
    for (k = 0; k < total; k++) oreg[k] = copie[k];
    oreg_lg = total; prefixe = "MULTI P";
    decode();
    oreg_lg = 32; prefixe = "MANETTE P";
  }
  // mode 15 octets : la limite porte sur les données d'un périphérique (taille dans le quartet bas de son
  // identifiant, au plus 15 ; au-delà, octet de taille étendue en mode 255) : aucun des périphériques du
  // cœur n'en a plus, le flux est donc le même, en autant de paquets (Mednafen ne coupe rien non plus)
  lg = intback_paquets(0x0A, 0);
  for (ok = lg >= total, k = 0; ok && k < total; k++) ok &= flux[k] == copie[k];
  bm_verifie("INTBACK 15 MEME FLUX", 1, (u32)(ok && n_paq == n_complet));
  for (ok = 1, k = 0; k < n_paq; k++)
    ok &= sr_paq[k] == (u8)(0x80 | (k == 0 ? 0x40 : 0) | (k + 1 < n_paq ? 0x20 : 0));
  bm_verifie("INTBACK 15 SR PDL NPE", 1, ok);
}

// Optimisation du temps de collecte (ST-169, « Peripheral Data Collection Time Optimization ») : INTBACK
// état puis manettes lancé juste après V-BLANK-OUT, suite écrite aussitôt l'interruption d'état reçue,
// ligne de l'interruption des manettes. SMPC du cœur MiSTer simulé avec son programme
// (modele/smpc_mister/jeu.sh, NTSC) : avec optimisation (IREG1 08H), ligne 10 la première fois puis lignes
// 205 à 207 (V-BLANK-IN à 224) ; sans (0AH), toujours ligne 10. Mednafen : début à V-BLANK-IN moins la
// durée de collecte et 1,25 ms. Puis arrêt (IREG0 C0H, comme Jissen Mahjong) une fois les données rendues :
// SR reste tel quel (MiSTer : C0H, Mednafen pareil).
#define TVSTAT REG16(0x25F80004)
#define VCNT   REG16(0x25F8000A)
#define EXTEN  REG16(0x25F80002)
static u32 sr_apres_arret, vbl_apres;
static u32 ligne_manettes(u8 ireg1, u32 dans_vbl) {
  u32 t, l = 0x3FF;
  while (SMPC(0x63) & 1) {}
  while (TVSTAT & 8) {}
  while (!(TVSTAT & 8)) {}                                   // V-BLANK-IN
  if (!dans_vbl) while (TVSTAT & 8) {}                       // V-BLANK-OUT
  IST = ~0x80u;
  SMPC(0x01) = 0x01; SMPC(0x03) = ireg1; SMPC(0x05) = 0xF0;
  SMPC(0x63) = 1; SMPC(0x1F) = 0x10;
  for (t = 0; t < 4000000 && !(IST & 0x80); t++) {}          // interruption d'état
  IST = ~0x80u;
  SMPC(0x01) = 0x80;                                         // suite
  vbl_apres = 0;
  for (t = 0; t < 8000000 && !(IST & 0x80); t++) if (!(TVSTAT & 8)) vbl_apres = 1;   // interruption des manettes
  if (IST & 0x80) { (void)EXTEN; l = VCNT & 0x3FF; }
  IST = ~0x80u;
  SMPC(0x01) = 0xC0;                                         // arrêt après la fin
  for (t = 0; t < 4000000 && (SMPC(0x63) & 1); t++) {}
  sr_apres_arret = SMPC(0x61);
  return l;
}

// Avec optimisation, un INTBACK lancé pendant le retour vertical (MiSTer : ligne 240) rend les manettes
// vers la fin de l'image suivante (ligne 206), pas à V-BLANK-OUT ; sans, à V-BLANK-OUT (ligne 10).
static void intback_optimise(void) {
  u32 l0, l1, l2, n0, v0, v1;
  n0 = ligne_manettes(0x0A, 0);
  bm_releve("INTBACK SANS OPT LIGNE", n0);
  bm_verifie("INTBACK SANS OPT TOT", 1, (u32)(n0 < 40));
  bm_verifie("INTBACK ARRET APRES FIN SR", 0xC0, sr_apres_arret & 0xF0);
  l0 = ligne_manettes(0x08, 0);                              // la collecte précédente n'était pas optimisée
  l1 = ligne_manettes(0x08, 0);
  l2 = ligne_manettes(0x08, 0);
  bm_releve("INTBACK OPT LIGNE 1", l0);
  bm_releve("INTBACK OPT LIGNE 2", l1);
  bm_verifie("INTBACK OPT PREMIERE TOT", 1, (u32)(l0 < 40));
  bm_verifie("INTBACK OPT ENSUITE TARD", 1, (u32)(l1 >= 180 && l1 < 0x3FF && l2 >= 180 && l2 < 0x3FF));
  v0 = ligne_manettes(0x08, 1);
  v1 = vbl_apres;
  bm_releve("INTBACK OPT VBL LIGNE", v0);
  bm_verifie("INTBACK OPT VBL TARD", 1, (u32)(v1 && v0 >= 180 && v0 < 0x3FF));
  v0 = ligne_manettes(0x0A, 1);                              // à V-BLANK-OUT : en tête de l'image suivante
  bm_releve("INTBACK SANS OPT VBL LIGNE", v0);
  // VCNT en fin de retour vertical : 1D5H à 1FFH en NTSC (V-BLANK-OUT à la dernière ligne)
  bm_verifie("INTBACK SANS OPT VBL TOT", 1, (u32)(v0 < 40 || (v0 >= 0x1D5 && v0 < 0x3FF)));
}

void tests_manettes(void) {
  u32 i, k, l1, l2;
  bm_section("MANETTES");
  bm_ref("SMPC 3");
  while (SMPC(0x63) & 1) {}
  SMPC(0x01) = 0x00; SMPC(0x03) = 0x0A; SMPC(0x05) = 0xF0;   // périphériques seuls, 15 octets par port
  SMPC(0x63) = 1; SMPC(0x1F) = 0x10;
  for (k = 0; k < 4; k++) attente_vblank();
  for (i = 0; i < 32; i++) oreg[i] = SMPC(0x21 + i * 2);
  SMPC(0x01) = 0x40;                                         // fin
  for (k = 0; k < 2; k++) attente_vblank();
  // un seul paquet lu ici : si les deux ports n'y tiennent pas (adaptateurs pleins de manettes
  // analogiques), le contenu est vérifié sur le flux complet par intback_multi
  l1 = longueur_port(oreg, 0, 32);
  l2 = l1 ? longueur_port(oreg, l1, 32) : 0;
  if (l1 && l2) decode();
  else bm_releve("MANETTE PLUSIEURS PAQUETS", 1);
  intback_multi();
  intback_optimise();
}
