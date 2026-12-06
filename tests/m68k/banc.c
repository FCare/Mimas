#define _GNU_SOURCE
/* Banc de test du 68000 de Kronos (Musashi) contre la suite SingleStepTests/680x0.

   Chaque test donne un état de départ (registres, SR, PC, mémoire) et une instruction.
   Musashi est compilé tel que Kronos le configure (m68kconf.h) et exécute l'instruction. On
   compare D0-D7, A0-A6, USP, SSP, SR, PC, la mémoire et la durée en cycles.

   La référence est le 68000 du cœur MiSTer (FX68K), simulé à part (mister/valide) : ses
   résultats, test par test, sont lus dans le dossier donné par --fx. Sans eux, la référence
   est l'état d'arrivée donné par la suite. Le 68000 de Mednafen, s'il est là, passe les
   mêmes tests, et l'on compte les tests où la suite elle-même diffère de la référence.

     banc <dossier des .bin> [--fx dossier] [--detail N] [--fichier NOM] [--resume fichier.tsv]

   Dernière ligne : l'empreinte de tous les résultats de Musashi. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <dirent.h>
#include <dlfcn.h>
#include "m68k.h"
#include "m68kcpu.h"

uint8_t *ram;                   /* 16 Mo, plage d'adresses du 68000 */

/* --apprendre-ae : table des erreurs d'adresse (m68k_aerr.inc) d'après les résultats de FX68K.
   Clé : gestionnaire de Musashi et rang de l'accès fautif ; valeurs constatées : PC empilé
   (moins l'adresse de l'instruction), durée, et les hypothèses d'effets faits avant la faute
   (drapeaux de MOVE) qui restent compatibles avec tous les tests. */
extern void (*m68ki_aerr_last_handler)(void);
extern uint m68ki_aerr_last_acc;
extern uint m68ki_aerr_data;
extern uint m68ki_aerr_snap[18], m68ki_aerr_addr0, m68ki_aerr_rw0, *m68ki_pd_reg, m68ki_pd_old;
typedef struct { void (*h)(void); unsigned acc; int pc[4]; int npc; unsigned cyc[4]; int ncyc; unsigned long long hyp; unsigned long n;
                 unsigned long n_lit, n_pd, n_db, n_push, n_pcadr, n_half, n_keep; int adr[4]; int nadr; unsigned long long hyp_suite; unsigned long n_suite; } Appris;
static int appris_suite;   /* le test en cours est jugé d'après la suite (FX68K n'a pas vu la faute) */
extern uint *m68ki_pi_reg, m68ki_pi_old;
static Appris appris[8192]; static int nappris, apprendre;
static void apprendre_ae(const uint32_t *dep, const uint32_t *att, const uint8_t *frame, uint32_t duree, uint32_t sr_empile) {
  int k, j; Appris *a = NULL;
  const int pc = (int)((uint32_t)frame[10] << 24 | (uint32_t)frame[11] << 16 | (uint32_t)frame[12] << 8 | frame[13]) - (int)dep[18];
  const unsigned ir = (unsigned)frame[6] << 8 | frame[7];
  for (k = 0; k < nappris; k++) if (appris[k].h == m68ki_aerr_last_handler && appris[k].acc == m68ki_aerr_last_acc) { a = &appris[k]; break; }
  if (!a) { if (nappris >= 8192) return; a = &appris[nappris++]; memset(a, 0, sizeof *a); a->h = m68ki_aerr_last_handler; a->acc = m68ki_aerr_last_acc; a->hyp = ~0ull; a->hyp_suite = ~0ull; }
  a->n++;
  if (appris_suite) a->n_suite++;
  {
    /* effets constatés (règle gardée si elle vaut pour tous les tests de la clé) */
    const uint32_t adr_att = (uint32_t)frame[2] << 24 | (uint32_t)frame[3] << 16 | (uint32_t)frame[4] << 8 | frame[5];
    const int d = (int)(adr_att - m68ki_aerr_addr0);
    const int sup = (dep[17] >> 13) & 1;
    if ((frame[1] & 0x10) && !(m68ki_aerr_rw0 & 0x10)) a->n_lit++;
    for (j = 0; j < a->nadr; j++) if (a->adr[j] == d) break;
    if (j == a->nadr && a->nadr < 4) a->adr[a->nadr++] = d;
    {
      const uint32_t pc_att = (uint32_t)frame[10] << 24 | (uint32_t)frame[11] << 16 | (uint32_t)frame[12] << 8 | frame[13];
      if (pc_att == adr_att) a->n_pcadr++;
    }
    if (m68ki_pi_reg != NULL && m68ki_pi_old == m68ki_aerr_addr0) {
      const int r = (int)(m68ki_pi_reg - m68ki_cpu.dar);
      const uint32_t v = r < 15 ? att[r] : (sup ? att[16] + 14 : att[15]);
      if (v == m68ki_aerr_snap[r] && v != m68ki_pi_old) a->n_keep++;
    }
    if (m68ki_pd_reg != NULL) {
      const int r = (int)(m68ki_pd_reg - m68ki_cpu.dar);
      const uint32_t v = r < 15 ? att[r] : (sup ? att[16] + 14 : att[15]);
      if (v == m68ki_pd_old && m68ki_aerr_snap[r] != m68ki_pd_old) a->n_pd++;
      if (v == m68ki_pd_old - 2 && m68ki_aerr_snap[r] == m68ki_pd_old - 4) a->n_half++;
    } else if (m68ki_aerr_snap[15] == (sup ? dep[16] : dep[15]) - 4 && (sup ? att[16] + 14 == dep[16] : att[15] == dep[15])) a->n_push++;
    for (j = 0; j < 8; j++)
      if (att[j] == dep[j] && m68ki_aerr_snap[j] != dep[j] && m68ki_aerr_snap[j] == ((dep[j] & 0xFFFF0000u) | ((dep[j] - 1) & 0xFFFF))) { a->n_db++; break; }
  }
  for (j = 0; j < a->npc; j++) if (a->pc[j] == pc) break;
  if (j == a->npc && a->npc < 4) a->pc[a->npc++] = pc;
  for (j = 0; j < a->ncyc; j++) if (a->cyc[j] == duree) break;
  if (j == a->ncyc && a->ncyc < 4) a->cyc[a->ncyc++] = duree;
  /* hypothèses sur les drapeaux de MOVE : h = nsrc | zsrc << 2 | vc << 4 (voir m68kcpu.c) ; on
     garde celles qui donnent le SR empilé */
  {
    const unsigned sz = ((ir >> 12) & 3) == 1 ? 8 : (((ir >> 12) & 3) == 3 ? 16 : 32);
    const uint32_t dv = m68ki_aerr_data, full = sz == 32 ? dv : (dv & ((1u << sz) - 1));
    unsigned h, zchain;
    for (zchain = 0; zchain < 2; zchain++)
    for (h = 0; h < 32; h++) {
      unsigned sr = m68ki_aerr_snap[17] & 0xFFFF;   /* SR de Musashi à la faute */
      const unsigned ns = h & 3, zs = (h >> 2) & 3;
      if (ns) { sr &= ~8u; if (((ns == 1 ? full >> (sz - 1) : (ns == 2 ? dv >> 31 : dv >> 15)) & 1)) sr |= 8; }
      if (zs) { const uint32_t z = zs == 1 ? full : (zs == 2 ? (dv >> 16) & 0xFFFF : dv & 0xFFFF);
        if (zchain) { if (z) sr &= ~4u; } else { sr &= ~4u; if (!z) sr |= 4; } }
      if (h & 16) sr &= ~3u;
      /* La suite et FX68K ne s'accordent pas toujours sur ces drapeaux : FX68K l'emporte quand
         la clé a des tests qu'il a jugés. */
      if ((sr & 0x1F) != (sr_empile & 0x1F)) { if (appris_suite) a->hyp_suite &= ~(1ull << (h + 32 * zchain)); else a->hyp &= ~(1ull << (h + 32 * zchain)); }
    }
  }
}
static int cmp_appris(const void *x, const void *y) {
  const Appris *a = x, *b = y; Dl_info ia, ib; int c;
  dladdr((void *)a->h, &ia); dladdr((void *)b->h, &ib);
  c = strcmp(ia.dli_sname ? ia.dli_sname : "", ib.dli_sname ? ib.dli_sname : "");
  return c ? c : (int)a->acc - (int)b->acc;
}
static void ecrire_appris(const char *chemin) {
  FILE *f = fopen(chemin, "w"); int k, douteux = 0;
  if (!f) return;
  qsort(appris, (size_t)nappris, sizeof appris[0], cmp_appris);
  fprintf(f, "/* Produit par tests/m68k/banc --apprendre-ae d'apres FX68K (le 68000 du coeur MiSTer) simule :\n"
             "   erreurs d'adresse, par gestionnaire de Musashi et rang de l'acces fautif (0 : lecture du\n"
             "   programme) : PC empile moins l'adresse de l'instruction, duree, effets faits avant la faute. */\n");
  for (k = 0; k < nappris; k++) {
    const Appris *a = &appris[k]; Dl_info i; unsigned fl = 0, h;
    dladdr((void *)a->h, &i);
    /* l'hypothèse la plus simple qui reste : aucune, puis VC, NZ, NZ+VC, NZ_HI... */
    if (a->n_suite == a->n) ((Appris *)a)->hyp = a->hyp_suite;   /* aucun test jugé par FX68K */
    /* la plus simple qui reste (le moins de bits) */
    { int best = 99; for (h = 0; h < 64; h++) if (a->hyp >> h & 1) { int nb = __builtin_popcount(h); if (nb < best) { best = nb; fl = (h & 31) | ((h & 32) ? 0x1000 : 0); } } }
    if (a->n_lit == a->n) fl |= 0x020;
    if (a->n_pd == a->n) fl |= 0x040;
    if (a->n_db == a->n) fl |= 0x080;
    if (a->n_push == a->n) fl |= 0x100;
    if (a->n_pcadr == a->n && a->npc > 1) fl |= 0x200;
    if (a->n_half == a->n) fl |= 0x400;
    if (a->n_keep == a->n) fl |= 0x800;
    if ((a->npc != 1 && !(fl & 0x200)) || a->ncyc != 1 || !a->hyp || a->nadr != 1 || (a->n_lit && a->n_lit != a->n) || (a->n_pd && a->n_pd != a->n) || (a->n_db && a->n_db != a->n) || (a->n_push && a->n_push != a->n)) {
      douteux++;
      fprintf(f, "\t/* %s acces %u : %lu tests, PC %d valeur(s) (%d...), duree %d valeur(s) (%u...), hypotheses %016llX, adresse %d valeur(s), lecture %lu, predec %lu, dbcc %lu, pile %lu : APPROCHE */\n",
              i.dli_sname ? i.dli_sname : "?", a->acc, a->n, a->npc, a->pc[0], a->ncyc, a->cyc[0], a->hyp, a->nadr, a->n_lit, a->n_pd, a->n_db, a->n_push);
    }
    fprintf(f, "\t{ %s, %u, %d, %u, %u, %d },\n", i.dli_sname ? i.dli_sname : "?", a->acc, a->pc[0], a->cyc[0], fl, a->adr[0]);
  }
  fclose(f);
  fprintf(stderr, "%d entrees, %d sans valeur unique\n", nappris, douteux);
}
static uint32_t touche[4096]; static int ntouche;
void banc_note(uint32_t a) { if (ntouche < 4096) touche[ntouche++] = a; }
#ifdef AVEC_MEDNAFEN
int mednafen_un_pas(const uint32_t *dep, uint32_t *arr);
#endif

unsigned int m68k_read_memory_8(unsigned int a) { return ram[a & 0xFFFFFF]; }
unsigned int m68k_read_memory_16(unsigned int a) { return (unsigned)ram[a & 0xFFFFFF] << 8 | ram[(a + 1) & 0xFFFFFF]; }
unsigned int m68k_read_memory_32(unsigned int a) { return m68k_read_memory_16(a) << 16 | m68k_read_memory_16(a + 2); }
void m68k_write_memory_8(unsigned int a, unsigned int v) { a &= 0xFFFFFF; banc_note(a); ram[a] = (uint8_t)v; }
void m68k_write_memory_16(unsigned int a, unsigned int v) { m68k_write_memory_8(a, v >> 8); m68k_write_memory_8(a + 1, v); }
void m68k_write_memory_32(unsigned int a, unsigned int v) { m68k_write_memory_16(a, v >> 16); m68k_write_memory_16(a + 2, v); }
unsigned int m68k_read_disassembler_8(unsigned int a) { return m68k_read_memory_8(a); }
unsigned int m68k_read_disassembler_16(unsigned int a) { return m68k_read_memory_16(a); }
unsigned int m68k_read_disassembler_32(unsigned int a) { return m68k_read_memory_32(a); }

enum { R_D0, R_A0 = 8, R_USP = 15, R_SSP, R_SR, R_PC, NREG };
typedef struct { uint32_t adr; uint8_t val; } Octet;
typedef struct {
  char nom[64];
  uint32_t dep[NREG]; uint16_t pre[2]; int ndep; Octet mdep[64];
  uint32_t arr[NREG]; int narr; Octet marr[64];
  uint32_t duree; uint16_t lectures, ecritures;
} Test;

static const uint8_t *lire(const uint8_t *p, Test *t) {
  uint16_t n; int i;
  memcpy(t->nom, p, 64); p += 64;
  memcpy(t->dep, p, 4 * NREG); p += 4 * NREG;
  memcpy(t->pre, p, 4); p += 4;
  memcpy(&n, p, 2); p += 2; t->ndep = n;
  for (i = 0; i < n; i++, p += 5) if (i < 64) { memcpy(&t->mdep[i].adr, p, 4); t->mdep[i].val = p[4]; }
  memcpy(t->arr, p, 4 * NREG); p += 4 * NREG;
  memcpy(&n, p, 2); p += 2; t->narr = n;
  for (i = 0; i < n; i++, p += 5) if (i < 64) { memcpy(&t->marr[i].adr, p, 4); t->marr[i].val = p[4]; }
  memcpy(&t->duree, p, 4); memcpy(&t->lectures, p + 4, 2); memcpy(&t->ecritures, p + 6, 2); p += 8;
  if (t->ndep > 64) t->ndep = 64;
  if (t->narr > 64) t->narr = 64;
  return p;
}

/* Sortes d'écart. */
enum { E_D, E_A, E_USP, E_SSP, E_PC, E_SR_CCR, E_SR_SYS, E_MEM, E_DUREE, NB_E };
static const char *const nom_e[NB_E] = { "Dn", "An", "USP", "SSP", "PC", "drapeaux XNZVC", "octet systeme de SR", "memoire", "duree" };

/* Le test attend-il une erreur d'adresse (groupe 0, pile de 14 octets) ? */
static int erreur_adresse(const Test *t) {
  uint32_t vec = 0; int trouve = 0, i;
  if (t->dep[R_SSP] - t->arr[R_SSP] == 14) return 1;
  for (i = 0; i < t->ndep; i++) if (t->mdep[i].adr >= 12 && t->mdep[i].adr < 16) { vec |= (uint32_t)t->mdep[i].val << ((15 - t->mdep[i].adr) * 8); trouve++; }
  return trouve == 4 && t->arr[R_PC] == vec;
}

static uint64_t mel(uint64_t h, uint64_t v) { h ^= v + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2); h *= 0xBF58476D1CE4E5B9ull; return h ^ (h >> 29); }

typedef struct { uint32_t r[NREG]; int cycles; unsigned masque; uint64_t hmem; uint32_t mem_adr; uint8_t mem_val, mem_att; } Res;

static int musashi_un_pas(const uint32_t *dep, uint32_t *arr) {
  int j, cycles;
  m68ki_cpu.stopped = 0;          /* un test précédent a pu arrêter le 68000 (double faute) */
  m68ki_cpu.run_mode = 0;
  m68k_set_reg(M68K_REG_SR, dep[R_SR]);
  for (j = 0; j < 8; j++) m68k_set_reg((m68k_register_t)(M68K_REG_D0 + j), dep[j]);
  for (j = 0; j < 7; j++) m68k_set_reg((m68k_register_t)(M68K_REG_A0 + j), dep[8 + j]);
  m68k_set_reg(M68K_REG_USP, dep[R_USP]);
  m68k_set_reg(M68K_REG_ISP, dep[R_SSP]);
  m68k_set_reg(M68K_REG_PC, dep[R_PC]);
  cycles = m68k_execute(1);
  for (j = 0; j < 8; j++) arr[j] = m68k_get_reg(NULL, (m68k_register_t)(M68K_REG_D0 + j));
  for (j = 0; j < 7; j++) arr[8 + j] = m68k_get_reg(NULL, (m68k_register_t)(M68K_REG_A0 + j));
  arr[R_USP] = m68k_get_reg(NULL, M68K_REG_USP); arr[R_SSP] = m68k_get_reg(NULL, M68K_REG_ISP);
  arr[R_SR] = m68k_get_reg(NULL, M68K_REG_SR); arr[R_PC] = m68k_get_reg(NULL, M68K_REG_PC);
  return cycles;
}

/* Référence d'un test : registres d'arrivée, durée, octets de mémoire attendus. */
typedef struct { uint32_t r[NREG]; uint32_t duree; int n; Octet m[160]; int err_adr; } Ref;

static void ref_suite(const Test *t, Ref *x) {
  int j;
  memcpy(x->r, t->arr, sizeof x->r); x->duree = t->duree;
  x->n = t->narr;
  for (j = 0; j < t->narr; j++) x->m[j] = t->marr[j];
}

/* Valeur de départ d'un octet de mémoire du test. */
static uint8_t depart(const Test *t, uint32_t a) {
  int j;
  for (j = 0; j < 4; j++) if (((t->dep[R_PC] + (uint32_t)j) & 0xFFFFFF) == a) return (uint8_t)(t->pre[j >> 1] >> ((j & 1) ? 0 : 8));
  for (j = 0; j < t->ndep; j++) if ((t->mdep[j].adr & 0xFFFFFF) == a) return t->mdep[j].val;
  return 0;
}

/* Fait passer le test à une mise en œuvre, compare à la référence, remet la mémoire à zéro. */
static void passer(int (*un_pas)(const uint32_t *, uint32_t *), const Test *t, const Ref *x, Res *r) {
  int j, k; unsigned m = 0;
  ntouche = 0;
  for (j = 0; j < t->ndep; j++) { ram[t->mdep[j].adr & 0xFFFFFF] = t->mdep[j].val; banc_note(t->mdep[j].adr & 0xFFFFFF); }
  for (j = 0; j < 4; j++) { const uint32_t a = (t->dep[R_PC] + (uint32_t)j) & 0xFFFFFF; ram[a] = (uint8_t)(t->pre[j >> 1] >> ((j & 1) ? 0 : 8)); banc_note(a); }
  r->cycles = un_pas(t->dep, r->r);
  for (j = 0; j < 8; j++) if (r->r[j] != x->r[j]) m |= 1u << E_D;
  for (j = 8; j < 15; j++) if (r->r[j] != x->r[j]) m |= 1u << E_A;
  if (r->r[R_USP] != x->r[R_USP]) m |= 1u << E_USP;
  if (r->r[R_SSP] != x->r[R_SSP]) m |= 1u << E_SSP;
  if (r->r[R_PC] != x->r[R_PC]) m |= 1u << E_PC;
  if ((r->r[R_SR] ^ x->r[R_SR]) & 0x1F) m |= 1u << E_SR_CCR;
  if ((r->r[R_SR] ^ x->r[R_SR]) & 0xA700) m |= 1u << E_SR_SYS;
  /* Les octets attendus ; puis tout octet écrit qui n'est pas attendu doit avoir gardé sa valeur de départ. */
  for (j = 0; j < x->n; j++) if (ram[x->m[j].adr & 0xFFFFFF] != x->m[j].val) {
    if (!(m >> E_MEM & 1)) { r->mem_adr = x->m[j].adr; r->mem_val = ram[x->m[j].adr & 0xFFFFFF]; r->mem_att = x->m[j].val; }
    m |= 1u << E_MEM;
  }
  for (j = 0; j < ntouche && !(m >> E_MEM & 1); j++) {
    for (k = 0; k < x->n; k++) if ((x->m[k].adr & 0xFFFFFF) == touche[j]) break;
    if (k == x->n && ram[touche[j]] != depart(t, touche[j])) { r->mem_adr = touche[j]; r->mem_val = ram[touche[j]]; r->mem_att = depart(t, touche[j]); m |= 1u << E_MEM; }
  }
  if (!m && (uint32_t)r->cycles != x->duree) m |= 1u << E_DUREE;
  r->hmem = 0;
  for (j = 0; j < ntouche; j++) r->hmem += mel(touche[j], ram[touche[j]]);   /* somme : sans ordre ni doublon gênant */
  for (j = 0; j < ntouche; j++) ram[touche[j]] = 0;
  r->masque = m;
}

/* La suite elle-même, comparée à la référence. */
static int suite_differe(const Test *t, const Ref *x) {
  int j, k;
  for (j = 0; j < NREG; j++) if (j != R_SR && t->arr[j] != x->r[j]) return 1;
  if ((t->arr[R_SR] ^ x->r[R_SR]) & 0xA71F) return 1;
  if (t->duree != x->duree) return 1;
  for (j = 0; j < x->n; j++) {
    for (k = 0; k < t->narr; k++) if (((t->marr[k].adr ^ x->m[j].adr) & 0xFFFFFF) == 0) break;
    if (k == t->narr ? x->m[j].val != depart(t, x->m[j].adr & 0xFFFFFF) : t->marr[k].val != x->m[j].val) return 1;
  }
  return 0;
}

/* Résultats de FX68K pour un fichier de tests (écrits par mister/valide). */
static const uint8_t *lire_fx(const uint8_t *p, Ref *x, int *valide) {
  uint16_t n; int j;
  *valide = *p++;
  memcpy(x->r, p, 4 * NREG); p += 4 * NREG;
  memcpy(&x->duree, p, 4); p += 4;
  memcpy(&n, p, 2); p += 2;
  x->n = 0;
  for (j = 0; j < n; j++, p += 5) if (x->n < 160) { memcpy(&x->m[x->n].adr, p, 4); x->m[x->n].val = p[4]; x->n++; }
  return p;
}

typedef struct { char forme[64]; int mus, att; unsigned long n; } Forme;
static Forme formes[2048]; static int nformes, durees, vider_ae; static const char *apprendre_sortie; static unsigned long ae_suite;
typedef struct { const char *fichier; unsigned masque; int mednafen, adr; unsigned long nombre; char exemple[420]; } Sorte;
static Sorte sortes[4096]; static int nsortes;

/* Range un écart par fichier, sorte de champs faux, avis de Mednafen et genre de test
   (adr : test d'erreur d'adresse), avec le premier exemple rencontré. */
static void noter_ecart(const char *fichier, const Test *t, const Ref *x, const Res *a, int med, int adr) {
  int s, j;
  for (s = 0; s < nsortes; s++) if (sortes[s].fichier == fichier && sortes[s].masque == a->masque && sortes[s].mednafen == med && sortes[s].adr == adr) break;
  if (s == nsortes && nsortes < 4096) {
    size_t q; char *e = sortes[s].exemple; const size_t z = sizeof sortes[s].exemple;
    sortes[s].fichier = fichier; sortes[s].masque = a->masque; sortes[s].mednafen = med; sortes[s].adr = adr; nsortes++;
    q = (size_t)snprintf(e, z, "%s : SR %04X->%04X (attendu %04X) PC %06X (attendu %06X) cycles %d (attendu %u)",
                         t->nom, t->dep[R_SR], a->r[R_SR], x->r[R_SR], a->r[R_PC], x->r[R_PC], a->cycles, x->duree);
    for (j = 0; j < 15 && q + 40 < z; j++) if (a->r[j] != x->r[j]) q += (size_t)snprintf(e + q, z - q, " %c%d %08X/%08X (depart %08X)", j < 8 ? 'D' : 'A', j & 7, a->r[j], x->r[j], t->dep[j]);
    if (a->r[R_SSP] != x->r[R_SSP] && q + 40 < z) q += (size_t)snprintf(e + q, z - q, " SSP %08X/%08X", a->r[R_SSP], x->r[R_SSP]);
    if ((a->masque >> E_MEM & 1) && q + 40 < z) q += (size_t)snprintf(e + q, z - q, " [%06X] %02X/%02X", a->mem_adr, a->mem_val, a->mem_att);
  }
  if (s < nsortes) sortes[s].nombre++;
}

int main(int argc, char **argv) {
  const char *dossier = NULL, *seul = NULL, *resume = NULL, *dossier_fx = NULL;
  int detail = 400, i, nf;
  struct dirent **liste;
  unsigned long tot[8] = { 0 }, ntests = 0, ae[3] = { 0 };
  uint64_t empreinte = 0;
  static char noms[256][64];
  for (i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--detail")) detail = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--fichier")) seul = argv[++i];
    else if (!strcmp(argv[i], "--resume")) resume = argv[++i];
    else if (!strcmp(argv[i], "--fx")) dossier_fx = argv[++i];
    else if (!strcmp(argv[i], "--durees")) durees = 1;
    else if (!strcmp(argv[i], "--vider-ae")) vider_ae = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--apprendre-ae")) apprendre = 1, apprendre_sortie = argv[++i];
    else dossier = argv[i];
  }
  if (!dossier) { fprintf(stderr, "usage : banc <dossier des .bin>\n"); return 2; }
  ram = calloc(1, 0x1000000);
  m68k_init();
  m68k_set_cpu_type(M68K_CPU_TYPE_68000);
  nf = scandir(dossier, &liste, NULL, alphasort);
  printf("Banc du 68000 : Musashi (configuration de Kronos) sur les tests SingleStepTests/680x0\n");
  printf("Reference : %s\n\n", dossier_fx ? "le 68000 du coeur MiSTer (FX68K) simule" : "l'etat d'arrivee donne par la suite");
  printf("%-12s %7s | %27s | %27s | %8s %9s\n", "", "", "Musashi", "Mednafen", "suite", "");
  printf("%-12s %7s | %8s %8s %8s  | %8s %8s %8s  | %8s %9s\n", "instruction", "tests", "conforme", "duree", "ecart", "conforme", "duree", "ecart", "differe", "err. adr.");
  for (i = 0; i < nf; i++) {
    char chemin[1024]; FILE *f; long taille; uint8_t *buf; const uint8_t *p; uint32_t n, k;
    unsigned long c[8] = { 0 };   /* 0 ok mus, 1 durée mus, 2 écart mus, 3 ok med, 4 durée med, 5 écart med, 6 err adr, 7 suite */
    uint8_t *bfx = NULL; const uint8_t *pfx = NULL;
    const char *nomf = liste[i]->d_name;
    size_t l = strlen(nomf);
    static Test t;
    if (l < 5 || strcmp(nomf + l - 4, ".bin")) continue;
    snprintf(noms[i & 255], 64, "%.*s", (int)(l - 4), nomf);
    if (seul && strcmp(seul, noms[i & 255])) continue;
    snprintf(chemin, sizeof chemin, "%s/%s", dossier, nomf);
    f = fopen(chemin, "rb"); if (!f) continue;
    fseek(f, 0, SEEK_END); taille = ftell(f); fseek(f, 0, SEEK_SET);
    buf = malloc((size_t)taille); if (fread(buf, 1, (size_t)taille, f) != (size_t)taille) { fclose(f); continue; } fclose(f);
    memcpy(&n, buf, 4); p = buf + 4;
    if (dossier_fx) {
      long tfx; FILE *g;
      snprintf(chemin, sizeof chemin, "%s/%s.fx", dossier_fx, noms[i & 255]);
      g = fopen(chemin, "rb");
      if (!g) { fprintf(stderr, "resultats de FX68K absents : %s\n", chemin); return 2; }
      fseek(g, 0, SEEK_END); tfx = ftell(g); fseek(g, 0, SEEK_SET);
      bfx = malloc((size_t)tfx); if (fread(bfx, 1, (size_t)tfx, g) != (size_t)tfx) return 2; fclose(g);
      pfx = bfx;
    }
    for (k = 0; k < n; k++) {
      Res a, b; int j, med = -1; static Ref x;
      p = lire(p, &t);
      if (pfx) {
        int valide;
        pfx = lire_fx(pfx, &x, &valide);
        /* Erreur d'adresse d'après FX68K : la pile superviseur descend de 14 octets. Non passé par FX68K : non compté. */
        if (!valide) { c[6]++; continue; }
        if (t.dep[R_SSP] - x.r[R_SSP] == 14 || erreur_adresse(&t)) {
          c[6]++;
          /* La suite voit une erreur d'adresse sur la dernière écriture, FX68K non : le banc
             FX68K arrête l'instruction au décodage de la suivante, qui précède cette écriture
             (MOVE vers -(An), (An)+...) ; la faute vient après. La suite fait alors foi. */
          appris_suite = 0;
          if (x.r[R_PC] != t.arr[R_PC] && erreur_adresse(&t)) { ref_suite(&t, &x); ae_suite++; appris_suite = 1; }
          if (vider_ae > 0) {
            /* --vider-ae N : état de départ et trame attendue, pour comprendre la règle */
            uint32_t sp = x.r[R_SSP]; int q;
            vider_ae--;
            printf("AE %s | SR %04X PC %06X pre %04X %04X SSP %08X USP %08X | att: PC %06X SR %04X cyc %u", t.nom, t.dep[R_SR], t.dep[R_PC], t.pre[0], t.pre[1], t.dep[R_SSP], t.dep[R_USP], x.r[R_PC], x.r[R_SR], x.duree);
            for (j = 0; j < 15; j++) if (x.r[j] != t.dep[j]) printf(" %c%d %08X->%08X", j < 8 ? 'D' : 'A', j & 7, t.dep[j], x.r[j]);
            printf(" | trame");
            for (q = 0; q < 14; q++) { int k; uint8_t v = 0; for (k = 0; k < x.n; k++) if ((x.m[k].adr & 0xFFFFFF) == ((sp + (uint32_t)q) & 0xFFFFFF)) v = x.m[k].val; printf("%s%02X", (q == 2 || q == 6 || q == 8 || q == 10) ? " " : "", v); }
            printf("\n");
          }
#if M68K_EMULATE_ADDRESS_ERROR
          /* Musashi compilé avec les erreurs d'adresse : on les compare, à part. */
          m68ki_aerr_last_handler = NULL;
          passer(musashi_un_pas, &t, &x, &a);
          for (j = 0; j < NREG; j++) empreinte = mel(empreinte, a.r[j]);
          empreinte = mel(empreinte, mel((uint64_t)a.cycles, a.hmem));
          if (!a.masque) ae[0]++; else if (a.masque == 1u << E_DUREE) ae[1]++; else ae[2]++;
          if (apprendre && m68ki_aerr_last_handler) {
            uint8_t frame[14]; int q, kk;
            for (q = 0; q < 14; q++) { frame[q] = depart(&t, (x.r[R_SSP] + (uint32_t)q) & 0xFFFFFF); for (kk = 0; kk < x.n; kk++) if ((x.m[kk].adr & 0xFFFFFF) == ((x.r[R_SSP] + (uint32_t)q) & 0xFFFFFF)) frame[q] = x.m[kk].val; }
            apprendre_ae(t.dep, x.r, frame, x.duree, (uint32_t)frame[8] << 8 | frame[9]);
          }
          if (a.masque) noter_ecart(noms[i & 255], &t, &x, &a, -1, 1);
          if ((a.masque || getenv("BANC_AE_TOUS")) && getenv("BANC_AE_DEBUG") && strstr(t.nom, getenv("BANC_AE_DEBUG")))
            printf("DEBUG %s : donnee %08X SR faute %04X ; faute Musashi adr %06X rw %X acces %u ; depart A0-A7 %08X %08X %08X %08X %08X %08X %08X SSP %08X D0 %08X\n", t.nom, m68ki_aerr_data, m68ki_aerr_snap[17], m68ki_aerr_address, m68ki_aerr_write_mode, m68ki_aerr_last_acc,
                   t.dep[8], t.dep[9], t.dep[10], t.dep[11], t.dep[12], t.dep[13], t.dep[14], t.dep[R_SSP], t.dep[0]);
#endif
          continue;
        }
        if (suite_differe(&t, &x)) c[7]++;
      } else {
        if (erreur_adresse(&t)) { c[6]++; continue; }   /* Kronos compile Musashi sans erreur d'adresse */
        ref_suite(&t, &x);
      }
      passer(musashi_un_pas, &t, &x, &a);
      for (j = 0; j < NREG; j++) empreinte = mel(empreinte, a.r[j]);
      empreinte = mel(empreinte, mel((uint64_t)a.cycles, a.hmem));
      if (!a.masque) c[0]++; else if (a.masque == 1u << E_DUREE) c[1]++; else c[2]++;
#ifdef AVEC_MEDNAFEN
      passer(mednafen_un_pas, &t, &x, &b);
      if (!b.masque) c[3]++; else if (b.masque == 1u << E_DUREE) c[4]++; else c[5]++;
      /* Mednafen : 0 d'accord avec la suite ; 1 comme Musashi ; 2 autre chose. */
      med = !b.masque ? 0 : (!memcmp(a.r, b.r, sizeof a.r) && a.hmem == b.hmem && a.cycles == b.cycles) ? 1 : 2;
#else
      (void)b;
#endif
      if (durees && a.masque == 1u << E_DUREE) {
        /* Forme de l'instruction (registres remplacés par n), durée de Musashi, durée attendue. */
        char forme[64]; const char *o = strchr(t.nom, '['); int q = 0, s;
        if (o) for (o++; *o && *o != ']' && q < 62; o++, q++) forme[q] = (*o >= '0' && *o <= '9' && q > 0 && (o[-1] == 'D' || o[-1] == 'A')) ? 'n' : *o;
        forme[q] = 0;
        for (s = 0; s < nformes; s++) if (!strcmp(formes[s].forme, forme) && formes[s].mus == a.cycles && formes[s].att == (int)x.duree) break;
        if (s == nformes && nformes < 2048) { strcpy(formes[s].forme, forme); formes[s].mus = a.cycles; formes[s].att = (int)x.duree; formes[s].n = 0; nformes++; }
        if (s < nformes) formes[s].n++;
      }
      if (a.masque) noter_ecart(noms[i & 255], &t, &x, &a, med, 0);
    }
    free(buf); free(bfx);
    printf("%-12s %7u | %8lu %8lu %8lu  | %8lu %8lu %8lu  | %8lu %9lu\n", noms[i & 255], n, c[0], c[1], c[2], c[3], c[4], c[5], c[7], c[6]);
    ntests += n;
    for (k = 0; k < 8; k++) tot[k] += c[k];
  }
  printf("%-12s %7lu | %8lu %8lu %8lu  | %8lu %8lu %8lu  | %8lu %9lu\n\n", "TOTAL", ntests, tot[0], tot[1], tot[2], tot[3], tot[4], tot[5], tot[7], tot[6]);
  printf("ERREURS D'ADRESSE (Musashi) : %lu conformes, %lu de duree differente, %lu differents, sur %lu (dont %lu jugees d'apres la suite : faute apres le decodage de l'instruction suivante)\n\n", ae[0], ae[1], ae[2], ae[0] + ae[1] + ae[2], ae_suite);
  printf("conforme : resultat et duree justes. duree : resultat juste, duree differente. ecart : resultat different.\n"
         "suite differe : tests ou l'etat d'arrivee donne par la suite n'est pas celui de la reference.\n"
         "err. adr. : tests d'erreur d'adresse, non passes (Musashi est compile sans).\n\n");
  {
    FILE *f = resume ? fopen(resume, "w") : NULL;
    static const char *const avis[4] = { "", "Mednafen d'accord avec la reference", "Mednafen fait comme Musashi", "Mednafen differe des deux" };
    int s, e;
    printf("=== Sortes d'ecart de Musashi (valeurs : Musashi/attendu) ===\n");
    for (s = 0; s < nsortes; s++) {
      char champs[200]; size_t q = 0;
      champs[0] = 0;
      for (e = 0; e < NB_E; e++) if (sortes[s].masque >> e & 1) q += (size_t)snprintf(champs + q, sizeof champs - q, "%s%s", q ? ", " : "", nom_e[e]);
      if (s < detail) printf("%-12s %7lu  [%s]%s %s\n      %s\n", sortes[s].fichier, sortes[s].nombre, champs, sortes[s].adr ? " ERREUR D'ADRESSE" : "", avis[sortes[s].mednafen + 1], sortes[s].exemple);
      if (f) fprintf(f, "%s\t%s\t%s%s\t%lu\n", sortes[s].fichier, champs, sortes[s].adr ? "erreur d'adresse " : "", avis[sortes[s].mednafen + 1], sortes[s].nombre);
    }
    if (f) fclose(f);
  }
  if (durees) {
    int s;
    printf("\n=== Durees differentes, par forme d'instruction (Musashi, attendu, nombre de tests) ===\n");
    for (s = 0; s < nformes; s++) printf("%-34s %4d %4d %6lu\n", formes[s].forme, formes[s].mus, formes[s].att, formes[s].n);
  }
  if (apprendre) ecrire_appris(apprendre_sortie);
  printf("\n%016llX\n", (unsigned long long)empreinte);
  return 0;
}
