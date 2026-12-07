// Lecteur Video CD et Photo CD de Kronos : programme chargé par le module (module.c) depuis la ROM de la carte.
//
// Il prend toute la console : affichage par le VDP2 (interface dessinée sur NBG0 par gui.c, vidéo de la
// carte par l'écran externe EXBG ou photo à la place de NBG1), manette du port 1 par le SMPC, disque et
// carte par le bloc CD. Commandes : lecteur-vcd/LISEZMOI.md.
// Norme Video CD 2.0 : INFO.VCD au FAD 300, ENTRIES.VCD au FAD 301 ; pistes 2 et suivantes : MPEG-1
// système en secteurs mode 2 forme 2 (sous-mode vidéo 62H, son 64H).
// Commandes de la carte : guide Sega « CD communication interface (MPEG part) » ; mêmes réglages que la
// démonstration tests/mpeg/rom/mpeg.c, vérifiée sur la carte émulée.
#include "socle.h"
#include "gui.h"

u16 rep[4];

void *memset(void *d, int c, unsigned n) { u8 *p = d; while (n--) *p++ = (u8)c; return d; }
void *memcpy(void *d, const void *s, unsigned n) { u8 *p = d; const u8 *q = s; while (n--) *p++ = *q++; return d; }

#define TVSTAT REG16(0x25F80004)

static void attente_vblank(void) {
  while (TVSTAT & 8) {}
  while (!(TVSTAT & 8)) {}
}

// nombre sur n chiffres décimaux (sans fin de chaîne)
static void num(char *d, u32 v, int n) {
  while (n--) { d[n] = (char)('0' + v % 10); v /= 10; }
}

// boîte de message au milieu d'un écran de fond, sans retour
static void message(const char *t) {
  int w = gui_largeur(t, 2) + 40;
  gui_fond(0, 0, L_ECRAN, H_ECRAN);
  gui_arrondi(L_ECRAN / 2 - w / 2, 96, w, 44, 12, C_PANNEAU + 1);
  gui_texte_ombre(L_ECRAN / 2 - w / 2 + 20, 111, t, C_BLANC, 2);
  gui_maj(0, 0, L_ECRAN, H_ECRAN);
  for (;;) attente_vblank();
}

// ---------------------------------------------------------------- manette (port 1)
#define SMPC(r) REG8(0x20100000 + (r))
#define B_DROITE 0x8000
#define B_GAUCHE 0x4000
#define B_BAS    0x2000
#define B_HAUT   0x1000
#define B_START  0x0800
#define B_A      0x0400
#define B_C      0x0200
#define B_B      0x0100
#define B_R      0x0080
#define B_X      0x0040
#define B_Y      0x0020
#define B_Z      0x0010
#define B_L      0x0008

// INTBACK des périphériques (SMPC, manuel ST-169 chapitre 3), premier paquet seulement ; rend les
// boutons enfoncés de la première manette numérique ou analogique du port 1 (1 = enfoncé).
static u16 manette(void) {
  u32 t;
  u16 b = 0;
  for (t = 0; t < 400000 && (SMPC(0x63) & 1); t++) {}
  REG32(0x25FE00A4) = ~0x80u;
  SMPC(0x01) = 0x00; SMPC(0x03) = 0x08; SMPC(0x05) = 0xF0;
  SMPC(0x63) = 1; SMPC(0x1F) = 0x10;
  for (t = 0; t < 400000 && !(REG32(0x25FE00A4) & 0x80); t++) {}
  if (REG32(0x25FE00A4) & 0x80) {
    u8 st = SMPC(0x21), id = SMPC(0x23);
    REG32(0x25FE00A4) = ~0x80u;
    if (st == 0xF1 && ((id >> 4) == 0 || (id >> 4) == 1) && (id & 15) >= 2)
      b = (u16)~((SMPC(0x25) << 8) | SMPC(0x27));
    if (SMPC(0x61) & 0x20) SMPC(0x01) = 0x40;   // données restantes : arrêt
  }
  for (t = 0; t < 400000 && (SMPC(0x63) & 1); t++) {}
  return b;
}

// ---------------------------------------------------------------- disque
static u32 toc[102];
static u32 premiere, derniere;     // pistes
static u32 secteur[512];
static char album[17];

static u32 piste_fad(u32 t) { return toc[t - 1] & 0xFFFFFF; }
static u32 piste_fin(u32 t) { return t < derniere ? piste_fad(t + 1) : (toc[101] & 0xFFFFFF); }

static int lit_toc(void) {
  u32 i, t;
  commande(0x0200, 0, 0, 0);
  for (t = 0; t < 4000000; t++) if (HIRQ & DRDY) break;
  if (t >= 4000000) return 0;
  for (i = 0; i < 102; i++) toc[i] = ((u32)DONNEE16 << 16) | DONNEE16;
  commande(0x0600, 0, 0, 0);
  premiere = (toc[99] >> 16) & 0xFF;
  derniere = (toc[100] >> 16) & 0xFF;
  return premiere >= 1 && derniere >= premiere && derniere <= 99;
}

static int lit_secteurs(u32 fad, u32 n, u32 *dst);

static int lit_secteur(u32 fad) {
  u32 i;
  commande(0x48FC, 0, 0, 0);
  commande(0x3000, 0, 0x0000, 0);
  commande(0x4603, 0x00FF, 0x0000, 0);
  commande(0x6000, 0, 0, 0);
  commande((u16)(0x1080 | ((fad >> 16) & 0x7F)), (u16)fad, 0x0080, 0x0001);
  for (i = 0; i < 600; i++) {
    commande(0x5100, 0, 0x0000, 0);
    if (rep[3] >= 1) break;
    attente_vblank();
  }
  if (i >= 600) return 0;
  return prend_secteurs(0, 1, secteur);
}

// ---------------------------------------------------------------- carte MPEG
static void carte_prete(void) {
  commande(0x9300, 0x0001, 0, 0);               // carte remise à zéro (décodeurs arrêtés)
  attend_hirq(MPED, 4000000);
  commande(0x92FF, 0xFFFF, 0, 0);
  commande(0x9100, 0, 0, 0);
  commande(0x9400, 0x0000, 0x0100, 0);          // film, décodage au VSYNC, sortie vers le VDP2
  // fenêtres (A1H) : image entière, rapport 1, affichée en 352 x 240 (réglages du lecteur d'origine)
  commande(0xA100, 0x0001, 0x0010, 0);
  commande(0xA101, 0x0001, 1, 1);
  commande(0xA102, 0x0001, 0, 0);
  commande(0xA103, 0x0001, 352, 240);
  commande(0xA200, 0x8000, 0, 0);               // bord noir
  commande(0x9604, 0x0001, 0, 0x0001);          // son ouvert, pause et gel levés
  commande(0x9500, 0x0000, 0, 0x00FF);          // lecture synchronisée, transferts automatiques
  commande(0x9D00, 0x0000, 0x0000, 0x0000);     // flux : tout
}

// Bloc CD : secteurs vidéo (sous-mode bit 1) vers la partition 0, son (bit 2) vers la partition 1.
static void filtres(void) {
  commande(0x48FC, 0, 0, 0);
  commande(0x3000, 0, 0x0000, 0);
  commande(0x4200, 0x0200, 0x0000, 0x0200);
  commande(0x4404, 0, 0x0000, 0);
  commande(0x4603, 0x0001, 0x0000, 0);
  commande(0x4200, 0x0400, 0x0100, 0x0400);
  commande(0x4404, 0, 0x0100, 0);
  commande(0x4603, 0x01FF, 0x0100, 0);
}

// ---------------------------------------------------------------- lecture d'un élément
// Élément joué : piste entière, point d'entrée jusqu'à la fin de sa piste, ou élément de segment
// (images fixes, menus). Une seule lecture à la fois : le disque, les filtres et la carte sont remis
// en place à chaque élément.
static u32 vu_transfert;       // la vidéo de l'élément a démarré (état de transfert atteint)
static u32 temps;              // secondes écoulées dans l'élément (code temporel du GOP)
static u32 image_sig, image_fixe;   // image affichée (98H) et images depuis son dernier changement
static int en_pause;
static u32 decalage;            // secondes du début de la piste au départ de la lecture
static u32 t0, t0_vu;          // premier code temporel vu : le temps affiché part de là
static u32 t0_attente;

static void arret_disque(void) {
  commande(0x11FF, 0xFFFF, 0, 0);               // Seek : pause de la tête
  commande(0x9300, 0x0001, 0, 0);               // décodeurs arrêtés
  attend_hirq(MPED, 4000000);
  commande(0x48FC, 0, 0, 0);
}

static void joue(u32 d, u32 n) {
  arret_disque();
  carte_prete();
  filtres();
  // connexions (9AH) : son sur la partition 1, vidéo sur la partition 0 ; fin au bit EOR ou au code de
  // fin du système, secteurs effacés une fois pris, tampons vidés au départ
  commande(0x9A07, 0x0001, 0x0027, 0x0000);
  commande(0xA000, 0x0100, 0, 0);               // affichage de la carte allumé
  commande((u16)(0x1080 | ((d >> 16) & 0x7F)), (u16)d, (u16)(0x0080 | ((n >> 16) & 0x7F)), (u16)n);
  vu_transfert = 0;
  image_fixe = 0;
  temps = 0;
  t0_vu = 0;
  t0_attente = 0;
  decalage = 0;
  en_pause = 0;
}

static void pause(int p) {
  commande(0x9680, p ? 0x0000 : 0x0001, 0, 0xFFFF);   // pause tenue (0) ou levée (1)
  en_pause = p;
}

// À chaque image pendant une lecture : rend 1 quand l'élément est fini.
static int suit_lecture(void) {
  // état de la vidéo (90H, octet bas de CR1, bits 0 à 2) : 4 transfert, retour à l'arrêt (1) à la fin
  commande(0x9000, 0, 0, 0);
  if ((rep[0] & 7) >= 4) vu_transfert = 1;
  if (vu_transfert && (rep[0] & 7) == 1) return 1;
  // code temporel du dernier GOP (98H) : CR3 heures (bits 8-12) et minutes, CR4 secondes (bits 8-13)
  commande(0x9800, 0, 0, 0);
  // les codes temporels ne repartent pas toujours de zéro à chaque piste ni à chaque point d'entrée :
  // le temps affiché compte depuis le premier vu, plus la place du départ dans la piste
  {
    u32 brut = ((rep[2] >> 8) & 31) * 3600 + (rep[2] & 63) * 60 + ((rep[3] >> 8) & 63);
    // premier code temporel : celui de la première image montrée (type d'image non nul dans CR2 ; la
    // carte rend des zéros avant)
    if (!t0_vu && vu_transfert && ((rep[1] >> 8) != 0 || ++t0_attente > 180)) { t0 = brut; t0_vu = 1; }
    temps = decalage + ((t0_vu && brut >= t0) ? brut - t0 : 0);
  }
  // fin sans retour à l'arrêt de la carte (flux sans bit EOR ni code de fin dans les secteurs vidéo,
  // vcdimager par exemple, ou image fixe seule) : le disque a fini l'élément (PAUSE) et l'image ne
  // change plus depuis 2 s
  {
    u32 sig = ((u32)rep[0] << 16 ^ (u32)rep[1] << 8 ^ rep[3]) & 0xFFFFFF;
    if (sig != image_sig) { image_sig = sig; image_fixe = 0; }
    else if (!en_pause) image_fixe++;
  }
  if (image_fixe >= 120) {
    commande(0x0000, 0, 0, 0);
    if (((rep[0] >> 8) & 0x0F) == 1) return 1;
  }
  return 0;
}

// ---------------------------------------------------------------- Video CD : fichiers de la norme
// INFO.VCD (FAD 300) : identifiant, album, taille de PSD.VCD (octet 44), adresse du premier segment
// (48, MSF en BCD), nombre d'éléments de segment (54), contenu de chacun (56 : bit 5 = suite du
// précédent). ENTRIES.VCD (FAD 301) : nombre de points d'entrée (10), puis piste et MSF en BCD (12).
// PSD.VCD (FAD 334, LBA 184) : listes de lecture, de choix et de fin ; renvois en multiples de 8 octets.
#define PSD_MAX 32768
static u8 info[2048], entrees[2048];
static u32 psd_mots[PSD_MAX / 4];
#define psd ((u8 *)psd_mots)
static u32 psd_taille, n_entrees, n_segments, seg0;

static u32 bcd(u8 v) { return (v >> 4) * 10 + (v & 15); }
static u32 msf(const u8 *p) { return bcd(p[0]) * 4500 + bcd(p[1]) * 75 + bcd(p[2]); }
static u32 g16(const u8 *p) { return ((u32)p[0] << 8) | p[1]; }
static u32 g32(const u8 *p) { return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3]; }

static int lit_fichiers_vcd(void) {
  u32 i;
  if (!lit_secteur(300)) return 0;
  memcpy(info, secteur, 2048);
  for (i = 0; i < 16; i++) {
    char c = (char)info[10 + i];
    album[i] = (c >= 0x20 && c < 0x7F) ? c : ' ';
  }
  album[16] = 0;
  if (lit_secteur(301)) {
    memcpy(entrees, secteur, 2048);
    n_entrees = g16(entrees + 10);
    if (n_entrees > 509) n_entrees = 509;
  }
  psd_taille = g32(info + 44);
  seg0 = msf(info + 48);
  n_segments = g16(info + 54);
  if (n_segments > 1980) n_segments = 1980;
  if (psd_taille > PSD_MAX) psd_taille = PSD_MAX;
  if (psd_taille && !lit_secteurs(150 + 184, (psd_taille + 2047) / 2048, psd_mots)) psd_taille = 0;
  return 1;
}

// Position d'un élément (numéros de la norme) : 2-99 piste, 100-599 point d'entrée jusqu'à la fin de sa
// piste, 1000-2979 élément de segment (150 secteurs, et les suivants marqués « suite »).
static int element(u32 id, u32 *d, u32 *n) {
  if (id >= 2 && id <= 99) {
    if (id < premiere + 1 || id > derniere) return 0;
    *d = piste_fad(id); *n = piste_fin(id) - *d;
    return 1;
  }
  if (id >= 100 && id <= 599) {
    u32 e = id - 100, t;
    if (e >= n_entrees) return 0;
    t = bcd(entrees[12 + 4 * e]);
    if (t < premiere + 1 || t > derniere) return 0;
    *d = msf(entrees + 13 + 4 * e); *n = piste_fin(t) - *d;
    return 1;
  }
  if (id >= 1000 && id <= 2979) {
    u32 sg = id - 1000, c = 1;
    if (sg >= n_segments || !seg0) return 0;
    while (sg + c < n_segments && (info[56 + sg + c] & 0x20)) c++;
    *d = seg0 + sg * 150; *n = 150 * c;
    return 1;
  }
  return 0;
}

// temps d'attente de la norme (wtime, atime, totime) en images ; 0xFFFFFFFF : sans fin
static u32 attente_images(u32 w) {
  if (w == 255) return 0xFFFFFFFF;
  return (w <= 60 ? w : (w - 60) * 10 + 60) * 60;
}

// ---------------------------------------------------------------- lecteur
// Deux façons de lire : avec le contrôle de lecture du disque (PBC, menus du PSD) quand il y en a un,
// ou piste par piste (liste des pistes, X pour y passer, Y pour revenir aux menus).
enum { ARRET, PISTES, PBC };
static int mode = ARRET;
static u32 piste, choix;
static u32 osd;                // images restantes d'affichage des informations (0 : caché)

// état du PBC
enum { P_JOUE, P_ATTENTE };
static u32 liste;              // début de la liste courante dans psd[]
static int phase;
static u32 p_item;             // liste de lecture : élément suivant
static u32 p_boucle;           // liste de choix : lectures restantes de l'élément (0 : sans fin)
static u32 p_compte;           // attente : images restantes
static u32 p_choix;            // liste de choix : numéro choisi

static void ecran_accueil(void);
static u32 ui_sig;              // contenu de l'interface affichée (0 : à redessiner)

static void arreter(void) {
  arret_disque();
  commande(0xA000, 0x0000, 0, 0);               // affichage de la carte éteint
  mode = ARRET;
  if (choix < premiere + 1 || choix > derniere) choix = premiere + 1;
  ecran_accueil();
}

static u32 debut;               // FAD de départ de la lecture en cours (piste ou chapitre)

static void lit_depuis(u32 t, u32 d) {
  joue(d, piste_fin(t) - d);
  decalage = (d - piste_fad(t)) / 75;
  piste = t;
  debut = d;
  mode = PISTES;
  osd = 240;
  ui_sig = 0;
}

static void lit_piste(u32 t) { lit_depuis(t, piste_fad(t)); }

// Chapitres : points d'entrée (ENTRIES.VCD) de la piste en cours ; le premier est le début de la piste.
static u32 entree_fad(u32 e) { return msf(entrees + 13 + 4 * e); }
static u32 entree_piste(u32 e) { return bcd(entrees[12 + 4 * e]); }
// position approchée dans la piste : code temporel du GOP (75 secteurs par seconde sur un Video CD)
static u32 position(void) {
  u32 p = piste_fad(piste) + temps * 75;
  return p < debut ? debut : p;
}
static u32 chapitre(u32 *n) {   // numéro (1...) du chapitre en cours, et nombre de chapitres de la piste
  u32 e, c = 0, k = 0, pos = position();
  for (e = 0; e < n_entrees; e++) {
    if (entree_piste(e) != piste) continue;
    k++;
    if (entree_fad(e) <= pos + 37) c = k;
  }
  if (n) *n = k;
  return c ? c : 1;
}
// chapitre suivant (sens 1) ou précédent (sens -1) ; rend 0 s'il n'y en a pas dans la piste
static int saute(int sens) {
  u32 e, pos = position(), cible = 0, trouve = 0;
  for (e = 0; e < n_entrees; e++) {
    u32 f = entree_fad(e);
    if (entree_piste(e) != piste) continue;
    if (sens > 0 && f > pos + 75 && (!trouve || f < cible)) { cible = f; trouve = 1; }
    // précédent : début du chapitre en cours après 3 s, sinon le chapitre d'avant
    if (sens < 0 && f + 225 <= pos && (!trouve || f > cible)) { cible = f; trouve = 1; }
  }
  if (!trouve) return 0;
  lit_depuis(piste, cible);
  return 1;
}

// --- PBC
static u32 ofs(u32 o) { return g16(psd + liste + o); }   // renvoi d'une liste (multiple de 8 octets)
static int est_choix(void);
// renvois : liste de lecture (10H) précédente 4, suivante 6, retour 8 ; liste de choix (18H, 1AH)
// précédente 6, suivante 8, retour 10, défaut 12, délai 14
static u32 o_prec(void) { return ofs(est_choix() ? 6 : 4); }
static u32 o_suiv(void) { return ofs(est_choix() ? 8 : 6); }
static u32 o_retour(void) { return ofs(est_choix() ? 10 : 8); }

static void pbc_fin(void) {
  choix = premiere + 1;
  arreter();
}

static void pbc_element(u32 id) {
  u32 d, n;
  if (element(id, &d, &n)) { joue(d, n); phase = P_JOUE; }
  else { arret_disque(); phase = P_ATTENTE; p_compte = 0; }
}

static void pbc_liste_suivante(void);

// Entre dans la liste à l'offset o (unités de 8 octets) ; 0xFFFF : renvoi absent
static void pbc_va(u32 o) {
  u32 t;
  if (o == 0xFFFF) return;
  if (o * 8 + 8 > psd_taille) { pbc_fin(); return; }
  liste = o * 8;
  t = psd[liste];
  mode = PBC;
  osd = 240;
  ui_sig = 0;
  if (t == 0x10) { p_item = 0; pbc_liste_suivante(); }            // liste de lecture
  else if (t == 0x18 || t == 0x1A) {                               // liste de choix
    p_boucle = psd[liste + 17] & 0x7F;
    p_choix = psd[liste + 3];
    pbc_element(g16(psd + liste + 18));
    if (phase == P_ATTENTE) p_compte = attente_images(psd[liste + 16]);
  } else pbc_fin();                                                // fin (1FH), commandes (20H)
}

// liste de lecture : élément suivant, ou attente puis liste suivante
static void pbc_liste_suivante(void) {
  u32 noi = psd[liste + 1];
  while (p_item < noi) {
    u32 d, n, id = g16(psd + liste + 14 + 2 * p_item++);
    if (element(id, &d, &n)) { joue(d, n); phase = P_JOUE; return; }
  }
  phase = P_ATTENTE;
  p_compte = attente_images(psd[liste + 12]);
}

static int est_choix(void) { return psd[liste] == 0x18 || psd[liste] == 0x1A; }

// fin de l'élément joué ou de l'attente
static void pbc_avance(void) {
  if (!est_choix()) {
    if (phase == P_JOUE) { pbc_liste_suivante(); return; }
    if (o_suiv() != 0xFFFF) pbc_va(o_suiv()); else pbc_fin();      // suivante
    return;
  }
  if (phase == P_JOUE) {
    if (p_boucle != 1) {                                           // encore une lecture (0 : sans fin)
      if (p_boucle) p_boucle--;
      pbc_element(g16(psd + liste + 18));
      return;
    }
    phase = P_ATTENTE;
    p_compte = attente_images(psd[liste + 16]);
    return;
  }
  if (ofs(14) != 0xFFFF) pbc_va(ofs(14));                          // délai écoulé
  else p_compte = 0xFFFFFFFF;
}

// ---------------------------------------------------------------- Photo CD
// Disque Photo CD : signature « PPPPHHHHOOOOTTTTOOOO____CCCCDDDD » à l'octet 64 du secteur 0 (FAD 150),
// images dans /PHOTO_CD/IMAGES/IMGnnnn.PCD (ISO 9660). Dans chaque fichier : attribut de rotation à
// l'octet E02H (2 bits), image Base/4 (384 x 256) au secteur 23, en PhotoYCC : pour chaque paire de
// lignes, deux lignes de luminance puis une ligne de chaque chrominance (demi-largeur).
// Affichage : NBG1 en image point par point 512 x 256, 32 768 couleurs, en VRAM 40000H (banques B0, B1).
#define MAX_PHOTOS 999
#define BASE4 (384 * 256 * 3 / 2)
static u32 photos[MAX_PHOTOS];     // FAD du début de chaque fichier
static u32 n_photos;
static u32 ycc[(BASE4 + 2047) / 2048 * 512];

// Lit n secteurs de 2048 octets depuis fad dans dst (par lots, au fil de leur arrivée).
static int lit_secteurs(u32 fad, u32 n, u32 *dst) {
  u32 fait = 0, attente = 0;
  commande(0x48FC, 0, 0, 0);
  commande(0x3000, 0, 0x0000, 0);
  commande(0x4603, 0x00FF, 0x0000, 0);
  commande(0x6000, 0, 0, 0);
  commande((u16)(0x1080 | ((fad >> 16) & 0x7F)), (u16)fad, (u16)(0x0080 | ((n >> 16) & 0x7F)), (u16)n);
  while (fait < n) {
    u32 k;
    commande(0x5100, 0, 0x0000, 0);
    k = rep[3];
    if (k > n - fait) k = n - fait;
    if (!k) { if (++attente > 600) return 0; attente_vblank(); continue; }
    attente = 0;
    if (!prend_secteurs(0, k, dst)) return 0;
    dst += k * 512;
    fait += k;
  }
  return 1;
}

// Entrée de répertoire ISO 9660 nommée nom (sans « ;1 ») dans le répertoire (étendue, taille) ;
// rend l'étendue (LBA) ou 0. Les images IMG*.PCD sont rangées dans photos[] quand avec_images.
static u32 cherche(u32 lba, u32 taille, const char *nom, int avec_images, u32 *taille_trouvee) {
  u32 s, o, trouve = 0;
  for (s = 0; s < (taille + 2047) / 2048 && s < 16; s++) {
    const u8 *d = (const u8 *)secteur;
    if (!lit_secteur(150 + lba + s)) return 0;
    for (o = 0; o < 2048 && d[o]; o += d[o]) {
      const u8 *e = d + o;
      u32 ext = e[2] | (e[3] << 8) | (e[4] << 16) | ((u32)e[5] << 24), nl = e[32], k;
      const char *n = (const char *)e + 33;
      for (k = 0; nom[k] && k < nl && n[k] == nom[k]; k++) {}
      if (nom[k] == 0 && (k == nl || n[k] == ';')) {
        trouve = ext;
        if (taille_trouvee) *taille_trouvee = e[10] | (e[11] << 8) | (e[12] << 16) | ((u32)e[13] << 24);
      }
      if (avec_images && nl >= 7 && n[0] == 'I' && n[1] == 'M' && n[2] == 'G' && n_photos < MAX_PHOTOS)
        photos[n_photos++] = 150 + ext;
    }
  }
  return trouve;
}

static int photocd_lit_liste(void) {
  const u8 *d = (const u8 *)secteur;
  u32 racine, taille, pcd, img, t_pcd = 2048, t_img = 2048;
  if (!lit_secteur(150 + 16)) return 0;                     // descripteur de volume
  racine = d[156 + 2] | (d[156 + 3] << 8) | (d[156 + 4] << 16);
  taille = d[156 + 10] | (d[156 + 11] << 8) | (d[156 + 12] << 16);
  pcd = cherche(racine, taille, "PHOTO_CD", 0, &t_pcd);
  if (!pcd) return 0;
  img = cherche(pcd, t_pcd, "IMAGES", 0, &t_img);
  if (!img) return 0;
  n_photos = 0;
  cherche(img, t_img, "", 1, 0);
  return n_photos > 0;
}

static u16 ycc_rvb(int Y, int c1, int c2) {
  // PhotoYCC vers RVB (Kodak) : L = 1,3584 Y ; C1 = 2,2179 (c1 - 156) ; C2 = 1,8215 (c2 - 137) ;
  // R = L + C2, V = L - 0,194 C1 - 0,509 C2, B = L + C1 ; en entiers sur 256
  int L = Y * 348, a = c1 - 156, b = c2 - 137;
  int r = (L + 466 * b) >> 8, g = (L - 110 * a - 237 * b) >> 8, bl = (L + 568 * a) >> 8;
  r = r < 0 ? 0 : (r > 255 ? 255 : r);
  g = g < 0 ? 0 : (g > 255 ? 255 : g);
  bl = bl < 0 ? 0 : (bl > 255 ? 255 : bl);
  return (u16)(0x8000 | ((bl >> 3) << 10) | ((g >> 3) << 5) | (r >> 3));
}

// Point (x, y) de l'image Base/4 (384 x 256)
static u16 ycc_point(u32 x, u32 y) {
  const u8 *d = (const u8 *)ycc + (y >> 1) * 384 * 3;
  return ycc_rvb(d[(y & 1) * 384 + x], d[768 + (x >> 1)], d[768 + 192 + (x >> 1)]);
}

// Image n : Base/4 réduite pour tenir en 352 x 240 (paysage : 352 x 234 ; portrait : 160 x 240)
static int montre_photo(u32 n) {
  u32 x, y, rot, w, h;
  volatile u16 *bm = (volatile u16 *)0x25E40000;   // image de NBG1 en VRAM 40000H
  if (!lit_secteurs(photos[n] + 1, 1, (u32 *)secteur)) return 0;
  rot = ((const u8 *)secteur)[0x602] & 3;
  if (!lit_secteurs(photos[n] + 23, (BASE4 + 2047) / 2048, ycc)) return 0;
  for (y = 0; y < 256; y++) for (x = 0; x < 512; x++) bm[y * 512 + x] = 0;
  if (rot & 1) { w = 160; h = 240; } else { w = 352; h = 234; }
  for (y = 0; y < h; y++) {
    volatile u16 *l = bm + (y + (240 - h) / 2) * 512 + (352 - w) / 2;
    for (x = 0; x < w; x++) {
      u32 sx, sy;
      if (!(rot & 1)) { sx = x * 384 / w; sy = y * 256 / h; if (rot == 2) { sx = 383 - sx; sy = 255 - sy; } }
      else {
        u32 u = x * 256 / w, v = y * 384 / h;      // u : 0..255 (largeur affichée), v : 0..383
        if (rot == 1) { sx = 383 - v; sy = u; }     // quart de tour vers la gauche
        else { sx = v; sy = 255 - u; }
      }
      l[x] = ycc_point(sx, sy);
    }
  }
  return 1;
}

// ---------------------------------------------------------------- interface : barre de boutons
// Barre en bas de l'écran (boutons de 30 x 30, celui qui a le curseur en orange, son nom au-dessus) et
// panneau d'informations en haut à gauche, sur des panneaux translucides. Ils apparaissent à chaque
// touche et s'effacent au bout de 4 s pendant la lecture (C : toujours, ou jamais).
enum { A_RIEN, A_PREC, A_LECTURE, A_ARRET, A_SUIV, A_LISTE, A_MENUS, A_RETOUR, A_VALIDE, A_MOINS, A_PLUS,
       A_DIAPO, A_INFO, A_PHOTO_PREC, A_PHOTO_SUIV };
typedef struct { u8 icone, action; const char *nom; } Bouton;
static Bouton barre[8];
static int n_barre, focus;
#define BARRE_Y 198

static void bouton(u8 icone, u8 action, const char *nom) {
  if (n_barre < 8) { barre[n_barre].icone = icone; barre[n_barre].action = action; barre[n_barre].nom = nom; n_barre++; }
}
static void barre_debut(void) { n_barre = 0; }
static void barre_fin(int defaut) {   // curseur sur l'action par défaut si le curseur n'a pas de sens
  int i;
  if (focus >= n_barre) focus = 0;
  if (defaut >= 0) for (i = 0; i < n_barre; i++) if (barre[i].action == defaut) { focus = i; break; }
}

static void dessine_barre(void) {
  int w = n_barre * 38 - 8, x0 = (L_ECRAN - w) / 2, i, lw;
  const char *nom;
  if (!n_barre) return;
  gui_arrondi(x0 - 10, BARRE_Y - 6, w + 20, 42, 12, C_PANNEAU + 2);
  for (i = 0; i < n_barre; i++) gui_bouton(x0 + i * 38, BARRE_Y, barre[i].icone, i == focus);
  nom = barre[focus].nom;
  lw = gui_largeur(nom, 1);
  gui_arrondi(L_ECRAN / 2 - lw / 2 - 8, BARRE_Y - 24, lw + 16, 15, 6, C_PANNEAU + 4);
  gui_texte(L_ECRAN / 2 - lw / 2, BARRE_Y - 20, nom, C_BLANC, 1);
}

// panneau d'informations : une ligne de texte, puis une icône et de grands chiffres
static void panneau(const char *haut, int icone, const char *chiffres, const char *apres) {
  int w = 72 + gui_largeur(haut, 1);
  int wc = 46;
  const char *c;
  for (c = chiffres; *c; c++) wc += *c == ':' ? 7 : 17;
  if (apres) wc += 6 + gui_largeur(apres, 1);
  if (wc + 14 > w) w = wc + 14;
  gui_arrondi(10, 10, w, 52, 12, C_PANNEAU + 2);
  gui_texte(22, 17, haut, C_GRIS_C, 1);
  if (icone >= 0) gui_icone(icone, 32, 42, C_ORANGE);
  {
    int x = 48 + gui_chiffres(48, 29, chiffres, C_BLANC);
    if (apres) gui_texte(x + 4, 46, apres, C_GRIS_C, 1);
  }
}

static void deux(char *d, u32 v) { num(d, v, 2); d[2] = 0; }
static void horloge(char *d, u32 s) {   // m:ss ou h:mm:ss
  if (s >= 3600) { num(d, s / 3600, 1); d[1] = ':'; num(d + 2, (s / 60) % 60, 2); d[4] = ':'; num(d + 5, s % 60, 2); d[7] = 0; }
  else { num(d, s / 60, 2); d[2] = ':'; num(d + 3, s % 60, 2); d[5] = 0; }
}

// ---------------------------------------------------------------- écran d'accueil (liste des pistes)
static int haut_cartes;            // première rangée affichée

static void aide(int x, int y, int icone, const char *touche, const char *texte) {
  gui_arrondi(x, y, 22, 22, 6, C_TOUCHE + 1);
  gui_texte(x + 8, y + 8, touche, C_BLANC, 1);
  (void)icone;
  gui_texte_ombre(x + 28, y + 8, texte, C_GRIS_C, 1);
}

static void ecran_accueil(void) {
  int n = (int)(derniere - premiere), sel = (int)(choix - premiere - 1), k;
  char tx[12];
  gui_fond(0, 0, L_ECRAN, H_ECRAN);
  gui_disque(28, 24, 13, C_GRIS_C);
  gui_disque(28, 24, 11, C_BLEU_C);
  gui_disque(28, 24, 4, C_GRIS_C);
  gui_disque(28, 24, 2, C_FOND + 4);
  gui_texte_ombre(50, 13, "VIDEO CD", C_BLANC, 2);
  gui_texte_ombre(50, 30, album, C_GRIS_C, 1);
  num(tx, (u32)n, 2); tx[2] = 0;
  gui_texte_ombre(L_ECRAN - 14 - gui_largeur(n > 1 ? "XX PISTES" : "XX PISTE", 1), 18, tx, C_JAUNE, 1);
  gui_texte_ombre(L_ECRAN - 14 - gui_largeur(n > 1 ? " PISTES" : " PISTE", 1), 18, n > 1 ? " PISTES" : " PISTE", C_GRIS_C, 1);
  if (sel / 4 < haut_cartes) haut_cartes = sel / 4;
  if (sel / 4 >= haut_cartes + 3) haut_cartes = sel / 4 - 2;
  for (k = 0; k < 12; k++) {
    int idx = haut_cartes * 4 + k, x = 12 + (k % 4) * 84, y = 50 + (k / 4) * 46, f = idx == sel;
    u32 t = premiere + 1 + (u32)idx, d;
    if (idx >= n) break;
    d = (piste_fin(t) - piste_fad(t)) / 75;
    gui_arrondi(x + 1, y + 2, 78, 40, 8, C_OMBRE);
    gui_arrondi_degrade(x, y, 78, 40, 8, f ? C_FOCUS : C_CARTE, 8);
    gui_cadre(x, y, 78, 40, 8, f ? C_JAUNE : C_GRIS_F);
    gui_texte(x + 7, y + 6, "PISTE", f ? C_NOIR : C_GRIS_C, 1);
    deux(tx, t - premiere);
    gui_texte(x + 7, y + 18, tx, f ? C_NOIR : C_BLANC, 2);
    horloge(tx, d);
    gui_texte(x + 71 - gui_largeur(tx, 1), y + 27, tx, f ? C_NOIR : C_GRIS_C, 1);
  }
  if (haut_cartes > 0) gui_icone(I_HAUT, L_ECRAN / 2, 44, C_GRIS_C);
  if ((haut_cartes + 3) * 4 < n) gui_icone(I_BAS, L_ECRAN / 2, 192, C_GRIS_C);
  gui_rect(12, 205, L_ECRAN - 24, 1, C_FOND + 20);
  aide(14, 212, I_LECTURE, "A", "LIRE");
  aide(86, 212, I_DROITE, "+", "CHOISIR");
  if (psd_taille) aide(178, 212, I_LISTE, "Y", "MENUS DU DISQUE");
  gui_maj(0, 0, L_ECRAN, H_ECRAN);
  ui_sig = 0;
}

// ---------------------------------------------------------------- interface pendant la lecture
static int infos_toujours;         // C : informations toujours affichées

static void barre_lecture(void) {
  barre_debut();
  if (mode == PBC && est_choix()) {
    bouton(I_GAUCHE, A_MOINS, "CHOIX PRECEDENT");
    bouton(I_VALIDE, A_VALIDE, "VALIDER LE CHOIX");
    bouton(I_DROITE, A_PLUS, "CHOIX SUIVANT");
    bouton(I_RETOUR, A_RETOUR, "RETOUR");
    bouton(I_LISTE, A_LISTE, "LISTE DES PISTES");
    barre_fin(-1);
    return;
  }
  bouton(I_PRECEDENT, A_PREC, mode == PBC ? "PRECEDENT" : "CHAPITRE PRECEDENT");
  bouton(en_pause ? I_LECTURE : I_PAUSE, A_LECTURE, en_pause ? "LECTURE" : "PAUSE");
  bouton(mode == PBC ? I_RETOUR : I_ARRET, mode == PBC ? A_RETOUR : A_ARRET, mode == PBC ? "RETOUR" : "ARRET");
  bouton(I_SUIVANT, A_SUIV, mode == PBC ? "SUIVANT" : "CHAPITRE SUIVANT");
  bouton(I_LISTE, A_LISTE, "LISTE DES PISTES");
  if (mode == PISTES && psd_taille) bouton(I_DISQUE, A_MENUS, "MENUS DU DISQUE");
  barre_fin(-1);
}

static u32 signature_lecture(int visible) {
  u32 nc = 0, c = mode == PISTES ? chapitre(&nc) : 0;
  return 0x80000000u | ((u32)visible << 30) | ((u32)focus << 26) | ((u32)en_pause << 25) | ((u32)(mode == PBC) << 24)
         | ((u32)(mode == PBC && est_choix()) << 23) | ((p_choix & 0x7F) << 16) | ((c & 0x3F) << 10) | (temps & 0x3FF)
         | (piste << 12);
}

static void interface_lecture(void) {
  int visible = osd || en_pause || infos_toujours;
  u32 sig = signature_lecture(visible);
  if (sig == ui_sig) return;
  ui_sig = sig;
  gui_efface(0, 0, L_ECRAN, H_ECRAN);
  if (visible) {
    char haut[32], ch[12];
    barre_lecture();
    if (mode == PBC && est_choix()) {
      u32 bsn = psd[liste + 3], nos = psd[liste + 2];
      memcpy(haut, "MENU   CHOIX   -  ", 19);
      num(haut + 13, bsn, 2); num(haut + 16, bsn + (nos ? nos - 1 : 0), 2); haut[18] = 0;
      deux(ch, p_choix);
      panneau(haut, I_LISTE, ch, 0);
    } else {
      u32 nc = 0, c = mode == PISTES ? chapitre(&nc) : 0;
      memcpy(haut, "PISTE   /  ", 12);
      num(haut + 6, piste - premiere, 2); num(haut + 9, derniere - premiere, 2);
      if (mode == PBC) memcpy(haut, "LECTURE", 8);
      if (nc > 1) { memcpy(haut + 11, "   CHAPITRE   /  ", 18); num(haut + 23, c, 2); num(haut + 26, nc, 2); }
      horloge(ch, temps);
      panneau(haut, en_pause ? I_PAUSE : I_LECTURE, ch, 0);
    }
    dessine_barre();
  }
  gui_maj(0, 0, L_ECRAN, H_ECRAN);
}

// action d'un bouton de la barre
static void action(int a) {
  switch (a) {
    case A_LECTURE: if (mode != PBC || phase == P_JOUE) pause(!en_pause); break;
    case A_ARRET: choix = piste; arreter(); break;
    case A_LISTE: choix = mode == PISTES ? piste : premiere + 1; arreter(); break;
    case A_MENUS: if (psd_taille) pbc_va(0); break;
    case A_PREC:
      if (mode == PBC) pbc_va(o_prec());
      else if (!saute(-1)) lit_piste((position() < debut + 225 && piste > premiere + 1) ? piste - 1 : piste);
      break;
    case A_SUIV:
      if (mode == PBC) pbc_va(o_suiv());
      else if (!saute(1) && piste < derniere) lit_piste(piste + 1);
      break;
    case A_RETOUR: pbc_va(o_retour()); break;
    case A_MOINS: { u32 bsn = psd[liste + 3]; if (p_choix > bsn) p_choix--; break; }
    case A_PLUS: { u32 bsn = psd[liste + 3], nos = psd[liste + 2]; if (p_choix + 1 < bsn + nos) p_choix++; break; }
    case A_VALIDE: {
      u32 bsn = psd[liste + 3], nos = psd[liste + 2];
      if (nos && p_choix >= bsn && p_choix < bsn + nos) pbc_va(g16(psd + liste + 20 + 2 * (p_choix - bsn)));
      break;
    }
    default: break;
  }
}

// Touches pendant la lecture : la croix déplace le curseur de la barre (haut et bas changent le
// numéro d'un menu), A actionne le bouton choisi ; raccourcis : START lecture et pause (choix par
// défaut dans un menu), L/R précédent et suivant, B arrêt ou retour, X liste des pistes, Y menus du
// disque, C informations toujours affichées ou non. Quand la barre est cachée, la première touche
// la fait revenir (sauf les raccourcis, qui agissent tout de suite).
static void touches_lecture(u16 nouveau) {
  int visible = osd || en_pause || infos_toujours;
  if (!nouveau) return;
  osd = 240;
  if (nouveau & B_C) { infos_toujours = !infos_toujours; return; }
  if (nouveau & B_X) { action(A_LISTE); return; }
  if ((nouveau & B_Y) && mode == PISTES) { action(A_MENUS); return; }
  if (nouveau & B_START) {
    if (mode == PBC && est_choix()) {
      u32 o = ofs(12), bsn = psd[liste + 3], nos = psd[liste + 2];
      if (o >= 0xFFFD && nos && p_choix >= bsn) o = g16(psd + liste + 20 + 2 * (p_choix - bsn));
      pbc_va(o);
    } else action(A_LECTURE);
    return;
  }
  if (nouveau & B_L) { action(A_PREC); return; }
  if (nouveau & B_R) { action(A_SUIV); return; }
  if (nouveau & B_B) { action(mode == PBC ? A_RETOUR : A_ARRET); return; }
  if (mode == PBC && est_choix()) {
    if (nouveau & B_HAUT) { action(A_PLUS); return; }
    if (nouveau & B_BAS) { action(A_MOINS); return; }
  }
  if (!visible) return;                     // la touche fait revenir la barre
  barre_lecture();
  if ((nouveau & B_GAUCHE) && focus > 0) focus--;
  if ((nouveau & B_DROITE) && focus + 1 < n_barre) focus++;
  if (nouveau & B_A) action(barre[focus].action);
}

// ---------------------------------------------------------------- Photo CD : interface
static void interface_photo(u32 n, int diapo, int visible, int chargement) {
  char haut[24], ch[8];
  gui_efface(0, 0, L_ECRAN, H_ECRAN);
  if (visible) {
    memcpy(haut, "PHOTO CD   SUR    ", 19);
    num(haut + 15, n_photos, 3); haut[18] = 0;
    num(ch, n + 1, 3); ch[3] = 0;
    panneau(chargement ? "CHARGEMENT..." : haut, I_PHOTO, ch, 0);
    barre_debut();
    bouton(I_GAUCHE, A_PHOTO_PREC, "PHOTO PRECEDENTE");
    bouton(diapo ? I_PAUSE : I_DIAPO, A_DIAPO, diapo ? "ARRETER LE DIAPORAMA" : "DIAPORAMA");
    bouton(I_DROITE, A_PHOTO_SUIV, "PHOTO SUIVANTE");
    bouton(I_INFO, A_INFO, "MASQUER LES INFORMATIONS");
    barre_fin(-1);
    dessine_barre();
  }
  gui_maj(0, 0, L_ECRAN, H_ECRAN);
}

static void photocd(void) {
  u16 avant = 0xFFFF, b, nouveau;
  u32 n = 0, compte = 0, osd_n = 240;
  int diapo = 0, cache = 0, change = 1;
  gui_photo(1);
  if (!photocd_lit_liste()) message("PAS DE PHOTO");
  focus = 2;
  for (;;) {
    interface_photo(n, diapo, !cache, 1);
    if (!montre_photo(n)) message("PHOTO ILLISIBLE");
    compte = 0;
    change = 1;
    for (;;) {
      int vis;
      attente_vblank();
      b = manette();
      nouveau = (u16)(b & ~avant);
      avant = b;
      if (nouveau) { if (!osd_n && !cache) change = 1; osd_n = 240; }
      if (nouveau & (B_R | B_DROITE | B_L | B_GAUCHE | B_A | B_START | B_C)) change = 1;
      if (nouveau & B_C) cache = !cache;
      if (nouveau & B_R) { n = (n + 1) % n_photos; break; }
      if (nouveau & B_L) { n = (n + n_photos - 1) % n_photos; break; }
      if (nouveau & B_START) { diapo = !diapo; compte = 0; }
      if (nouveau & B_GAUCHE && focus > 0) focus--;
      if (nouveau & B_DROITE && focus < 3) focus++;
      if (nouveau & B_A) {
        int a = barre[focus].action;
        if (a == A_PHOTO_PREC) { n = (n + n_photos - 1) % n_photos; break; }
        if (a == A_PHOTO_SUIV) { n = (n + 1) % n_photos; break; }
        if (a == A_DIAPO) { diapo = !diapo; compte = 0; }
        if (a == A_INFO) cache = 1;
      }
      if (diapo && ++compte >= 300) { n = (n + 1) % n_photos; break; }   // diaporama : 5 s par photo
      if (osd_n && diapo && --osd_n == 0) change = 1;
      vis = !cache && (osd_n || !diapo);
      if (change) { interface_photo(n, diapo, vis, 0); change = 0; }
    }
  }
}

void principal(void) {
  u16 avant = 0xFFFF, b, nouveau;
  u32 i;
  REG32(0x25FE00A0) = 0xFFFFFFFF;               // SCU : interruptions masquées (attente active)
  REG16(0x25C00000) = 0x8000;                   // VDP1 : liste de commandes vide (fin)
  gui_init();
  if (!lit_toc()) message("DISQUE ILLISIBLE");
  // Photo CD (signature du secteur 0, comme le module) ou Video CD
  if (lit_secteur(150)) {
    static const char sig[] = "PPPPHHHHOOOOTTTTOOOO____CCCCDDDD";
    const u8 *d = (const u8 *)secteur + 64;
    for (i = 0; i < 32 && d[i] == (u8)sig[i]; i++) {}
    if (i == 32) photocd();
  }
  if (!lit_fichiers_vcd()) message("DISQUE ILLISIBLE");
  choix = premiere + 1;
  if (choix > derniere) message("PAS DE PISTE VIDEO");
  // départ d'elle-même, comme un lecteur de salon : menus du disque (liste 1, au début de PSD.VCD) s'il
  // y en a, sinon première piste
  focus = 1;
  if (psd_taille) pbc_va(0); else lit_piste(choix);
  for (;;) {
    attente_vblank();
    b = manette();
    nouveau = (u16)(b & ~avant);
    avant = b;
    if (mode == ARRET) {
      int sel = (int)(choix - premiere - 1), n = (int)(derniere - premiere), avant_sel = sel;
      if (nouveau & B_GAUCHE) sel--;
      if (nouveau & B_DROITE) sel++;
      if (nouveau & B_HAUT) sel -= 4;
      if (nouveau & B_BAS) sel += 4;
      if (nouveau & B_L) sel = 0;
      if (nouveau & B_R) sel = n - 1;
      if (sel < 0) sel = 0;
      if (sel >= n) sel = n - 1;
      choix = premiere + 1 + (u32)sel;
      if (sel != avant_sel) ecran_accueil();
      if (nouveau & (B_START | B_A)) { focus = 1; lit_piste(choix); }
      else if ((nouveau & B_Y) && psd_taille) pbc_va(0);
      continue;
    }
    touches_lecture(nouveau);
    if (mode == ARRET) continue;
    if (mode == PBC) {
      if (phase == P_JOUE && suit_lecture()) pbc_avance();
      else if (phase == P_ATTENTE && p_compte != 0xFFFFFFFF && (p_compte == 0 || --p_compte == 0)) pbc_avance();
    } else if (suit_lecture()) {
      if (piste < derniere) lit_piste(piste + 1);
      else { choix = premiere + 1; arreter(); }
    }
    if (mode == ARRET) continue;
    if (osd) osd--;
    interface_lecture();
  }
}
