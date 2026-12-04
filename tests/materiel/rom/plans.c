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
  c[0] = 9; c[10] = 319; c[11] = 223;            // découpe système
  for (i = 16; i < 32; i++) c[i] = 0;
  c[16] = 4; c[18] = 0x00C0; c[24] = 319; c[26] = 319; c[27] = 223; c[29] = 223;   // polygone 0000 plein écran
  c[32] = 0x8000;
  REG16(0x25D00004) = 1;
  for (i = 0; i < 2000000; i++)
    if (REG16(0x25D00010) & 2) break;
  bm_etat_tampon();
  attente_vblank();
  REG16(0x25D00002) = 3;
  attente_vblank();
  attente_vblank();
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
static void remplit_plan(u32 adr, int mots, int grand, int couleurs, int pages) {
  u32 n = (u32)pages * (grand ? 32 * 32 : 64 * 64), i;
  for (i = 0; i < n; i++) {
    u32 h = hasard();
    if (mots == 2) {
      u32 palette = couleurs ? ((h >> 8) & 3) << 4 : (h >> 8) & 0x3F;
      REG16(VRAM2 + adr + i * 4) = (u16)(((h & 3) << 14) | palette);
      REG16(VRAM2 + adr + i * 4 + 2) = (u16)(0x1000 + ((h >> 16) % 0xFF0));
    } else if (mots == 0) {
      REG16(VRAM2 + adr + i * 2) = (u16)((((h >> 8) & (couleurs ? 3 : 15)) << 12) | ((h & 3) << 10) | ((h >> 16) & (grand ? 0x3F8 : 0x3FF)));
    } else {
      u32 num = grand ? 0x400 + ((h >> 16) % 0x3F8) : (h >> 16) % 0xFF0;
      REG16(VRAM2 + adr + i * 2) = (u16)((((h >> 8) & (couleurs ? 3 : 15)) << 12) | num);
    }
  }
}

void tests_plans(void) {
  static const u16 a_pncn[4] = {0x30, 0x32, 0x34, 0x36};
  static const u8 tailles[3] = {0, 1, 3};
  u32 i;
  int n, couleurs, mots, grand, t, scene = 0;
  char nom[28];

  bm_section("PLANS A CONTENU");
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
            // 16 couleurs : un accès ; 256 : deux ; 2048 et 32 768 : quatre, aux temps permis après T0 (table 3.4)
            v2w(0x14, (u16)(((4 + n) << 12) | ((couleurs ? 4 + n : 15) << 8) | ((couleurs > 1 ? 4 + n : 15) << 4) | 15));
            v2w(0x16, (u16)(((couleurs > 1 ? 4 + n : 15) << 12) | 0x0FFF));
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

  // remise en état pour l'écran de résultats
  v2w(0x20, 0);
  v2w(0x2C, 0); v2w(0x3C, 0); v2w(0x3A, 0); v2w(0x28, 0); v2w(0x2A, 0);
  v2w(0x70, 0); v2w(0x74, 0); v2w(0x80, 0); v2w(0x84, 0);
  bm_affichage();
  bm_etat_scene(0);
  bm_releve("SCENES A MODELE", (u32)scene);
}
