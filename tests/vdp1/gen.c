// Générateur d'états de tracé « KBV1 » pour le banc du tracé exact du VDP1 (tests/vdp1).
//
//   gen <graine> <fichier.kbv1> [famille]
//
// Même disposition que les scènes V1 du banc matériel (tests/materiel/rom/trace.c) : en 4 TVMR,
// en 6 FBCR, en 2000H les 256 premiers Ko de la VRAM du VDP1, en 42000H le tampon avant le tracé.
// La liste de commandes est tirée au hasard, biaisée vers les cas limites : triangles, figures
// réduites et dégénérées, retournements, HSS, codes de fin, découpes à cheval, coordonnées
// locales, débordements, tous les modes de couleur et de calcul, maillage, MSB, 8 bits, rotation,
// double entrelacement. famille : 0 tout (défaut), 1 sans 8 bits ni entrelacement.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { TAILLE = 0xC2000, TEXTURES = 0x10000, TABLES = 0x30000 };
static uint8_t e[TAILLE];
static uint64_t g;
static uint32_t h32(void) { g ^= g << 13; g ^= g >> 7; g ^= g << 17; return (uint32_t)(g >> 11); }
static int entre(int a, int b) { return a + (int)(h32() % (uint32_t)(b - a + 1)); }
static int chance(int pct) { return (int)(h32() % 100) < pct; }
static void w16(uint32_t vadr, uint16_t v) { e[0x2000 + vadr] = (uint8_t)(v >> 8); e[0x2001 + vadr] = (uint8_t)v; }

static int n_cmd;
static uint32_t cmd(uint16_t ctrl) {
  uint32_t a = (uint32_t)n_cmd * 32;
  int i;
  for (i = 0; i < 16; i++) w16(a + i * 2, 0);
  w16(a, ctrl);
  n_cmd++;
  return a;
}
static void champ(uint32_t a, int i, uint16_t v) { w16(a + i * 2, v); }

static int coord(int lo, int hi) {
  if (chance(8)) return entre(-1100, 1100);     // très loin
  return entre(lo, hi);
}

static void figure(int tvm) {
  static const uint16_t comms[] = {0, 1, 2, 3, 4, 5, 6, 7};
  int genre = entre(0, 7), comm = comms[genre], k;
  uint16_t pmod = 0;
  int cm = entre(0, 5);
  uint32_t a = cmd((uint16_t)comm);
  int zx0 = 0, zy0 = 0, zx1 = 319, zy1 = 223, petit = chance(25);
  if (tvm) { zx1 = 511; zy1 = 255; }
  if (petit) { int cx = entre(0, zx1), cy = entre(0, zy1), r = entre(0, 12); zx0 = cx - r; zx1 = cx + r; zy0 = cy - r; zy1 = cy + r; }
  pmod |= (uint16_t)(cm << 3);
  pmod |= (uint16_t)entre(0, 7);                         // CCB
  if (chance(40)) pmod |= 0x40;                          // SPD
  if (chance(40)) pmod |= 0x80;                          // ECD
  if (chance(15)) pmod |= 0x100;                         // MESH
  if (chance(25)) pmod |= (uint16_t)(chance(50) ? 0x400 : 0x600);   // découpe utilisateur dedans / dehors
  if (chance(25)) pmod |= 0x800;                         // PCLP
  if (chance(25)) pmod |= 0x1000;                        // HSS
  if (chance(8)) pmod = (uint16_t)((pmod & ~7) | 0x8000);   // MSB On
  if (chance(4)) pmod = (uint16_t)(pmod | (h32() & 0x6000)); // bits inutilisés
  champ(a, 2, pmod);
  if (comm >= 4) champ(a, 3, (uint16_t)h32());
  else if (cm == 1) champ(a, 3, (uint16_t)((TABLES + 0x100 + (h32() & 0x3F) * 32) / 8));
  else champ(a, 3, (uint16_t)h32());
  if (comm <= 3) {
    int l = chance(5) ? 0 : entre(1, 63), hh = chance(5) ? 0 : entre(1, chance(30) ? 255 : 64);
    int wl = l ? l * 8 : 8, hl = hh ? hh : 1;
    uint32_t oct = cm == 5 ? (uint32_t)(wl * hl * 2) : cm >= 2 ? (uint32_t)(wl * hl) : (uint32_t)(wl * hl / 2);
    uint32_t base;
    if (oct > 0x1F000) { hh = 16; hl = 16; oct = cm == 5 ? (uint32_t)(wl * 32) : cm >= 2 ? (uint32_t)(wl * 16) : (uint32_t)(wl * 8); }
    base = TEXTURES + ((h32() % (0x20000 - oct)) & ~31u);
    if (chance(3)) base |= 8;                            // adresse non alignée sur 20H
    champ(a, 0, (uint16_t)(comm | (h32() & 0x30)));      // retournements
    champ(a, 4, (uint16_t)(base / 8));
    champ(a, 5, (uint16_t)((l << 8) | hh));
  }
  champ(a, 14, (uint16_t)((TABLES + (h32() & 0x1FF) * 8) / 8));
  for (k = 0; k < 4; k++) {
    int x = coord(zx0, zx1), y = coord(zy0, zy1);
    champ(a, 6 + 2 * k, (uint16_t)(x & 0xFFFF));
    champ(a, 7 + 2 * k, (uint16_t)(y & 0xFFFF));
  }
  if (genre == 2 || genre == 3 || genre == 4) {
    if (chance(15)) { champ(a, 12, (uint16_t)(int16_t)coord(zx0, zx1)); }   // rien de spécial
    if (chance(20)) {                                    // triangle : C = D
      uint16_t cx = (uint16_t)(e[0x2000 + a + 20] << 8 | e[0x2001 + a + 20]), cy = (uint16_t)(e[0x2000 + a + 22] << 8 | e[0x2001 + a + 22]);
      champ(a, 12, cx); champ(a, 13, cy);
    }
  }
  if (comm == 1) {
    int zp = chance(30) ? 0 : (entre(1, 3) | (entre(1, 3) << 2));
    champ(a, 0, (uint16_t)(1 | (h32() & 0x30) | (zp << 8)));
    if (zp) { champ(a, 8, (uint16_t)entre(chance(10) ? -20 : 0, 200)); champ(a, 9, (uint16_t)entre(chance(10) ? -20 : 0, 150)); }
  }
  if (comm == 0 && chance(20)) champ(a, 6, (uint16_t)entre(-70, 380));
  if (chance(2)) champ(a, 0, (uint16_t)((e[0x2000 + a] << 8 | e[0x2001 + a]) | 0x4000));   // sautée (JP = 1xx)
}

int main(int argc, char** argv) {
  FILE* f;
  int famille = argc > 3 ? atoi(argv[3]) : 0, i, n, tvm = 0, fbcr = 3;
  if (argc < 3) { fprintf(stderr, "usage : gen <graine> <fichier> [famille]\n"); return 1; }
  g = 0x9E3779B97F4A7C15ull ^ (strtoull(argv[1], NULL, 0) * 0xD1B54A32D192ED03ull);
  for (i = 0; i < 20; i++) h32();
  memset(e, 0, sizeof(e));
  memcpy(e, "KBV1", 4);
  if (famille == 0 && chance(15)) tvm = chance(50) ? 1 : 3;
  if (famille == 0 && !tvm && chance(12)) tvm = 2;
  if (famille == 0 && chance(12)) fbcr |= 0x08 | (chance(50) ? 0x04 : 0);
  if (chance(30)) fbcr |= 0x10;                          // EOS
  e[4] = 0; e[5] = (uint8_t)tvm;
  e[6] = 0; e[7] = (uint8_t)fbcr;
  // textures et tables
  for (i = 0; i < 0x20000; i += 2) {
    uint16_t v = (uint16_t)h32();
    int r = (int)(h32() % 100);
    if (r < 3) v = 0xFFFF; else if (r < 5) v = 0x7FFF; else if (r < 8) v = 0;
    if ((v & 0xF) == 0xF && chance(60)) v ^= 1;
    if ((v & 0xF0) == 0xF0 && chance(60)) v ^= 0x10;
    w16(TEXTURES + (uint32_t)i, v);
  }
  for (i = 0; i < 0x4000; i += 2) w16(TABLES + (uint32_t)i, (uint16_t)h32());
  // tampon avant : du bruit, avec bit 15 au hasard
  for (i = 0; i < 0x20000; i++) { uint16_t v = (uint16_t)h32(); e[0x42000 + i * 2] = (uint8_t)(v >> 8); e[0x42001 + i * 2] = (uint8_t)v; }
  // liste
  n_cmd = 0;
  {
    uint32_t a = cmd(9);
    champ(a, 10, (uint16_t)(chance(15) ? entre(0, 1023) : tvm ? 511 : 319));
    champ(a, 11, (uint16_t)(chance(15) ? entre(0, 511) : tvm == 3 ? 511 : tvm ? 255 : 223));
    a = cmd(8);
    champ(a, 6, (uint16_t)entre(0, 200)); champ(a, 7, (uint16_t)entre(0, 150));
    champ(a, 10, (uint16_t)entre(100, 400)); champ(a, 11, (uint16_t)entre(60, 260));
    a = cmd(10);
    champ(a, 6, (uint16_t)(chance(70) ? 0 : entre(-300, 300))); champ(a, 7, (uint16_t)(chance(70) ? 0 : entre(-200, 200)));
  }
  n = entre(1, 24);
  for (i = 0; i < n; i++) {
    if (chance(6)) { uint32_t a = cmd(10); champ(a, 6, (uint16_t)entre(-300, 300)); champ(a, 7, (uint16_t)entre(-200, 200)); }
    if (chance(4)) { uint32_t a = cmd(8); champ(a, 6, (uint16_t)entre(0, 300)); champ(a, 7, (uint16_t)entre(0, 200)); champ(a, 10, (uint16_t)entre(0, 400)); champ(a, 11, (uint16_t)entre(0, 260)); }
    figure(tvm);
  }
  cmd(0x8000);
  if (!(f = fopen(argv[2], "wb")) || fwrite(e, 1, TAILLE, f) != TAILLE) { perror(argv[2]); return 1; }
  fclose(f);
  return 0;
}
