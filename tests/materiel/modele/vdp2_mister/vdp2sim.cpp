// Modèle de la sortie du VDP2 : le VDP2 (et le VDP1 pour la sortie du tampon de sprites) du cœur
// MiSTer Saturn simulés par Verilator. Référence prioritaire du banc (décision de Francois du
// 5 décembre 2026), utilisée pour ce que le modèle écrit d'après le manuel (vdp2ref) ne sait pas
// rendre, d'abord les cycles d'accès à la VRAM.
//
//   vdp2sim <état de scène KBE1> <image.ppm>
//
// L'état est celui de vdp2ref : registres écrits, CRAM, tampon de sprites, VRAM. Le banc charge la
// VRAM directement, écrit la CRAM et les registres par le bus du processeur, laisse passer deux
// images puis capture la troisième, point par point, pendant l'affichage (HBL_N et VBL_N à 1).
#include "Vhaut.h"
#include "verilated.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

enum { O_REGS = 4, O_CRAM = 0x200, O_TAMPON = 0x2000, O_VRAM = 0x42000, TAILLE = 0xC2000 };
static std::vector<uint8_t> e(TAILLE);
static uint16_t vram[4][0x10000], fb[2][0x20000];
static Vhaut *t;
static long cycle;
static int t_dot = 100, t_prise = 7, t_donnee = 5, attente = -1;
static uint32_t lat_a0, lat_a1, lat_b0, lat_b1;
static bool lat_ra, lat_rb;

static uint16_t be16(size_t o) { return (uint16_t)((e[o] << 8) | e[o + 1]); }
static uint32_t lit32(int banc, uint32_t a) { a &= 0xFFFF; return ((uint32_t)vram[banc][a] << 16) | vram[banc][a ^ 1]; }

// Un cycle de l'horloge du système. La VRAM imite le contrôleur SDRAM du cœur (sdram1.sv) : adresse
// prise pendant que le VDP2 tient sa demande, donnée rendue quelques cycles plus tard (réglé par
// comparaison avec des scènes sûres).
static void horloge() {
  t->CE_R = (cycle & 1) == 0;
  t->CE_F = (cycle & 1) == 1;
  if (attente == 0) {
    if (lat_ra) { t->RA0_Q = lit32(0, lat_a0); t->RA1_Q = lit32(1, lat_a1); }
    if (lat_rb) { t->RB0_Q = lit32(2, lat_b0); t->RB1_Q = lit32(3, lat_b1); }
  }
  if (attente >= 0) attente--;
  t->FB0_Q = fb[0][t->FB0_A & 0x1FFFF];
  t->FB1_Q = fb[1][t->FB1_A & 0x1FFFF];
  t->CLK = 0; t->eval();
  t->CLK = 1; t->eval();
  if (t->DCE_R) t_dot = 0; else t_dot++;
  if (std::getenv("VDP2SIM_DEBUG") && t->RA_RD) { static long n; if (n++ < 6) std::fprintf(stderr, "RA_RD t=%d A0=%05X A1=%05X\n", t_dot, (unsigned)t->RA0_A, (unsigned)t->RA1_A); }
  if (std::getenv("VDP2SIM_DEBUG") && t->RB_RD) { static long n; if (n++ < 6) std::fprintf(stderr, "RB_RD t=%d B0=%05X B1=%05X\n", t_dot, (unsigned)t->RB0_A, (unsigned)t->RB1_A); }
  if (t_dot == t_prise) {
    lat_ra = t->RA_RD; lat_rb = t->RB_RD;
    lat_a0 = t->RA0_A; lat_a1 = t->RA1_A; lat_b0 = t->RB0_A; lat_b1 = t->RB1_A;
    attente = t_donnee;
  }
  cycle++;
}

// Écriture d'un mot par le bus B (protocole lu dans VDP2.sv : deux mots d'adresse, puis la donnée).
static void ecrit(uint32_t adr, uint16_t v) {
  while (!(cycle & 1) == 0) horloge();             // phases alignées sur CE_R
  t->CS2_N = 0; t->AD_N = 1; t->DTEN_N = 1; t->REQ_N = 1;
  t->DI = (uint16_t)((adr >> 9) & 0xFFF);          // bit 15 = 0 : poids forts ; bit 14 = 0 : écriture
  horloge(); horloge();
  t->DI = (uint16_t)(0x8000 | ((adr >> 1) & 0xFF));
  horloge(); horloge();
  t->AD_N = 0; t->DTEN_N = 0; t->REQ_N = 0; t->DI = v;
  horloge();
  t->REQ_N = 1; t->DTEN_N = 1;
  horloge();
  t->CS2_N = 1; t->AD_N = 1;
  horloge(); horloge();
}

int main(int argc, char **argv) {
  FILE *f;
  if (argc < 3 || !(f = std::fopen(argv[1], "rb")) || std::fread(e.data(), 1, TAILLE, f) != TAILLE || std::memcmp(e.data(), "KBE1", 4)) {
    std::fprintf(stderr, "usage : vdp2sim <état KBE1> <image.ppm>\n");
    return 1;
  }
  std::fclose(f);
  for (int b = 0; b < 4; b++)
    for (int i = 0; i < 0x10000; i++) vram[b][i] = be16(O_VRAM + b * 0x20000 + i * 2);
  for (int i = 0; i < 0x20000; i++) fb[0][i] = fb[1][i] = be16(O_TAMPON + i * 2);
  unsigned tvmd = be16(O_REGS), L = (const int[]){320, 352, 640, 704}[tvmd & 3], H = (((tvmd >> 4) & 3) == 2 ? 256 : ((tvmd >> 4) & 3) ? 240 : 224) * ((tvmd & 0xC0) == 0xC0 ? 2 : 1);
    // limite du banc de simulation : un état figé (pas les changements en cours d'image)
  // moniteur exclusif (HRESO 4 à 7) : 480 lignes dans le cœur, mais le montage ne sert pas la VRAM au bon
  // moment à ce rythme de points (image noire, 160 points par ligne) : hors de la simulation pour l'instant
  if (tvmd & 4) { std::fprintf(stderr, "hors de la simulation : moniteur exclusif\n"); return 2; }
  const bool haute = (tvmd & 2) != 0, double_d = (tvmd & 0xC0) == 0xC0;
  if (!std::memcmp(e.data() + 0x130, "KBL1", 4)) { std::fprintf(stderr, "hors de la simulation : changements en cours d'image\n"); return 2; }
  if (std::getenv("VDP2SIM_PRISE")) t_prise = std::atoi(std::getenv("VDP2SIM_PRISE"));
  if (std::getenv("VDP2SIM_DONNEE")) t_donnee = std::atoi(std::getenv("VDP2SIM_DONNEE"));
  Verilated::commandArgs(argc, argv);
  t = new Vhaut;
  t->RST_N = 0; t->CS2_N = 1; t->AD_N = 1; t->DTEN_N = 1; t->REQ_N = 1; t->DI = 0;
  t->SIM_TVMR = (tvmd & 2) ? 1 : 0;
  t->SIM_PAL = be16(O_REGS + 0x04) & 1;              // TVSTAT relu par le programme de test                // haute résolution : tampon de 8 bits
  for (int i = 0; i < 40; i++) horloge();
  t->RST_N = 1;
  for (int i = 0; i < 40; i++) horloge();
  ecrit(0x180000 + 0x0E, be16(O_REGS + 0x0E));     // RAMCTL d'abord : il fixe la façon d'écrire la CRAM
  // en mode 0, une écriture va dans les deux moitiés : on n'écrit que la moitié basse (la haute de l'état
  // n'est pas forcément sa copie, Kronos ne la recopiant pas)
  for (int i = 0, n = ((be16(O_REGS + 0x0E) >> 12) & 3) ? 0x800 : 0x400; i < n; i++) ecrit(0x100000 + i * 2, be16(O_CRAM + i * 2));
  for (int r = 0; r < 0x120; r += 2)
    if (r != 0x04 && r != 0x08 && r != 0x0A && r != 0x20) ecrit(0x180000 + r, be16(O_REGS + r));
  ecrit(0x180000 + 0x20, be16(O_REGS + 0x20));     // BGON en dernier
  if (std::getenv("VDP2SIM_DEBUG")) std::fprintf(stderr, "TVMD %04X BGON %04X CRAM[1] %04X (attendu %04X %04X %04X)\n", t->DBG_TVMD, t->DBG_BGON, t->DBG_PAL, be16(O_REGS), be16(O_REGS + 0x20), be16(O_CRAM + 2));
  static uint8_t image[704 * 512 * 3];
  int vbl_old = t->VBL_N, hbl_old = t->HBL_N, images = 0, x = 0, y = -1, cible = std::getenv("VDP2SIM_IMAGE") ? std::atoi(std::getenv("VDP2SIM_IMAGE")) : 3;
  long limite = std::getenv("VDP2SIM_CYCLES") ? std::atol(std::getenv("VDP2SIM_CYCLES")) : 20000000L;
  bool fini = false;
  // haute résolution : un point à chaque DCE_R et à chaque DCE_F ; double densité : deux trames de suite,
  // la trame (FIELD) choisit les lignes paires ou impaires
  int trames = double_d ? 2 : 1, trame = 0;
  for (long c = 0; c < limite && !fini; c++) {
    horloge();
    if (!(t->DCE_R || (haute && t->DCE_F_O))) continue;
    int vbl = t->VBL_N, hbl = t->HBL_N;
    if (vbl && !vbl_old) {
      images++; y = -1;
      if (images >= cible) trame = t->FIELD_O;
      if (images == cible + trames) fini = true;
    }
    if (images >= cible && images < cible + trames && vbl) {
      if (hbl && !hbl_old) { y++; x = 0; }
      int ly = double_d ? y * 2 + trame : y;
      if (hbl && y >= 0 && ly < (int)H && x < (int)L) {
        uint8_t *p = image + (ly * L + x) * 3;
        p[0] = t->R; p[1] = t->G; p[2] = t->B;
      }
      if (hbl) x++;
    }
    if (std::getenv("VDP2SIM_DEBUG") && images == cible) {
      static long n, nz, act; n++; if (t->R | t->G | t->B) nz++; if (hbl && vbl) act++;
      if (vbl && !hbl && hbl_old && y < 3) std::fprintf(stderr, "ligne %d : %d points actifs ; points %ld, non noirs %ld, actifs %ld\n", y, x, n, nz, act);
    }
    vbl_old = vbl; hbl_old = hbl;
  }
  if (!fini) { std::fprintf(stderr, "vdp2sim : pas assez d'images (%d)\n", images); return 3; }
  if (!(f = std::fopen(argv[2], "wb"))) return 1;
  std::fprintf(f, "P6\n%u %u\n255\n", L, H);
  std::fwrite(image, 1, L * H * 3, f);
  std::fclose(f);
  delete t;
  return 0;
}
