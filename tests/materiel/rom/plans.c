// Tranche « plans à contenu » : le rendu des plans du VDP2 eux-mêmes (chapitre 4 du manuel).
//
// Ici l'image attendue n'est plus calculée par le programme : il livre l'état complet de la
// scène (bm_etat_scene) et c'est le modèle de référence sur l'hôte (modele/vdp2ref.c), écrit
// d'après le manuel, qui rend l'image à comparer à la capture.
//
// Le contenu est du bruit : motifs, noms de motif et palettes tirés au hasard (suite fixe).
// Une erreur d'adressage, de retournement, de palette ou de défilement donne alors une image
// différente presque partout, au lieu de passer inaperçue sur un décor régulier.
#include "banc.h"

#define VRAM2 0x25E00000
#define CRAM 0x25F00000
#define MOTIFS 0x20000      // banque A1 : motifs, numéros 0x1000 à 0x1FFF
#define PLAN_A 0x40000      // banque B0 : deux plans de noms de motif
#define PLAN_B 0x50000

static u32 graine = 0x2F6E2B1;
static u32 hasard(void) {
  graine ^= graine << 13;
  graine ^= graine >> 17;
  graine ^= graine << 5;
  return graine;
}

static void vide_sprites(void) {
  volatile u16 *c = (volatile u16 *)0x25C00000;
  int i;
  for (i = 0; i < 16; i++) c[i] = 0;
  c[0] = 9; c[10] = 511; c[11] = 255;            // découpe système : tout le tampon (352 et 704 points le montrent au-delà de 320)
  for (i = 16; i < 32; i++) c[i] = 0;
  c[16] = 4; c[18] = 0x00C0; c[24] = 511; c[26] = 511; c[27] = 255; c[29] = 255;   // polygone 0000 sur tout le tampon
  c[32] = 0x8000;
  REG16(0x25D00004) = 1;
  // CEF peut encore montrer la fin du tracé précédent : attendre qu'il retombe, puis qu'il remonte
  for (i = 0; i < 20000; i++)
    if (!(REG16(0x25D00010) & 2)) break;
  for (i = 0; i < 2000000; i++)
    if (REG16(0x25D00010) & 2) break;
  bm_etat_tampon();
  attente_vblank();
  REG16(0x25D00002) = 3;
  attente_vblank();
  attente_vblank();
}

// Trace huit barres verticales de 40 points entre les lignes y0 et y1 (valeur 0 : pas de barre),
// puis présente le tampon. Le reste du tampon est vide.
static void barres(const u16 *v, int y0, int y1) {
  volatile u16 *c = (volatile u16 *)0x25C00000;
  int i, k, n = 0;
  for (i = 0; i < 16; i++) c[i] = 0;
  c[0] = 9; c[10] = 319; c[11] = 223;
  n = 1;
  for (k = -1; k < 8; k++) {
    volatile u16 *q = c + n * 16;
    if (k >= 0 && (!v || !v[k])) continue;
    for (i = 0; i < 16; i++) q[i] = 0;
    q[0] = 4; q[2] = 0x00C0;
    q[3] = k < 0 ? 0 : v[k];   /* v non nul ici */
    q[6] = (u16)(k < 0 ? 0 : k * 40); q[7] = (u16)(k < 0 ? 0 : y0);
    q[8] = (u16)(k < 0 ? 319 : k * 40 + 39); q[9] = q[7];
    q[10] = q[8]; q[11] = (u16)(k < 0 ? 223 : y1);
    q[12] = q[6]; q[13] = q[11];
    n++;
  }
  c[n * 16] = 0x8000;
  REG16(0x25D00004) = 1;
  // CEF peut encore montrer la fin du tracé précédent : attendre qu'il retombe, puis qu'il remonte
  for (i = 0; i < 20000; i++)
    if (!(REG16(0x25D00010) & 2)) break;
  for (i = 0; i < 2000000; i++)
    if (REG16(0x25D00010) & 2) break;
  // contrôle : le tampon de tracé relu par le processeur porte bien la première barre (en mode manuel,
  // le processeur lit le tampon où le VDP1 trace, manuel VDP1 chapitre 4)
  for (k = 0; k < 8; k++)
    if (v && v[k]) {
      bm_verifie("BARRES DANS LE TAMPON", v[k], REG16(0x25C80000 + ((u32)((y0 + y1) / 2) * 512 + (u32)(k * 40 + 20)) * 2));
      break;
    }
  bm_etat_tampon();
  attente_vblank();
  REG16(0x25D00002) = 3;
  attente_vblank();
  attente_vblank();
}

// Tampon de 8 bits (VDP1, TVMR : TVM = 1, 1024 x 256 points d'un octet) écrit directement par le
// processeur, huit barres de 80 points : l'image attendue ne dépend pas du tracé du VDP1 (vérifié à
// part par trace8()). Le VDP1 reste ensuite dans ce mode.
static void tampon8(const u16 *v, int y0, int y1) {
  u32 x, y;
  REG16(0x25D00000) = 1;
  for (y = 0; y < 256; y++)
    for (x = 0; x < 1024; x += 4) {
      u32 b = (y >= (u32)y0 && y <= (u32)y1 && x < 640) ? (v[x / 80] & 0xFF) : 0;
      REG32(0x25C80000 + y * 1024 + x) = b * 0x01010101u;
    }
  bm_etat_tampon();
  attente_vblank();
  REG16(0x25D00002) = 3;
  attente_vblank();
  attente_vblank();
}

// Trace en mode 8 bits un polygone (x0, y0)-(x1, y1) de couleur c, sans changer de tampon.
static void trace8(int x0, int y0, int x1, int y1, u16 c) {
  volatile u16 *q = (volatile u16 *)0x25C00000;
  int i;
  REG16(0x25D00000) = 1;
  for (i = 0; i < 48; i++) q[i] = 0;
  q[0] = 9; q[10] = 1023; q[11] = 255;
  q[16] = 4; q[18] = 0x00C0; q[19] = c;
  q[22] = (u16)x0; q[23] = (u16)y0; q[24] = (u16)x1; q[25] = (u16)y0;
  q[26] = (u16)x1; q[27] = (u16)y1; q[28] = (u16)x0; q[29] = (u16)y1;
  q[32] = 0x8000;
  REG16(0x25D00004) = 1;
  // CEF peut encore montrer la fin du tracé précédent : attendre qu'il retombe, puis qu'il remonte
  for (i = 0; i < 20000; i++)
    if (!(REG16(0x25D00010) & 2)) break;
  for (i = 0; i < 2000000; i++)
    if (REG16(0x25D00010) & 2) break;
}

// Pose le mode de la CRAM puis la remplit dans ce mode (un changement de mode change la
// façon dont la CRAM est lue : on ne suppose rien de son contenu d'avant).
static int mode_cram = -1;
static void pose_cram(int mode) {
  u32 i;
  if (mode == mode_cram) return;
  mode_cram = mode;
  v2w(0x0E, (u16)(0x0300 | (mode << 12)));
  if (mode == 2) for (i = 0; i < 0x400; i++) REG32(CRAM + i * 4) = hasard() & 0x00FFFFFF;
  else for (i = 0; i < (mode == 1 ? 0x800u : 0x400u); i++) REG16(CRAM + i * 2) = (u16)(hasard() & 0x7FFF);
}

// Remplit un plan de noms de motif au hasard, dans le format demandé.
//   mots : 0 = un mot avec retournements (10 bits de numéro), 1 = un mot sans retournement
//   (12 bits), 2 = deux mots.
static int motifs_b0;      // 1 : motifs en B0 (numéros 0x2000 à 0x2FFF), pour RBG1
static void remplit_plan(u32 adr, int mots, int grand, int couleurs, int pages) {
  u32 n = (u32)pages * (grand ? 32 * 32 : 64 * 64), i;
  for (i = 0; i < n; i++) {
    u32 h = hasard();
    if (mots == 2) {
      u32 palette = couleurs ? ((h >> 8) & 3) << 4 : (h >> 8) & 0x3F;
      REG16(VRAM2 + adr + i * 4) = (u16)(((h & 3) << 14) | (((h >> 28) & 3) << 12) | palette);   // retournements, priorité et calcul spéciaux
      REG16(VRAM2 + adr + i * 4 + 2) = (u16)((motifs_b0 ? 0x2000 : 0x1000) + ((h >> 16) % 0xFF0));
    } else if (mots == 0) {
      REG16(VRAM2 + adr + i * 2) = (u16)((((h >> 8) & (couleurs ? 3 : 15)) << 12) | ((h & 3) << 10) | ((h >> 16) & (grand ? 0x3F8 : 0x3FF)));
    } else {
      u32 num = grand ? (motifs_b0 ? 0x800 : 0x400) + ((h >> 16) % 0x3F8) : (h >> 16) % 0xFF0;
      REG16(VRAM2 + adr + i * 2) = (u16)((((h >> 8) & (couleurs ? 3 : 15)) << 12) | num);
    }
  }
}

// Plan simple pour les scènes qui portent sur autre chose que le format : nom de motif sur un
// mot avec retournements, motifs 1 x 1, un plan d'une page, défilement tiré au hasard.
// pn et cp : nombres d'accès VRAM par cycle (tables 3.2 et 3.3). Les noms de motif sont en B0
// à partir de T0, les motifs en A1 aux temps T0, T1, T2 et T7 (table 3.4).
static void plan_simple(int n, int couleurs, int pn, int cp) {
  static const u16 a_pncn[4] = {0x30, 0x32, 0x34, 0x36};
  u32 carte = PLAN_A / 0x2000, acces_pn = 0xFFFFFFFF, acces_cp = 0xFFFFFFFF, dx = hasard() & 0x7FF, dy = hasard() & 0x7FF;
  int i;
  v2w(0x20, 0);
  pose_cram(0);
  remplit_plan(PLAN_A, 0, 0, couleurs, 1);
  for (i = 0; i < pn; i++) acces_pn = (acces_pn & ~(15u << (28 - 4 * i))) | ((u32)n << (28 - 4 * i));
  {
    // temps des accès aux motifs : permis par la table 3.4 quel que soit le nom de motif (T0 à T3) dont ils dépendent
    static const u8 temps[4] = {0, 1, 2, 7};
    for (i = 0; i < cp; i++) acces_cp = (acces_cp & ~(15u << (28 - 4 * temps[i]))) | ((u32)(4 + n) << (28 - 4 * temps[i]));
  }
  v2w(0x18, (u16)(acces_pn >> 16)); v2w(0x1A, (u16)acces_pn);
  v2w(0x14, (u16)(acces_cp >> 16)); v2w(0x16, (u16)acces_cp);
  if (n == 0) { v2w(0x28, (u16)(couleurs << 4)); v2w(0x2A, 0); }
  else if (n == 1) { v2w(0x28, (u16)(couleurs << 12)); v2w(0x2A, 0); }
  else if (n == 2) { v2w(0x28, 0); v2w(0x2A, (u16)(couleurs << 1)); }
  else { v2w(0x28, 0); v2w(0x2A, (u16)(couleurs << 5)); }
  v2w(a_pncn[n], 0x8004);
  v2w(0x3A, 0);
  v2w(0x3C, (u16)(((carte >> 6) & 7) << (n * 4)));
  v2w(0x40 + n * 4, (u16)((carte & 0x3F) * 0x0101));
  v2w(0x42 + n * 4, (u16)((carte & 0x3F) * 0x0101));
  if (n == 0) { v2w(0x70, (u16)dx); v2w(0x72, 0); v2w(0x74, (u16)dy); v2w(0x76, 0); }
  else if (n == 1) { v2w(0x80, (u16)dx); v2w(0x82, 0); v2w(0x84, (u16)dy); v2w(0x86, 0); }
  else if (n == 2) { v2w(0x90, (u16)dx); v2w(0x92, (u16)dy); }
  else { v2w(0x94, (u16)dx); v2w(0x96, (u16)dy); }
  v2w(0xF8, n == 0 ? 3 : n == 1 ? 0x0300 : 0);
  v2w(0xFA, n == 2 ? 3 : n == 3 ? 0x0300 : 0);
}

void tests_plans(void) {
  static const u16 a_pncn[4] = {0x30, 0x32, 0x34, 0x36};
  static const u8 tailles[3] = {0, 1, 3};
  u32 i;
  int n, couleurs, mots, grand, t, scene = 0;
  char nom[40];                                 // les noms de scène tiennent en 27 caractères (bm_entree)

  bm_section("PLANS A CONTENU");
  // 3.10 (figure 3.10) : en CRAM mode 0, la moitié haute porte les mêmes couleurs que la basse ; le cœur
  // MiSTer écrit les deux moitiés à chaque écriture et lit l'une ou l'autre selon le bit 11 de l'adresse.
  bm_ref("VDP2 3.10");
  v2w(0x0E, 0x0300);
  REG16(CRAM + 0x800) = 0x1234; REG16(CRAM) = 0x5A5A;
  bm_verifie("CRAM MODE 0 MOITIE HAUTE", 0x5A5A, REG16(CRAM + 0x800));
  REG16(CRAM + 0xFFE) = 0x2468;
  bm_verifie("CRAM MODE 0 MOITIE BASSE", 0x2468, REG16(CRAM + 0x7FE));
  mode_cram = -1;
  vide_sprites();
  v2w(0x20, 0);
  for (i = 0; i < 0x20000; i += 4) REG32(VRAM2 + MOTIFS + i) = hasard();
  pose_cram(0);
  for (i = 0xC0; i < 0xE0; i += 2) v2w(i, 0);    // pas de fenêtre
  v2w(0xE0, 0); v2w(0xE4, 0); v2w(0xE6, 0);
  v2w(0x10, 0xFFFF); v2w(0x12, 0xFFFF);          // banque A0 : aucun accès
  v2w(0x1C, 0xFFFF); v2w(0x1E, 0xFFFF);          // banque B1 : aucun accès

  for (n = 0; n < 4; n++)
    for (couleurs = 0; couleurs < 4; couleurs++)
      if (couleurs < 2 || n < 2)
      for (mots = 0; mots < 3; mots++)
        for (grand = 0; grand < 2; grand++)
          for (t = 0; t < 3; t++) {
            int plsz = tailles[t], pages = plsz == 0 ? 1 : plsz == 1 ? 2 : 4;
            u32 page = mots == 2 ? (grand ? 0x1000 : 0x4000) : (grand ? 0x800 : 0x2000);
            u32 ca = PLAN_A / page, cb = PLAN_B / page, dx = hasard() & 0x7FF, dy = hasard() & 0x7FF;
            // quelques scènes aux bornes du défilement
            if ((scene % 9) == 4) { dx = 0x7FF; dy = 0x7FF; }
            if ((scene % 9) == 7) { dx = 0; dy = 0; }
            v2w(0x20, 0);
            remplit_plan(PLAN_A, mots, grand, couleurs, pages);
            remplit_plan(PLAN_B, mots, grand, couleurs, pages);
            // accès VRAM : nom de motif en B0 au temps T0, motif en A1 aux temps T0 et T1
            v2w(0x18, (u16)((n << 12) | 0x0FFF)); v2w(0x1A, 0xFFFF);
            // 16 couleurs : un accès ; 256 : deux ; 2048 et 32 768 : quatre, en T0, T1, T2 et T7 (le cœur MiSTer,
            // référence prioritaire, ne sert pas un accès en T4 aux motifs de NBG1)
            v2w(0x14, (u16)(((4 + n) << 12) | ((couleurs ? 4 + n : 15) << 8) | ((couleurs > 1 ? 4 + n : 15) << 4) | 15));
            v2w(0x16, (u16)(0xFFF0 | (couleurs > 1 ? 4 + n : 15)));
            // 2048 couleurs : CRAM en mode 1 (2048 couleurs) ; sinon mode 0
            pose_cram(couleurs == 2 ? 1 : 0);
            // format des motifs
            if (n == 0) { v2w(0x28, (u16)(grand | (couleurs << 4))); v2w(0x2A, 0); }
            else if (n == 1) { v2w(0x28, (u16)((grand << 8) | (couleurs << 12))); v2w(0x2A, 0); }
            else if (n == 2) { v2w(0x28, 0); v2w(0x2A, (u16)(grand | (couleurs << 1))); }
            else { v2w(0x28, 0); v2w(0x2A, (u16)((grand << 4) | (couleurs << 5))); }
            // nom de motif : un mot complété par PNCN (numéro complémentaire 4 : motifs dès 0x1000)
            v2w(a_pncn[n], mots == 2 ? 0 : (u16)(0x8000 | (mots == 1 ? 0x4000 : 0) | (mots == 1 && grand ? 0 : 4)));
            v2w(0x3A, (u16)(plsz << (n * 2)));
            v2w(0x3C, (u16)(((ca >> 6) & 7) << (n * 4)));   // les deux plans ont les mêmes bits hauts
            v2w(0x40 + n * 4, (u16)((ca & 0x3F) | ((cb & 0x3F) << 8)));   // plans A et B
            v2w(0x42 + n * 4, (u16)((cb & 0x3F) | ((ca & 0x3F) << 8)));   // plans C et D
            if (n == 0) { v2w(0x70, (u16)dx); v2w(0x72, 0); v2w(0x74, (u16)dy); v2w(0x76, 0); }
            else if (n == 1) { v2w(0x80, (u16)dx); v2w(0x82, 0); v2w(0x84, (u16)dy); v2w(0x86, 0); }
            else if (n == 2) { v2w(0x90, (u16)dx); v2w(0x92, (u16)dy); }
            else { v2w(0x94, (u16)dx); v2w(0x96, (u16)dy); }
            v2w(0xF8, n == 0 ? 3 : n == 1 ? 0x0300 : 0);
            v2w(0xFA, n == 2 ? 3 : n == 3 ? 0x0300 : 0);
            // une scène sur deux : le point 0 est une couleur comme les autres (bit de transparence de BGON)
            v2w(0x20, (u16)((1 << n) | ((scene & 1) ? 0x100 << n : 0)));
            {
              const char *m = "P N0 016C 1M0 1X1 PL0";
              for (i = 0; m[i]; i++) nom[i] = m[i];
              nom[i] = 0;
              nom[3] = (char)('0' + n);
              if (couleurs == 1) { nom[5] = '2'; nom[6] = '5'; nom[7] = '6'; }
              if (couleurs == 2) { nom[5] = '2'; nom[6] = 'K'; nom[7] = ' '; }
              if (couleurs == 3) { nom[5] = '3'; nom[6] = '2'; nom[7] = 'K'; }
              nom[10] = mots == 2 ? '2' : '1';
              nom[12] = mots == 1 ? '1' : '0';
              if (grand) { nom[14] = '2'; nom[16] = '2'; }
              nom[20] = (char)('0' + plsz);
            }
            sc_modele(nom, "VDP2 4");
            scene++;
          }
  // cellules en 16 M de couleurs (NBG0) : huit accès aux motifs par cycle, tous les temps de la banque A1 ;
  // le nom de motif en B0. Le manuel (table 3.4) n'en laisse pas autant : attendu du VDP2 de MiSTer simulé
  for (mots = 0; mots < 3; mots++)
    for (grand = 0; grand < 2; grand++) {
      u32 page = mots == 2 ? (grand ? 0x1000 : 0x4000) : (grand ? 0x800 : 0x2000), ca = PLAN_A / page;
      v2w(0x20, 0);
      remplit_plan(PLAN_A, mots, grand, 4, 1);
      v2w(0x18, 0x0FFF); v2w(0x1A, 0xFFFF);
      v2w(0x14, 0x4444); v2w(0x16, 0x4444);
      pose_cram(0);
      v2w(0x28, (u16)(grand | (4 << 4))); v2w(0x2A, 0);
      v2w(0x30, mots == 2 ? 0 : (u16)(0x8000 | (mots == 1 ? 0x4000 : 0) | (mots == 1 && grand ? 0 : 4)));
      v2w(0x3A, 0);
      v2w(0x3C, (u16)((ca >> 6) & 7));
      v2w(0x40, (u16)((ca & 0x3F) * 0x0101)); v2w(0x42, (u16)((ca & 0x3F) * 0x0101));
      v2w(0x70, (u16)(hasard() & 0x7FF)); v2w(0x72, 0); v2w(0x74, (u16)(hasard() & 0x7FF)); v2w(0x76, 0);
      v2w(0xF8, 3); v2w(0xFA, 0);
      v2w(0x20, 0x0001);
      {
        const char *m = "P N0 16MC 1M0 1X1 PL0";
        for (i = 0; m[i]; i++) nom[i] = m[i];
        nom[i] = 0;
        nom[10] = mots == 2 ? '2' : '1';
        nom[12] = mots == 1 ? '1' : '0';
        if (grand) { nom[14] = '2'; nom[16] = '2'; }
      }
      sc_modele_sim(nom, "VDP2 4");
      scene++;
    }

  // ---- agrandissement, réduction, défilement fractionnaire (5.2) : NBG0 et NBG1, 16 et 256 couleurs
  {
    static const struct { u16 zx, zy, zmctl; } z[] = {
      {0x100, 0x100, 0}, {0x080, 0x080, 0}, {0x040, 0x0C0, 0}, {0x0AB, 0x333, 0},   // agrandissements
      {0x180, 0x155, 1}, {0x200, 0x200, 1},                                         // réduction jusqu'à la moitié
      {0x2AB, 0x7FF, 2}, {0x400, 0x400, 2},                                         // jusqu'au quart (16 couleurs)
    };
    unsigned k;
    for (n = 0; n < 2; n++)
      for (couleurs = 0; couleurs < 2; couleurs++)
        for (k = 0; k < 2 * sizeof z / sizeof z[0]; k++) {
          const char *m = "Z N0 016C X000 Y000 E";   // E : défilement entier ; F : avec fraction
          int fraction = k & 1;
          int acces = z[k / 2].zmctl == 2 ? 4 : z[k / 2].zmctl == 1 ? 2 : 1, b = n ? 0x80 : 0x70;
          if (couleurs && z[k / 2].zmctl == 2) continue;
          plan_simple(n, couleurs, acces, couleurs ? acces * 2 : acces);
          v2w(0x98, (u16)(z[k / 2].zmctl << (n * 8)));
          v2w(b, (u16)(hasard() & 0x7FF)); v2w(b + 2, fraction ? (u16)(hasard() & 0xFF00) : 0);     // défilement et sa fraction
          v2w(b + 4, (u16)(hasard() & 0x7FF)); v2w(b + 6, fraction ? (u16)(hasard() & 0xFF00) : 0);
          v2w(b + 8, z[k / 2].zx >> 8); v2w(b + 10, (u16)(z[k / 2].zx << 8));
          v2w(b + 12, z[k / 2].zy >> 8); v2w(b + 14, (u16)(z[k / 2].zy << 8));
          v2w(0x20, (u16)(1 << n));
          for (i = 0; m[i]; i++) nom[i] = m[i];
          nom[i] = 0;
          nom[3] = (char)('0' + n);
          if (couleurs) { nom[5] = '2'; nom[6] = '5'; nom[7] = '6'; }
          for (i = 0; i < 3; i++) {
            nom[11 + i] = "0123456789ABCDEF"[(z[k / 2].zx >> (8 - 4 * i)) & 15];
            nom[16 + i] = "0123456789ABCDEF"[(z[k / 2].zy >> (8 - 4 * i)) & 15];
          }
          if (fraction) nom[20] = 'F';
          // réduction au quart : attendu du manuel (5.2), que suit Mednafen (vdp2_render.cpp, T_DrawNBG) ;
          // MiSTer s'en écarte par une erreur d'indice probable de VDP2.sv (MISTER.md), non suivie (règle de
          // Francois : le manuel corrigé prime quand il est clair)
          sc_modele(nom, "VDP2 5.2");
          scene++;
          v2w(0x98, 0);
          v2w(b + 2, 0); v2w(b + 6, 0);
          v2w(b + 8, 1); v2w(b + 10, 0); v2w(b + 12, 1); v2w(b + 14, 0);
        }
  }

  // ---- décalage d'adresse en CRAM des NBG (CRAOFA, 10.1) : les bits du décalage s'ajoutent aux bits 8
  // à 10 de l'adresse de couleur, en CRAM modes 0, 1 et 2
  for (n = 0; n < 4; n++)
    for (t = 0; t < 3; t++) {
      static const char *m = "O N0 CRAM 0 DECALAGE 0";
      u16 d = (u16)(1 + hasard() % 7);
      couleurs = n & 1;
      plan_simple(n, couleurs, 1, couleurs ? 2 : 1);
      pose_cram(t);
      v2w(0xE4, (u16)(d << (n * 4)));
      v2w(0x20, (u16)(1 << n));
      for (i = 0; m[i]; i++) nom[i] = m[i];
      nom[i] = 0;
      nom[3] = (char)('0' + n); nom[10] = (char)('0' + t); nom[21] = (char)('0' + d);
      sc_modele(nom, "VDP2 10.1");
      scene++;
      v2w(0xE4, 0);
    }
  pose_cram(0);

  // ---- défilement et zoom par ligne, défilement vertical par colonne (5.3) : NBG0 et NBG1
  {
    // sc : bits de SCRCTL du plan (1 colonne, 2 X par ligne, 4 Y par ligne, 8 zoom par ligne, 0x10 à 0x30 intervalle)
    static const struct { const char *nom; u8 sc, zmctl, aligne, provisoire; } l[] = {
      {"X PAS 1", 0x02, 0, 0, 0}, {"X PAS 2", 0x12, 0, 0, 0}, {"X PAS 4", 0x22, 0, 0, 0}, {"X PAS 8", 0x32, 0, 0, 0},
      // Y par ligne et défilement par colonne : attendus confirmés par le cœur MiSTer simulé
      {"Y PAS 1", 0x04, 0, 0, 0}, {"Y PAS 2", 0x14, 0, 0, 0}, {"Y PAS 4", 0x24, 0, 0, 0}, {"Y PAS 8", 0x34, 0, 0, 0},
      {"X ET Y", 0x06, 0, 0, 0}, {"ZOOM PAS 1", 0x08, 0, 0, 0}, {"ZOOM PAS 4", 0x28, 0, 0, 0},
      {"X Y ZOOM", 0x0E, 0, 0, 0}, {"ZOOM REDUCTION", 0x08, 1, 0, 0},
      {"COLONNES", 0x01, 0, 1, 0}, {"COLONNES X LIBRE", 0x01, 0, 0, 0}, {"COLONNES ET X", 0x03, 0, 1, 0},
    };
    unsigned k;
    for (n = 0; n < 2; n++)
      for (k = 0; k < sizeof l / sizeof l[0]; k++) {
        const char *m = "L N0 ";
        int b = n ? 0x80 : 0x70, acces = l[k].zmctl ? 2 : 1;
        plan_simple(n, (int)(k & 1), acces, (k & 1) ? acces * 2 : acces);
        // table par ligne en 0x10000 : 224 lignes de trois valeurs au plus ; table par colonne en 0x18000
        for (i = 0; i < 224 * 3; i++) {
          u32 h = hasard();
          REG16(VRAM2 + 0x10000 + i * 4) = (u16)(h & 0x7FF);
          REG16(VRAM2 + 0x10000 + i * 4 + 2) = (u16)((h >> 8) & 0xFF00);
        }
        if (l[k].sc & 8) {     // les incréments : de 0,25 à 1 (ou à 2 en réduction), à leur place dans chaque entrée
          int par = ((l[k].sc >> 1) & 1) + ((l[k].sc >> 2) & 1) + 1, pos = par - 1;
          for (i = 0; i < 224; i++) {
            u32 z = 0x40 + hasard() % (l[k].zmctl ? 0x1C0 : 0xC0);
            REG16(VRAM2 + 0x10000 + (i * par + pos) * 4) = (u16)(z >> 8);
            REG16(VRAM2 + 0x10000 + (i * par + pos) * 4 + 2) = (u16)(z << 8);
          }
        }
        for (i = 0; i < 41; i++) {
          u32 h = hasard();
          REG16(VRAM2 + 0x18000 + i * 4) = (u16)(h & 0x7FF);
          REG16(VRAM2 + 0x18000 + i * 4 + 2) = (u16)((h >> 8) & 0xFF00);
        }
        v2w(n ? 0xA4 : 0xA0, 0); v2w(n ? 0xA6 : 0xA2, 0x8000);        // LSTA : 0x10000 / 2
        v2w(0x9C, 0); v2w(0x9E, 0xC000);                               // VCSTA : 0x18000 / 2
        if (l[k].sc & 1) v2w(0x10, (u16)(((n ? 0xD : 0xC) << 12) | 0x0FFF));   // accès à la table par colonne, en A0 au temps T0
        if (l[k].aligne) v2w(b, (u16)(v2r(b) & 0x7F8));               // défilement X multiple de 8
        v2w(0x98, (u16)(l[k].zmctl << (n * 8)));
        v2w(0x9A, (u16)(l[k].sc << (n * 8)));
        v2w(0x20, (u16)(1 << n));
        for (i = 0; m[i]; i++) nom[i] = m[i];
        nom[3] = (char)('0' + n);
        for (t = 0; l[k].nom[t]; t++) nom[i + t] = l[k].nom[t];
        nom[i + t] = 0;
        if (l[k].provisoire) sc_provisoire();
        sc_modele(nom, "VDP2 5.3");
        scene++;
        v2w(0x9A, 0); v2w(0x98, 0); v2w(0x10, 0xFFFF);
      }
    // les deux plans avec défilement par colonne : entrées alternées dans la table
    plan_simple(1, 0, 1, 1);
    {
      u16 b0l = v2r(0x18), a1l = v2r(0x14), mp = v2r(0x44), pn = v2r(0x32);
      plan_simple(0, 0, 1, 1);
      // NBG1 en plus de NBG0 : mêmes tables, accès ajoutés
      v2w(0x18, (u16)((v2r(0x18) & 0xF0FF) | 0x0100)); v2w(0x14, (u16)((v2r(0x14) & 0xF0FF) | 0x0500));
      (void)b0l; (void)a1l;
      v2w(0x32, pn); v2w(0x44, mp); v2w(0x46, mp);
      v2w(0x80, 64); v2w(0x84, 32);
      v2w(0xF8, 0x0203);
      for (i = 0; i < 82; i++) {
        u32 h = hasard();
        REG16(VRAM2 + 0x18000 + i * 4) = (u16)(h & 0x7FF);
        REG16(VRAM2 + 0x18000 + i * 4 + 2) = (u16)((h >> 8) & 0xFF00);
      }
      v2w(0x9C, 0); v2w(0x9E, 0xC000);
      v2w(0x10, 0xCDFF);                                               // NBG0 en T0 puis NBG1 en T1, même banque
      v2w(0x70, (u16)(v2r(0x70) & 0x7F8));
      v2w(0x9A, 0x0101);
      v2w(0x20, 0x0003);
      sc_modele("L N0 N1 COLONNES", "VDP2 5.3");
      scene++;
      v2w(0x9A, 0); v2w(0x10, 0xFFFF); v2w(0x20, 0);
    }
  }

  // ---- mosaïque (4.11) : pavés de 1 à 16 points dans chaque sens, sur chacun des quatre plans
  {
    static const u8 pave[5][2] = {{1, 0}, {0, 1}, {3, 3}, {15, 15}, {6, 2}};
    unsigned k;
    for (n = 0; n < 4; n++)
      for (k = 0; k < 5; k++) {
        const char *m = "M N0 H00 V00";
        plan_simple(n, (int)(k & 1), 1, (k & 1) ? 2 : 1);
        v2w(0x22, (u16)((1 << n) | (pave[k][0] << 8) | (pave[k][1] << 12)));
        v2w(0x20, (u16)(1 << n));
        for (i = 0; m[i]; i++) nom[i] = m[i];
        nom[i] = 0;
        nom[3] = (char)('0' + n);
        nom[6] = (char)('0' + (pave[k][0] + 1) / 10); nom[7] = (char)('0' + (pave[k][0] + 1) % 10);
        nom[10] = (char)('0' + (pave[k][1] + 1) / 10); nom[11] = (char)('0' + (pave[k][1] + 1) % 10);
        sc_modele(nom, "VDP2 4.11");
        scene++;
        v2w(0x22, 0);
      }
  }

  // ---- calcul de couleur (12), décalage de couleur (13), ombres (14) sur des plans à contenu :
  // NBG0 (priorité 5), NBG1 (4), NBG2 (3), et des sprites dont les bits choisissent les registres
  // de priorité 0 à 3 (6, 4, 2, 6) et les rapports 0 à 7. L'arrondi des mélanges n'est pas
  // donné par le manuel : un cran de tolérance.
  {
    // lnclen : LNCLEN ; lignes : 1 couleur de ligne par ligne (LCCLMD), 2 fond par ligne (BKCLMD),
    // 4 adresses de CRAM de la table de ligne sur 11 bits (le bit 10 doit être ignoré en mode 0, figure 7.3)
    static const struct { const char *nom; u16 ccctl, spctl, wctld, clofen, sdctl; u8 tampon, provisoire, lnclen, lignes, cram; } c[] = {
      {"C RAPPORT N0", 0x0001, 0, 0, 0, 0, 0, 0, 0, 0}, {"C RAPPORT N0 N1 N2", 0x0007, 0, 0, 0, 0, 0, 0, 0, 0},
      {"C PAR LE DESSOUS", 0x0207, 0, 0, 0, 0, 0, 0, 0, 0}, {"C ADDITION", 0x0107, 0, 0, 0, 0, 0, 0, 0, 0},
      {"C SPRITES PRIO <= 4", 0x0040, 0x0400, 0, 0, 0, 0, 0, 0, 0}, {"C SPRITES PRIO = 6", 0x0040, 0x1600, 0, 0, 0, 0, 0, 0, 0},
      {"C SPRITES PRIO >= 4", 0x0040, 0x2400, 0, 0, 0, 0, 0, 0, 0}, {"C SPRITES ET PLANS", 0x0047, 0x2000, 0, 0, 0, 0, 0, 0, 0},
      {"C DESSOUS AVEC SPRITES", 0x0247, 0x2000, 0, 0, 0, 0, 0, 0, 0}, {"C ADDITION AVEC SPRITES", 0x0147, 0x2000, 0, 0, 0, 0, 0, 0, 0},
      {"C FENETRE INTERIEUR", 0x0047, 0x2000, 0x0200, 0, 0, 0, 0, 0, 0}, {"C FENETRE EXTERIEUR", 0x0047, 0x2000, 0x0300, 0, 0, 0, 0, 0, 0},
      {"C ETENDU", 0x0447, 0x2000, 0, 0, 0, 0, 0, 0, 0}, {"C ETENDU SANS NBG1", 0x0445, 0x2000, 0, 0, 0, 0, 0, 0, 0},
      {"C ETENDU SANS SPRITES", 0x0407, 0x2000, 0, 0, 0, 0, 0, 0, 0}, {"C ETENDU PAR LE DESSOUS", 0x0647, 0x2000, 0, 0, 0, 0, 0, 0, 0},
      {"C ETENDU CONDITION FAUSSE", 0x0447, 0x1700, 0, 0, 0, 0, 0, 0, 0},
      {"C DECALAGE", 0, 0, 0, 0x006F, 0, 0, 0, 0, 0}, {"C DECALAGE ET CALCUL", 0x0047, 0x2000, 0, 0x006F, 0, 0, 0, 0, 0},
      {"C DECALAGE SPRITES SEULS", 0x0047, 0x2000, 0, 0x0040, 0, 0, 0, 0, 0},
      {"C OMBRE NORMALE PARTOUT", 0, 0, 0, 0, 0x003F, 1, 0, 0, 0}, {"C OMBRE NORMALE NBG0", 0, 0, 0, 0, 0x0001, 1, 0, 0, 0},
      {"C OMBRE NORMALE FOND", 0, 0, 0, 0, 0x0020, 1, 0, 0, 0}, {"C OMBRE NORMALE ET CALCUL", 0x0007, 0, 0, 0, 0x003F, 1, 0, 0, 0},
      {"C OMBRE MSB", 0, 0x0003, 0, 0, 0x013F, 2, 0, 0, 0}, {"C OMBRE MSB SANS TPSDSL", 0, 0x0003, 0, 0, 0x003F, 2, 0, 0, 0},
      // sprites RVB et palette mêlés (9.1, SPCLMD) : les points RVB prennent les registres 0
      {"C MELES", 0, 0x0020, 0, 0, 0, 3, 0, 0, 0}, {"C MELES ET CALCUL", 0x0047, 0x2020, 0, 0, 0, 3, 0, 0, 0},
      {"C MELES CALCUL PRIO = 6", 0x0040, 0x1620, 0, 0x0040, 0, 3, 0, 0, 0},
      // types 8 à F (9.1) : octet bas du tampon, avec calcul de couleur et ombre normale
      {"C TYPE 8", 0x0047, 0x2008, 0, 0, 0x003F, 4, 0, 0, 0}, {"C TYPE 9", 0x0047, 0x2009, 0, 0, 0x003F, 4, 0, 0, 0},
      {"C TYPE A", 0x0047, 0x200A, 0, 0, 0x003F, 4, 0, 0, 0}, {"C TYPE B", 0x0047, 0x200B, 0, 0, 0x003F, 4, 0, 0, 0},
      {"C TYPE C", 0x0047, 0x200C, 0, 0, 0x003F, 4, 0, 0, 0}, {"C TYPE D", 0x0047, 0x200D, 0, 0, 0x003F, 4, 0, 0, 0},
      {"C TYPE E", 0x0047, 0x200E, 0, 0, 0x003F, 4, 0, 0, 0}, {"C TYPE F", 0x0047, 0x200F, 0, 0, 0x003F, 4, 0, 0, 0},
      // point de couleur 0 dont les bits de priorité ou de rapport ne sont pas nuls : le manuel ne tranche pas
      {"C COULEUR 0 TYPE 0", 0, 0x0000, 0, 0, 0, 5, 0, 0, 0}, {"C COULEUR 0 TYPE 5", 0, 0x0005, 0, 0, 0, 5, 0, 0, 0},
      // condition « bit de poids fort de la couleur » (9.2, bulletin SOA-7) ; la CRAM reçoit des bits 15
      {"C SPRITES BIT DE CRAM", 0x0040, 0x3000, 0, 0, 0, 0, 0, 0, 0}, {"C MELES BIT DE CRAM", 0x0040, 0x3020, 0, 0, 0, 3, 0, 0, 0},
      // écran de couleur de ligne (7.1, 11.3) et fond par ligne (7.2)
      {"LC UNIE", 0x0007, 0, 0, 0, 0, 0, 0, 0x01, 0}, {"LC PAR LIGNE", 0x0007, 0, 0, 0, 0, 0, 0, 0x07, 1},
      {"LC PAR LE DESSOUS", 0x0207, 0, 0, 0, 0, 0, 0, 0x07, 1}, {"LC ADDITION", 0x0107, 0, 0, 0, 0, 0, 0, 0x07, 1},
      {"LC SOUS SPRITES", 0x0047, 0x2000, 0, 0, 0, 0, 0, 0x20, 1}, {"LC NBG1 SEUL", 0x0007, 0, 0, 0, 0, 0, 0, 0x02, 1},
      {"LC ETENDU", 0x0427, 0, 0, 0, 0, 0, 0, 0x07, 1}, {"LC ETENDU SANS LCCCEN", 0x0407, 0, 0, 0, 0, 0, 0, 0x07, 1},
      {"LC ETENDU 3E SANS CC", 0x0425, 0, 0, 0, 0, 0, 0, 0x07, 1},
      {"LC BIT 10 IGNORE", 0x0007, 0, 0, 0, 0, 0, 0, 0x07, 5},
      // calcul étendu en CRAM modes 1 et 2 (12.1) : attendu du cœur MiSTer simulé
      {"C ETENDU CRAM 1", 0x0447, 0x2000, 0, 0, 0, 0, 0, 0, 0, 1}, {"C ETENDU CRAM 2", 0x0447, 0x2000, 0, 0, 0, 0, 0, 0, 0, 2},
      {"C ETENDU SANS SPR CRAM 1", 0x0407, 0x2000, 0, 0, 0, 0, 0, 0, 0, 1}, {"C ETENDU SANS SPR CRAM 2", 0x0407, 0x2000, 0, 0, 0, 0, 0, 0, 0, 2},
      {"C ETENDU MELES CRAM 1", 0x0447, 0x2020, 0, 0, 0, 3, 0, 0, 0, 1}, {"C ETENDU MELES CRAM 2", 0x0447, 0x2020, 0, 0, 0, 3, 0, 0, 0, 2},
      {"LC ETENDU CRAM 1", 0x0427, 0, 0, 0, 0, 0, 0, 0x07, 1, 1}, {"LC ETENDU CRAM 2", 0x0427, 0, 0, 0, 0, 0, 0, 0x07, 1, 2},
      // décalage de couleur (13) sur des couleurs de CRAM modes 1 et 2 (RVB 5 et 8 bits) : attendu du cœur MiSTer simulé
      {"C DECALAGE CRAM 1", 0, 0, 0, 0x006F, 0, 0, 0, 0, 0, 1}, {"C DECALAGE CRAM 2", 0, 0, 0, 0x006F, 0, 0, 0, 0, 0, 2},
      {"C DECALAGE ET CALCUL CRAM 2", 0x0047, 0x2000, 0, 0x006F, 0, 0, 0, 0, 0, 2},
      {"LC FOND PAR LIGNE", 0, 0, 0, 0, 0, 0, 0, 0, 2}, {"LC FOND PAR LIGNE ET CALCUL", 0x0007, 0, 0, 0, 0, 0, 0, 0, 2},
      // gradation (12.2) : bord gauche selon le cœur MiSTer
      {"G GRADATION NBG0", 0xA001, 0, 0, 0, 0, 0, 0, 0, 0}, {"G GRADATION NBG1", 0xC003, 0, 0, 0, 0, 0, 0, 0, 0},
      {"G GRADATION SPRITES", 0x8040, 0x2000, 0, 0, 0, 0, 0, 0, 0}, {"G GRADATION NBG2 SANS CC", 0xD000, 0, 0, 0, 0, 0, 0, 0, 0},
      {"G GRADATION ET ETENDU", 0xA401, 0, 0, 0, 0, 0, 0, 0, 0}, {"G GRADATION PAR LE DESSOUS", 0xA201, 0, 0, 0, 0, 0, 0, 0, 0},
    };
    static const u16 barres_cc[8] = {0x0200, 0x4A01, 0x9202, 0xDA03, 0x2204, 0x6A05, 0xB206, 0xFA07};   // priorité k & 3, rapport k
    static const u16 barres_on[8] = {0x07FE, 0x47FE, 0x87FE, 0xC7FE, 0x0210, 0x4211, 0x8212, 0xC213};   // ombre normale, puis sprites
    static const u16 barres_me[8] = {0x8C63, 0xFFFF, 0x0200, 0x4A01, 0xB5AD, 0x1202, 0x801F, 0x5A03};   // RVB et palette alternés
    static const u16 barres_8b[8] = {0x0011, 0x0055, 0x0091, 0x00D5, 0x007E, 0x00FE, 0x003E, 0x1200};   // octet bas : priorité, rapport, ombres ; octet haut seul
    static const u16 barres_c0[8] = {0x4000, 0x0800, 0x8000, 0xC000, 0x2000, 0x1000, 0x4001, 0x7000};   // couleur 0 avec d'autres bits
    static const u16 barres_om[8] = {0x8000, 0xA000, 0xC000, 0xE000, 0x8210, 0xA211, 0x4212, 0x6213};   // type 3 : ombres MSB, sprites marqués ou non
    unsigned k;
    int dernier = -1;
    for (k = 0; k < sizeof c / sizeof c[0]; k++) {
      v2w(0x20, 0);
      if (c[k].tampon != dernier) { barres(c[k].tampon == 0 ? barres_cc : c[k].tampon == 1 ? barres_on : c[k].tampon == 2 ? barres_om : c[k].tampon == 3 ? barres_me : c[k].tampon == 4 ? barres_8b : barres_c0, 40, 183); dernier = c[k].tampon; }
      pose_cram(c[k].cram);
      if ((c[k].spctl & 0x3000) == 0x3000) {                     // bits 15 au hasard dans la palette
        for (i = 0; i < 0x400; i++) REG16(CRAM + i * 2) = (u16)hasard();
        mode_cram = -1;
      }
      remplit_plan(PLAN_A, 0, 0, 0, 1);
      remplit_plan(PLAN_B, 0, 0, 0, 1);
      v2w(0x18, 0x012F); v2w(0x1A, 0xFFFF);                      // noms de motif de NBG0, NBG1, NBG2 en B0
      v2w(0x14, 0x456F); v2w(0x16, 0xFFFF);                      // leurs motifs en A1
      v2w(0x28, 0); v2w(0x2A, 0);
      v2w(0x30, 0x8004); v2w(0x32, 0x8004); v2w(0x34, 0x8004);
      v2w(0x3A, 0); v2w(0x3C, 0);
      v2w(0x40, (u16)((PLAN_A / 0x2000) * 0x0101)); v2w(0x42, (u16)((PLAN_A / 0x2000) * 0x0101));
      v2w(0x44, (u16)((PLAN_B / 0x2000) * 0x0101)); v2w(0x46, (u16)((PLAN_B / 0x2000) * 0x0101));
      v2w(0x48, (u16)((PLAN_A / 0x2000) * 0x0101)); v2w(0x4A, (u16)((PLAN_A / 0x2000) * 0x0101));
      v2w(0x70, (u16)(hasard() & 0x7FF)); v2w(0x72, 0); v2w(0x74, (u16)(hasard() & 0x7FF)); v2w(0x76, 0);
      v2w(0x80, (u16)(hasard() & 0x7FF)); v2w(0x82, 0); v2w(0x84, (u16)(hasard() & 0x7FF)); v2w(0x86, 0);
      v2w(0x90, (u16)(hasard() & 0x7FF)); v2w(0x92, (u16)(hasard() & 0x7FF));
      v2w(0xF8, 0x0405); v2w(0xFA, 0x0003);
      v2w(0xF0, 0x0406); v2w(0xF2, 0x0602); v2w(0xF4, 0); v2w(0xF6, 0);
      v2w(0x100, 0x0400); v2w(0x102, 0x0C08); v2w(0x104, 0x1410); v2w(0x106, 0x1F1B);   // rapports des sprites : 0, 4, ..., 27, 31
      v2w(0x108, 0x140A); v2w(0x10A, 0x001E); v2w(0x10E, 0x0800);                       // NBG0 10, NBG1 20, NBG2 30, fond 8
      v2w(0xC0, 60 * 2); v2w(0xC2, 30); v2w(0xC4, 259 * 2); v2w(0xC6, 149);             // W0, pour la fenêtre de calcul
      v2w(0xD6, c[k].wctld);
      v2w(0xE0, c[k].spctl); v2w(0xE2, c[k].sdctl);
      v2w(0x110, c[k].clofen); v2w(0x112, 0x002A);                                      // décalage B pour NBG1, NBG3, fond
      v2w(0x114, 40); v2w(0x116, (u16)(-56) & 0x1FF); v2w(0x118, 255);
      v2w(0x11A, (u16)(-256) & 0x1FF); v2w(0x11C, 24); v2w(0x11E, (u16)(-8) & 0x1FF);
      v2w(0xEC, c[k].ccctl);
      if (c[k].lnclen || c[k].lignes)
        for (i = 0; i < 224; i++) { REG16(VRAM2 + 0x60000 + i * 2) = (u16)(hasard() & ((c[k].lignes & 4) ? 0x7FF : 0x3FF)); REG16(VRAM2 + 0x61000 + i * 2) = (u16)hasard(); }
      v2w(0xE8, c[k].lnclen);
      v2w(0xA8, (u16)(0x0003 | ((c[k].lignes & 1) ? 0x8000 : 0))); v2w(0xAA, 0);         // LCTA : 0x60000
      v2w(0xAC, (c[k].lignes & 2) ? 0x8003 : 0x0003); v2w(0xAE, (c[k].lignes & 2) ? 0x0800 : 0xFFFF);   // BKTA : 0x61000 par ligne
      v2w(0x10E, 0x0811);                                                               // fond 8, ligne 17
      {
        // gradation : l'écran désigné doit être sans point transparent (12.2) ; pour les sprites, les bords
        // des barres restent (bord gauche : selon le cœur MiSTer)
        static const u16 tp[8] = {0, 0, 0x0100, 0, 0x0200, 0x0400, 0, 0};
        v2w(0x20, (c[k].ccctl & 0x8000) ? (u16)(0x0007 | tp[(c[k].ccctl >> 12) & 7]) : 0x0007);
      }
      for (i = 0; c[k].nom[i]; i++) nom[i] = c[k].nom[i];
      nom[i] = 0;
      if (c[k].provisoire) sc_provisoire();
      sc_tolerance(1);
      // gradation : les deux premières colonnes dépendent des points que le VDP2 calcule avant le bord de
      // l'écran ; l'attendu vient du cœur MiSTer simulé
      if ((c[k].ccctl & 0x8000) || c[k].cram) sc_modele_sim(nom, "VDP2 12 13 14");
      else sc_modele(nom, "VDP2 12 13 14");
      scene++;
    }
    v2w(0x20, 0);
    pose_cram(0);
    v2w(0xE8, 0); v2w(0xA8, 0); v2w(0xAA, 0); v2w(0xAC, 0x0003); v2w(0xAE, 0xFFFF);
    v2w(0xEC, 0); v2w(0xE0, 0); v2w(0xE2, 0); v2w(0xD6, 0); v2w(0x110, 0); v2w(0x112, 0);
    for (i = 0xC0; i < 0xC8; i += 2) v2w(i, 0);
    for (i = 0x100; i < 0x110; i += 2) v2w(i, 0);
    v2w(0x14, 0xFFFF); v2w(0x18, 0xFFFF);
    vide_sprites();
  }

  // ---- fonctions spéciales (10.3, 11.2, 12.3) : priorité et calcul de couleur par motif et par point.
  // Trois plans en noms de motif sur deux mots, dont les bits de priorité et de calcul spéciaux
  // sont tirés au hasard motif par motif ; NBG0 et NBG1 partent de la même priorité.
  {
    static const struct { const char *nom; u16 sfprmd, sfccmd, sfsel, sfcode, ccctl; } f[] = {
      {"S PRIORITE PAR MOTIF", 0x0015, 0, 0, 0, 0}, {"S PRIORITE PAR POINT A", 0x002A, 0, 0, 0xA55A, 0},
      {"S PRIORITE PAR POINT B", 0x002A, 0, 7, 0xA55A, 0}, {"S PRIORITE MODES MELES", 0x0019, 0, 2, 0x0FF0, 0},
      {"S PRIORITE CODE NUL", 0x002A, 0, 0, 0x0000, 0}, {"S PRIORITE CODE PLEIN", 0x002A, 0, 0, 0x00FF, 0},
      {"S CALCUL PAR MOTIF", 0, 0x0015, 0, 0, 0x0007}, {"S CALCUL PAR POINT", 0, 0x002A, 5, 0x3CC3, 0x0007},
      {"S CALCUL PAR BIT DE CRAM", 0, 0x003F, 0, 0, 0x0007}, {"S CALCUL MODES MELES", 0, 0x0039, 0, 0x8181, 0x0007},
      {"S PRIORITE ET CALCUL", 0x0026, 0x0019, 3, 0x5A5A, 0x0007},
    };
    unsigned k;
    barres(0, 0, 0);                                             // pas de sprite
    for (k = 0; k < sizeof f / sizeof f[0]; k++) {
      v2w(0x20, 0);
      mode_cram = -1;                                            // CRAM refaite : le bit 15 des couleurs sert au mode 3
      v2w(0x0E, 0x0300);
      for (i = 0; i < 0x400; i++) REG16(CRAM + i * 2) = (u16)hasard();
      mode_cram = -1;
      remplit_plan(PLAN_A, 2, 0, 0, 1);
      remplit_plan(PLAN_B, 2, 0, 0, 1);
      v2w(0x18, 0x012F); v2w(0x1A, 0xFFFF);
      v2w(0x14, 0x456F); v2w(0x16, 0xFFFF);
      v2w(0x28, 0); v2w(0x2A, 0);
      v2w(0x30, 0); v2w(0x32, 0); v2w(0x34, 0);                  // noms de motif sur deux mots
      v2w(0x3A, 0); v2w(0x3C, 0);
      v2w(0x40, (u16)((PLAN_A / 0x4000) * 0x0101)); v2w(0x42, (u16)((PLAN_A / 0x4000) * 0x0101));
      v2w(0x44, (u16)((PLAN_B / 0x4000) * 0x0101)); v2w(0x46, (u16)((PLAN_B / 0x4000) * 0x0101));
      v2w(0x48, (u16)((PLAN_A / 0x4000) * 0x0101)); v2w(0x4A, (u16)((PLAN_A / 0x4000) * 0x0101));
      v2w(0x70, (u16)(hasard() & 0x7FF)); v2w(0x72, 0); v2w(0x74, (u16)(hasard() & 0x7FF)); v2w(0x76, 0);
      v2w(0x80, (u16)(hasard() & 0x7FF)); v2w(0x82, 0); v2w(0x84, (u16)(hasard() & 0x7FF)); v2w(0x86, 0);
      v2w(0x90, (u16)(hasard() & 0x7FF)); v2w(0x92, (u16)(hasard() & 0x7FF));
      v2w(0xF8, 0x0404); v2w(0xFA, 0x0004);                      // même priorité de départ pour les trois
      v2w(0x108, 0x140A); v2w(0x10A, 0x001E);
      v2w(0x24, f[k].sfsel); v2w(0x26, f[k].sfcode);
      v2w(0xEA, f[k].sfprmd); v2w(0xEE, f[k].sfccmd);
      v2w(0xEC, f[k].ccctl);
      v2w(0x20, 0x0007);
      for (i = 0; f[k].nom[i]; i++) nom[i] = f[k].nom[i];
      nom[i] = 0;
      sc_tolerance(f[k].ccctl ? 1 : 0);
      sc_modele(nom, "VDP2 11.2 12.3");
      scene++;
    }
    v2w(0x20, 0);
    v2w(0xEA, 0); v2w(0xEE, 0); v2w(0xEC, 0); v2w(0x24, 0); v2w(0x26, 0);
    v2w(0x108, 0); v2w(0x10A, 0);
    v2w(0x14, 0xFFFF); v2w(0x18, 0xFFFF);
  }

  // fonctions spéciales sur des bitmaps (10.3, 11.2, 12.3) : bits BMPR et BMCC de BMPNA. NBG0 et NBG1 en
  // bitmaps de 256 couleurs (512 x 256, banques A0 et A1), NBG0 un cran sous NBG1.
  {
    static const struct { const char *nom; u16 sfprmd, sfccmd, sfcode, ccctl, bmpna; } f[] = {
      {"S BITMAP PRIORITE BMPR", 0x0001, 0, 0, 0, 0x0020}, {"S BITMAP PRIORITE BMPR NUL", 0x0001, 0, 0, 0, 0x0000},
      {"S BITMAP PRIORITE PAR POINT", 0x0002, 0, 0xA55A, 0, 0x0020},
      {"S BITMAP CALCUL BMCC", 0, 0x0001, 0, 0x0001, 0x0010}, {"S BITMAP CALCUL BMCC NUL", 0, 0x0001, 0, 0x0001, 0x0000},
      {"S BITMAP CALCUL PAR POINT", 0, 0x0002, 0x3CC3, 0x0001, 0x0010},
      {"S BITMAP NBG1 BMPR ET BMCC", 0x0004, 0x0004, 0, 0x0002, 0x3000},
    };
    unsigned k;
    u16 cyc[8], ramctl = v2r(0x0E);
    for (k = 0; k < 8; k++) cyc[k] = v2r(0x10 + k * 2);
    v2w(0x20, 0);
    for (i = 0; i < 0x40000; i += 4) REG32(VRAM2 + i) = hasard();
    for (k = 0; k < sizeof f / sizeof f[0]; k++) {
      v2w(0x20, 0);
      mode_cram = -1;
      v2w(0x0E, 0x0300);
      for (i = 0; i < 0x400; i++) REG16(CRAM + i * 2) = (u16)hasard();
      mode_cram = -1;
      v2w(0x10, 0x4444); v2w(0x12, 0x4444); v2w(0x14, 0x5555); v2w(0x16, 0x5555);
      v2w(0x18, 0xFFFF); v2w(0x1A, 0xFFFF); v2w(0x1C, 0xFFFF); v2w(0x1E, 0xFFFF);
      v2w(0x28, 0x1212);                                         // NBG0 et NBG1 : bitmaps 512 x 256, 256 couleurs
      v2w(0x2A, 0);
      v2w(0x2C, f[k].bmpna);
      v2w(0x3C, 0x0010);                                         // MPOFN : NBG1 dans le bloc 20000H
      v2w(0x70, (u16)(hasard() & 0x1FF)); v2w(0x72, 0); v2w(0x74, (u16)(hasard() & 0xFF)); v2w(0x76, 0);
      v2w(0x80, (u16)(hasard() & 0x1FF)); v2w(0x82, 0); v2w(0x84, (u16)(hasard() & 0xFF)); v2w(0x86, 0);
      v2w(0xF8, 0x0504); v2w(0xFA, 0);                           // NBG0 4, NBG1 5
      v2w(0x108, 0x140A);
      v2w(0x24, 0); v2w(0x26, f[k].sfcode);
      v2w(0xEA, f[k].sfprmd); v2w(0xEE, f[k].sfccmd);
      v2w(0xEC, f[k].ccctl);
      v2w(0x20, 0x0003);
      for (i = 0; f[k].nom[i]; i++) nom[i] = f[k].nom[i];
      nom[i] = 0;
      sc_tolerance(f[k].ccctl ? 1 : 0);
      sc_modele(nom, "VDP2 11.2 12.3");
      scene++;
    }
    v2w(0x20, 0);
    v2w(0xEA, 0); v2w(0xEE, 0); v2w(0xEC, 0); v2w(0x26, 0); v2w(0x2C, 0); v2w(0x3C, 0); v2w(0x28, 0);
    v2w(0x108, 0);
    for (k = 0; k < 8; k++) v2w(0x10 + k * 2, cyc[k]);   // état laissé tel que les scènes suivantes l'attendent
    v2w(0x0E, ramctl);
  }

  // ---- RBG0 (chapitre 6), sans table de coefficients. Les transformations sont choisies pour
  // que tous les produits des formules de la page 147 tombent juste : translations, échelles
  // par puissances de deux, quarts de tour, cisaillement d'un demi-point par ligne.
  {
    // U : 1,0 en virgule fixe à 10 bits ; K : 1,0 pour kx et ky (16 bits de fraction)
#define U 1024
#define K 65536
    struct rot { const char *nom; s32 xst, yst, zst, dxst, dyst, dx, dy, A, B, C, D, E, F; s16 px, py, pz, cx, cy, cz; s32 mx, my, kx, ky; u8 over, plsz, format, sim; };
    // sim : attendu du VDP2 de MiSTer simulé (fonctions que le modèle ne couvre pas)
    // format : 0 = un mot 16 couleurs, 1 = deux mots 256 couleurs, 2 = un mot sans retournement, motifs 2 x 2, 16 couleurs
    static const struct rot r[] = {
      {"R IDENTITE", 0, 0, 0, 0, U, U, 0, U, 0, 0, 0, U, 0, 0, 0, 0, 0, 0, 0, 0, 0, K, K, 0, 0, 0},
      {"R TRANSLATION", 0, 0, 0, 0, U, U, 0, U, 0, 0, 0, U, 0, 0, 0, 0, 0, 0, 0, 123 * U + 512, -45 * U, K, K, 0, 0, 0},
      {"R DEPART XST YST", 77 * U, -30 * U + 256, 0, 0, U, U, 0, U, 0, 0, 0, U, 0, 0, 0, 0, 0, 0, 0, 0, 0, K, K, 0, 0, 1},
      {"R REDUCTION 2", 0, 0, 0, 0, U, U, 0, U, 0, 0, 0, U, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2 * K, 2 * K, 0, 0, 0},
      {"R AGRANDI 2 ET 4", 0, 0, 0, 0, U, U, 0, U, 0, 0, 0, U, 0, 0, 0, 0, 0, 0, 0, 0, 0, K / 2, K / 4, 0, 0, 1},
      {"R ECHELLE PAR MATRICE", 0, 0, 0, 0, U, U, 0, 2 * U, 0, 0, 0, U / 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, K, K, 0, 0, 0},
      {"R QUART DE TOUR", 0, 0, 0, 0, U, U, 0, 0, U, 0, -U, 0, 0, 0, 0, 0, 0, 0, 0, 0, 300 * U, K, K, 0, 0, 0},
      {"R DEMI TOUR", 0, 0, 0, 0, U, U, 0, -U, 0, 0, 0, -U, 0, 0, 0, 0, 0, 0, 0, 400 * U, 300 * U, K, K, 0, 0, 1},
      {"R ECRAN TOURNE", 0, 0, 0, U, 0, 0, U, U, 0, 0, 0, U, 0, 0, 0, 0, 0, 0, 0, 0, 0, K, K, 0, 0, 0},
      {"R CISAILLEMENT", 0, 0, 0, U / 2, U, U, 0, U, 0, 0, 0, U, 0, 0, 0, 0, 0, 0, 0, 0, 0, K, K, 0, 0, 0},
      {"R CENTRE ET VUE", 0, 0, 0, 0, U, U, 0, 0, -U, 0, U, 0, 0, 160, 112, 0, 40, -25, 0, 17 * U, 9 * U, K, K, 0, 0, 0},
      {"R ZST ET C F", 0, 0, 16 * U, 0, U, U, 0, U, 0, 2 * U, 0, U, -U, 0, 0, 4, 0, 0, 0, 0, 0, K, K, 0, 0, 0},
      {"R KX NEGATIF", 0, 0, 0, 0, U, U, 0, U, 0, 0, 0, U, 0, 0, 0, 0, 0, 0, 0, 0, 0, -K, K, 0, 0, 0},
      {"R HORS ZONE REPETE", 0, 0, 0, 0, U, U, 0, U, 0, 0, 0, U, 0, 0, 0, 0, 0, 0, 0, -100 * U, 1990 * U, K, K, 0, 0, 0},
      {"R HORS ZONE TRANSPARENT", 0, 0, 0, 0, U, U, 0, U, 0, 0, 0, U, 0, 0, 0, 0, 0, 0, 0, -100 * U, 1990 * U, K, K, 2, 0, 0},
      {"R ZONE 512", 0, 0, 0, 0, U, U, 0, U, 0, 0, 0, U, 0, 0, 0, 0, 0, 0, 0, 380 * U, 420 * U, K, K, 3, 0, 0},
      {"R PLAN 2X1", 0, 0, 0, 0, U, U, 0, U, 0, 0, 0, U, 0, 0, 0, 0, 0, 0, 0, 900 * U, 400 * U, K, K, 0, 1, 0},
      {"R PLAN 2X2", 0, 0, 0, 0, U, U, 0, U, 0, 0, 0, U, 0, 0, 0, 0, 0, 0, 0, 900 * U, 900 * U, K, K, 0, 3, 1},
      {"R PLAN 2X2 HORS ZONE", 0, 0, 0, 0, U, U, 0, U, 0, 0, 0, U, 0, 0, 0, 0, 0, 0, 0, 3990 * U, -90 * U, K, K, 2, 3, 0},
      {"R MOTIFS 2X2", 0, 0, 0, 0, U, U, 0, U, 0, 0, 0, U, 0, 0, 0, 0, 0, 0, 0, 55 * U, 66 * U, K, K, 0, 0, 2},
      // motif de dépassement (OVPNRA et OVPNRB, 4.7) hors de la zone de la carte
      {"R MOTIF DE DEPASSEMENT", 0, 0, 0, 0, U, U, 0, U, 0, 0, 0, U, 0, 0, 0, 0, 0, 0, 0, -100 * U, 1990 * U, K, K, 1, 0, 0, 1},
      {"R DEPASSEMENT 2X2 256C", 0, 0, 0, 0, U, U, 0, U, 0, 0, 0, U, 0, 0, 0, 0, 0, 0, 0, 3990 * U, -90 * U, K, K, 1, 3, 1, 1},
      // angles quelconques : produits qui ne tombent pas juste, précision du cœur MiSTer
      {"R ANGLE 30", 0, 0, 0, 0, U, U, 0, 887, -512, 0, 512, 887, 0, 0, 0, 0, 160, 112, 0, 50 * U, 60 * U, K, K, 0, 0, 0, 1},
      {"R ANGLE 200 ECHELLE", 0, 0, 0, 0, U, U, 0, -962, 350, 0, -350, -962, 0, 0, 0, 0, 160, 112, 0, 700 * U, 500 * U, 3 * K / 2, 3 * K / 4, 0, 3, 1, 1},
      {"R PERSPECTIVE", 0, 0, 100 * U, 0, U, U, 0, U, 0, 300, 0, U, -200, 0, 0, 20, 160, 112, 0, 0, 0, K, K, 0, 0, 0, 1},
    };
    unsigned k;
    int ab;
    barres(0, 0, 0);
    for (ab = 0; ab < 2; ab++)
      for (k = 0; k < sizeof r / sizeof r[0]; k++) {
        const struct rot *q = &r[k];
        u32 t = VRAM2 + 0x1F000 + (ab ? 0x80 : 0), ca, cb, page;
        int mots = q->format == 1 ? 2 : q->format == 2 ? 1 : 0, grand = q->format == 2, couleurs = q->format == 1;
        int pages = q->plsz == 0 ? 1 : q->plsz == 1 ? 2 : 4;
        const s32 *v = &q->xst;
        if (ab && (k % 3)) continue;                             // paramètre B : une transformation sur trois
        v2w(0x20, 0);
        pose_cram(0);
        v2w(0x0E, 0x032C);                                       // RAMCTL : pour RBG0, motifs en A1, noms de motif en B0
        remplit_plan(PLAN_A, mots, grand, couleurs, pages);
        remplit_plan(PLAN_B, mots, grand, couleurs, pages);
        // table de paramètres (figure 6.3) : l'autre jeu reçoit du bruit, il ne doit pas servir
        for (i = 0; i < 0x100; i += 4) REG32(VRAM2 + 0x1F000 + i) = hasard();
        for (i = 0; i < 13; i++) { REG16(t + i * 4) = (u16)(v[i] >> 10); REG16(t + i * 4 + 2) = (u16)(v[i] << 6); }
        REG16(t + 0x34) = (u16)q->px; REG16(t + 0x36) = (u16)q->py; REG16(t + 0x38) = (u16)q->pz;
        REG16(t + 0x3C) = (u16)q->cx; REG16(t + 0x3E) = (u16)q->cy; REG16(t + 0x40) = (u16)q->cz;
        REG16(t + 0x44) = (u16)(q->mx >> 10); REG16(t + 0x46) = (u16)(q->mx << 6);
        REG16(t + 0x48) = (u16)(q->my >> 10); REG16(t + 0x4A) = (u16)(q->my << 6);
        REG16(t + 0x4C) = (u16)(q->kx >> 16); REG16(t + 0x4E) = (u16)q->kx;
        REG16(t + 0x50) = (u16)(q->ky >> 16); REG16(t + 0x52) = (u16)q->ky;
        v2w(0xBC, 0x0000); v2w(0xBE, 0xF800);                    // RPTA : 0x1F000 / 2
        v2w(0xB0, (u16)ab);                                      // RPMD : paramètre A ou B
        v2w(0xB2, 0); v2w(0xB4, 0); v2w(0xB6, 0);
        v2w(0x2A, (u16)((grand << 8) | (couleurs << 12)));       // CHCTLB : RBG0
        v2w(0x28, 0);
        // PNCR. En deux mots, les 10 bits bas ne servent qu'au motif de dépassement (OVPNR, lu comme un
        // nom de motif d'un mot complété par PNCR, manuel corrigé p. 115) : SCN = 4 met son motif en A1
        // (numéros 1000H-13FFH), la banque réservée aux motifs de RBG0 (RAMCTL 032CH). Avec 0, il tombait
        // en A0, banque sans accès aux motifs (réglage interdit : MiSTer y lit la valeur du bus).
        v2w(0x38, mots == 2 ? 0x0004 : (u16)(0x8000 | (mots == 1 ? 0x4000 : 4)));
        v2w(0x3A, (u16)((q->plsz | (q->over << 2)) << (ab ? 12 : 8)));
        v2w(0x3E, 0);
        page = mots == 2 ? (grand ? 0x1000 : 0x4000) : (grand ? 0x800 : 0x2000);
        ca = PLAN_A / page; cb = PLAN_B / page;
        v2w(0x3E, (u16)(((ca >> 6) & 7) * 0x11));                // MPOFR : bits hauts des deux jeux
        for (i = 0; i < 16; i += 2) v2w((ab ? 0x60 : 0x50) + i, (u16)((i & 2) ? (cb & 0x3F) | ((ca & 0x3F) << 8) : (ca & 0x3F) | ((cb & 0x3F) << 8)));
        v2w(0xFC, 3);
        v2w(0x20, (u16)(0x0010 | ((k & 1) ? 0x1000 : 0)));
        for (i = 0; q->nom[i]; i++) nom[i] = q->nom[i];
        if (ab) { nom[i++] = ' '; nom[i++] = 'B'; }
        nom[i] = 0;
        v2w(0xB8, (u16)hasard()); v2w(0xBA, (u16)hasard());   // motifs de dépassement : seuls servent avec over = 1
        if (q->sim) sc_modele_sim(nom, "VDP2 6");
        else sc_modele(nom, "VDP2 6");
        scene++;
        if (!ab && k == 0) {
          // fenêtres de transparence sur RBG0 (WCTLC, 8.1) et sprites mêlés à RBG0 (priorités, calcul de couleur)
          static const struct { const char *nom; u16 wctlc, fcp, ccctl; } f[] = {
            {"R FENETRE W0 INTERIEUR", 0x0002, 4, 0}, {"R FENETRE W0 EXTERIEUR", 0x0003, 4, 0},
            {"R FENETRE W0 OU W1", 0x000A, 4, 0}, {"R FENETRE W0 ET W1", 0x008A, 4, 0},
            {"R FENETRE W1 EXT ET W0", 0x008E, 4, 0},
            {"R SPRITES PRIO 4", 0, 4, 0}, {"R SPRITES SOUS RBG0", 0, 7, 0}, {"R SPRITES SUR RBG0", 0, 1, 0},
            {"R SPRITES FENETRE RBG0", 0x0003, 4, 0},
            {"R CALCUL SPRITES ET RBG0", 0, 4, 0x0050}, {"R CALCUL PAR LE DESSOUS", 0, 4, 0x0250},
          };
          static const u16 spr[8] = {0x0200, 0x4A01, 0x9202, 0xDA03, 0x2204, 0x6A05, 0xB206, 0xFA07};
          unsigned j;
          v2w(0xC0, 60 * 2); v2w(0xC2, 30); v2w(0xC4, 259 * 2); v2w(0xC6, 149);
          v2w(0xC8, 100 * 2); v2w(0xCA, 80); v2w(0xCC, 300 * 2); v2w(0xCE, 200);
          for (j = 0; j < sizeof f / sizeof f[0]; j++) {
            int sprites = j >= 5;
            v2w(0x20, 0);
            if (sprites) barres(spr, 40, 183); else barres(0, 0, 0);
            v2w(0xE0, 0); v2w(0xF0, 0x0301); v2w(0xF2, 0x0705);
            v2w(0x100, 0x0400); v2w(0x102, 0x0C08); v2w(0x104, 0x1410); v2w(0x106, 0x1F1B);
            v2w(0x10C, 12);
            v2w(0xFC, f[j].fcp);
            v2w(0xD4, f[j].wctlc);
            v2w(0xEC, f[j].ccctl);
            v2w(0x20, 0x0010);
            for (i = 0; f[j].nom[i]; i++) nom[i] = f[j].nom[i];
            nom[i] = 0;
            if (f[j].ccctl) sc_tolerance(1);
            sc_modele(nom, "VDP2 8 11");
            scene++;
          }
          v2w(0xD4, 0); v2w(0xEC, 0); v2w(0xFC, 3); v2w(0xF0, 0); v2w(0xF2, 0); v2w(0x10C, 0);
          for (i = 0x100; i < 0x108; i += 2) v2w(i, 0);
          for (i = 0xC0; i < 0xD0; i += 2) v2w(i, 0);
          barres(0, 0, 0);
        }
        if (!ab && k < 3 && k != 1) {
          // décalage d'adresse en CRAM de RBG0 (CRAOFB, 10.1), en CRAM modes 0, 1 et 2
          int m;
          for (m = 0; m < 3; m++) {
            static const char *o = "R CRAM 0 DECALAGE 0 256C";
            u16 d = (u16)(1 + hasard() % 7);
            v2w(0x20, 0);
            pose_cram(m);
            v2w(0x0E, (u16)(0x032C | (m << 12)));
            v2w(0xE6, d);
            v2w(0x20, 0x0010);
            for (i = 0; o[i]; i++) nom[i] = o[i];
            nom[i] = 0;
            nom[7] = (char)('0' + m); nom[18] = (char)('0' + d);
            if (!couleurs) { nom[20] = '0'; nom[21] = '1'; }
            sc_modele(nom, "VDP2 10.1");
            scene++;
            v2w(0xE6, 0);
          }
        }
      }
    // ---- tables de coefficients (6.4) et modes de paramètres 2 et 3. Les deux jeux sont des
    // translations (A vers (100, 50), B vers (600, 300)) ; la table, en VRAM 0x60000, porte des
    // coefficients qui sont des puissances de deux, pour que tout tombe juste.
    {
      // kt : bits de KTCTL du jeu (1 table, 2 un mot, 4 et 8 mode) ; point : une banque réservée aux coefficients
      static const struct { const char *nom; u8 kt, point, msb, rpmd, wctld, cram; } c[] = {
        {"K LIGNE 2 MOTS", 0x01, 0, 0, 0, 0}, {"K LIGNE 1 MOT", 0x03, 0, 0, 0, 0},
        {"K LIGNE KX", 0x05, 0, 0, 0, 0}, {"K LIGNE KY", 0x0B, 0, 0, 0, 0},
        {"K LIGNE XP 2 MOTS", 0x0D, 0, 0, 0, 0}, {"K LIGNE XP 1 MOT", 0x0F, 0, 0, 0, 0},
        {"K POINT 2 MOTS", 0x01, 1, 0, 0, 0}, {"K POINT 1 MOT KX", 0x07, 1, 0, 0, 0}, {"K POINT XP", 0x0D, 1, 0, 0, 0},
        {"K POINT TRANSPARENCE", 0x01, 1, 1, 0, 0}, {"K LIGNE TRANSPARENCE", 0x03, 0, 1, 0, 0},
        {"K MODE 2 BASCULE VERS B", 0x01, 1, 1, 2, 0},
        {"K MODE 3 FENETRE INT", 0x00, 0, 0, 3, 0x02}, {"K MODE 3 FENETRE EXT", 0x00, 0, 0, 3, 0x03},
        {"K PARAMETRE B AVEC TABLE", 0x01, 1, 0, 1, 0},
        // table en CRAM (CRKTE, CRAM mode 1, seconde moitié de la CRAM) : lue à chaque point ; le modèle ne
        // la couvre pas, attendu du VDP2 de MiSTer simulé
        {"K CRAM 1 MOT", 0x03, 1, 0, 0, 0, 1}, {"K CRAM 1 MOT KX", 0x07, 1, 0, 0, 0, 1},
        {"K CRAM TRANSPARENCE", 0x03, 1, 1, 0, 0, 1},
        // couleur de ligne tirée des coefficients (KLCE, deux mots : bits 30-24 = bas de l'adresse de la
        // couleur de ligne), écran de couleur de ligne inséré sous RBG0 avec calcul de couleur
        {"K CRAM COULEUR DE LIGNE", 0x11, 1, 0, 0, 0, 2},
      };
      static const s32 puissances[8] = {K / 2, K, 2 * K, K / 4, K, K, 2 * K, K / 2};
      for (k = 0; k < sizeof c / sizeof c[0]; k++) {
        int un_mot = (c[k].kt >> 1) & 1, mode = (c[k].kt >> 2) & 3, jeu;
        u32 ca = PLAN_A / 0x2000, cb = PLAN_B / 0x2000;
        v2w(0x20, 0);
        pose_cram(c[k].cram ? 1 : 0);
        if (c[k].cram) v2w(0x0E, 0x932C);                         // RAMCTL : CRKTE, CRAM mode 1, aucune banque de coefficients
        else v2w(0x0E, (u16)(0x032C | (c[k].point ? 0x40 : 0)));  // RAMCTL : B1 réservée aux coefficients, ou non
        remplit_plan(PLAN_A, 0, 0, 0, 1);
        remplit_plan(PLAN_B, 0, 0, 0, 1);
        for (jeu = 0; jeu < 2; jeu++) {
          u32 t = VRAM2 + 0x1F000 + (jeu ? 0x80 : 0);
          for (i = 0; i < 0x60; i += 2) REG16(t + i) = 0;
          REG16(t + 0x10) = 1; REG16(t + 0x14) = 1;               // dYst = 1, dX = 1
          REG16(t + 0x1C) = 1; REG16(t + 0x2C) = 1;               // A = 1, E = 1
          REG16(t + 0x44) = (u16)(jeu ? 600 : 100); REG16(t + 0x48) = (u16)(jeu ? 300 : 50);
          REG16(t + 0x4C) = 1; REG16(t + 0x50) = 1;               // kx = ky = 1
          REG16(t + 0x54) = (u16)(un_mot || c[k].cram ? 0 : 0x8000);   // KAst : avec KTAOF, la table est en 0x60000
          REG16(t + 0x58) = (u16)(c[k].point ? 2 : 1);            // dKAst
          REG16(t + 0x5C) = (u16)(c[k].point ? 1 : 0);            // dKAx
        }
        for (i = 0; i < 1024; i++) {
          u32 h = hasard(), m = (c[k].msb && (h & 7) == 0) ? 1 : 0;
          if (mode == 3) {                                        // Xp entier de 0 à 1023
            if (un_mot) REG16(VRAM2 + 0x60000 + i * 2) = (u16)((m << 15) | (((h >> 8) & 0x3FF) << 2));
            else REG32(VRAM2 + 0x60000 + i * 4) = (m << 31) | (((h >> 8) & 0x3FF) << 8);
          } else {
            u32 v = (u32)puissances[(h >> 8) & 7];
            if (c[k].cram == 2) { if (i < 512) REG32(CRAM + 0x800 + i * 4) = (m << 31) | ((h & 0x7F) << 24) | v; }
            else if (c[k].cram) REG16(CRAM + 0x800 + i * 2) = (u16)((m << 15) | (v >> 6));
            else if (un_mot) REG16(VRAM2 + 0x60000 + i * 2) = (u16)((m << 15) | (v >> 6));
            else REG32(VRAM2 + 0x60000 + i * 4) = (m << 31) | v;
          }
        }
        v2w(0xBC, 0x0000); v2w(0xBE, 0xF800);
        v2w(0xB0, c[k].rpmd);
        v2w(0xB2, 0);
        v2w(0xB4, (u16)(c[k].rpmd == 1 ? c[k].kt << 8 : c[k].kt));
        v2w(0xB6, un_mot ? 0x0303 : 0x0101);                      // KTAOF : 3 x 20000H, ou 1 x 40000H
        v2w(0x2A, 0); v2w(0x28, 0);
        v2w(0x38, 0x8004);
        v2w(0x3A, 0);
        v2w(0x3E, 0);
        for (i = 0; i < 16; i += 2) {
          v2w(0x50 + i, (u16)((ca & 0x3F) * 0x0101));             // A : seize fois le plan A
          v2w(0x60 + i, (u16)((cb & 0x3F) * 0x0101));             // B : seize fois le plan B
        }
        v2w(0xC0, 60 * 2); v2w(0xC2, 30); v2w(0xC4, 259 * 2); v2w(0xC6, 149);
        v2w(0xD6, c[k].wctld);
        v2w(0xFC, 3);
        v2w(0x20, 0x1010);                                        // RBG0, point 0 opaque : seuls les coefficients rendent transparent
        for (i = 0; c[k].nom[i]; i++) nom[i] = c[k].nom[i];
        nom[i] = 0;
        if (c[k].cram == 2) {
          for (i = 0; i < 224; i++) REG16(VRAM2 + 0x61000 + i * 2) = (u16)(0x0080 | (hasard() & 0x380));   // table de couleur de ligne
          v2w(0xA8, 0x8003); v2w(0xAA, 0x0800);                   // LCTA : 0x61000, une par ligne
          v2w(0xE8, 0x0010);                                      // LNCLEN : RBG0
          v2w(0xEC, 0x0010); v2w(0x10C, 0x000C); v2w(0x10E, 0x0008);   // calcul de couleur de RBG0, rapports
        }
        // coefficients en CRAM : le modèle du manuel ne les couvre pas et la simulation de MiSTer s'écarte de
        // Mednafen (ECARTS.md) ; attendu de l'oracle du rendu (manuel et Mednafen, décision de Francois du
        // 6 décembre 2026)
        if (c[k].cram) { sc_modele_oracle(nom, "VDP2 6.4"); mode_cram = -1; }
        else sc_modele(nom, "VDP2 6.4");
        scene++;
      }
      v2w(0xB4, 0); v2w(0xB6, 0); v2w(0xD6, 0);
      v2w(0xA8, 0); v2w(0xAA, 0); v2w(0xE8, 0); v2w(0xEC, 0); v2w(0x10C, 0); v2w(0x10E, 0);
      for (i = 0xC0; i < 0xC8; i += 2) v2w(i, 0);
    }
    // ---- RBG1 (6.2) : toujours le jeu B, registres de NBG0 ; RBG0 garde le jeu A. Banques fixées par
    // le manuel : noms de motif de RBG1 en B1, ses motifs en B0 ; RBG0 a ses noms de motif en A0 et ses
    // motifs en A1. Une table de coefficients lue par ligne peut aller dans n'importe quelle banque (A0 ici).
    {
      // a, b : transformations de r[] pour RBG0 et RBG1 ; f1 : format de RBG1 (-1 : celui de la transformation) ;
      // opt : 1 table de coefficients de B (deux mots), 2 table d'un mot avec bits de transparence,
      // 4 fenêtre W0 sur RBG1, 8 calcul de couleur de RBG1, 16 mosaïque, 32 décalage de couleur
      static const struct { const char *nom; u8 a, b; signed char f1; u8 p0, p1, opt; } c[] = {
        {"R1 DESSUS", 1, 0, -1, 2, 3, 0}, {"R1 DESSOUS", 14, 6, -1, 3, 2, 0},
        {"R1 PRIORITE EGALE", 13, 7, -1, 3, 3, 0}, {"R1 DEMI TOUR", 0, 7, -1, 2, 4, 0},
        {"R1 REDUCTION 2", 1, 3, -1, 2, 4, 0}, {"R1 AGRANDI 2 ET 4", 1, 4, -1, 2, 4, 0},
        {"R1 CISAILLEMENT", 1, 9, -1, 2, 4, 0}, {"R1 CENTRE ET VUE", 1, 10, -1, 2, 4, 0},
        {"R1 ECRAN TOURNE", 1, 8, -1, 2, 4, 0}, {"R1 ZST ET C F", 1, 11, -1, 2, 4, 0},
        {"R1 HORS ZONE TRANSPARENT", 1, 14, -1, 3, 5, 0}, {"R1 ZONE 512", 1, 15, -1, 3, 5, 0},
        {"R1 PLAN 2X1", 1, 16, -1, 2, 4, 0}, {"R1 PLAN 2X2", 1, 17, -1, 2, 4, 0},
        {"R1 PLAN 2X2 HORS ZONE", 1, 18, -1, 2, 4, 0}, {"R1 MOTIFS 2X2", 1, 19, -1, 2, 4, 0},
        {"R1 2 MOTS 256 COULEURS", 1, 1, 1, 2, 4, 0}, {"R1 RBG0 PLAN 2X2", 17, 1, -1, 4, 2, 0},
        {"R1 COEFFICIENTS", 1, 0, -1, 2, 4, 1}, {"R1 COEFFICIENTS TRANSPARENT", 1, 0, -1, 2, 4, 2},
        {"R1 FENETRE", 1, 1, -1, 2, 4, 4}, {"R1 CALCUL DE COULEUR", 1, 1, -1, 2, 4, 8},
        {"R1 MOSAIQUE", 1, 6, -1, 2, 4, 16}, {"R1 DECALAGE", 1, 1, -1, 2, 4, 32},
      };
      static const s32 puissances[8] = {K / 2, K, 2 * K, K / 4, K, K, 2 * K, K / 2};
      for (i = 0; i < 0x20000; i += 4) REG32(VRAM2 + 0x40000 + i) = hasard();   // motifs de RBG1 en B0
      for (k = 0; k < sizeof c / sizeof c[0]; k++) {
        int jeu;
        v2w(0x20, 0);
        pose_cram(0);
        v2w(0x0E, 0x030E);                                       // RAMCTL : A0 noms de motif, A1 motifs (RBG0) ; B0 et B1 à 00
        for (jeu = 0; jeu < 2; jeu++) {
          const struct rot *q = &r[jeu ? c[k].b : c[k].a];
          u32 t = VRAM2 + 0x1F000 + (jeu ? 0x80 : 0), plan = jeu ? 0x60000 : 0, page, carte;
          int fmt = jeu ? (c[k].f1 >= 0 ? c[k].f1 : q->format) : 0;
          int mots = fmt == 1 ? 2 : fmt == 2 ? 1 : 0, grand = fmt == 2, couleurs = fmt == 1;
          const s32 *v = &q->xst;
          motifs_b0 = jeu;
          remplit_plan(plan, mots, grand, couleurs, q->plsz == 0 ? 1 : q->plsz == 1 ? 2 : 4);
          for (i = 0; i < 0x80; i += 4) REG32(t + i) = 0;
          for (i = 0; i < 13; i++) { REG16(t + i * 4) = (u16)(v[i] >> 10); REG16(t + i * 4 + 2) = (u16)(v[i] << 6); }
          REG16(t + 0x34) = (u16)q->px; REG16(t + 0x36) = (u16)q->py; REG16(t + 0x38) = (u16)q->pz;
          REG16(t + 0x3C) = (u16)q->cx; REG16(t + 0x3E) = (u16)q->cy; REG16(t + 0x40) = (u16)q->cz;
          REG16(t + 0x44) = (u16)(q->mx >> 10); REG16(t + 0x46) = (u16)(q->mx << 6);
          REG16(t + 0x48) = (u16)(q->my >> 10); REG16(t + 0x4A) = (u16)(q->my << 6);
          REG16(t + 0x4C) = (u16)(q->kx >> 16); REG16(t + 0x4E) = (u16)q->kx;
          REG16(t + 0x50) = (u16)(q->ky >> 16); REG16(t + 0x52) = (u16)q->ky;
          if (jeu && (c[k].opt & 3)) {                           // table par ligne en 0x18000, dKAst = 1
            REG16(t + 0x54) = (u16)((c[k].opt & 2) ? 0xC000 : 0x6000);
            REG16(t + 0x58) = 1;
          }
          page = mots == 2 ? (grand ? 0x1000 : 0x4000) : (grand ? 0x800 : 0x2000);
          carte = plan / page;
          for (i = 0; i < 16; i += 2) v2w((jeu ? 0x60 : 0x50) + i, (u16)((carte & 0x3F) * 0x0101));
          if (jeu) {
            v2w(0x3E, (u16)(((carte >> 6) & 7) << 4));
            v2w(0x28, (u16)(grand | (couleurs << 4)));             // CHCTLA (NBG0) : RBG1
            v2w(0x30, mots == 2 ? 0 : (u16)(mots == 1 ? (grand ? 0xC000 : 0xC008) : 0x8008));   // PNCN0 : motifs dès 0x2000
            v2w(0x3A, (u16)(((q->plsz | (q->over << 2)) << 12) | (r[c[k].a].plsz | (r[c[k].a].over << 2)) << 8));
          } else {
            v2w(0x2A, 0);                                        // CHCTLB : RBG0, un mot, 16 couleurs
            v2w(0x38, 0x8004);
          }
        }
        motifs_b0 = 0;
        if (c[k].opt & 3) {
          int un_mot = (c[k].opt >> 1) & 1;
          for (i = 0; i < 256; i++) {
            u32 h = hasard(), m = (un_mot && (h & 7) == 0) ? 1 : 0, w = (u32)puissances[(h >> 8) & 7];
            if (un_mot) REG16(VRAM2 + 0x18000 + i * 2) = (u16)((m << 15) | (w >> 6));
            else REG32(VRAM2 + 0x18000 + i * 4) = w;
          }
        }
        v2w(0xBC, 0x0000); v2w(0xBE, 0xF800);
        v2w(0xB0, 0); v2w(0xB2, 0);
        v2w(0xB4, (c[k].opt & 3) ? (u16)(((c[k].opt & 2) ? 0x03 : 0x01) << 8) : 0);
        v2w(0xB6, 0);
        v2w(0xC0, 60 * 2); v2w(0xC2, 30); v2w(0xC4, 259 * 2); v2w(0xC6, 149);
        v2w(0xD0, (c[k].opt & 4) ? 0x0002 : 0);
        v2w(0xEC, (c[k].opt & 8) ? 0x0001 : 0); v2w(0x108, 12);
        v2w(0x22, (c[k].opt & 16) ? 0x0301 : 0);
        v2w(0x110, (c[k].opt & 32) ? 0x0001 : 0); v2w(0x112, 0);
        v2w(0x114, 40); v2w(0x116, (u16)(-56) & 0x1FF); v2w(0x118, 255);
        v2w(0xF8, c[k].p1); v2w(0xFC, c[k].p0);
        v2w(0x20, (u16)(0x0030 | ((k & 2) ? 0x0100 : 0)));        // transparence de RBG1 coupée une fois sur deux
        for (i = 0; c[k].nom[i]; i++) nom[i] = c[k].nom[i];
        nom[i] = 0;
        if (c[k].opt & 8) sc_tolerance(1);                       // arrondi du mélange non documenté
        sc_modele(nom, "VDP2 6.2");
        scene++;
      }
      v2w(0x20, 0);
      v2w(0xB4, 0); v2w(0xD0, 0); v2w(0xEC, 0); v2w(0x108, 0); v2w(0x22, 0); v2w(0x110, 0);
      for (i = 0x114; i < 0x11A; i += 2) v2w(i, 0);
      for (i = 0xC0; i < 0xC8; i += 2) v2w(i, 0);
      v2w(0x28, 0); v2w(0x30, 0); v2w(0xF8, 0);
    }
    // ---- RBG0 en bitmap (4.10, 4.7) : toute la VRAM est du bruit, déclarée en motifs (RDBS = 11) ;
    // la table de paramètres passe en 0x7F000, dans le bitmap s'il est grand (le modèle lit la même VRAM).
    {
      // a : transformation de r[] ; f : couleurs (0 à 4) ; t : R0BMSZ ; m : décalage de carte ; opt : 1 jeu B, 2 bits spéciaux
      static const struct { const char *nom; u8 a, f, t, m, opt; } c[] = {
        {"RB 16C 512X256", 1, 0, 0, 1, 0}, {"RB 16C 512X512 DEMI TOUR", 7, 0, 1, 2, 0},
        {"RB 256C 512X256 QUART", 6, 1, 0, 3, 0}, {"RB 256C 512X512", 1, 1, 1, 0, 0},
        {"RB 2048C 512X256", 3, 2, 0, 1, 0}, {"RB 2048C 512X512", 1, 2, 1, 2, 0},
        {"RB 32KC 512X256", 1, 3, 0, 0, 0}, {"RB 32KC 512X512 REDUIT", 3, 3, 1, 1, 0},
        {"RB 16MC 512X256", 1, 4, 0, 0, 0}, {"RB 16MC 512X512 AGRANDI", 4, 4, 1, 2, 0},
        {"RB HORS ZONE TRANSPARENT", 14, 1, 0, 1, 0}, {"RB HORS ZONE 512X512", 14, 0, 1, 1, 0},
        {"RB ZONE 512 HAUTEUR 256", 15, 1, 0, 1, 0}, {"RB ZONE 512", 15, 0, 1, 3, 0},
        {"RB CENTRE ET VUE", 10, 1, 1, 0, 0}, {"RB CISAILLEMENT", 9, 0, 0, 2, 0},
        {"RB JEU B", 7, 1, 0, 2, 1}, {"RB BITS SPECIAUX", 1, 0, 0, 1, 2},
      };
      for (i = 0; i < 0x80000; i += 4) REG32(VRAM2 + i) = hasard();
      for (k = 0; k < sizeof c / sizeof c[0]; k++) {
        const struct rot *q = &r[c[k].a];
        int jeu = c[k].opt & 1;
        u32 t = VRAM2 + 0x7F000 + (jeu ? 0x80 : 0);
        const s32 *v = &q->xst;
        v2w(0x20, 0);
        pose_cram(c[k].f == 2 ? 1 : 0);
        v2w(0x0E, (u16)(((c[k].f == 2) ? 0x1300 : 0x0300) | 0xFF));    // RAMCTL : quatre banques en motifs ; 2048 couleurs : CRAM mode 1
        for (i = 0; i < 0x80; i += 4) REG32(t + i) = 0;
        for (i = 0; i < 13; i++) { REG16(t + i * 4) = (u16)(v[i] >> 10); REG16(t + i * 4 + 2) = (u16)(v[i] << 6); }
        REG16(t + 0x34) = (u16)q->px; REG16(t + 0x36) = (u16)q->py; REG16(t + 0x38) = (u16)q->pz;
        REG16(t + 0x3C) = (u16)q->cx; REG16(t + 0x3E) = (u16)q->cy; REG16(t + 0x40) = (u16)q->cz;
        REG16(t + 0x44) = (u16)(q->mx >> 10); REG16(t + 0x46) = (u16)(q->mx << 6);
        REG16(t + 0x48) = (u16)(q->my >> 10); REG16(t + 0x4A) = (u16)(q->my << 6);
        REG16(t + 0x4C) = (u16)(q->kx >> 16); REG16(t + 0x4E) = (u16)q->kx;
        REG16(t + 0x50) = (u16)(q->ky >> 16); REG16(t + 0x52) = (u16)q->ky;
        v2w(0xBC, 0x0003); v2w(0xBE, 0xF800);                    // RPTA : 0x7F000 / 2
        v2w(0xB0, (u16)jeu); v2w(0xB2, 0); v2w(0xB4, 0); v2w(0xB6, 0);
        v2w(0x2A, (u16)(0x0200 | (c[k].t << 10) | (c[k].f << 12)));   // CHCTLB : RBG0 en bitmap
        v2w(0x2E, (u16)((hasard() & 7) | ((c[k].opt & 2) ? 0x30 : 0)));   // BMPNB : palette, priorité et calcul spéciaux
        v2w(0x3A, (u16)((q->over << 2) << (jeu ? 12 : 8)));
        v2w(0x3E, (u16)(c[k].m << (jeu ? 4 : 0)));
        v2w(0xEA, (c[k].opt & 2) ? 0x0100 : 0);                  // SFPRMD : RBG0 par point de bitmap
        v2w(0xFC, (c[k].opt & 2) ? 2 : 3);
        v2w(0x20, (u16)(0x0010 | ((k & 1) ? 0x1000 : 0)));
        for (i = 0; c[k].nom[i]; i++) nom[i] = c[k].nom[i];
        nom[i] = 0;
        sc_modele(nom, "VDP2 4.10");
        scene++;
      }
      v2w(0x20, 0);
      v2w(0x2E, 0); v2w(0xEA, 0); v2w(0xBC, 0); v2w(0xBE, 0);
      v2w(0x0E, 0x0300);
      mode_cram = -1;
    }
    v2w(0x20, 0);
    v2w(0xB0, 0); v2w(0x2A, 0); v2w(0x38, 0); v2w(0x3A, 0); v2w(0x3E, 0); v2w(0xFC, 0);
    v2w(0x0E, 0x0300);
    mode_cram = -1;
#undef U
#undef K
  }

  // ---- bitmaps (4.10) : NBG0 jusqu'à 16 M de couleurs, NBG1 jusqu'à 32 768 ; les quatre tailles.
  // Toute la VRAM est du bruit : un bitmap plus grand que la VRAM se répète.
  v2w(0x20, 0);
  for (i = 0; i < 0x80000; i += 4) REG32(VRAM2 + i) = hasard();
  for (n = 0; n < 2; n++)
    for (couleurs = 0; couleurs < (n ? 4 : 5); couleurs++)
      for (t = 0; t < 4; t++) {
        const char *m = "B N0 016C T0";
        u16 acces = (u16)((4 + n) * 0x1111);
        u32 dx = hasard() & 0x7FF, dy = hasard() & 0x7FF;
        v2w(0x20, 0);
        pose_cram(couleurs == 2 ? 1 : 0);
        for (i = 0x10; i < 0x20; i += 2) v2w(i, acces);          // les quatre banques ne servent qu'au bitmap
        v2w(0x28, n == 0 ? (u16)(2 | (t << 2) | (couleurs << 4)) : (u16)(0x200 | (t << 10) | (couleurs << 12)));
        v2w(0x2A, 0);
        v2w(0x2C, (u16)((scene & 3) << (n * 8)));                  // BMPNA : palette
        v2w(0x3C, (u16)(((scene >> 2) & 3) << (n * 4)));           // MPOFN : bloc de 20000H
        if (n == 0) { v2w(0x70, (u16)dx); v2w(0x72, 0); v2w(0x74, (u16)dy); v2w(0x76, 0); }
        else { v2w(0x80, (u16)dx); v2w(0x82, 0); v2w(0x84, (u16)dy); v2w(0x86, 0); }
        v2w(0xF8, n == 0 ? 3 : 0x0300);
        v2w(0xFA, 0);
        v2w(0x20, (u16)((1 << n) | ((scene & 1) ? 0x100 << n : 0)));
        for (i = 0; m[i]; i++) nom[i] = m[i];
        nom[i] = 0;
        nom[3] = (char)('0' + n);
        if (couleurs == 1) { nom[5] = '2'; nom[6] = '5'; nom[7] = '6'; }
        if (couleurs == 2) { nom[5] = '2'; nom[6] = 'K'; nom[7] = ' '; }
        if (couleurs == 3) { nom[5] = '3'; nom[6] = '2'; nom[7] = 'K'; }
        if (couleurs == 4) { nom[5] = '1'; nom[6] = '6'; nom[7] = 'M'; nom[8] = ' '; }
        nom[11] = (char)('0' + t);
        sc_modele(nom, "VDP2 4.10");
        scene++;
      }

  // ---- bitmap à cheval sur deux banques, cycles d'accès donnés dans une seule (3.3) : réglage
  // d'Aquazone (écran de chargement) : NBG0 en 32 768 couleurs, 1024 x 256 (lignes 0 à 127 en banque A,
  // 128 à 255 en banque B), VRAM non partagée, accès aux motifs en T0-T3 de A0 seulement. Le manuel
  // ne dit pas ce qui s'affiche ; attendu du VDP2 de MiSTer simulé (Mednafen : moitié basse transparente).
  {
    static const struct { const char *nom; u16 a0l, b0l; } c[] = {
      {"CY BM 32K ACCES EN A", 0x4444, 0xFFFF}, {"CY BM 32K ACCES EN B", 0xFFFF, 0x4444},
    };
    unsigned k;
    for (k = 0; k < sizeof c / sizeof c[0]; k++) {
      v2w(0x20, 0);
      pose_cram(0);
      v2w(0x0E, 0x0000);                                         // RAMCTL : A et B non partagées
      for (i = 0x10; i < 0x20; i += 2) v2w(i, 0xFFFF);
      v2w(0x10, c[k].a0l); v2w(0x18, c[k].b0l);
      v2w(0x28, (u16)(2 | (2 << 2) | (3 << 4)));                 // NBG0 : bitmap 1024 x 256, 32 768 couleurs
      v2w(0x2A, 0); v2w(0x2C, 0); v2w(0x3C, 0);
      v2w(0x70, 0); v2w(0x72, 0); v2w(0x74, 0); v2w(0x76, 0);
      v2w(0xF8, 3); v2w(0xFA, 0);
      v2w(0x20, 0x0001);
      for (i = 0; c[k].nom[i]; i++) nom[i] = c[k].nom[i];
      nom[i] = 0;
      sc_modele_sim(nom, "VDP2 3.3");
      scene++;
    }
    v2w(0x20, 0);
    v2w(0x0E, 0x0300);
    for (i = 0x10; i < 0x20; i += 2) v2w(i, 0xFFFF);
  }

  // ---- CRAM en mode 2 (chapitre 10) : 1024 couleurs de 24 bits, sur un bitmap de 256 couleurs
  v2w(0x20, 0);
  pose_cram(2);
  for (i = 0x10; i < 0x20; i += 2) v2w(i, 0x4444);
  v2w(0x28, 0x0012); v2w(0x2C, 2); v2w(0x3C, 1);
  v2w(0x70, 123); v2w(0x74, 45);
  v2w(0xF8, 3);
  v2w(0x20, 1);
  sc_modele("B N0 256C CRAM MODE 2", "VDP2 10");
  scene++;

  // CRAM mode 1 (2048 couleurs de 15 bits) sous un bitmap de 256 couleurs, puis 2048 couleurs en
  // CRAM mode 0 : la table 4.10 dit qu'elles deviennent 1024 (le bit 10 du point ne compte plus).
  v2w(0x20, 0);
  pose_cram(1);
  v2w(0x2C, 7);                                  // palette 7 : indices 0x700 à 0x7FF, hors des 1024 premiers
  v2w(0x20, 1);
  sc_modele("B N0 256C CRAM MODE 1", "VDP2 10");
  scene++;
  v2w(0x20, 0);
  pose_cram(0);
  v2w(0x28, 0x0022); v2w(0x2C, 0);
  v2w(0x20, 1);
  sc_modele("B N0 2K CRAM MODE 0", "VDP2 4.10");
  scene++;

  // ---- modes d'écran (3.1, TVMD) : 352, 640 et 704 points, 240 lignes. Deux plans à contenu,
  // accès VRAM aux temps T0 et T1 seulement (les seuls avec T2 et T3 en haute résolution), sprites
  // vides ; fenêtre W0 dont les coordonnées horizontales comptent en points de haute résolution (8.1).
  {
    static const struct { const char *nom; u16 tvmd; u8 fen, spr; } m[] = {
      // sprites en double densité : tampon du VDP1 tracé une fois, sans double entrelacement, et laissé tel
      // quel (pas de changement de tampon) ; attendu du VDP2 de MiSTer simulé
      {"E SPRITES 320X224", 0x8000, 0, 1}, {"E ENTRELACE DOUBLE SPRITES", 0x80C0, 0, 1}, {"E ENTRELACE SIMPLE SPRITES", 0x8080, 0, 1},
      {"E 352X224", 0x8001, 0}, {"E 320X240", 0x8010, 0}, {"E 352X240", 0x8011, 0},
      {"E 640X224", 0x8002, 0}, {"E 704X224", 0x8003, 0}, {"E 704X240", 0x8013, 0},
      {"E 352X240 FENETRE", 0x8011, 1}, {"E 704X224 FENETRE", 0x8003, 1}, {"E 640X240 FENETRE", 0x8012, 1},
      {"E 320X224 FENETRE", 0x8000, 1},
      // entrelacés (2.1) : simple = même image dans les deux trames ; double densité = 448 ou 480 lignes
      {"E ENTRELACE SIMPLE", 0x8080, 0}, {"E ENTRELACE DOUBLE", 0x80C0, 0}, {"E 704 ENTRELACE DOUBLE", 0x80C3, 0},
      {"E ENTRELACE DOUBLE 240", 0x80D0, 0}, {"E ENTRELACE DOUBLE FENETRE", 0x80C0, 1}, {"E 640 ENTRELACE SIMPLE FEN", 0x8082, 1},
      // 256 lignes : console PAL seulement (disque en zone E, lancer.sh --pal)
      {"E PAL 320X256", 0x8020, 0}, {"E PAL 352X256 FENETRE", 0x8021, 1}, {"E PAL 704X256", 0x8023, 0},
    };
    unsigned k;
    vide_sprites();
    for (k = 0; k < sizeof m / sizeof m[0]; k++) {
      int haute = (m[k].tvmd & 2) != 0;
      if (((m[k].tvmd >> 4) & 3) == 2 && !(REG16(0x25F80004) & 1)) continue;   // 256 lignes hors PAL : interdit
      v2w(0x20, 0);
      if (m[k].spr == 1) {
        static const u16 spr[8] = {0x0200, 0x4A01, 0x9202, 0xDA03, 0x2204, 0x6A05, 0xB206, 0xFA07};
        barres(spr, 40, 183);
      }
      pose_cram(0);
      remplit_plan(PLAN_A, 0, 0, 0, 1);
      remplit_plan(PLAN_B, 0, 0, 0, 1);
      v2w(0x18, 0x01FF); v2w(0x1A, 0xFFFF);                      // B0 : noms de motif de NBG0 en T0, NBG1 en T1
      v2w(0x14, 0x45FF); v2w(0x16, 0xFFFF);                      // A1 : leurs motifs
      v2w(0x28, 0); v2w(0x2A, 0);
      v2w(0x30, 0x8004); v2w(0x32, 0x8004);
      v2w(0x3A, 0); v2w(0x3C, 0);
      v2w(0x40, (u16)((PLAN_A / 0x2000) * 0x0101)); v2w(0x42, (u16)((PLAN_A / 0x2000) * 0x0101));
      v2w(0x44, (u16)((PLAN_B / 0x2000) * 0x0101)); v2w(0x46, (u16)((PLAN_B / 0x2000) * 0x0101));
      v2w(0x70, (u16)(hasard() & 0x7FF)); v2w(0x72, 0); v2w(0x74, (u16)(hasard() & 0x7FF)); v2w(0x76, 0);
      v2w(0x80, (u16)(hasard() & 0x7FF)); v2w(0x82, 0); v2w(0x84, (u16)(hasard() & 0x7FF)); v2w(0x86, 0);
      v2w(0x78, 1); v2w(0x7A, 0); v2w(0x7C, 1); v2w(0x7E, 0);
      v2w(0x88, 1); v2w(0x8A, 0); v2w(0x8C, 1); v2w(0x8E, 0);
      v2w(0xF8, 0x0405);
      if (m[k].fen) {
        v2w(0xC0, haute ? 211 : 211 * 2); v2w(0xC2, 37);
        v2w(0xC4, haute ? 523 : 271 * 2 + 1); v2w(0xC6, 201);
        v2w(0xD0, 0x0002);                                       // NBG0 transparent dans W0
      }
      // haute résolution : types de sprites de 8 bits (le VDP1 envoie un octet haut à FFH, qu'un type de 16 bits
      // prendrait pour un sprite opaque sur tout l'écran)
      v2w(0xE0, haute ? 0x0008 : 0x0000);
      if (m[k].spr == 1) { v2w(0xF0, 0x0606); v2w(0xF2, 0x0606); }
      v2w(0x00, m[k].tvmd);
      v2w(0x20, 0x0003);
      for (i = 0; m[k].nom[i]; i++) nom[i] = m[k].nom[i];
      nom[i] = 0;
      if (m[k].spr == 2) sc_modele_sim(nom, "VDP2 3.1");
      else if (m[k].spr) { sc_modele_sim(nom, "VDP2 3.1"); vide_sprites(); v2w(0xF0, 0); v2w(0xF2, 0); }
      else sc_modele(nom, "VDP2 3.1");
      scene++;
      v2w(0x00, 0x8000);
      v2w(0xD0, 0);
      for (i = 0xC0; i < 0xC8; i += 2) v2w(i, 0);
    }
    // écran éteint (DISP = 0) : BDCLMD choisit l'écran de fond (une seule couleur : MiSTer garde la dernière
    // couleur lue, ce qui n'est sûr qu'avec une couleur pour tout l'écran) ou le noir
    v2w(0xAC, 0x0003); v2w(0xAE, 0x0800);           // BKTA : 0x61000, une couleur
    REG16(VRAM2 + 0x61000) = 0x2D6B;
    sc_modele_eteint("E ECRAN ETEINT BDCLMD 1", "VDP2 3.1", 0x0100);
    sc_modele_eteint("E ECRAN ETEINT BDCLMD 0", "VDP2 3.1", 0x0000);
    v2w(0xAC, 0x0003); v2w(0xAE, 0xFFFF);
    v2w(0x20, 0);
    v2w(0x14, 0xFFFF); v2w(0x18, 0xFFFF);
  }

  // ---- temps (V2-12) : registres, CRAM et VRAM changés au début d'une ligne, à chaque image, comme le
  // font les jeux sur interruption de ligne. Le moment exact où une écriture prend effet n'est pas
  // donné par le manuel : la ligne attendue suit les bords des drapeaux du cœur MiSTer, référence prioritaire.
  {
    static const u32 a_sx[1] = {0x70}, a_sy[1] = {0x74}, a_on[1] = {0x20}, a_pr[1] = {0xF8};
    static const u32 a_co[4] = {0x110, 0x114, 0x116, 0x118}, a_cc[2] = {0xEC, 0x108};
    static const u16 n_on[1] = {0x0003}, o_on[1] = {0x0001}, o_pr[1] = {0x0405}, n_pr[1] = {0x0305};
    static const u16 o_co[4] = {0, 0, 0, 0}, n_co[4] = {0x0001, 60, (u16)(-40) & 0x1FF, 20};
    static const u16 o_cc[2] = {0, 0x000C}, n_cc[2] = {0x0001, 0x000C};
    u32 a_cram[8], a_vram[16];
    u16 o_sx[1], n_sx[1], o_sy[1], n_sy[1], o_cram[8], n_cram[8], o_vram[16], n_vram[16];
    unsigned k;
    vide_sprites();
    for (k = 0; k < 15; k++) {
      v2w(0x20, 0);
      pose_cram(0);
      remplit_plan(PLAN_A, 0, 0, 0, 1);
      remplit_plan(PLAN_B, 0, 0, 0, 1);
      v2w(0x18, 0x01FF); v2w(0x1A, 0xFFFF);
      v2w(0x14, 0x45FF); v2w(0x16, 0xFFFF);
      v2w(0x28, 0); v2w(0x2A, 0);
      v2w(0x30, 0x8004); v2w(0x32, 0x8004);
      v2w(0x3A, 0); v2w(0x3C, 0);
      v2w(0x40, (u16)((PLAN_A / 0x2000) * 0x0101)); v2w(0x42, (u16)((PLAN_A / 0x2000) * 0x0101));
      v2w(0x44, (u16)((PLAN_B / 0x2000) * 0x0101)); v2w(0x46, (u16)((PLAN_B / 0x2000) * 0x0101));
      v2w(0x70, (u16)(hasard() & 0x7FF)); v2w(0x72, 0); v2w(0x74, (u16)(hasard() & 0x7FF)); v2w(0x76, 0);
      v2w(0x80, (u16)(hasard() & 0x7FF)); v2w(0x82, 0); v2w(0x84, (u16)(hasard() & 0x7FF)); v2w(0x86, 0);
      v2w(0xF8, 0x0405);
      v2w(0x20, 0x0003);
      o_sx[0] = v2r(0x70); n_sx[0] = (u16)((o_sx[0] + 37) & 0x7FF);
      o_sy[0] = v2r(0x74); n_sy[0] = (u16)((o_sy[0] + 101) & 0x7FF);
      for (i = 0; i < 8; i++) {
        a_cram[i] = 0x100000 + (hasard() & 0x3FF) * 2;
        o_cram[i] = REG16(CRAM + (a_cram[i] - 0x100000)); n_cram[i] = (u16)(hasard() & 0x7FFF);
      }
      for (i = 0; i < 16; i++) {
        a_vram[i] = PLAN_A + (hasard() & 0xFFF) * 2;
        o_vram[i] = REG16(VRAM2 + a_vram[i]); n_vram[i] = (u16)hasard();
      }
      switch (k) {
        case 0: sc_modele_coupe("T DEFILEMENT X LIGNE 100", "VDP2 4.4", 100, 1, a_sx, o_sx, n_sx); break;
        case 1: sc_modele_coupe("T DEFILEMENT Y LIGNE 50", "VDP2 4.4", 50, 1, a_sy, o_sy, n_sy); break;
        case 2: sc_modele_coupe("T NBG1 ALLUME LIGNE 120", "VDP2 4.1", 120, 1, a_on, o_on, n_on); break;
        case 3: sc_modele_coupe("T PRIORITE LIGNE 80", "VDP2 11.1", 80, 1, a_pr, o_pr, n_pr); break;
        case 4: sc_modele_coupe("T CRAM LIGNE 112", "VDP2 3.4", 112, 8, a_cram, o_cram, n_cram); break;
        case 5: sc_modele_coupe("T VRAM LIGNE 160", "VDP2 3.3", 160, 16, a_vram, o_vram, n_vram); break;
        case 6: sc_modele_coupe("T DECALAGE LIGNE 30", "VDP2 13", 30, 4, a_co, o_co, n_co); break;
        case 7: sc_tolerance(1); sc_modele_coupe("T CALCUL LIGNE 200", "VDP2 12", 200, 2, a_cc, o_cc, n_cc); break;
        // plusieurs changements par image, chacun à sa ligne
        case 8: {
          static const u16 l[4] = {40, 90, 140, 190};
          static const u32 a[4] = {0x70, 0x70, 0x70, 0x70};
          u16 o[4], nv[4];
          for (i = 0; i < 4; i++) { o[i] = i ? nv[i - 1] : o_sx[0]; nv[i] = (u16)((o_sx[0] + 29 * (i + 1)) & 0x7FF); }
          sc_modele_coupes("T DEFILEMENT X 4 BANDES", "VDP2 4.4", 4, l, a, o, nv);
          break;
        }
        case 9: {
          static const u16 l[2] = {60, 150};
          static const u32 a[2] = {0x20, 0x20};
          static const u16 o[2] = {0x0003, 0x0001}, nv[2] = {0x0001, 0x0003};
          sc_modele_coupes("T NBG1 ETEINT PUIS RALLUME", "VDP2 4.1", 2, l, a, o, nv);
          break;
        }
        case 10: {
          // huit couleurs de la palette de NBG0 changées toutes les 24 lignes
          u16 l[8], o[8], nv[8];
          u32 a[8];
          for (i = 0; i < 8; i++) {
            l[i] = (u16)(12 + 24 * i);
            a[i] = 0x100000 + (hasard() & 0x3FF) * 2;
            o[i] = REG16(CRAM + (a[i] - 0x100000)); nv[i] = (u16)(hasard() & 0x7FFF);
          }
          for (i = 0; i < 8; i++) { unsigned j; for (j = 0; j < i; j++) if (a[j] == a[i]) o[i] = nv[j]; }
          sc_modele_coupes("T CRAM 8 LIGNES", "VDP2 3.4", 8, l, a, o, nv);
          break;
        }
        case 13: sc_modele_it("T IT SCU DEFILEMENT X 100", "SCU VDP2", 100, 1, a_sx, o_sx, n_sx); break;
        case 14: sc_modele_it("T IT SCU CRAM LIGNE 60", "SCU VDP2", 60, 8, a_cram, o_cram, n_cram); break;
        case 12:
          // huit couleurs de la palette changées au milieu de la ligne 100 (vers le point 160) : la CRAM est lue
          // à chaque point, le changement se voit à partir du point où il a lieu
          sc_modele_milieu("T CRAM MILIEU DE LIGNE", "VDP2 3.4", 100, 160, 8, a_cram, o_cram, n_cram);
          break;
        case 11: {
          static const u16 l[3] = {30, 100, 170};
          static const u32 a[3] = {0xF8, 0x74, 0xF8};
          u16 o[3], nv[3];
          o[0] = 0x0405; nv[0] = 0x0305; o[1] = o_sy[0]; nv[1] = n_sy[0]; o[2] = 0x0305; nv[2] = 0x0405;
          sc_modele_coupes("T PRIORITE ET DEFILEMENT Y", "VDP2 11.1", 3, l, a, o, nv);
          break;
        }
      }
      scene++;
    }
    v2w(0x20, 0); v2w(0xEC, 0); v2w(0x108, 0); v2w(0x110, 0);
    for (i = 0x114; i < 0x11A; i += 2) v2w(i, 0);
    v2w(0x14, 0xFFFF); v2w(0x18, 0xFFFF);
  }

  // ---- cycles d'accès à la VRAM (3.3, tables 3.2 à 3.4) : plans auxquels il manque des accès, ou dont
  // les accès sont mal placés. Le manuel dit seulement que l'affichage n'est alors pas garanti ;
  // l'attendu est celui du VDP2 du cœur MiSTer simulé (référence prioritaire).
  {
    static const struct { const char *nom; signed char n, couleurs, pn, cp; u16 a0, b0, a1; } c[] = {
      {"CY N0 16C CORRECT", 0, 0, 1, 1, 0, 0, 0}, {"CY N0 SANS NOM DE MOTIF", 0, 0, 0, 1, 0, 0, 0},
      {"CY N0 SANS MOTIF", 0, 0, 1, 0, 0, 0, 0}, {"CY N0 256C CORRECT", 0, 1, 1, 2, 0, 0, 0},
      {"CY N0 256C UN SEUL MOTIF", 0, 1, 1, 1, 0, 0, 0}, {"CY N1 SANS NOM DE MOTIF", 1, 0, 0, 1, 0, 0, 0},
      {"CY N0 NOM DANS AUTRE BANQUE", 0, 0, -1, 1, 0x0FFF, 0xFFFF, 0}, {"CY N0 MOTIF AVANT LE NOM", 0, 0, -1, -1, 0xFFFF, 0xFF0F, 0x4FFF},
      {"CY N0 NOM EN T3", 0, 0, -1, 1, 0xFFFF, 0xFFF0, 0},
    };
    unsigned k;
    vide_sprites();
    for (k = 0; k < sizeof c / sizeof c[0]; k++) {
      plan_simple(c[k].n, c[k].couleurs, c[k].pn < 0 ? 1 : c[k].pn, c[k].cp < 0 ? 1 : c[k].cp);
      if (c[k].pn < 0) { v2w(0x10, c[k].a0); v2w(0x18, c[k].b0); }    // accès aux noms de motif posés à la main
      if (c[k].cp < 0) v2w(0x14, c[k].a1);
      v2w(0x20, (u16)(1 << c[k].n));
      for (i = 0; c[k].nom[i]; i++) nom[i] = c[k].nom[i];
      nom[i] = 0;
      sc_modele_sim(nom, "VDP2 3.3");
      scene++;
    }
    v2w(0x20, 0);
    v2w(0x10, 0xFFFF); v2w(0x12, 0xFFFF);
    v2w(0x14, 0xFFFF); v2w(0x16, 0xFFFF); v2w(0x18, 0xFFFF); v2w(0x1A, 0xFFFF);
  }

  // ---- sprites en haute résolution (9.1, VDP1 TVMR) : tampon de 8 bits de 1024 x 256 points, types
  // 8 à F, écran de 640 ou 704 points, devant NBG0. Le modèle lit le tampon octet par octet.
  {
    static const u16 barres_h8[8] = {0x0011, 0x0055, 0x0091, 0x00D5, 0x007E, 0x00FE, 0x003E, 0x00C3};
    static const struct { const char *nom; u16 tvmd, spctl, ccctl; } h[] = {
      {"H8 TYPE 8 640", 0x8002, 0x0008, 0}, {"H8 TYPE 9 640", 0x8002, 0x0009, 0},
      {"H8 TYPE A 640", 0x8002, 0x000A, 0}, {"H8 TYPE B 640", 0x8002, 0x000B, 0},
      {"H8 TYPE C 704", 0x8003, 0x000C, 0}, {"H8 TYPE D 704", 0x8003, 0x000D, 0},
      {"H8 TYPE E 704", 0x8003, 0x000E, 0}, {"H8 TYPE F 704", 0x8003, 0x000F, 0},
      {"H8 TYPE 9 CALCUL", 0x8002, 0x2009, 0x0040}, {"H8 TYPE D CALCUL", 0x8003, 0x200D, 0x0040},
    };
    unsigned k;
    // tracé du VDP1 en 8 bits : un octet par point, lignes de 1024 octets (VDP1 1.2, tableau des modes)
    bm_ref("VDP1 TVMR");
    trace8(600, 100, 619, 109, 0x5A);
    bm_verifie("8 BITS POINT 600 100", 0x5A, REG8(0x25C80000 + 100 * 1024 + 600));
    bm_verifie("8 BITS POINT 619 109", 0x5A, REG8(0x25C80000 + 109 * 1024 + 619));
    trace8(1000, 50, 1010, 52, 0xA5);
    bm_verifie("8 BITS POINT 1005 51", 0xA5, REG8(0x25C80000 + 51 * 1024 + 1005));
    tampon8(barres_h8, 30, 200);
    for (k = 0; k < sizeof h / sizeof h[0]; k++) {
      v2w(0x20, 0);
      pose_cram(0);
      remplit_plan(PLAN_A, 0, 0, 0, 1);
      v2w(0x18, 0x0FFF); v2w(0x1A, 0xFFFF);
      v2w(0x14, 0x4FFF); v2w(0x16, 0xFFFF);
      v2w(0x28, 0); v2w(0x30, 0x8004); v2w(0x3A, 0); v2w(0x3C, 0);
      v2w(0x40, (u16)((PLAN_A / 0x2000) * 0x0101)); v2w(0x42, (u16)((PLAN_A / 0x2000) * 0x0101));
      v2w(0x70, (u16)(hasard() & 0x7FF)); v2w(0x72, 0); v2w(0x74, (u16)(hasard() & 0x7FF)); v2w(0x76, 0);
      v2w(0xF8, 0x0003);
      v2w(0xF0, 0x0605); v2w(0xF2, 0x0402); v2w(0xF4, 0x0106); v2w(0xF6, 0x0705);
      v2w(0x100, 0x0400); v2w(0x102, 0x0C08); v2w(0x104, 0x1410); v2w(0x106, 0x1F1B);
      v2w(0xE0, h[k].spctl); v2w(0xEC, h[k].ccctl);
      v2w(0x00, h[k].tvmd);
      v2w(0x20, 0x0001);
      for (i = 0; h[k].nom[i]; i++) nom[i] = h[k].nom[i];
      nom[i] = 0;
      sc_tolerance(1);
      sc_modele(nom, "VDP2 9.1");
      scene++;
    }
    v2w(0x00, 0x8000);
    v2w(0x20, 0); v2w(0xEC, 0); v2w(0xE0, 0x0020);
    v2w(0xF0, 0x0606); v2w(0xF2, 0x0606); v2w(0xF4, 0x0606); v2w(0xF6, 0x0606);
    for (i = 0x100; i < 0x108; i += 2) v2w(i, 0);
    v2w(0x14, 0xFFFF); v2w(0x18, 0xFFFF);
    REG16(0x25D00000) = 0;                        // TVMR : retour au tampon de 16 bits
    vide_sprites();
  }

  // remise en état pour l'écran de résultats
  v2w(0x20, 0);
  v2w(0x2C, 0); v2w(0x3C, 0); v2w(0x3A, 0); v2w(0x28, 0); v2w(0x2A, 0);
  v2w(0x70, 0); v2w(0x74, 0); v2w(0x80, 0); v2w(0x84, 0);
  bm_affichage();
  bm_etat_scene(0);
  bm_releve("SCENES A MODELE", (u32)scene);
}
