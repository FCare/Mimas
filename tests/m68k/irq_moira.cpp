// Interruptions et STOP : le 68000 de Kronos (Moira, m68kbus) contre FX68K (mister/irq.cpp).
// Mêmes scénarios : corps de NOP, MULU, accès mémoire ou STOP ; niveau L présenté sur IPL au
// cycle T après S (fin du préchargement du deuxième mot du corps), au milieu d'une instruction
// s'il le faut (M68kBusSetEvent). Compare la fin du traitement, le PC et le SR empilés et la
// date de l'acquittement.
//
//   irq_moira <resultats de irq> [--detail N] [--brut]
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include "m68kbus.h"

static uint8_t *ram;
static uint32_t lit8(uint32_t a) { return ram[a & 0xFFFFFF]; }
static uint32_t lit16(uint32_t a) { return (uint32_t)ram[a & 0xFFFFFF] << 8 | ram[(a + 1) & 0xFFFFFF]; }
static void ecrit8(uint32_t a, uint32_t v) { ram[a & 0xFFFFFF] = (uint8_t)v; }
static void ecrit16(uint32_t a, uint32_t v) { ecrit8(a, v >> 8); ecrit8(a + 1, v); }
static void pose16(uint32_t a, uint16_t v) { ecrit16(a, v); }
static void pose32(uint32_t a, uint32_t v) { ecrit16(a, v >> 16); ecrit16(a + 2, (uint16_t)v); }

static const char *const nom_corps[] = { "nop", "mulu", "mem", "stop" };
static uint32_t guet_adr; static int64_t guet_fin, iack_m;   // fin de la lecture de guet_adr ; acquittement
static int brut;
static int crochet(uint32_t a, int ecr, int taille, int fc) {
  (void)taille; (void)fc;
  if (!ecr && (a & 0xFFFFFE) == guet_adr && guet_fin < 0) guet_fin = M68kBusNow() + 2;
  return 0;
}
static int iack(int64_t now, int niveau) { (void)niveau; iack_m = now; return 0; }

int main(int argc, char **argv) {
  FILE *f; char ligne[256]; int detail = 20, montres = 0;
  unsigned long n = 0, ok = 0, ecart = 0;
  if (argc < 2) { fprintf(stderr, "usage : irq_moira <resultats de irq>\n"); return 2; }
  for (int i = 2; i < argc; i++) { if (!strcmp(argv[i], "--detail")) detail = atoi(argv[++i]); else if (!strcmp(argv[i], "--brut")) brut = 1; }
  f = fopen(argv[1], "r");
  if (!f) { perror(argv[1]); return 2; }
  ram = (uint8_t *)calloc(1, 0x1000000);
  M68kBusInit(lit8, lit16, ecrit8, ecrit16);
  M68kBusSetHook(crochet);
  if (brut) M68kBusSetIack(iack);
  while (fgets(ligne, sizeof ligne, f)) {
    char corps_s[16], fin_s[32]; int L, masque, T, corps;
    long fx_fin = -1, fx_iack = -1, fx_s = -1; unsigned fx_pc = 0, fx_sr = 0;
    if (sscanf(ligne, "%15s %d %d %d %31s", corps_s, &L, &masque, &T, fin_s) != 5) continue;
    for (corps = 0; corps < 4; corps++) if (!strcmp(corps_s, nom_corps[corps])) break;
    if (corps == 4) continue;
    if (strcmp(fin_s, "-")) sscanf(ligne, "%*s %*d %*d %*d %ld %x %x %ld %ld", &fx_fin, &fx_pc, &fx_sr, &fx_iack, &fx_s);
    if (T == 0) continue;   // T = 0 : non joué par irq.cpp (bord de l'échantillonnage)
    memset(ram, 0, 0x10000);
    pose32(0, 0x00000800); pose32(4, 0x00000400);
    for (int v = 1; v <= 7; v++) pose32(0x60 + 4 * v, 0x2000 + 0x10 * v);
    for (int v = 1; v <= 7; v++) { pose16(0x2000 + 0x10 * v, 0x4E71); pose16(0x2002 + 0x10 * v, 0x60FE); }
    uint32_t a = 0x400;
    pose16(a, 0x46FC); pose16(a + 2, (uint16_t)(0x2000 | masque << 8)); a += 4;
    const uint32_t debut = a;
    for (int k = 0; k < 64; k++) {
      switch (corps) {
        case 0: pose16(a, 0x4E71); a += 2; break;
        case 1: pose16(a, 0xC0FC); pose16(a + 2, 0xFFFF); a += 4; break;
        case 2: pose16(a, 0x2290); a += 2; break;
        case 3: if (k == 0) { pose16(a, 0x4E72); pose16(a + 2, (uint16_t)(0x2000 | masque << 8)); a += 4; } else { pose16(a, 0x4E71); a += 2; } break;
      }
    }
    M68kBusSetNow(0);
    M68kBusSetIPL(0);
    M68kBusReset();
    // S : fin de la lecture de debut + 2
    guet_adr = debut + 2; guet_fin = -1;
    while (guet_fin < 0 && M68kBusNow() < 1000) M68kBusStep();
    const int64_t s = guet_fin;
    const uint32_t routine = 0x2000 + 0x10 * L;
    M68kBusSetIPLAt(L, s + T);
    // fin : fin de la lecture de routine + 2
    guet_adr = routine + 2; guet_fin = -1; iack_m = -1;
    while (guet_fin < 0 && M68kBusNow() - s < 400) M68kBusStep();
    const long fin = guet_fin >= 0 ? (long)(guet_fin - s) : -1;
    n++;
    M68kBusState st; M68kBusGetState(&st);
    const uint32_t sp = 0x800 - 6;
    const unsigned pc = fin >= 0 ? (unsigned)((lit16(sp + 2) << 16 | lit16(sp + 4)) - debut) : 0;
    const unsigned sr = fin >= 0 ? lit16(sp) : 0;
    if (brut) {
      printf("%s %d %d %d fin %ld/%ld iack %ld/%ld s %ld/%ld pc %X/%X sr %04X/%04X\n", corps_s, L, masque, T, fin, fx_fin,
             iack_m >= 0 ? (long)(iack_m - s) : -1, fx_iack, (long)s, fx_s, pc, fx_pc, sr, fx_sr);
      continue;
    }
    if (fin == fx_fin && (fin < 0 || (pc == fx_pc && sr == fx_sr))) ok++;
    else {
      ecart++;
      if (montres++ < detail)
        printf("%s L%d masque %d T %d : Kronos fin %ld pc %X sr %04X ; FX68K fin %ld pc %X sr %04X (acquittement %ld)\n",
               corps_s, L, masque, T, fin, pc, sr, fx_fin, fx_pc, fx_sr, fx_iack);
    }
  }
  fclose(f);
  if (!brut) printf("Interruptions : %lu essais, %lu identiques a FX68K, %lu differents\n", n, ok, ecart);
  return ecart != 0;
}
