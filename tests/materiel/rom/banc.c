// Socle du banc : initialisation de l'affichage, console de texte sur NBG0, résultats.
#include "banc.h"

#define VDP2 0x25F80000
#define VDP2_VRAM 0x25E00000
#define VDP2_CRAM 0x25F00000
#define TVSTAT REG16(VDP2 + 0x04)

static volatile u32 *const bloc = (volatile u32 *)BM_BLOC;
static struct bm_entree *const entrees = (struct bm_entree *)(BM_BLOC + 0x40);
static struct bm_releve *const releves = (struct bm_releve *)(BM_BLOC + 0x1DF00);
static u32 n_entrees, n_releves, n_ecarts, n_conformes, n_section;
static const char *ref_courante = "";
static u8 drapeaux_suivants;
static int ligne_ecran = 3;

// Police 5x7, caractères 0x20 à 0x5F. Un octet par ligne, bit 4 à gauche.
static const u8 police[64][7] = {
  {0x00,0x00,0x00,0x00,0x00,0x00,0x00}, {0x04,0x04,0x04,0x04,0x04,0x00,0x04}, {0x0A,0x0A,0x0A,0x00,0x00,0x00,0x00},
  {0x0A,0x0A,0x1F,0x0A,0x1F,0x0A,0x0A}, {0x04,0x0F,0x14,0x0E,0x05,0x1E,0x04}, {0x18,0x19,0x02,0x04,0x08,0x13,0x03},
  {0x0C,0x12,0x14,0x08,0x15,0x12,0x0D}, {0x0C,0x04,0x08,0x00,0x00,0x00,0x00}, {0x02,0x04,0x08,0x08,0x08,0x04,0x02},
  {0x08,0x04,0x02,0x02,0x02,0x04,0x08}, {0x00,0x04,0x15,0x0E,0x15,0x04,0x00}, {0x00,0x04,0x04,0x1F,0x04,0x04,0x00},
  {0x00,0x00,0x00,0x00,0x0C,0x04,0x08}, {0x00,0x00,0x00,0x1F,0x00,0x00,0x00}, {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C},
  {0x00,0x01,0x02,0x04,0x08,0x10,0x00},
  {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}, {0x0E,0x11,0x01,0x02,0x04,0x08,0x1F},
  {0x1F,0x02,0x04,0x02,0x01,0x11,0x0E}, {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E},
  {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, {0x1F,0x01,0x02,0x04,0x08,0x08,0x08}, {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E},
  {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C}, {0x00,0x0C,0x0C,0x00,0x0C,0x0C,0x00}, {0x00,0x0C,0x0C,0x00,0x0C,0x04,0x08},
  {0x02,0x04,0x08,0x10,0x08,0x04,0x02}, {0x00,0x00,0x1F,0x00,0x1F,0x00,0x00}, {0x08,0x04,0x02,0x01,0x02,0x04,0x08},
  {0x0E,0x11,0x01,0x02,0x04,0x00,0x04},
  {0x0E,0x11,0x01,0x0D,0x15,0x15,0x0E}, {0x0E,0x11,0x11,0x11,0x1F,0x11,0x11}, {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E},
  {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}, {0x1C,0x12,0x11,0x11,0x11,0x12,0x1C}, {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F},
  {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10}, {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F}, {0x11,0x11,0x11,0x1F,0x11,0x11,0x11},
  {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E}, {0x07,0x02,0x02,0x02,0x02,0x12,0x0C}, {0x11,0x12,0x14,0x18,0x14,0x12,0x11},
  {0x10,0x10,0x10,0x10,0x10,0x10,0x1F}, {0x11,0x1B,0x15,0x15,0x11,0x11,0x11}, {0x11,0x11,0x19,0x15,0x13,0x11,0x11},
  {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}, {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}, {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D},
  {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}, {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}, {0x1F,0x04,0x04,0x04,0x04,0x04,0x04},
  {0x11,0x11,0x11,0x11,0x11,0x11,0x0E}, {0x11,0x11,0x11,0x11,0x11,0x0A,0x04}, {0x11,0x11,0x11,0x15,0x15,0x15,0x0A},
  {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11}, {0x11,0x11,0x11,0x0A,0x04,0x04,0x04}, {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F},
  {0x0E,0x08,0x08,0x08,0x08,0x08,0x0E}, {0x00,0x10,0x08,0x04,0x02,0x01,0x00}, {0x0E,0x02,0x02,0x02,0x02,0x02,0x0E},
  {0x04,0x0A,0x11,0x00,0x00,0x00,0x00}, {0x00,0x00,0x00,0x00,0x00,0x00,0x1F},
};

void attente_vblank(void) {
  while (TVSTAT & 8) {}
  while (!(TVSTAT & 8)) {}
}

static u16 ecran[28][40];   // copie du texte affiché, pour le remettre après une scène qui a pris toute la VRAM

void bm_affichage(void) {
  int i, c, l, x;
  v2w(0x00, 0);                       // écran éteint pendant la mise en place
  for (i = 0x0E; i < 0x120; i += 2) v2w(i, 0);
  v2w(0x0E, 0x0300);                  // RAMCTL : CRAM mode 0, VRAM A et B coupées en deux
  v2w(0x10, 0x04FF);                  // CYCA0 : nom de motif NBG0, motif NBG0
  v2w(0x12, 0xFFFF);
  for (i = 0x14; i < 0x20; i += 2) v2w(i, 0xFFFF);
  v2w(0x30, 0x8000);                  // PNCN0 : nom de motif sur un mot
  v2w(0x40, 0x0202);                  // plans A et B de NBG0 en VRAM 0x4000
  v2w(0x42, 0x0202);
  v2w(0x78, 1);                       // pas de zoom : incréments de coordonnées à 1,0
  v2w(0x7C, 1);
  v2w(0x88, 1);
  v2w(0x8C, 1);
  v2w(0xAC, 0x0003);                  // table de couleur de fond en fin de VRAM
  v2w(0xAE, 0xFFFF);
  v2w(0xE0, 0x0020);                  // SPCTL : sprites type 0, RVB et palette mêlés
  v2w(0xF0, 0x0606);                  // priorité des sprites : 6
  v2w(0xF2, 0x0606);
  v2w(0xF4, 0x0606);
  v2w(0xF6, 0x0606);
  v2w(0xF8, 0x0007);                  // NBG0 devant
  for (i = 0; i < 0x8000; i += 2) REG16(VDP2_VRAM + i) = 0;
  REG16(VDP2_VRAM + 0x7FFFE) = 0x2000;          // fond bleu sombre
  for (c = 0; c < 64; c++)
    for (l = 0; l < 7; l++) {
      u32 v = 0;
      for (x = 0; x < 5; x++)
        if (police[c][l] & (0x10 >> x)) v |= 1u << (24 - 4 * x);
      REG32(VDP2_VRAM + (0x20 + c) * 32 + l * 4) = v;
    }
  for (i = 0; i < 0x800; i += 2) REG16(VDP2_CRAM + i) = 0;
  REG16(VDP2_CRAM + 0x02) = 0x7FFF;             // palette 0 : blanc
  REG16(VDP2_CRAM + 0x22) = 0x03E0;             // palette 1 : vert
  REG16(VDP2_CRAM + 0x42) = 0x001F;             // palette 2 : rouge
  REG16(VDP2_CRAM + 0x62) = 0x03FF;             // palette 3 : jaune
  v2w(0x20, 0x0001);                  // BGON : NBG0
  for (l = 0; l < 28; l++)
    for (x = 0; x < 40; x++) REG16(VDP2_VRAM + 0x4000 + (l * 64 + x) * 2) = ecran[l][x];
  v2w(0x00, 0x8000);                  // TVMD : affichage, 320x224
}

void ecrit(int col, int lig, int palette, const char *t) {
  volatile u16 *p = (volatile u16 *)(VDP2_VRAM + 0x4000 + (lig * 64 + col) * 2);
  while (*t && col++ < 40) {
    char c = *t++;
    if (c >= 'a' && c <= 'z') c -= 32;
    if (c < 0x20 || c > 0x5F) c = '?';
    if (lig >= 0 && lig < 28) ecran[lig][col - 1] = (u16)((palette << 12) | c);
    *p++ = (u16)((palette << 12) | c);
  }
}

void ecrit_hex(int col, int lig, int palette, u32 v, int chiffres) {
  char t[9];
  int i;
  for (i = 0; i < chiffres; i++) {
    u32 d = (v >> (4 * (chiffres - 1 - i))) & 15;
    t[i] = (char)(d < 10 ? '0' + d : 'A' + d - 10);
  }
  t[chiffres] = 0;
  ecrit(col, lig, palette, t);
}

void ecrit_dec(int col, int lig, int palette, u32 v) {
  char t[11];
  int i = 10;
  t[10] = 0;
  do { t[--i] = (char)('0' + v % 10); v /= 10; } while (v);
  ecrit(col, lig, palette, t + i);
}

static void copie_nom(char *d, const char *s, int n) {
  int i = 0;
  for (; i < n - 1 && s[i]; i++) d[i] = s[i];
  for (; i < n; i++) d[i] = 0;
}

void bm_init(void) {
  u32 i;
  REG32(0x25FE00A0) = 0xFFFFFFFF;               // SCU : toutes les interruptions masquées
  for (i = 0; i < 0x40 / 4; i++) bloc[i] = 0;
  bloc[0] = 0x4B424D31;                         // "KBM1"
  bm_affichage();
  ecrit(1, 1, 0, "BANC MATERIEL KRONOS");
  (void)bm_tics_nominaux();                     // horloge 320 ou 352 relevée dès le départ (INTBACK, état seul)
}

void bm_section(const char *nom) {
  n_section++;
  if (ligne_ecran < 24) ecrit(1, ligne_ecran++, 3, nom);
}

void bm_ref(const char *ref) { ref_courante = ref; }
void bm_provisoire(void) { drapeaux_suivants |= BM_PROVISOIRE; }
struct bm_entree *bm_derniere(void) { return &entrees[n_entrees - 1]; }

static struct bm_entree *nouvelle(const char *nom, u32 attendu, u32 obtenu, u8 statut) {
  struct bm_entree *e;
  if (n_entrees >= BM_MAX_ENTREES) n_entrees = BM_MAX_ENTREES - 1;
  e = &entrees[n_entrees++];
  copie_nom(e->nom, nom, sizeof e->nom);
  copie_nom(e->ref, ref_courante, sizeof e->ref);
  e->attendu = attendu;
  e->obtenu = obtenu;
  e->aux0 = e->aux1 = 0;
  e->statut = statut;
  e->drapeaux = drapeaux_suivants;
  e->section = (u16)n_section;
  e->reserve = 0;
  drapeaux_suivants = 0;
  bloc[2] = n_entrees;
  return e;
}

int bm_verifie(const char *nom, u32 attendu, u32 obtenu) {
  int ok = attendu == obtenu;
  nouvelle(nom, attendu, obtenu, ok ? BM_CONFORME : BM_ECART);
  if (ok) n_conformes++;
  else {
    n_ecarts++;
    if (ligne_ecran < 24) {
      ecrit(2, ligne_ecran, 2, nom);
      ecrit_hex(31, ligne_ecran++, 2, obtenu, 8);
    }
  }
  return ok;
}

void bm_releve(const char *nom, u32 valeur) { nouvelle(nom, 0, valeur, BM_RELEVE); }

struct bm_releve *bm_nouveau_releve(void) {
  struct bm_releve *r;
  if (n_releves >= BM_MAX_RELEVES) return 0;
  r = &releves[n_releves++];
  r->entree = n_entrees - 1;
  bloc[4] = n_releves;
  return r;
}

static u16 ombre_vdp2[0x90];
void v2w(unsigned r, u16 v) { ombre_vdp2[r >> 1] = v; REG16(VDP2 + r) = v; }
u16 v2r(unsigned r) { return ombre_vdp2[r >> 1]; }

void bm_etat_tampon(void) {
  u32 i;
  for (i = 0; i < 512 * 256 * 2; i += 4) REG32(BM_ETAT + 0x2000 + i) = REG32(0x25C80000 + i);
}

void bm_etat_scene(int avec) {
  u32 i;
  REG32(BM_ETAT + 0x124) = 0;                    // marque « SIM2 » de la scène précédente
  if (!avec) { REG32(BM_ETAT) = 0; return; }
  for (i = 0; i < 0x120; i += 2) REG16(BM_ETAT + 4 + i) = ombre_vdp2[i >> 1];
  REG16(BM_ETAT + 4 + 0x04) = TVSTAT;            // TVSTAT relu (bit 0 : PAL) à la place de son ombre
  for (i = 0; i < 0x1000; i += 4) REG32(BM_ETAT + 0x200 + i) = REG32(VDP2_CRAM + i);
  for (i = 0; i < 0x80000; i += 4) REG32(BM_ETAT + 0x42000 + i) = REG32(VDP2_VRAM + i);
  REG32(BM_ETAT) = 0x4B424531;                  // "KBE1"
}

void bm_scene_sans_attente(u32 numero) { bloc[3] = numero; }

void bm_scene(u32 numero) {
  int i;
  bloc[3] = numero;
  for (i = 0; i < 8; i++) attente_vblank();
}

void bm_fin(void) {
  ecrit(1, 25, 0, "VERIFICATIONS");
  ecrit_dec(15, 25, 0, n_conformes + n_ecarts);
  ecrit(1, 26, 1, "CONFORMES");
  ecrit_dec(15, 26, 1, n_conformes);
  ecrit(21, 26, n_ecarts ? 2 : 1, "ECARTS");
  ecrit_dec(28, 26, n_ecarts ? 2 : 1, n_ecarts);
  attente_vblank();
  attente_vblank();
  bloc[1] = 1;
}

// Écrans des écarts et des relevés, pour lire les verdicts sur console : une entrée par ligne,
// 24 par page (lignes 1 à 24, le pied reste aux lignes 25 et 26), pages tournées toutes les 300
// images, en boucle. La première page donne les indices des écarts en clair (une photo suffit),
// les suivantes le détail : un écart (rouge) montre « attendu / obtenu » sur 40 colonnes (nom abrégé
// à 19 caractères) ; un relevé (jaune) montre sa valeur.
void bm_ecarts(void) {
  u32 i, n = 0, pages, page;
  char vide[41], court[20];
  int l;

  for (i = 0; i < n_entrees; i++) if (entrees[i].statut != BM_CONFORME) n++;
  pages = 1 + (n ? (n + 23) / 24 : 1);
  for (i = 0; i < 40; i++) vide[i] = ' ';
  vide[40] = 0;
  for (page = 0;; page = (page + 1) % pages) {
    u32 k = 0;
    for (i = 0; i < 25; i++) ecrit(0, (int)i, 0, vide);
    ecrit(0, 0, 3, "ECARTS ET RELEVES");
    ecrit(19, 0, 0, "PAGE");
    ecrit_dec(24, 0, 0, page + 1);
    ecrit(26, 0, 0, "/");
    ecrit_dec(27, 0, 0, pages);
    if (page == 0) {
      ecrit(1, 1, 2, "INDICES DES ECARTS");
      ecrit_dec(20, 1, 2, n_ecarts);
      l = 2;
      for (i = 0; i < n_entrees && l < 25; i++) {
        if (entrees[i].statut != BM_ECART) continue;
        ecrit_dec((int)((k % 13) * 3), l, 2, i);
        if (++k % 13 == 0) l++;
      }
    } else {
      l = 1;
      for (i = 0; i < n_entrees && l < 25; i++) {
        struct bm_entree *e = &entrees[i];
        u32 j;
        if (e->statut == BM_CONFORME) continue;
        if (k++ / 24 != page - 1) continue;
        ecrit_dec(0, l, 0, i);
        if (e->statut == BM_ECART) {
          for (j = 0; j < 19 && e->nom[j]; j++) court[j] = e->nom[j];
          court[j] = 0;
          ecrit(3, l, 2, court);
          ecrit_hex(23, l, 1, e->attendu, 8);
          ecrit(31, l, 0, "/");
          ecrit_hex(32, l++, 2, e->obtenu, 8);
        } else {
          ecrit(3, l, 3, e->nom);
          ecrit_hex(32, l++, 3, e->obtenu, 8);
        }
      }
    }
    bm_attend_images(300);
  }
}

// BM_TRANCHES (construire.sh, variable BANC_TRANCHES) : masque des tranches à jouer, pour ne relancer
// que les tests touchés par un correctif (1 VDP1, 2 scènes, 4 plans, 8 registres, 16 tracé, 32 cache,
// 64 SMPC, 128 CD, 256 SCSP, 512 SH7604, 2048 SCU ; 1024 ajoute les cas qui font planter Kronos). Les verdicts d'une passe partielle ne se comparent pas à la référence enregistrée.
#ifndef BM_TRANCHES
#define BM_TRANCHES 0xBFF
#endif
void principal(void) {
  bm_init();
  if (BM_TRANCHES & 1) tests_vdp1();
  else {                                           // les tranches suivantes comptent sur le mode manuel du VDP1
    attente_vblank(); REG16(0x25D00002) = 3; attente_vblank(); attente_vblank();
  }
  if (BM_TRANCHES & 2) tests_scenes();
  if (BM_TRANCHES & 4) tests_plans();
  if (BM_TRANCHES & 8) { tests_registres(); tests_sauvegarde(); tests_cartouche(); }
  if (BM_TRANCHES & 16) tests_trace();
  if (BM_TRANCHES & 32) tests_cache();
  if (BM_TRANCHES & 64) tests_smpc();
  if (BM_TRANCHES & 128) tests_cd();
  if (BM_TRANCHES & 256) tests_scsp();
  if (BM_TRANCHES & 512) { tests_sh2(); tests_sh7604(); }
  if (BM_TRANCHES & 2048) tests_scu();
  if (BM_TRANCHES & 64) tests_smpc_fin();
  if (BM_TRANCHES & 512) tests_sh2_durees();     // en dernier : les numéros des sections précédentes ne bougent pas
  bm_fin();
  for (;;) attente_vblank();
}

// Durées mesurées au FRT (φ/8) ramenées au temps émulé : le FRT de l'émulateur peut ne pas tourner au
// bon rythme (vérifié à part, « FRT TICS PAR IMAGE ») ; on mesure ses tics sur deux images et on rapporte
// chaque durée aux tics nominaux d'une image (263 ou 313 lignes de 427 points de 4 φ).
static u32 tics_par_image;
// Tics nominaux d'une image : 263 ou 313 lignes de 427 points (horloge du système en mode 320) ou de 455
// points (mode 352, après CKCHG352 : le BIOS peut laisser l'une ou l'autre), 4 φ par point, FRT à φ/8.
// Le mode vient du bit DOTSEL d'OREG10 (INTBACK, état seul ; manuel du SMPC).
static int horloge_352 = -1;
u32 bm_tics_nominaux(void) {
  if (horloge_352 < 0) {
    while (REG8(0x20100063) & 1) {}
    REG8(0x20100001) = 0x01; REG8(0x20100003) = 0x00; REG8(0x20100005) = 0xF0;
    REG8(0x20100063) = 1; REG8(0x2010001F) = 0x10;
    while (REG8(0x20100063) & 1) {}
    horloge_352 = (REG8(0x20100035) >> 6) & 1;
  }
  return ((REG16(0x25F80004) & 1) ? 313u : 263u) * (horloge_352 ? 455u : 427u) / 2u;
}
// Fréquence φ de l'horloge du système (SH-2) : NTSC 26,874 ou 28,636 MHz, PAL 26,6875 ou 28,4375 MHz
u32 bm_phi_hz(void) {
  (void)bm_tics_nominaux();
  if (REG16(0x25F80004) & 1) return horloge_352 ? 28437500u : 26687500u;
  return horloge_352 ? 28636360u : 26874100u;
}
u32 bm_tics_vers_reels(u32 t) {
  if (!tics_par_image) {
    u32 tot = 0, j;
    u16 av, tt;
    REG8(0xFFFFFE16) = 0;
    while (!(REG16(0x25F80004) & 8)) {}
    while (REG16(0x25F80004) & 8) {}
    av = (u16)((REG8(0xFFFFFE12) << 8) | REG8(0xFFFFFE13));
    for (j = 0; j < 2; j++) {
      while (!(REG16(0x25F80004) & 8)) { tt = (u16)((REG8(0xFFFFFE12) << 8) | REG8(0xFFFFFE13)); tot += (u16)(tt - av); av = tt; }
      while (REG16(0x25F80004) & 8) { tt = (u16)((REG8(0xFFFFFE12) << 8) | REG8(0xFFFFFE13)); tot += (u16)(tt - av); av = tt; }
    }
    tics_par_image = tot / 2 ? tot / 2 : 1;
  }
  return (u32)(((unsigned long long)t * bm_tics_nominaux()) / tics_par_image);
}

// Attend `n` images au FRT, sans regarder TVSTAT (écran éteint : VBLANK peut rester à 1)
void bm_attend_images(u32 n) {
  u32 t = 0, cible;
  u16 av, tt;
  (void)bm_tics_vers_reels(1);                    // mesure les tics par image si ce n'est pas fait
  cible = n * tics_par_image;
  REG8(0xFFFFFE16) = 0;
  av = (u16)((REG8(0xFFFFFE12) << 8) | REG8(0xFFFFFE13));
  while (t < cible) { tt = (u16)((REG8(0xFFFFFE12) << 8) | REG8(0xFFFFFE13)); t += (u16)(tt - av); av = tt; }
}
