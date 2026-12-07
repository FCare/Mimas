// Tranche « scènes » : ce que voient les jeux, c'est-à-dire la sortie du VDP2 avec les
// sprites du VDP1 dedans. La sortie vidéo n'est pas relisible par le programme : chaque scène
// est affichée, signalée à kronos-run qui la capture, et accompagnée de l'image attendue,
// calculée ici point par point d'après le manuel et rangée par plages (longueur, couleur).
// outils/rapport.py compare la capture à cette image.
//
// Source de vérité : « VDP2 User's Manual », ST-058-R2-060194. Chapitres cités : 8 (fenêtres),
// 9 (données de sprite), 11 (priorités), 12 (calcul de couleur), 13 (décalage de couleur).
//
// Les plans sont unis (un motif plein répété) : l'image attendue ne dépend alors que de ce
// que la scène vérifie (fenêtres, priorités, mélange), pas du rendu des motifs.
#include "banc.h"
#include "tickets.h"

#define VDP2 0x25F80000
#define VRAM2 0x25E00000
#define CRAM 0x25F00000
#define R2(o) REG16(VDP2 + (o))

#define VRAM1 0x25C00000
#define FBCR REG16(0x25D00002)
#define PTMR REG16(0x25D00004)
#define EDSR REG16(0x25D00010)

#define L 320
#define H 224

// Couleurs (RVB 5 bits, format de la CRAM en mode 0)
#define C_FOND 0x2000
#define C_SPRITE 0x7FFF
static const u16 c_plan[4] = {0x001F, 0x03E0, 0x7C00, 0x03FF};   // NBG0 rouge, NBG1 vert, NBG2 bleu, NBG3 jaune

// ---- image attendue --------------------------------------------------------------------
struct scene {
  char nom[28];
  char ref[12];
  u32 plages;        // nombre de plages
  u32 tolerance;     // écart admis par composante, sur 5 bits
  u8 aux[8];         // réglages de la scène, pour le rapport
  u32 provisoire;
  u16 donnees[];     // (longueur, couleur) ...
};
static struct scene *const sc = (struct scene *)BM_SCENE;
static u32 numero;
static u16 pl_couleur;
static u32 pl_longueur;

static void sc_debut(const char *nom, const char *ref) {
  int i;
  for (i = 0; i < 27 && nom[i]; i++) sc->nom[i] = nom[i];
  for (; i < 28; i++) sc->nom[i] = 0;
  for (i = 0; i < 11 && ref[i]; i++) sc->ref[i] = ref[i];
  for (; i < 12; i++) sc->ref[i] = 0;
  for (i = 0; i < 8; i++) sc->aux[i] = 0;
  sc->plages = 0;
  sc->tolerance = 0;
  sc->provisoire = 0;
  pl_longueur = 0;
}

static void sc_vide(void) {
  if (pl_longueur) {
    sc->donnees[sc->plages * 2] = (u16)pl_longueur;
    sc->donnees[sc->plages * 2 + 1] = pl_couleur;
    sc->plages++;
    pl_longueur = 0;
  }
}
static void sc_point(u16 c) {
  if (pl_longueur && (c != pl_couleur || pl_longueur == 0xFFFF)) sc_vide();
  pl_couleur = c;
  pl_longueur++;
}

// Affiche la scène quelques images, la signale, la tient le temps de la capture.
static void sc_capture(void) {
  int i;
  sc_vide();
  bm_etat_scene(0);                              // scènes à image attendue calculée ici : pas d'état
  for (i = 0; i < 4; i++) attente_vblank();
  bm_scene(++numero);
}

static u32 modele_provisoire, modele_tolerance;
void sc_provisoire(void) { modele_provisoire = 1; }
void sc_tolerance(u32 t) { modele_tolerance = t; }      // écart admis sur 5 bits pour la prochaine scène à modèle   // la prochaine scène à modèle repose sur une lecture personnelle

// Scène à modèle : pas d'image attendue ici, l'état complet est livré au modèle de l'hôte.
// Scène à modèle dont l'attendu vient du VDP2 du cœur MiSTer simulé (modele/vdp2_mister) plutôt que
// du modèle écrit d'après le manuel : pour ce que celui-ci ne rend pas (cycles d'accès à la VRAM).
// Scène dont l'attendu vient de l'oracle du rendu (yabause/src/core/video/oracle, tests/oracle/scene.c) :
// marque « ORA1 » à la place de « SIM2 ».
void sc_modele_oracle(const char *nom, const char *ref) {
  int i;
  sc_debut(nom, ref);
  sc->provisoire = modele_provisoire;
  sc->tolerance = modele_tolerance;
  modele_provisoire = modele_tolerance = 0;
  bm_etat_scene(1);
  REG32(BM_ETAT + 0x124) = 0x4F524131;            // "ORA1"
  for (i = 0; i < 4; i++) attente_vblank();
  bm_scene(++numero);
  REG32(BM_ETAT + 0x124) = 0;
}

void sc_modele_sim(const char *nom, const char *ref) {
  int i;
  sc_debut(nom, ref);
  sc->provisoire = modele_provisoire;
  sc->tolerance = modele_tolerance;
  modele_provisoire = modele_tolerance = 0;
  bm_etat_scene(1);
  REG32(BM_ETAT + 0x124) = 0x53494D32;            // "SIM2" : attendu à tirer de la simulation
  for (i = 0; i < 4; i++) attente_vblank();
  bm_scene(++numero);
  REG32(BM_ETAT + 0x124) = 0;
}

// Écran éteint (TVMD = tvmd, DISP = 0) : l'image montre l'écran de fond si BDCLMD = 1, du noir sinon
// (manuel 3.1 ; attendu du modèle : la simulation de MiSTer, partie d'un reset, n'a pas de couleur de fond
// chargée quand l'écran est déjà éteint, elle rend du noir dans les deux cas). TVSTAT n'est plus un repère
// (VBLANK peut rester à 1) : attentes au FRT ; l'affichage est rallumé après la capture.
void sc_modele_eteint(const char *nom, const char *ref, u16 tvmd) {
  u16 anc = v2r(0x00);
  (void)bm_tics_vers_reels(1);                    // rythme du FRT mesuré tant que l'écran est allumé
  sc_debut(nom, ref);
  sc->provisoire = modele_provisoire;
  sc->tolerance = modele_tolerance;
  modele_provisoire = modele_tolerance = 0;
  v2w(0x00, tvmd);
  bm_etat_scene(1);
  bm_attend_images(4);
  bm_scene_sans_attente(++numero);
  bm_attend_images(16);
  v2w(0x00, anc);
  bm_attend_images(10);
}

void sc_modele(const char *nom, const char *ref) {
  int i;
  sc_debut(nom, ref);
  sc->provisoire = modele_provisoire;
  sc->tolerance = modele_tolerance;
  modele_provisoire = modele_tolerance = 0;
  bm_etat_scene(1);
  for (i = 0; i < 4; i++) attente_vblank();
  bm_scene(++numero);
}

static void ecrit_coupe(u32 adr, u16 v) {
  if (adr < 0x200) v2w(adr, v);
  else if (adr >= 0x100000) REG16(0x25F00000 + (adr - 0x100000)) = v;
  else REG16(0x25E00000 + adr) = v;
}

// Scène de tracé du VDP1 : l'état « KBV1 » est déjà rangé (rom/trace.c) ; l'attendu vient du
// VDP1 du cœur MiSTer simulé (modele/vdp1_mister).
void sc_modele_vdp1(const char *nom, const char *ref) {
  int i;
  sc_debut(nom, ref);
  sc->provisoire = modele_provisoire;
  sc->tolerance = modele_tolerance;
  modele_provisoire = modele_tolerance = 0;
  for (i = 0; i < 2; i++) attente_vblank();
  bm_scene(++numero);
}

#define TVSTAT_C REG16(0x25F80004)
void sc_modele_coupe(const char *nom, const char *ref, int ligne, int n, const u32 *adr, const u16 *anc, const u16 *nouv) {
  int i, f, l;
  u16 avant, t;
  sc_debut(nom, ref);
  sc->provisoire = modele_provisoire;
  sc->tolerance = modele_tolerance;
  modele_provisoire = modele_tolerance = 0;
  for (i = 0; i < n; i++) ecrit_coupe(adr[i], anc[i]);
  bm_etat_scene(1);
  // liste des changements pour le modèle (BM_ETAT + 0x130, voir modele/vdp2ref.c)
  REG32(BM_ETAT + 0x130) = 0x4B424C31;           // "KBL1"
  REG16(BM_ETAT + 0x134) = (u16)ligne;
  REG16(BM_ETAT + 0x136) = (u16)n;
  for (i = 0; i < n; i++) { REG32(BM_ETAT + 0x138 + i * 8) = adr[i]; REG32(BM_ETAT + 0x13C + i * 8) = nouv[i]; }
  for (f = 0; f < 16; f++) {
    while (!(TVSTAT_C & 8)) {}
    for (i = 0; i < n; i++) ecrit_coupe(adr[i], anc[i]);
    while (TVSTAT_C & 8) {}
    // la ligne `ligne` commence après le retour horizontal de la ligne précédente : `ligne` débuts
    // de HBLANK depuis la fin du retour vertical (bords des drapeaux : cœur MiSTer)
    avant = TVSTAT_C & 4;
    for (l = 0; l < ligne;) { t = TVSTAT_C; if ((t & 4) && !avant) l++; avant = t & 4; }
    for (i = 0; i < n; i++) ecrit_coupe(adr[i], nouv[i]);
    if (f == 4) bm_scene_sans_attente(++numero);
  }
  while (!(TVSTAT_C & 8)) {}
  for (i = 0; i < n; i++) ecrit_coupe(adr[i], anc[i]);
  REG32(BM_ETAT + 0x130) = 0;
}

// Comme sc_modele_coupe, mais chaque changement a sa ligne (lignes[] croissantes) : plusieurs
// changements par image. Liste « KBL2 » pour le modèle : adresse, ligne, nouvelle valeur.
void sc_modele_coupes(const char *nom, const char *ref, int n, const u16 *lignes, const u32 *adr, const u16 *anc, const u16 *nouv) {
  int i, f, l, j;
  u16 avant, t;
  sc_debut(nom, ref);
  sc->provisoire = modele_provisoire;
  sc->tolerance = modele_tolerance;
  modele_provisoire = modele_tolerance = 0;
  for (i = n - 1; i >= 0; i--) ecrit_coupe(adr[i], anc[i]);
  bm_etat_scene(1);
  REG32(BM_ETAT + 0x130) = 0x4B424C32;           // "KBL2"
  REG16(BM_ETAT + 0x134) = 0;
  REG16(BM_ETAT + 0x136) = (u16)n;
  for (i = 0; i < n; i++) { REG32(BM_ETAT + 0x138 + i * 8) = adr[i]; REG16(BM_ETAT + 0x13C + i * 8) = lignes[i]; REG16(BM_ETAT + 0x13E + i * 8) = nouv[i]; }
  for (f = 0; f < 16; f++) {
    while (!(TVSTAT_C & 8)) {}
    for (i = n - 1; i >= 0; i--) ecrit_coupe(adr[i], anc[i]);
    while (TVSTAT_C & 8) {}
    avant = TVSTAT_C & 4;
    for (l = 0, j = 0; j < n;) {
      while (j < n && lignes[j] == l) { ecrit_coupe(adr[j], nouv[j]); j++; }
      if (j >= n) break;
      t = TVSTAT_C; if ((t & 4) && !avant) l++; avant = t & 4;
    }
    if (f == 4) bm_scene_sans_attente(++numero);
  }
  while (!(TVSTAT_C & 8)) {}
  for (i = n - 1; i >= 0; i--) ecrit_coupe(adr[i], anc[i]);
  REG32(BM_ETAT + 0x130) = 0;
}

// Changement au milieu d'une ligne : à chaque image, au début de la ligne `ligne`, attend que HCNT
// (figé par la lecture d'EXTEN ; en 320 points, HCNT = 2 x le point) atteigne 2 x `point`, écrit les
// nouvelles valeurs, relève HCNT juste après et range le point relevé dans la liste « KBL3 » pour le
// modèle (la dernière image capturée fait foi). Si HCNT n'avance pas, l'attente s'arrête au bout de
// quelques milliers de lectures et le point relevé est celui que rend HCNT.
void sc_modele_milieu(const char *nom, const char *ref, int ligne, int point, int n, const u32 *adr, const u16 *anc, const u16 *nouv) {
  int i, f, l;
  u16 avant, t, h = 0;
  sc_debut(nom, ref);
  sc->provisoire = modele_provisoire;
  sc->tolerance = modele_tolerance;
  modele_provisoire = modele_tolerance = 0;
  for (i = 0; i < n; i++) ecrit_coupe(adr[i], anc[i]);
  bm_etat_scene(1);
  REG32(BM_ETAT + 0x130) = 0x4B424C33;           // "KBL3"
  REG16(BM_ETAT + 0x134) = 0;
  REG16(BM_ETAT + 0x136) = (u16)n;
  for (f = 0; f < 16; f++) {
    u32 k;
    while (!(TVSTAT_C & 8)) {}
    for (i = 0; i < n; i++) ecrit_coupe(adr[i], anc[i]);
    while (TVSTAT_C & 8) {}
    avant = TVSTAT_C & 4;
    for (l = 0; l < ligne;) { t = TVSTAT_C; if ((t & 4) && !avant) l++; avant = t & 4; }
    // HCNT : HCT x 2 ; HCT compte 0 à 15AH puis saute à 1B0H-1FFH pendant le retour de ligne (VDP2 de
    // MiSTer). On attend d'abord la partie affichée de la ligne (HCT < 320), puis le point voulu.
    for (k = 0; k < 4000; k++) { (void)REG16(0x25F80002); if ((REG16(0x25F80008) & 0x3FF) < 2 * 320) break; }
    for (k = 0; k < 4000; k++) { (void)REG16(0x25F80002); if ((REG16(0x25F80008) & 0x3FF) >= (u16)(2 * point)) break; }
    for (i = 0; i < n; i++) ecrit_coupe(adr[i], nouv[i]);
    (void)REG16(0x25F80002);
    h = (u16)((REG16(0x25F80008) & 0x3FF) >> 1);
    if (h >= 0x1B0) h = 0;                       // retour de ligne d'avant le début : comme le point 0
    if (f == 4) {
      for (i = 0; i < n; i++) {
        REG32(BM_ETAT + 0x138 + i * 12) = adr[i];
        REG16(BM_ETAT + 0x13C + i * 12) = (u16)ligne;
        REG16(BM_ETAT + 0x13E + i * 12) = (u16)(h < 320 ? h : 319);
        REG16(BM_ETAT + 0x140 + i * 12) = nouv[i];
      }
      bm_scene_sans_attente(++numero);
    }
  }
  while (!(TVSTAT_C & 8)) {}
  for (i = 0; i < n; i++) ecrit_coupe(adr[i], anc[i]);
  REG32(BM_ETAT + 0x130) = 0;
}

// Changement par interruption de la minuterie 0 de la SCU (vecteur 43H, niveau 12) à la ligne `ligne`,
// comme le font les jeux ; liste « KBL1 » pour le modèle (même attendu que sc_modele_coupe).
static const u32 *it_adr;
static const u16 *it_nouv;
static int it_n;
static volatile u32 it_compte, it_ligne;
static void __attribute__((interrupt_handler)) it_t0(void) {
  int i;
  (void)REG16(0x25F80002);                       // EXTEN fige HCNT et VCNT
  it_ligne = REG16(0x25F8000A) & 0x3FF;
  it_compte++;
  for (i = 0; i < it_n; i++) ecrit_coupe(it_adr[i], it_nouv[i]);
  REG32(0x25FE00A0) = 0xBFFF & ~0x08u;           // prise, l'interruption a remis IMS à BFFFH : on le récrit
}
// interruption restée présentée au SH-2 pendant qu'il la masquait : prise d'abord, elle remasque tout
static void __attribute__((interrupt_handler)) it_autre(void) {
  REG32(0x25FE00A0) = 0xBFFF & ~0x08u;
}
static u32 sr_lit(void) { u32 v; __asm__ volatile("stc sr,%0" : "=r"(v)); return v; }
static void sr_ecrit(u32 v) { __asm__ volatile("ldc %0,sr" : : "r"(v)); }
static u32 vbr_lit(void) { u32 v; __asm__ volatile("stc vbr,%0" : "=r"(v)); return v; }
void sc_modele_it(const char *nom, const char *ref, int ligne, int n, const u32 *adr, const u16 *anc, const u16 *nouv) {
  volatile u32 *vbr = (volatile u32 *)vbr_lit();
  u32 anc_v[14], sr = sr_lit();
  int i, f;
  for (i = 0; i < 14; i++) { anc_v[i] = vbr[0x40 + i]; vbr[0x40 + i] = (u32)it_autre; }
  sc_debut(nom, ref);
  sc->provisoire = modele_provisoire;
  sc->tolerance = modele_tolerance;
  modele_provisoire = modele_tolerance = 0;
  for (i = 0; i < n; i++) ecrit_coupe(adr[i], anc[i]);
  bm_etat_scene(1);
  REG32(BM_ETAT + 0x130) = 0x4B424C31;           // "KBL1"
  REG16(BM_ETAT + 0x134) = (u16)ligne;
  REG16(BM_ETAT + 0x136) = (u16)n;
  for (i = 0; i < n; i++) { REG32(BM_ETAT + 0x138 + i * 8) = adr[i]; REG32(BM_ETAT + 0x13C + i * 8) = nouv[i]; }
  it_adr = adr; it_nouv = nouv; it_n = n;
  it_compte = 0; it_ligne = 0xFFFF;
  vbr[0x43] = (u32)it_t0;
  // T0C : la minuterie 0 lève son drapeau à la fin de la ligne T0C - 2 (MiSTer et Mednafen, rom/scu.c) ;
  // le gestionnaire écrit pendant ce retour de ligne, le changement vaut à partir de la ligne T0C - 1 :
  // T0C = ligne + 1 pour qu'il tombe sur la ligne nommée
  REG32(0x25FE0090) = (u32)(ligne + 1);          // T0C
  REG32(0x25FE0098) = 1;                         // T1MD : minuteries en service
  REG32(0x25FE00A4) = ~0x08u;
  REG32(0x25FE00A0) = 0xBFFF & ~0x08u;           // minuterie 0 seule démasquée (IMS n'est qu'en écriture)
  sr_ecrit((sr & ~0xF0u) | 0xB0u);               // masque 11 : le niveau 12 passe
  for (f = 0; f < 16; f++) {
    while (!(TVSTAT_C & 8)) {}
    for (i = 0; i < n; i++) ecrit_coupe(adr[i], anc[i]);
    while (TVSTAT_C & 8) {}
    if (f == 4) bm_scene_sans_attente(++numero);
  }
  sr_ecrit(sr | 0xF0u);
  REG32(0x25FE00A0) = 0xBFFF;
  REG32(0x25FE0098) = 0;
  for (i = 0; i < 14; i++) vbr[0x40 + i] = anc_v[i];
  sr_ecrit(sr);
  while (!(TVSTAT_C & 8)) {}
  for (i = 0; i < n; i++) ecrit_coupe(adr[i], anc[i]);
  REG32(BM_ETAT + 0x130) = 0;  bm_releve("IT SCU : INTERRUPTIONS", it_compte);
  bm_releve("IT SCU : VCNT DANS L'IT", it_ligne);
}

// ---- mise en place des plans unis ------------------------------------------------------
// Motif 0x81 : plein de l'indice 1. Plans de NBG0 à NBG3 en VRAM 0x8000, 0xA000, 0xC000,
// 0xE000 ; NBGn prend la palette 4 + n.
static void plans_unis(void) {
  int n, i;
  for (i = 0; i < 32; i += 4) REG32(VRAM2 + 0x81 * 32 + i) = 0x11111111;
  for (n = 0; n < 4; n++) {
    for (i = 0; i < 0x2000; i += 2) REG16(VRAM2 + 0x8000 + n * 0x2000 + i) = (u16)(((4 + n) << 12) | 0x81);
    REG16(CRAM + ((4 + n) * 16 + 1) * 2) = c_plan[n];
  }
  REG16(CRAM + 0x101 * 2) = C_SPRITE;
}

static void scene_registres(void) {
  int i;
  v2w(0x20, 0);
  v2w(0x10, 0x0123);                             // CYCA0 : noms de motif de NBG0 à NBG3,
  v2w(0x12, 0x4567);                             //         puis leurs motifs
  for (i = 0; i < 4; i++) {
    v2w(0x30 + i * 2, 0x8000);                   // PNCNn : un mot
    v2w(0x40 + i * 4, (u16)((4 + i) * 0x0101));  // plans A et B
    v2w(0x42 + i * 4, (u16)((4 + i) * 0x0101));  // plans C et D
  }
  for (i = 0xC0; i < 0xE0; i += 2) v2w(i, 0);    // fenêtres
  v2w(0xE0, 0x0000);                             // SPCTL : type 0, palette seule
  v2w(0xE4, 0); v2w(0xE6, 0);                    // décalages d'adresse CRAM
  v2w(0xEC, 0);                                  // CCCTL
  v2w(0xF0, 0x0505); v2w(0xF2, 0x0505); v2w(0xF4, 0x0505); v2w(0xF6, 0x0505);
  v2w(0xF8, 0x0304);                             // NBG0 : 4, NBG1 : 3
  v2w(0xFA, 0x0102);                             // NBG2 : 2, NBG3 : 1
  for (i = 0x100; i < 0x120; i += 2) v2w(i, 0);  // rapports, décalage de couleur
  v2w(0x20, 0x000F);
}

static void console_registres(void) {
  int i;
  v2w(0x20, 0);
  v2w(0x10, 0x04FF);
  v2w(0x12, 0xFFFF);
  v2w(0x40, 0x0202); v2w(0x42, 0x0202);
  for (i = 0xC0; i < 0xE0; i += 2) v2w(i, 0);
  v2w(0xE0, 0x0020);
  v2w(0xE4, 0); v2w(0xE6, 0); v2w(0xEC, 0);
  v2w(0xF0, 0x0606); v2w(0xF2, 0x0606); v2w(0xF4, 0x0606); v2w(0xF6, 0x0606);
  v2w(0xF8, 0x0007);
  v2w(0xFA, 0);
  for (i = 0x100; i < 0x120; i += 2) v2w(i, 0);
  v2w(0x20, 0x0001);
}

// ---- sprites : liste de rectangles tracée puis présentée -------------------------------
static int n_cmd;
static volatile u16 *commande(u16 ctrl) {
  volatile u16 *c = (volatile u16 *)(VRAM1 + n_cmd * 32);
  int i;
  for (i = 0; i < 16; i++) c[i] = 0;
  c[0] = ctrl;
  n_cmd++;
  return c;
}
static void sp_rect(u16 pmod, u16 valeur, int x0, int y0, int x1, int y1) {
  volatile u16 *c = commande(4);
  c[2] = (u16)(0x00C0 | pmod);
  c[3] = valeur;
  c[6] = (u16)x0; c[7] = (u16)y0; c[8] = (u16)x1; c[9] = (u16)y0;
  c[10] = (u16)x1; c[11] = (u16)y1; c[12] = (u16)x0; c[13] = (u16)y1;
}
static void sp_debut(void) {
  volatile u16 *c;
  n_cmd = 0;
  c = commande(9); c[10] = L - 1; c[11] = H - 1;
  c = commande(8); c[10] = L - 1; c[11] = H - 1;
  commande(0xA);
  sp_rect(0, 0, 0, 0, L - 1, H - 1);             // tampon vidé
}
// Trace dans le tampon caché puis échange les tampons (mode manuel, VDP1 4.2).
static void sp_presente(void) {
  u32 i;
  commande(0x8000);
  PTMR = 1;
  for (i = 0; i < 2000000; i++)
    if (EDSR & 2) break;
  attente_vblank();
  FBCR = 3;
  attente_vblank();
  attente_vblank();
}

// ================== fenêtres (chapitre 8) =================================================
// Octet de réglage d'un écran : bit 7 logique (0 OU, 1 ET), bit 5 SW utilisée, bit 4 zone de
// SW, bit 3 W1 utilisée, bit 2 zone de W1, bit 1 W0 utilisée, bit 0 zone de W0 (0 : l'intérieur
// est la zone active, 1 : l'extérieur). La zone active d'une fenêtre de transparence rend
// l'écran transparent (8.2).
struct fenetre {
  u16 sx, sy, ex, ey;     // valeurs écrites dans les registres
  int par_ligne;          // table de lignes en VRAM
};
static struct fenetre w[2];
static u16 table_lignes[2][H][2];
// Zone du tampon de sprites dont le bit 15 est à 1 (fenêtre de sprites), et zone visible
static int sw_x0, sw_y0, sw_x1, sw_y1, sv_x0, sv_y0, sv_x1, sv_y1;

static int dans(int n, int x, int y) {
  // 8.1 : en mode normal le bit 0 de la coordonnée horizontale est sans effet ; les bords font partie
  // de l'intérieur. Coordonnées hors de l'écran : règles du cœur MiSTer, référence prioritaire
  // (VDP2.sv, W0_HIT) : un début horizontal >= 360H vaut le bord gauche ; une fin >= 360H ou égale à
  // 2ECH annule la fenêtre sur la ligne ; un début vertical à 1FEH ou une fin >= 1FEH : aucune ligne ;
  // une fin verticale de F0H à 1EDH : toutes les lignes.
  unsigned sx = w[n].sx & 0x3FF, ex = w[n].ex & 0x3FF, sy = w[n].sy & 0x1FF, ey = w[n].ey & 0x1FF;
  int vy = ((unsigned)y >= sy && (unsigned)y <= ey && sy != 0x1FE && ey < 0x1FE) || (ey >= 0xF0 && ey <= 0x1ED);
  if (!vy) return 0;
  if (w[n].par_ligne) {
    sx = table_lignes[n][y][0] & 0x3FF;
    ex = table_lignes[n][y][1] & 0x3FF;
  }
  ex &= 0x3FE;
  if (ex >= 0x360 || ex == 0x2EC) return 0;
  return (x >= (int)(sx >> 1) || sx >= 0x360) && x <= (int)(ex >> 1);
}
static int dans_sw(int x, int y) { return x >= sw_x0 && x <= sw_x1 && y >= sw_y0 && y <= sw_y1; }

static int transparent(u8 r, int x, int y) {
  int ou = 0, et = 1, v;
  if (r & 0x02) { v = dans(0, x, y); if (r & 0x01) v = !v; ou |= v; et &= v; }
  if (r & 0x08) { v = dans(1, x, y); if (r & 0x04) v = !v; ou |= v; et &= v; }
  if (r & 0x20) { v = dans_sw(x, y); if (r & 0x10) v = !v; ou |= v; et &= v; }
  // Aucune fenêtre utilisée : rien d'actif en OU, tout l'écran actif en ET (8, bit xxLOG).
  return (r & 0x80) ? et : ou;
}

static void pose_fenetres(void) {
  int n, y;
  for (n = 0; n < 2; n++) {
    v2w(0xC0 + n * 8, w[n].sx);
    v2w(0xC2 + n * 8, w[n].sy);
    v2w(0xC4 + n * 8, w[n].ex);
    v2w(0xC6 + n * 8, w[n].ey);
    if (w[n].par_ligne) {
      u32 adr = 0x10000 + (u32)n * 0x1000;
      for (y = 0; y < H; y++) {
        REG16(VRAM2 + adr + y * 4) = table_lignes[n][y][0];
        REG16(VRAM2 + adr + y * 4 + 2) = table_lignes[n][y][1];
      }
      // LWTAn : bits 18 à 1 d'une adresse comptée en mots, comme les autres tables du VDP2
      // (le bit 0 manque parce qu'une ligne occupe deux mots).
      v2w(0xD8 + n * 4, (u16)(0x8000 | ((adr >> 17) & 7)));
      v2w(0xDA + n * 4, (u16)((adr >> 1) & 0xFFFE));
    } else {
      v2w(0xD8 + n * 4, 0);
      v2w(0xDA + n * 4, 0);
    }
  }
}

// Image attendue d'une scène de fenêtres : r[0..3] pour NBG0 à NBG3, r[4] pour les sprites.
static void attendu_fenetres(const u8 *r, u16 actifs) {
  static u8 bord[L + 2];   // abscisses où la couleur peut changer (les autres reprennent la précédente)
  int x, y, n;
  u16 c = 0;
  for (x = 0; x <= L; x++) bord[x] = (u8)(w[0].par_ligne || w[1].par_ligne);
  bord[0] = 1;
  for (n = 0; n < 2; n++) {
    int a = w[n].sx >> 1, b = (w[n].ex >> 1) + 1;
    if (a <= L) bord[a] = 1;
    if (b <= L) bord[b] = 1;
  }
  bord[sv_x0] = bord[sv_x1 + 1] = bord[sw_x0] = bord[sw_x1 + 1] = 1;
  for (y = 0; y < H; y++)
    for (x = 0; x < L; x++) {
      if (!bord[x]) { sc_point(c); continue; }
      c = C_FOND;
      if (x >= sv_x0 && x <= sv_x1 && y >= sv_y0 && y <= sv_y1 && !transparent(r[4], x, y)) c = C_SPRITE;
      else
        for (n = 0; n < 4; n++)
          if ((actifs & (1 << n)) && !transparent(r[n], x, y)) { c = c_plan[n]; break; }
      sc_point(c);
    }
}

static void pose_reglages(const u8 *r) {
  int i;
  v2w(0xD0, (u16)(r[0] | (r[1] << 8)));
  v2w(0xD2, (u16)(r[2] | (r[3] << 8)));
  v2w(0xD4, (u16)(r[4] << 8));
  for (i = 0; i < 5; i++) sc->aux[i] = r[i];
}

static void fenetres(void) {
  static const u8 code[3] = {0, 2, 3};           // non utilisée, intérieur actif, extérieur actif
  int s, n, y;
  u8 r[5];

  // Sprites : une bande visible à droite, et une zone dont le bit 15 vaut 1 (type 3 :
  // bit 15 = fenêtre de sprites quand SPWINEN = 1, 8.1 « Sprite Window »).
  sv_x0 = 200; sv_y0 = 10; sv_x1 = 299; sv_y1 = 213;
  sw_x0 = 60; sw_y0 = 70; sw_x1 = 259; sw_y1 = 169;
  sp_debut();
  sp_rect(0, 0x0101, sv_x0, sv_y0, sv_x1, sv_y1);
  sp_rect(0x8000, 0, sw_x0, sw_y0, sw_x1, sw_y1);   // MSB ON : met le bit 15 à 1, garde la couleur
  sp_presente();

  scene_registres();
  v2w(0xE0, 0x0013);                             // SPCTL : SPWINEN, type 3
  w[0] = (struct fenetre){40 * 2, 30, 199 * 2, 149, 0};
  w[1] = (struct fenetre){120 * 2, 90, 279 * 2, 189, 0};
  pose_fenetres();

  // Les 54 combinaisons (W0, W1, SW : absente, intérieur actif, extérieur actif ; OU, ET).
  // Passe 0 : sur NBG0 seul (NBG1 derrière, sans fenêtre). Passe 1 : sur les sprites seuls.
  // Passe 2 : sur les cinq écrans à la fois, chacun avec une combinaison différente.
  {
    static const char lettre[3] = {'-', 'I', 'E'};
    int passe;
    for (passe = 0; passe < 3; passe++)
      for (s = 0; s < 54; s++) {
        char nom[28] = "NBG0 W0. W1. SW. OU";
        if (passe == 1) { nom[0] = 'S'; nom[1] = 'P'; nom[2] = 'R'; nom[3] = 'I'; }
        if (passe == 2) { nom[0] = 'T'; nom[1] = 'O'; nom[2] = 'U'; nom[3] = 'S'; }
        nom[7] = lettre[s % 3]; nom[11] = lettre[(s / 3) % 3]; nom[15] = lettre[(s / 9) % 3];
        if (s >= 27) { nom[17] = 'E'; nom[18] = 'T'; }
        sc_debut(nom, "VDP2 8");
        for (n = 0; n < 5; n++) {
          int c = (s + 11 * n) % 54;
          if (passe == 0) c = n == 0 ? s : 0;
          if (passe == 1) c = n == 4 ? s : 0;
          r[n] = (u8)(code[c % 3] | (code[(c / 3) % 3] << 2) | (code[(c / 9) % 3] << 4) | ((c / 27) << 7));
        }
        pose_reglages(r);
        attendu_fenetres(r, 15);
        sc_capture();
      }
  }

  // ---- valeurs limites : W0 seule, sur NBG0, intérieur puis extérieur actif --------------
  {
    static const struct { const char *nom; u16 sx, sy, ex, ey; } cas[] = {
      {"W0 UN POINT EN 0 0", 0, 0, 0, 0},
      {"W0 UN POINT EN 319 223", 319 * 2, 223, 319 * 2, 223},
      {"W0 UNE LIGNE", 0, 100, 319 * 2, 100},
      {"W0 UNE COLONNE", 160 * 2, 0, 160 * 2, 223},
      {"W0 PLEIN ECRAN", 0, 0, 319 * 2, 223},
      {"W0 DEBUT X APRES FIN", 200 * 2, 50, 100 * 2, 150},
      {"W0 DEBUT Y APRES FIN", 100 * 2, 150, 200 * 2, 50},
      {"W0 FIN HORS ECRAN", 300 * 2, 200, 0x3FF, 0x1FF},
      {"W0 BIT 0 DE X IGNORE", 100 * 2 + 1, 50, 200 * 2 + 1, 150},
    };
    unsigned i, zone;
    for (i = 0; i < sizeof cas / sizeof cas[0]; i++)
      for (zone = 0; zone < 2; zone++) {
        sc_debut(cas[i].nom, "VDP2 8.1");
        w[0] = (struct fenetre){cas[i].sx, cas[i].sy, cas[i].ex, cas[i].ey, 0};
        pose_fenetres();
        r[0] = (u8)(2 | zone); r[1] = r[2] = r[3] = r[4] = 0;
        pose_reglages(r);
        attendu_fenetres(r, 15);
        sc_capture();
      }
  }

  // ---- fenêtre par ligne (8.1 « Normal Line Window ») : un losange, puis des lignes vides --
  for (y = 0; y < H; y++) {
    int d = y < 112 ? y : 223 - y;               // demi-largeur
    table_lignes[0][y][0] = (u16)((160 - d) * 2);
    table_lignes[0][y][1] = (u16)((159 + d) * 2);
    if ((y & 15) == 8) { table_lignes[0][y][0] = 200 * 2; table_lignes[0][y][1] = 100 * 2; }   // début > fin
  }
  for (n = 0; n < 2; n++) {
    sc_debut(n ? "W0 PAR LIGNE EXTERIEUR" : "W0 PAR LIGNE INTERIEUR", "VDP2 8.1");
    w[0] = (struct fenetre){0, 20, 0, 200, 1};
    pose_fenetres();
    r[0] = (u8)(2 | n); r[1] = r[2] = r[3] = r[4] = 0;
    pose_reglages(r);
    attendu_fenetres(r, 15);
    // « 1st line » de la figure 8.4 = ligne 0 de l'écran : confirmé par le cœur MiSTer (VDP2.sv 1463, 1314)
    sc_capture();
  }
  w[0].par_ligne = 0;
  pose_fenetres();
  r[0] = 0;
  pose_reglages(r);
}

// ================== sprites du VDP1 dans le VDP2 (chapitres 9 et 11) ======================
// Huit barres verticales de 40 points. La barre k porte dans ses bits de priorité la valeur
// k (réduite au nombre de bits du type ; figure 9.1 : un type à deux bits a PR1 et PR0, le
// bit absent PR2 est lu à 0, donc ces types n'atteignent que les registres 0 à 3). NBG0 couvre l'écran en priorité 4 : une barre se
// voit si le registre de priorité que ses bits désignent vaut 4 ou plus (11.1 : à priorité
// égale le sprite passe devant ; priorité 0 : transparent).
static const struct { u8 bits, decalage; } type_pr[8] = {{2, 14}, {3, 13}, {1, 14}, {2, 13}, {2, 13}, {3, 12}, {3, 12}, {3, 12}};

static void pose_priorites_sprites(const u8 *p) {
  int i;
  for (i = 0; i < 4; i++) v2w(0xF0 + i * 2, (u16)(p[i * 2] | (p[i * 2 + 1] << 8)));
}

static void types_de_sprites(void) {
  static const u8 jeux[4][8] = {
    {5, 1, 6, 2, 7, 3, 4, 0}, {1, 5, 2, 6, 3, 7, 0, 4}, {5, 5, 1, 1, 6, 6, 2, 2}, {5, 5, 5, 5, 1, 0, 1, 0}};
  int t, j, k, x, y;
  char nom[24] = "SPRITE TYPE 0 JEU 0";
  scene_registres();
  v2w(0x20, 0x0001);                             // NBG0 seul
  for (t = 0; t < 8; t++) {
    int bits = type_pr[t].bits;
    sp_debut();
    for (k = 0; k < 8; k++)
      sp_rect(0, (u16)(((k & ((1 << bits) - 1)) << type_pr[t].decalage) | 0x101), k * 40, 0, k * 40 + 39, H - 1);
    sp_presente();
    v2w(0xE0, (u16)t);
    for (j = 0; j < 4; j++) {
      nom[12] = (char)('0' + t);
      nom[18] = (char)('0' + j);
      sc_debut(nom, "VDP2 9.1 9.2");
      pose_priorites_sprites(jeux[j]);
      sc->aux[0] = (u8)t; sc->aux[1] = (u8)j;
      for (y = 0; y < H; y++)
        for (x = 0; x < L; x++) {
          int reg = (x / 40) & ((1 << bits) - 1);
          sc_point(jeux[j][reg] >= 4 ? C_SPRITE : c_plan[0]);
        }
      sc_capture();
    }
  }
}

// Ordre des écrans à priorité égale (11.1) et priorité 0.
static void priorites(void) {
  static const struct { const char *nom; u16 bgon; u16 prina, prinb; u8 sprite; u16 haut, bas; } cas[] = {
    // haut : couleur attendue dans la bande de sprites ; bas : ailleurs
    {"EGALITE SPRITE ET 4 PLANS", 0x0F, 0x0303, 0x0303, 3, C_SPRITE, 0x001F},
    {"EGALITE NBG1 NBG2 NBG3", 0x0E, 0x0303, 0x0303, 2, 0x03E0, 0x03E0},
    {"EGALITE NBG2 NBG3", 0x0C, 0x0303, 0x0303, 2, 0x7C00, 0x7C00},
    {"PRIORITE 0 SUR NBG0", 0x0F, 0x0300, 0x0102, 2, 0x03E0, 0x03E0},
    {"PRIORITE 0 PARTOUT", 0x0F, 0x0000, 0x0000, 0, C_FOND, C_FOND},
    {"PRIORITE 7 SUR NBG3", 0x0F, 0x0304, 0x0702, 6, 0x03FF, 0x03FF},
    {"SPRITE 7 DEVANT NBG 7", 0x0F, 0x0707, 0x0707, 7, C_SPRITE, 0x001F},
  };
  unsigned i;
  int x, y;
  u8 p[8];
  scene_registres();
  sp_debut();
  sp_rect(0, 0x0101, 0, 0, L - 1, 99);           // sprites : bande du haut
  sp_presente();
  for (i = 0; i < sizeof cas / sizeof cas[0]; i++) {
    sc_debut(cas[i].nom, "VDP2 11.1");
    v2w(0x20, cas[i].bgon);
    v2w(0xF8, cas[i].prina);
    v2w(0xFA, cas[i].prinb);
    for (x = 0; x < 8; x++) p[x] = cas[i].sprite;
    pose_priorites_sprites(p);
    for (y = 0; y < H; y++)
      for (x = 0; x < L; x++) sc_point(y < 100 ? cas[i].haut : cas[i].bas);
    sc_capture();
  }
}

// Sprites RVB et palette mêlés (9.1, SPCLMD = 1), décalage d'adresse CRAM des sprites,
// décalage de couleur (chapitre 13).
static void melange(void) {
  int x, y;
  scene_registres();
  v2w(0x20, 0x0001);

  sp_debut();
  sp_rect(0, 0x0101, 0, 0, 79, H - 1);           // palette
  sp_rect(0, 0x8000 | (10 << 10) | (20 << 5) | 30, 80, 0, 159, H - 1);   // RVB
  sp_rect(0, 0x0001, 160, 0, 239, H - 1);        // palette, indice 1 : noir en CRAM
  sp_presente();                                 // 240 à 319 : rien (0000, transparent)
  REG16(CRAM + 2) = 0;

  sc_debut("SPRITES RVB ET PALETTE", "VDP2 9.1");
  v2w(0xE0, 0x0020);
  for (y = 0; y < H; y++)
    for (x = 0; x < L; x++) sc_point(x < 80 ? C_SPRITE : x < 160 ? (u16)((10 << 10) | (20 << 5) | 30) : x < 240 ? 0 : c_plan[0]);
  sc_capture();

  // CRAOFB, SPCAOS = 1 : l'indice de couleur des sprites est décalé de 0x100
  sc_debut("DECALAGE CRAM DES SPRITES", "VDP2 CRAOFB");
  v2w(0xE0, 0x0000);
  v2w(0xE6, 0x0010);
  REG16(CRAM + 0x201 * 2) = 0x03FF;
  for (y = 0; y < H; y++)
    for (x = 0; x < L; x++) sc_point(x < 80 ? 0x03FF : x < 160 ? c_plan[0] : x < 240 ? C_SPRITE : c_plan[0]);
  // La barre RVB, lue comme palette (indice 0x29E, priorité 4), prend la couleur de NBG0 : elle ne compte pas.
  REG16(CRAM + 0x39E * 2) = c_plan[0];
  sc_capture();
  v2w(0xE6, 0);

  // Décalage de couleur A sur les sprites : +8, -8 et 0 sur 5 bits (valeurs sur 8 bits : +64, -64)
  sc_debut("DECALAGE DE COULEUR SPRITES", "VDP2 13");
  REG16(CRAM + 0x101 * 2) = (16 << 10) | (16 << 5) | 16;
  v2w(0xE0, 0x0020);
  v2w(0x110, 0x0040);                            // CLOFEN : sprites
  v2w(0x112, 0);                                 // CLOFSL : décalage A
  v2w(0x114, 64); v2w(0x116, (u16)(-64) & 0x1FF); v2w(0x118, 0);
  for (y = 0; y < H; y++)
    for (x = 0; x < L; x++)
      sc_point(x < 80 ? (u16)((16 << 10) | (8 << 5) | 24) : x < 160 ? (u16)((10 << 10) | (12 << 5) | 31) : x < 240 ? (u16)(8 << 0) : c_plan[0]);
  sc_capture();

  // Saturation : +255 et -256
  sc_debut("DECALAGE DE COULEUR LIMITES", "VDP2 13");
  v2w(0x114, 255); v2w(0x116, 0x100); v2w(0x118, 255);
  for (y = 0; y < H; y++)
    for (x = 0; x < L; x++) sc_point(x < 240 ? 0x7C1F : c_plan[0]);
  sc_capture();
  v2w(0x110, 0);
  REG16(CRAM + 0x101 * 2) = C_SPRITE;
  REG16(CRAM + 2) = 0x7FFF;
}

// Calcul de couleur entre sprites et NBG0 (chapitre 12) : rapport choisi par les bits CC du
// point (type 0 : trois bits), registres CCRSA à CCRSD ; rapport n : (31 - n) parts du
// dessus pour (n + 1) parts du dessous, sur 32. L'arrondi n'est pas donné : tolérance de 1.
static void calcul_sprites(void) {
  static const u8 rapport[8] = {0, 4, 8, 12, 16, 20, 27, 31};
  int k, x, y, cas;
  scene_registres();
  v2w(0x20, 0x0001);
  REG16(CRAM + 0x101 * 2) = 0x7FFF;
  sp_debut();
  for (k = 0; k < 8; k++) sp_rect(0, (u16)((k << 11) | 0x101), k * 40, 0, k * 40 + 39, H - 1);
  sp_presente();
  for (k = 0; k < 4; k++) v2w(0x100 + k * 2, (u16)(rapport[k * 2] | (rapport[k * 2 + 1] << 8)));
  v2w(0xEC, 0x0040);                             // CCCTL : calcul sur les sprites, par rapport, côté dessus
  // cas 0 : condition « priorité >= 0 » (toujours) ; cas 1 : « priorité = 3 » alors qu'elle vaut 5 (jamais)
  for (cas = 0; cas < 2; cas++) {
    sc_debut(cas ? "CALCUL SPRITE CONDITION NON" : "CALCUL SPRITE PAR RAPPORT", "VDP2 12 9.3");
    v2w(0xE0, cas ? (u16)(0x1000 | (3 << 8)) : (u16)(0x2000 | (0 << 8)));
    sc->tolerance = 1;
    for (y = 0; y < H; y++)
      for (x = 0; x < L; x++) {
        int n = rapport[x / 40], c, v = 0;
        if (cas) { sc_point(C_SPRITE); continue; }
        for (c = 0; c < 15; c += 5) {
          int dessus = (C_SPRITE >> c) & 31, dessous = (c_plan[0] >> c) & 31;
          v |= ((dessus * (31 - n) + dessous * (n + 1)) / 32) << c;
        }
        sc_point((u16)v);
      }
    sc_capture();
  }
  v2w(0xEC, 0);
}

// ================== cas tirés des tickets de FCare/Kronos =================================
// Réglages de fenêtres relevés dans les sauvegardes d'état jointes aux tickets (rom/tickets.h,
// produit par outils/tickets_yss.py) : positions, tables par ligne et réglage de chaque écran
// tels que les jeux les posent, rejoués sur les plans unis. Seule la résolution normale est
// retenue. Le manuel ne dit rien d'une coordonnée qui sort de l'écran (ticket 1330) : ces
// scènes-là sont provisoires, le modèle compare les valeurs telles quelles.
static void decimal(char *d, unsigned v, int chiffres) {
  while (chiffres--) { d[chiffres] = (char)('0' + v % 10); v /= 10; }
}

static void tickets_fenetres(void) {
  unsigned i;
  int n, y, passe;
  scene_registres();
  // Passe 0 : jeux sans fenêtre de sprites (SPWINEN = 0). Le bit 15 du tampon y serait une
  // ombre (chapitre 14) : le tampon ne porte que la bande visible. Passe 1 : jeux avec
  // SPWINEN = 1, tampon avec la zone à bit 15.
  for (passe = 0; passe < 2; passe++) {
  sp_debut();
  sp_rect(0, 0x0101, sv_x0, sv_y0, sv_x1, sv_y1);
  if (passe) sp_rect(0x8000, 0, sw_x0, sw_y0, sw_x1, sw_y1);
  sp_presente();
  for (i = 0; i < sizeof tickets / sizeof tickets[0]; i++) {
    char nom[28] = "T0000 FENETRES 00";
    int sw = 0;
    for (n = 0; n < 5; n++) sw |= tickets[i].r[n] & 0x20;
    if (tickets[i].spwinen != passe) continue;
    if (sw && !tickets[i].spwinen) continue;     // fenêtre de sprites demandée sans SPWINEN : indéfini
    decimal(nom + 1, tickets[i].ticket, 4);
    decimal(nom + 15, i, 2);
    sc_debut(nom, "VDP2 8");
    for (n = 0; n < 2; n++) {
      int t = tickets[i].table[n];
      w[n] = (struct fenetre){tickets[i].wp[n * 4], tickets[i].wp[n * 4 + 1], tickets[i].wp[n * 4 + 2], tickets[i].wp[n * 4 + 3], t >= 0};

      if (t >= 0)
        for (y = 0; y < H; y++) {
          table_lignes[n][y][0] = ticket_tables[t].lignes[y][0];
          table_lignes[n][y][1] = ticket_tables[t].lignes[y][1];
        }
    }
    pose_fenetres();
    v2w(0xE0, (u16)(0x0003 | (tickets[i].spwinen << 4)));
    pose_reglages(tickets[i].r);
    attendu_fenetres(tickets[i].r, 15);
    sc_capture();
  }
  }
  w[0] = w[1] = (struct fenetre){0, 0, 0, 0, 0};
  pose_fenetres();
}

// Ombres (chapitre 14). Tickets 902 (ombre normale), 614 (ombre MSB), 701 (ombre sur le fond).
// L'ombre rend le point de sprite transparent et divise par deux la luminosité de l'image
// qui se trouve dessous, si l'écran concerné l'accepte (SDCTL).
static void ombres(void) {
  static const struct { const char *nom; u16 spctl, valeur, sdctl, bgon; u16 attendu; int provisoire; } cas[] = {
    // type 0 : onze bits de couleur, ombre normale = 7FE
    {"T902 OMBRE NORMALE SUR NBG0", 0x0000, 0x07FE, 0x0001, 1, 0x000F, 0},
    {"T701 OMBRE NORMALE SUR FOND", 0x0000, 0x07FE, 0x0020, 0, 0x1000, 0},
    {"T701 OMBRE MSB SUR FOND", 0x0003, 0x8000, 0x0120, 0, 0x1000, 0},
    {"OMBRE NORMALE REFUSEE", 0x0000, 0x07FE, 0x0000, 1, 0x001F, 0},   // MiSTer : VDP2.sv 3279
    // type 3 : bit 15 = ombre. Seul à 1 : ombre transparente (il faut TPSDSL) ; avec une couleur : ombre du sprite
    {"T614 OMBRE MSB TRANSPARENTE", 0x0003, 0x8000, 0x0101, 1, 0x000F, 0},
    {"OMBRE MSB SANS TPSDSL", 0x0003, 0x8000, 0x0001, 1, 0x001F, 0},
    {"T614 OMBRE MSB SUR SPRITE", 0x0003, 0x8101, 0x0101, 1, 0x3DEF, 0},
  };
  unsigned i;
  int x, y;
  scene_registres();
  for (i = 0; i < sizeof cas / sizeof cas[0]; i++) {
    sp_debut();
    sp_rect(0, cas[i].valeur, 0, 0, 159, H - 1);
    sp_presente();
    sc_debut(cas[i].nom, "VDP2 14");
    v2w(0x20, cas[i].bgon);
    v2w(0xE0, cas[i].spctl);
    v2w(0xE2, cas[i].sdctl);
    for (y = 0; y < H; y++)
      for (x = 0; x < L; x++) sc_point(x < 160 ? cas[i].attendu : cas[i].bgon ? c_plan[0] : C_FOND);
    sc->provisoire = (u32)cas[i].provisoire;
    sc_capture();
  }
  v2w(0xE2, 0);
}

// Ticket 690 : le décalage de couleur s'applique au résultat du calcul de couleur, avec le
// décalage (A ou B) de l'écran qui est l'image du dessus (chapitre 13).
static void decalage_apres_calcul(void) {
  int x, y, c;
  scene_registres();
  v2w(0x20, 0x0001);
  sp_debut();
  sp_rect(0, 0x0101, 0, 0, 159, H - 1);          // type 0, bits CC à 0 : rapport du registre 0
  sp_presente();
  REG16(CRAM + 0x101 * 2) = (16 << 10) | (16 << 5) | 16;
  v2w(0xE0, 0x2000);                             // condition « priorité >= 0 »
  v2w(0xEC, 0x0040);                             // calcul de couleur sur les sprites
  v2w(0x100, 15);                                // 16 parts du sprite pour 16 de NBG0
  v2w(0x110, 0x0041);                            // décalage sur les sprites et sur NBG0
  v2w(0x112, 0x0001);                            // sprites : décalage A ; NBG0 : décalage B
  v2w(0x114, 0); v2w(0x116, 64); v2w(0x118, 0);              // A : vert + 8 (sur 5 bits)
  v2w(0x11A, (u16)(-128) & 0x1FF); v2w(0x11C, 0); v2w(0x11E, 64);   // B : rouge - 16, bleu + 8
  sc_debut("T690 DECALAGE APRES CALCUL", "VDP2 13");
  sc->tolerance = 1;
  for (y = 0; y < H; y++)
    for (x = 0; x < L; x++) {
      u16 v = 0;
      if (x >= 160) { sc_point((u16)((8 << 10) | 15)); continue; }   // NBG0 seul : (31,0,0) + B
      for (c = 0; c < 15; c += 5) {
        int m = (16 * 16 + ((c_plan[0] >> c) & 31) * 16) / 32;        // mélange d'abord
        if (c == 5) m += 8;                                           // puis décalage A (image du dessus : sprite)
        v |= (u16)((m > 31 ? 31 : m) << c);
      }
      sc_point(v);
    }
  sc_capture();
  v2w(0xEC, 0); v2w(0x110, 0);
  REG16(CRAM + 0x101 * 2) = C_SPRITE;
}

// Fenêtre de calcul de couleur (8.2) : dans sa zone active le calcul de couleur n'est PAS fait.
// Tickets 568, 1002 (inversion corrigée en janvier 2022).
static void fenetre_calcul(void) {
  int zone, cible, x, y, c;
  scene_registres();
  v2w(0x20, 0x0003);                             // NBG0 devant NBG1
  sp_debut();
  sp_rect(0, 0x0101, 200, 0, 299, H - 1);
  sp_presente();
  w[0] = (struct fenetre){60 * 2, 40, 239 * 2, 179, 0};
  pose_fenetres();
  v2w(0x108, 15);                                // NBG0 : 16 pour 16
  v2w(0x100, 15);                                // sprites, registre 0 : 16 pour 16
  for (cible = 0; cible < 2; cible++)
    for (zone = 0; zone < 2; zone++) {
      sc_debut(cible ? (zone ? "T568 FEN CALCUL SPRITE EXT" : "T568 FEN CALCUL SPRITE INT")
                     : (zone ? "T568 FEN CALCUL NBG0 EXT" : "T568 FEN CALCUL NBG0 INT"), "VDP2 8.2");
      v2w(0xEC, cible ? 0x0040 : 0x0001);        // calcul de couleur sur les sprites ou sur NBG0
      v2w(0xE0, 0x2000);                         // sprites : condition toujours vraie
      v2w(0xD6, (u16)((2 | zone) << 8));         // fenêtre de calcul : W0, intérieur ou extérieur actif
      sc->tolerance = 1;
      for (y = 0; y < H; y++)
        for (x = 0; x < L; x++) {
          int dans_w = x >= 60 && x <= 239 && y >= 40 && y <= 179;
          int actif = zone ? !dans_w : dans_w;   // zone active : pas de calcul
          int sprite = x >= 200 && x <= 299;
          u16 dessus = sprite ? C_SPRITE : c_plan[0], dessous = sprite ? c_plan[0] : c_plan[1], v = 0;
          if (actif || (cible ? !sprite : sprite)) { sc_point(dessus); continue; }
          for (c = 0; c < 15; c += 5) v |= (u16)(((((dessus >> c) & 31) + ((dessous >> c) & 31)) * 16 / 32) << c);
          sc_point(v);
        }
      sc_capture();
    }
  v2w(0xEC, 0); v2w(0xD6, 0);
  w[0] = (struct fenetre){0, 0, 0, 0, 0};
  pose_fenetres();
}

// Calcul de couleur étendu (12.1, table 12.2 ; CRAM en mode 0, sans écran de ligne) : la
// deuxième image devient la moyenne des deuxième et troisième images si l'écran de la
// deuxième a son bit de calcul de couleur ; puis le calcul ordinaire se fait avec l'image du dessus.
// Tickets 771 (EXCCEN sans effet quand BOKEN = 1) et 812 (pour un sprite en deuxième image,
// seul le bit SPCCEN compte, pas la condition de calcul des sprites).
static u16 moitie(u16 a, u16 b) {
  int c;
  u16 v = 0;
  for (c = 0; c < 15; c += 5) v |= (u16)(((((a >> c) & 31) + ((b >> c) & 31)) >> 1) << c);
  return v;
}

static void calcul_etendu(void) {
  static const struct { const char *nom; u16 ccctl; int sprite; } cas[] = {
    {"ETENDU 2E SANS CALCUL", 0x0401, 0},        // EXCCEN, NBG0
    {"ETENDU 2E AVEC CALCUL", 0x0403, 0},        // EXCCEN, NBG0, NBG1
    {"T771 ETENDU ET GRADATION", 0x8403, 0},     // BOKEN (sur les sprites, absents) : EXCCEN ignoré
    {"T812 ETENDU SPRITE EN 2E", 0x0441, 1},     // EXCCEN, sprites, NBG0
  };
  unsigned i;
  int x, y;
  u8 p[8] = {3, 3, 3, 3, 3, 3, 3, 3};
  scene_registres();
  v2w(0x20, 0x0007);                             // NBG0 (4), NBG1 (3), NBG2 (2)
  v2w(0x108, 15);                                // NBG0 : 16 pour 16
  for (i = 0; i < sizeof cas / sizeof cas[0]; i++) {
    sp_debut();
    if (cas[i].sprite) sp_rect(0, 0x0101, 0, 0, 159, H - 1);
    sp_presente();
    pose_priorites_sprites(p);                   // sprites en priorité 3 : derrière NBG0, devant NBG1 (11.1)
    v2w(0xE0, 0x1700);                           // condition « priorité = 7 » : jamais vraie
    v2w(0xEC, cas[i].ccctl);
    sc_debut(cas[i].nom, "VDP2 12.1");
    sc->tolerance = 1;
    for (y = 0; y < H; y++)
      for (x = 0; x < L; x++) {
        u16 deuxieme = c_plan[1];
        if (cas[i].sprite && x < 160) deuxieme = moitie(C_SPRITE, c_plan[1]);
        else if (cas[i].ccctl == 0x0403) deuxieme = moitie(c_plan[1], c_plan[2]);
        sc_point(moitie(c_plan[0], deuxieme));
      }
    sc_capture();
  }
  v2w(0xEC, 0);
}

// Comportements relevés sur console dans les tickets, que le manuel ne décrit pas : provisoires.
static void observations_tickets(void) {
  int t, x, y;
  scene_registres();
  v2w(0x20, 0x0001);
  // #643 (Fire Pro Gaiden), #667, puis Mystaria : en tampon RVB et palette mêlés, que devient un
  // point 8000 (noir RVB) ? Le manuel ne le dit pas. Le cœur MiSTer le rend noir, sauf avec
  // un type de sprite 2 à 7 ET la fenêtre de sprites en service, où il est transparent
  // (réglage que le manuel déconseille). Attendus d'après MiSTer, référence prioritaire.
  sp_debut();
  sp_rect(0, 0x8000, 0, 0, 159, H - 1);
  sp_presente();
  for (t = 0; t < 3; t++) {
    static const struct { const char *nom; u16 spctl; int noir; } m[3] = {
      {"T643 8000 MELE TYPE 1", 0x0021, 1}, {"T643 8000 MELE TYPE 3", 0x0023, 1}, {"T643 8000 MELE TYPE 3 SW", 0x0033, 0}};
    sc_debut(m[t].nom, "TICKET 643");
    v2w(0xE0, m[t].spctl);
    for (y = 0; y < H; y++)
      for (x = 0; x < L; x++) sc_point(x < 160 && m[t].noir ? 0 : c_plan[0]);
    sc_capture();
  }
  // #908 (Kunoichi Torimonochou) : type de sprite 8 bits avec un tampon de 16 bits, le VDP2
  // ne regarde que les 8 bits bas de chaque point.
  sp_debut();
  sp_rect(0, 0x8000, 0, 0, 159, H - 1);          // octet bas nul : transparent
  sp_rect(0, 0x8091, 160, 0, 319, H - 1);        // octet bas 91 : couleur 0x91
  sp_presente();
  REG16(CRAM + 0x91 * 2) = 0x7FE0;
  sc_debut("T908 TYPE F TAMPON 16 BITS", "TICKET 908");
  v2w(0xE0, 0x000F);
  for (y = 0; y < H; y++)
    for (x = 0; x < L; x++) sc_point(x < 160 ? c_plan[0] : 0x7FE0);   // confirmé par le cœur MiSTer
  sc_capture();
}

void tests_scenes(void) {
  plans_unis();
  attente_vblank();
  FBCR = 3;                                      // VDP1 en mode manuel (déjà le cas après tests_vdp1)
  attente_vblank();
  attente_vblank();
  fenetres();
  types_de_sprites();
  priorites();
  melange();
  calcul_sprites();
  ombres();
  decalage_apres_calcul();
  fenetre_calcul();
  calcul_etendu();
  observations_tickets();
  tickets_fenetres();
  sp_debut();
  sp_presente();
  console_registres();
  bm_section("SCENES VDP2");
  bm_ref("VDP2");
  bm_releve("SCENES A COMPARER", numero);
}
