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
static uint16_t fb2[0x20000];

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

/* Mode « gpu » : marcheur seul, puis chaque ligne tracée à part (perime estimé par le
   marcheur) et les écritures appliquées mot par mot dans l'ordre des clés (ligne, rang), comme
   les passes du GPU. */
typedef struct { V1xCmd c; V1xLigne l; } LigneEnr;
typedef struct { LigneEnr* v; long n, cap; } Lignes;
static void note_ligne(void* ctx, const V1xCmd* c, const V1xLigne* l) {
  Lignes* L = (Lignes*)ctx;
  if (L->n == L->cap) { L->cap = L->cap ? L->cap * 2 : 1024; L->v = (LigneEnr*)realloc(L->v, (size_t)L->cap * sizeof(*L->v)); }
  L->v[L->n].c = *c; L->v[L->n].l = *l; L->n++;
}
typedef struct { uint32_t adr, ligne, rang; V1xFragment f; } Frag;
typedef struct { Frag* v; long n, cap; uint32_t ligne; } Frags;
static void note_point(void* ctx, const V1xFragment* f) {
  Frags* F = (Frags*)ctx;
  if (F->n == F->cap) { F->cap = F->cap ? F->cap * 2 : 4096; F->v = (Frag*)realloc(F->v, (size_t)F->cap * sizeof(*F->v)); }
  F->v[F->n].adr = f->adr; F->v[F->n].ligne = F->ligne; F->v[F->n].rang = f->rang; F->v[F->n].f = *f; F->n++;
}
static int cmp_frag(const void* a, const void* b) {
  const Frag* x = (const Frag*)a; const Frag* y = (const Frag*)b;
  if (x->adr != y->adr) return x->adr < y->adr ? -1 : 1;
  if (x->ligne != y->ligne) return x->ligne < y->ligne ? -1 : 1;
  return x->rang < y->rang ? -1 : x->rang > y->rang;
}
static long mode_gpu(void) {
  V1xEtat s2; V1xMemoire m2; Lignes L = {0, 0, 0}; Frags F = {0, 0, 0, 0};
  long i, ecarts = 0;
  for (i = 0; i < 0x20000; i++) fb2[i] = (uint16_t)((e[0x42000 + i * 2] << 8) | e[0x42001 + i * 2]);
  v1x_etat_init(&s2);
  s2.tvmr = (uint16_t)((e[4] << 8) | e[5]);
  s2.fbcr = (uint16_t)((e[6] << 8) | e[7]);
  memset(&m2, 0, sizeof(m2));
  m2.vram = vram; m2.fb = fb2; m2.ligne = note_ligne; m2.ctx_ligne = &L; m2.max_pas = 50000000;
  v1x_liste(&s2, &m2, 100000);
  for (i = 0; i < L.n; i++) {
    uint16_t per[2];
    per[0] = (uint16_t)L.v[i].l.perime[0]; per[1] = (uint16_t)L.v[i].l.perime[1];
    F.ligne = (uint32_t)i;
    v1x_tracer_ligne(&L.v[i].c, &L.v[i].l, &m2, per, note_point, &F, NULL);
  }
  qsort(F.v, (size_t)F.n, sizeof(Frag), cmp_frag);
  for (i = 0; i < F.n; i++) fb2[F.v[i].adr] = v1x_appliquer(&L.v[F.v[i].ligne].c, &F.v[i].f, fb2[F.v[i].adr], NULL);
  for (i = 0; i < 0x20000; i++) ecarts += fb2[i] != fb[i];
  free(L.v); free(F.v);
  return ecarts;
}

/* Mode temps : durée de chaque commande chez MiSTer (écart entre deux débuts de lecture de
   table, lignes « C » du journal) et grandeurs relevées par le marcheur pour la même commande,
   une ligne « K » par commande, pour tests/vdp1/temps.py. */
static void temps(const char* journal) {
  FILE* f = fopen(journal, "r");
  char l[128];
  long cyc[4096];
  uint32_t ad[4096];
  int nc = 0, i, k;
  V1xEtat s3; V1xMemoire m3;
  uint32_t adr = 0, ret = 0; int sub = 0;
  if (!f) return;
  while (fgets(l, sizeof(l), f) && nc < 4096) {
    long c; unsigned a;
    if (sscanf(l, "C %ld %x", &c, &a) == 2) { cyc[nc] = c; ad[nc] = a; nc++; }
  }
  fclose(f);
  v1x_etat_init(&s3);
  s3.tvmr = (uint16_t)((e[4] << 8) | e[5]);
  s3.fbcr = (uint16_t)((e[6] << 8) | e[7]);
  memset(&m3, 0, sizeof(m3));
  m3.vram = vram; m3.fb = fb2; m3.max_pas = 50000000;
  for (i = 0; i < nc - 1; i++) {
    uint16_t ctrl = (uint16_t)((vram[adr * 2] << 8) | vram[adr * 2 + 1]);
    uint32_t next = (adr + 0x10) & 0x3FFFF;
    double avant[16];
    long est = 0;
    if (ad[i] != adr) break;   /* liste hors de 0..FFFH : on s'arrête */
    memcpy(avant, s3.stat, sizeof(avant));
    if (!((ctrl >> 14) & 1) && !(ctrl >> 15)) est = v1x_commande(&s3, &m3, adr << 1);
    printf("K %d %ld %ld", ctrl & 0xF, cyc[i + 1] - cyc[i], est);
    for (k = 0; k < 16; k++) printf(" %.0f", s3.stat[k] - avant[k]);
    printf("\n");
    switch ((ctrl >> 12) & 3) {
      case 0: adr = next; break;
      case 1: adr = (((uint32_t)vram[adr * 2 + 2] << 8 | vram[adr * 2 + 3]) & 0xFFFC) << 2; break;
      case 2: if (!sub) ret = next; sub = 1; adr = (((uint32_t)vram[adr * 2 + 2] << 8 | vram[adr * 2 + 3]) & 0xFFFC) << 2; break;
      case 3: adr = sub ? ret : next; sub = 0; break;
    }
    if (ctrl >> 15) break;
  }
}

static unsigned long long fnv_init(void) { return 0xcbf29ce484222325ull; }
static unsigned long long fnv(unsigned long long h, uint32_t a, uint16_t d, uint8_t we) {
  uint8_t o[6] = {(uint8_t)a, (uint8_t)(a >> 8), (uint8_t)(a >> 16), (uint8_t)d, (uint8_t)(d >> 8), we};
  int i;
  for (i = 0; i < 6; i++) { h ^= o[i]; h *= 0x100000001b3ull; }
  return h;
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
  memset(&m, 0, sizeof(m));
  m.vram = vram; m.fb = fb; m.rappel = note; m.ctx = &j; m.max_pas = 50000000;
  rc = v1x_liste(&s, &m, 100000);
  if (!(f = fopen(argv[2], "r"))) { perror(argv[2]); return 2; }
  /* résumé (« N nombre empreinte » puis les lignes « C ») ou journal complet de vdp1ref */
  if (fgets(ligne, sizeof(ligne), f) && ligne[0] == 'N') {
    unsigned long long hm = 0, hc = fnv_init();
    long nm = 0;
    fclose(f);
    sscanf(ligne, "N %ld %llx", &nm, &hm);
    for (i = 0; i < j.n; i++) hc = fnv(hc, j.v[i].adr, j.v[i].val, j.v[i].we);
    if (nm == j.n && hm == hc) {
      if (argc > 3 && !strcmp(argv[3], "gpu")) {
        long g = mode_gpu();
        if (g) { printf("ECART-GPU %ld mots\n", g); return 1; }
      }
      printf("OK %ld", nm);
      if (getenv("V1X_TEMPS")) temps(argv[2]);
      printf("\n");
      return 0;
    }
    printf("ECART (empreinte : %ld écritures chez MiSTer, %ld au port C ; refaire le journal complet pour le détail)\n", nm, j.n);
    return 1;
  }
  rewind(f);
  while (fgets(ligne, sizeof(ligne), f)) {
    long cyc; int k; unsigned a, d, we;
    if (sscanf(ligne, "%ld %d %x %x %x", &cyc, &k, &a, &d, &we) != 5) continue;
    if (n == cap) { cap = cap ? cap * 2 : 4096; r = realloc(r, (size_t)cap * sizeof(*r)); }
    r[n].cyc = cyc; r[n].a = a; r[n].d = (uint16_t)d; r[n].we = (uint8_t)we; n++;
  }
  fclose(f);
  if (getenv("V1X_RESUME")) {
    /* résumé du journal de MiSTer, pour ne pas garder les journaux (des dizaines de Mo) */
    FILE* o = fopen(getenv("V1X_RESUME"), "w");
    unsigned long long h = fnv_init();
    if (o) {
      for (i = 0; i < n; i++) h = fnv(h, r[i].a, r[i].d, r[i].we);
      fprintf(o, "N %ld %016llx\n", n, h);
      if ((f = fopen(argv[2], "r"))) {
        while (fgets(ligne, sizeof(ligne), f)) if (ligne[0] == 'C') fputs(ligne, o);
        fclose(f);
      }
      fclose(o);
    }
  }
  for (i = 0; i < n && i < j.n; i++)
    if (r[i].a != j.v[i].adr || r[i].we != j.v[i].we || r[i].d != j.v[i].val) break;
  if (i == n && i == j.n) {
    if (argc > 3 && !strcmp(argv[3], "gpu")) {
      long g = mode_gpu();
      if (g) { printf("ECART-GPU %ld mots\n", g); return 1; }
    }
    printf("OK %ld", n);
    if (getenv("V1X_TEMPS")) temps(argv[2]);
    printf("\n");
    return 0;
  }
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
