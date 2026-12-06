/* Interruptions et STOP du 68000 de Kronos (Musashi) contre FX68K simulé (mister/irq.cpp).
 *
 * Même programme que irq.cpp : MOVE #sr,SR, puis un corps (NOP, MULU, accès mémoire, STOP).
 * Le niveau L apparaît sur IPL au cycle T compté depuis le début du corps. Musashi est mené
 * comme Kronos le mène (scsp.c, mode exact) : il exécute jusqu'à la date T, en la dépassant
 * de quelques cycles s'il finit une instruction, puis reçoit le niveau avec ce dépassement
 * (m68k_set_irq_ago). On relève la fin du traitement de l'interruption (date où le PC est sur
 * la routine), le PC et le SR empilés, et on compare ligne à ligne aux résultats de FX68K :
 *
 *   irq_banc <résultats de irq> [--detail N]
 *
 * Rend 0 si tout est identique. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "m68k.h"
#include "m68kcpu.h"

static uint8_t *ram;
unsigned int m68k_read_memory_8(unsigned int a) { return ram[a & 0xFFFFFF]; }
unsigned int m68k_read_memory_16(unsigned int a) { return (unsigned)ram[a & 0xFFFFFF] << 8 | ram[(a + 1) & 0xFFFFFF]; }
unsigned int m68k_read_memory_32(unsigned int a) { return m68k_read_memory_16(a) << 16 | m68k_read_memory_16(a + 2); }
void m68k_write_memory_8(unsigned int a, unsigned int v) { ram[a & 0xFFFFFF] = (uint8_t)v; }
void m68k_write_memory_16(unsigned int a, unsigned int v) { m68k_write_memory_8(a, v >> 8); m68k_write_memory_8(a + 1, v); }
void m68k_write_memory_32(unsigned int a, unsigned int v) { m68k_write_memory_16(a, v >> 16); m68k_write_memory_16(a + 2, v); }
unsigned int m68k_read_disassembler_8(unsigned int a) { return m68k_read_memory_8(a); }
unsigned int m68k_read_disassembler_16(unsigned int a) { return m68k_read_memory_16(a); }
unsigned int m68k_read_disassembler_32(unsigned int a) { return m68k_read_memory_32(a); }
static void pose16(uint32_t a, uint16_t v) { m68k_write_memory_16(a, v); }
static void pose32(uint32_t a, uint32_t v) { m68k_write_memory_32(a, v); }

static const char *const nom_corps[] = { "nop", "mulu", "mem", "stop" };

int main(int argc, char **argv) {
  FILE *f; char ligne[256]; int detail = 20, montres = 0, i;
  unsigned long n = 0, ok = 0, ecart = 0;
  if (argc < 2) { fprintf(stderr, "usage : irq_banc <resultats de irq>\n"); return 2; }
  for (i = 2; i < argc; i++) if (!strcmp(argv[i], "--detail")) detail = atoi(argv[++i]);
  f = fopen(argv[1], "r");
  if (!f) { perror(argv[1]); return 2; }
  ram = calloc(1, 0x1000000);
  m68k_init();
  m68k_set_cpu_type(M68K_CPU_TYPE_68000);
  while (fgets(ligne, sizeof ligne, f)) {
    char corps_s[16], fin_s[32]; int L, masque, T, corps, k, v;
    long fx_fin = -1, fx_iack = -1, fx_s = -1; unsigned fx_pc = 0, fx_sr = 0;
    if (sscanf(ligne, "%15s %d %d %d %31s", corps_s, &L, &masque, &T, fin_s) != 5) continue;
    for (corps = 0; corps < 4; corps++) if (!strcmp(corps_s, nom_corps[corps])) break;
    if (corps == 4) continue;
    if (strcmp(fin_s, "-")) sscanf(ligne, "%*s %*d %*d %*d %ld %x %x %ld %ld", &fx_fin, &fx_pc, &fx_sr, &fx_iack, &fx_s);
    if (T == 0) continue;   /* T = 0 : non joué par irq.cpp (bord de l'échantillonnage) */
    /* programme */
    memset(ram, 0, 0x10000);
    pose32(0, 0x00000800); pose32(4, 0x00000400);
    for (v = 1; v <= 7; v++) pose32(0x60 + 4 * v, 0x2000 + 0x10 * v);
    for (v = 1; v <= 7; v++) { pose16(0x2000 + 0x10 * v, 0x4E71); pose16(0x2002 + 0x10 * v, 0x60FE); }
    {
      uint32_t a = 0x400, debut;
      pose16(a, 0x46FC); pose16(a + 2, (uint16_t)(0x2000 | masque << 8)); a += 4;
      debut = a;
      for (k = 0; k < 64; k++) {
        switch (corps) {
          case 0: pose16(a, 0x4E71); a += 2; break;
          case 1: pose16(a, 0xC0FC); pose16(a + 2, 0xFFFF); a += 4; break;
          case 2: pose16(a, 0x2290); a += 2; break;
          case 3: if (k == 0) { pose16(a, 0x4E72); pose16(a + 2, (uint16_t)(0x2000 | masque << 8)); a += 4; } else { pose16(a, 0x4E71); a += 2; } break;
        }
      }
      m68k_set_irq(0);
      m68k_pulse_reset();
      for (k = 0; k < 8; k++) m68k_set_reg((m68k_register_t)(M68K_REG_D0 + k), 0);
      for (k = 0; k < 7; k++) m68k_set_reg((m68k_register_t)(M68K_REG_A0 + k), 0);
      m68k_execute(1);                     /* MOVE #sr,SR */
      {
        const unsigned long long s = m68ki_clock, t = s + (unsigned long long)T;
        const uint32_t routine = 0x2000 + 0x10 * L;
        long fin = -1; int garde;
        /* jusqu'à la date T, comme ex_run_to : le 68000 dépasse au plus d'une instruction */
        while (m68ki_clock < t) m68k_execute((int)(t - m68ki_clock));
        m68k_set_irq_ago((unsigned)L, (unsigned)(m68ki_clock - t));
        if (m68k_get_reg(NULL, M68K_REG_PC) == routine) fin = (long)(m68ki_clock + m68ki_cpu.int_cycles - s);
        for (garde = 0; garde < 200 && fin < 0; garde++) {
          if (m68ki_clock - s > 400) break;
          m68k_execute(1);
          if (m68k_get_reg(NULL, M68K_REG_PC) == routine) fin = (long)(m68ki_clock - s);
        }
        n++;
        {
          const uint32_t sp = m68k_get_reg(NULL, M68K_REG_SP);
          const unsigned pc = fin >= 0 ? (unsigned)(m68k_read_memory_32(sp + 2) - debut) : 0;
          const unsigned sr = fin >= 0 ? m68k_read_memory_16(sp) : 0;
          if (fin == fx_fin && (fin < 0 || (pc == fx_pc && sr == fx_sr))) ok++;
          else {
            ecart++;
            if (montres++ < detail)
              printf("%s L%d masque %d T %d : Musashi fin %ld pc %X sr %04X ; FX68K fin %ld pc %X sr %04X (acquittement %ld)\n",
                     corps_s, L, masque, T, fin, pc, sr, fx_fin, fx_pc, fx_sr, fx_iack);
          }
        }
      }
    }
  }
  fclose(f);
  printf("Interruptions : %lu essais, %lu identiques a FX68K, %lu differents\n", n, ok, ecart);
  return ecart != 0;
}
