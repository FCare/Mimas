/* Rejeu d'une trace de bussim (SCSP.sv et FX68K du cœur MiSTer simulés) par l'arbitre de Kronos
   (yabause/src/sys/scsp/src/scspbus.c, sans le rafraîchissement du manuel, que MiSTer ne fait
   pas) : pour chaque cycle de bus du 68000, la date de DTACK ; pour chaque cycle de la mémoire,
   son propriétaire. L'occupation par le générateur et le DSP est prise dans la trace.

     rejeu <trace.txt> [--detail N]

   Rend 0 si tout est identique. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "scspbus.h"

typedef struct { char sorte; int64_t a, d, e; uint32_t adr; char rw; uint32_t v; } Ligne;
static Ligne *L; static size_t nl;
typedef struct { int64_t d, f; char rw, mg; } Scu;
static Scu *U; static size_t nu;
static int64_t *mt; static char *mp; static size_t nm;     /* cycles de la mémoire de la trace */
static unsigned long mem_ok, mem_ko; static int detail = 10, montres;

static size_t cherche(int64_t h) {   /* indice du cycle de la trace qui commence à h, ou nm */
  size_t lo = 0, hi = nm;
  while (lo < hi) { size_t m = (lo + hi) / 2; if (mt[m] < h) lo = m + 1; else hi = m; }
  return lo < nm && mt[lo] == h ? lo : nm;
}
static void occupation(int64_t h, ScspBusMasque *pcm, ScspBusMasque *dsp) {
  memset(pcm, 0, sizeof *pcm); memset(dsp, 0, sizeof *dsp);
  for (unsigned i = 0; i < 128; i++) {
    const size_t k = cherche(h + 4 * (int64_t)i);
    if (k == nm) continue;
    if (mp[k] == 'P') pcm->m[i >> 5] |= 1u << (i & 31);
    if (mp[k] == 'D') dsp->m[i >> 5] |= 1u << (i & 31);
  }
}
static unsigned long uok, uko;
static void trace_scu(int64_t d, int64_t fin) {
  for (size_t k = 0; k < nu; k++) if (U[k].d == d) {
    if (fin == U[k].f) uok++;
    else { uko++; if (montres++ < detail) printf("  SCU %c %c demandee a %lld : arbitre fin %lld, MiSTer %lld\n", U[k].rw, U[k].mg, (long long)d, (long long)fin, (long long)U[k].f); }
    return;
  }
}
static ScspBus *bus_dbg; static int64_t dbg0 = -1, dbg1 = -1;
static void trace(int64_t h, char p) {
  const size_t k = cherche(h);
  if (h >= dbg0 && h <= dbg1) {
    printf("    [%lld] %c (MiSTer %c) file", (long long)h, p, k < nm ? mp[k] : '?');
    for (int i = 0; i < bus_dbg->nscu; i++) printf(" %lld%c%c", (long long)bus_dbg->scu[i].h, bus_dbg->scu[i].ecr ? 'w' : 'r', bus_dbg->scu[i].reg ? 'g' : 'm');
    printf(" latch %d lect %lld ecr %lld dma %d wr %d len %u regdma %d\n", bus_dbg->scu_latch, (long long)bus_dbg->lect_h, (long long)bus_dbg->ecr_h, bus_dbg->dma_exec, bus_dbg->dma_wr, bus_dbg->dma_len, bus_dbg->reg_dma);
  }
  if (k == nm) return;
  if (mp[k] == p) mem_ok++;
  else { mem_ko++; if (montres++ < detail) printf("  cycle de la memoire %lld : arbitre %c, MiSTer %c\n", (long long)h, p, mp[k]); }
}

int main(int argc, char **argv) {
  if (argc < 2) { fprintf(stderr, "usage : rejeu <trace.txt> [--detail N]\n"); return 2; }
  for (int i = 2; i < argc; i++) if (!strcmp(argv[i], "--detail")) detail = atoi(argv[++i]);
  FILE *f = fopen(argv[1], "r");
  if (!f) { perror(argv[1]); return 2; }
  char buf[256]; size_t cap = 1 << 16, capm = 1 << 16, capu = 1 << 12; int64_t grille = -1, reset = 0;
  L = malloc(cap * sizeof *L); mt = malloc(capm * sizeof *mt); mp = malloc(capm); U = malloc(capu * sizeof *U);
  while (fgets(buf, sizeof buf, f)) {
    if (buf[0] == 'S' && grille < 0) grille = atoll(buf + 2);
    else if (buf[0] == 'R') reset = atoll(buf + 2);
    else if (buf[0] == 'M') {
      long long h; char p;
      if (sscanf(buf, "M %lld %c", &h, &p) != 2) continue;
      if (nm == capm) { capm *= 2; mt = realloc(mt, capm * sizeof *mt); mp = realloc(mp, capm); }
      mt[nm] = h; mp[nm] = p; nm++;
    } else if (buf[0] == 'U') {
      long long d, fi; char rw, mg;
      if (sscanf(buf, "U %lld %lld %c %c", &d, &fi, &rw, &mg) != 4) continue;
      if (nu == capu) { capu *= 2; U = realloc(U, capu * sizeof *U); }
      U[nu].d = d; U[nu].f = fi; U[nu].rw = rw; U[nu].mg = mg; nu++;
    } else if (buf[0] == 'B') {
      long long a, d, e; unsigned adr, v = 0; char rw; int fc, u, l;
      if (sscanf(buf, "B %lld %lld %lld %x %c %d %d %d %x", &a, &d, &e, &adr, &rw, &fc, &u, &l, &v) < 8) continue;
      if (nl == cap) { cap *= 2; L = realloc(L, cap * sizeof *L); }
      L[nl].a = a; L[nl].d = d; L[nl].e = e; L[nl].adr = adr; L[nl].rw = rw; L[nl].v = v; nl++;
    }
  }
  fclose(f);
  (void)reset;
  /* deux passes : avec la trace des cycles de la mémoire (pas à pas), puis sans (avec les sauts
     de l'arbitre, comme dans Kronos) ; DTACK et fins de la SCU comparés aux deux */
  unsigned long ok = 0, ko = 0, ignore = 0, ok2 = 0, ko2 = 0;
  for (int passe = 0; passe < 2; passe++) {
  unsigned long *pok = passe ? &ok2 : &ok, *pko = passe ? &ko2 : &ko;
  unsigned long uok0 = uok, uko0 = uko;
  ScspBus b;
  ScspBusInit(&b, grille, occupation, 0);
  b.trace = passe ? NULL : trace; b.trace_scu = trace_scu; bus_dbg = &b;
  if (getenv("REJEU_DEBUG")) sscanf(getenv("REJEU_DEBUG"), "%lld %lld", (long long *)&dbg0, (long long *)&dbg1);
  size_t iu = 0;
  for (size_t k = 0; k <= nl; k++) {
    while (iu < nu && (k == nl || U[iu].d <= L[k].a + 1024)) {
      if (U[iu].d >= grille) (void)ScspBusScu(&b, U[iu].d, U[iu].rw == 'w', U[iu].mg == 'g');
      iu++;
    }
    if (k == nl) { ScspBusAvance(&b, L[nl - 1].d + 4096); break; }
    const Ligne *x = &L[k];
    if (x->a < grille || x->d < 0 || x->adr >= 0x200000) { if (!passe) ignore++; continue; }
    const int reg = x->adr >= 0x100000;
    int64_t dt;
    if (x->rw == 'r') dt = ScspBus68kLecture(&b, x->a, reg);
    else {
      dt = ScspBus68kEcriture(&b, x->a, reg);
      if (x->adr == 0x100416 && (x->v & 0x1000)) ScspBusDmaEcriture(&b, (x->v >> 1) & 0x7FF, (x->v >> 13) & 1);
    }
    if (dt == x->d) (*pok)++;
    else {
      (*pko)++;
      if (montres++ < detail)
        printf("  %sacces %06X %c (AS %lld) : arbitre DTACK %lld, MiSTer %lld\n", passe ? "(sauts) " : "", x->adr, x->rw, (long long)x->a, (long long)dt, (long long)x->d);
    }
  }
  if (passe && (uok - uok0 != uok0 || uko - uko0 != uko0)) { /* fins de la SCU : même compte aux deux passes */ }
  }
  printf("%s : acces du 68000 %lu identiques, %lu differents (%lu hors comparaison), avec sauts %lu identiques, %lu differents ; SCU %lu identiques, %lu differents (deux passes) ; cycles de la memoire %lu identiques, %lu differents\n",
         argv[1], ok, ko, ignore, ok2, ko2, uok, uko, mem_ok, mem_ko);
  return ko || ko2 || uko || mem_ko;
}
