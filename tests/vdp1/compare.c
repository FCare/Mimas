// Banc du tracé exact du VDP1 : rejoue un état « KBV1 » avec le port C (vdp1_exact.c) et compare
// son journal d'écritures à celui du VDP1 de MiSTer simulé (vdp1ref, VDP1REF_JOURNAL).
//
//   compare <état.kbv1> <journal de vdp1ref>
//
// Sortie : « OK n » (n écritures identiques, dans le même ordre) ou « ECART i : … » ; code 0 si
// identique, 1 sinon.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "vdp1_exact.h"

enum { TAILLE = 0xC2000 };
static uint8_t e[TAILLE];
static uint8_t vram[0x80000];
static uint16_t fb[0x20000];

typedef struct { V1xEcriture* v; uint32_t* cmd; long* hf; long n, cap; V1xEtat* s; } Journal;
static void note(void* ctx, const V1xEcriture* w) {
  Journal* j = (Journal*)ctx;
  if (j->n == j->cap) {
    j->cap = j->cap ? j->cap * 2 : 4096;
    j->v = (V1xEcriture*)realloc(j->v, (size_t)j->cap * sizeof(*j->v));
    j->cmd = (uint32_t*)realloc(j->cmd, (size_t)j->cap * sizeof(uint32_t));
    j->hf = (long*)realloc(j->hf, (size_t)j->cap * sizeof(long));
  }
  j->hf[j->n] = j->s->hors_file;
  j->cmd[j->n] = j->s->adr_commande;
  j->v[j->n++] = *w;
}

int main(int argc, char** argv) {
  FILE* f;
  Journal j = {0, 0, 0, 0, 0, 0};
  V1xEtat s;
  V1xMemoire m;
  long i, n = 0, cap = 0;
  struct { long cyc; uint32_t a; uint16_t d; uint8_t we; }* r = NULL;
  char ligne[128];
  int rc;
  if (argc < 3 || !(f = fopen(argv[1], "rb")) || fread(e, 1, TAILLE, f) != TAILLE || memcmp(e, "KBV1", 4)) {
    fprintf(stderr, "usage : compare <état KBV1> <journal>\n");
    return 2;
  }
  fclose(f);
  memcpy(vram, e + 0x2000, 0x40000);
  for (i = 0; i < 0x20000; i++) fb[i] = (uint16_t)((e[0x42000 + i * 2] << 8) | e[0x42001 + i * 2]);
  v1x_etat_init(&s);
  s.tvmr = (uint16_t)((e[4] << 8) | e[5]);
  s.fbcr = (uint16_t)((e[6] << 8) | e[7]);
  j.s = &s;
  m.vram = vram; m.fb = fb; m.rappel = note; m.ctx = &j; m.max_pas = 50000000;
  rc = v1x_liste(&s, &m, 100000);
  if (!(f = fopen(argv[2], "r"))) { perror(argv[2]); return 2; }
  while (fgets(ligne, sizeof(ligne), f)) {
    long cyc; int k; unsigned a, d, we;
    if (sscanf(ligne, "%ld %d %x %x %x", &cyc, &k, &a, &d, &we) != 5) continue;
    if (n == cap) { cap = cap ? cap * 2 : 4096; r = realloc(r, (size_t)cap * sizeof(*r)); }
    r[n].cyc = cyc; r[n].a = a; r[n].d = (uint16_t)d; r[n].we = (uint8_t)we; n++;
  }
  fclose(f);
  for (i = 0; i < n && i < j.n; i++) {
    if (r[i].a != j.v[i].adr || r[i].we != j.v[i].we || r[i].d != j.v[i].val) break;
  }
  if (i == n && i == j.n) { printf("OK %ld\n", n); return 0; }
  printf("ECART %ld sur %ld (MiSTer) / %ld (port C), liste %d", i, n, j.n, rc);
  if (i < n) printf(" ; MiSTer : adr %05x (x %u y %u) val %04x we %x cycle %ld", r[i].a, r[i].a & 0x1FF, r[i].a >> 9, r[i].d, r[i].we, r[i].cyc);
  if (i < j.n) printf(" ; port C : adr %05x (x %u y %u) val %04x we %x", j.v[i].adr, j.v[i].adr & 0x1FF, j.v[i].adr >> 9, j.v[i].val, j.v[i].we);
  if (i < j.n) {
    uint32_t a = j.cmd[i];
    int k;
    printf(" ; commande %u en %05x :", a / 32, a);
    for (k = 0; k < 16; k++) printf(" %04x", (vram[a + k * 2] << 8) | vram[a + k * 2 + 1]);
  }
  printf(" ; TVMR %x FBCR %x", s.tvmr, s.fbcr);
  if (i < j.n && j.hf[i]) printf(" ; MOTIF PERIME (%ld lectures hors file avant)", j.hf[i]);
  printf("\n");
  return 1;
}
