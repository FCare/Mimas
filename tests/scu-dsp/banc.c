#define _POSIX_C_SOURCE 199309L
/* Banc de test du DSP de la SCU.

   Pour chaque essai : le modèle de référence (dspref.c, validé à part contre le DSP du cœur
   MiSTer), le DSP de Mednafen et celui de Kronos exécutent le même programme depuis le même
   état. On compare l'état à l'arrêt : registres, drapeaux, PC, RAM de données et de
   programme, mots échangés avec les bus, nombre d'instructions.

     banc [--cat N] [--debut N] [--nombre N] [--pas N] [--detail N] [--resume fichier] [--sans-mednafen]

   Dernière ligne : l'empreinte de tous les résultats de Kronos. */
#include <stdio.h>
#include <stdlib.h>
#define _POSIX_C_SOURCE 199309L
#include <string.h>
#include <time.h>
#include "tirage.h"
#include "instr.h"

static void depuis_modele(const Resultat *m, ResI *r) {
  const DspRegs *x = &m->fin.r;
  memset(r, 0, sizeof *r);
  r->ac = x->ac; r->p = x->p; r->rx = x->rx; r->ry = x->ry;
  memcpy(r->ct, x->ct, 4);
  r->pc = x->pc - 1; r->top = x->top; r->lop = x->lop;
  r->s = x->s; r->z = x->z; r->c = x->c; r->v = x->v; r->e = x->e; r->ex = x->ex; r->t0 = x->t0;
  /* Le port d'état rend le PC de lecture, en avance d'une instruction : on le ramène à l'adresse de reprise. */
  r->statut = (m->statut & ~0xFFu) | ((m->statut - 1) & 0xFF);
  r->statut_milieu = m->statut_milieu ? ((m->statut_milieu & ~0xFFu) | ((m->statut_milieu - 1) & 0xFF)) : 0;
  memcpy(r->md, m->fin.md, sizeof r->md); memcpy(r->prog, m->fin.prog, sizeof r->prog);
  r->instr = m->cycle_ex < 0 ? -1 : (m->cycle_ex - 3) / 2;
  r->nmots = m->nmots; r->hdonnees = m->hdonnees;
}

/* Champs comparés ; bit dans le masque d'écart. */
enum { F_AC, F_P, F_RX, F_RY, F_CT, F_PC, F_TOP, F_LOP, F_S, F_Z, F_C, F_V, F_E, F_EX, F_STATUT_PC, F_STATUT_DRAPEAUX,
       F_STATUT_MILIEU, F_MD, F_PRG, F_DONNEES, F_INSTR, NB_F };
static const char *const nom_f[NB_F] = { "AC", "P", "RX", "RY", "CT", "PC", "TOP", "LOP", "S", "Z", "C", "V", "E", "EX",
  "PC relu", "drapeaux relus", "etat relu en cours", "RAM de donnees", "RAM de programme", "mots du DMA", "nombre d'instructions" };

static unsigned ecart(const ResI *ref, const ResI *x, int avec_dma, int relu_pc_brut) {
  unsigned m = 0;
  if (ref->ac != x->ac) m |= 1u << F_AC;
  if (ref->p != x->p) m |= 1u << F_P;
  if (ref->rx != x->rx) m |= 1u << F_RX;
  if (ref->ry != x->ry) m |= 1u << F_RY;
  if (memcmp(ref->ct, x->ct, 4)) m |= 1u << F_CT;
  if (ref->pc != x->pc) m |= 1u << F_PC;
  if (ref->top != x->top) m |= 1u << F_TOP;
  if (ref->lop != x->lop) m |= 1u << F_LOP;
  if (ref->s != x->s) m |= 1u << F_S;
  if (ref->z != x->z) m |= 1u << F_Z;
  if (ref->c != x->c) m |= 1u << F_C;
  if (ref->v != x->v) m |= 1u << F_V;
  if (ref->e != x->e) m |= 1u << F_E;
  if (ref->ex != x->ex) m |= 1u << F_EX;
  if (((ref->statut - (relu_pc_brut ? 0 : 0)) & 0xFF) != (x->statut & 0xFF)) m |= 1u << F_STATUT_PC;
  if ((ref->statut ^ x->statut) & 0x00FF0000u) m |= 1u << F_STATUT_DRAPEAUX;
  /* Pendant un DMA, le programme peut attendre : l'instant de la lecture dépend de la durée du transfert. */
  if (!avec_dma && ((ref->statut_milieu ^ x->statut_milieu) & 0x007F0000u)) m |= 1u << F_STATUT_MILIEU;
  if (memcmp(ref->md, x->md, sizeof ref->md)) m |= 1u << F_MD;
  if (memcmp(ref->prog, x->prog, sizeof ref->prog)) m |= 1u << F_PRG;
  if (ref->nmots != x->nmots || ref->hdonnees != x->hdonnees) m |= 1u << F_DONNEES;
  if (!avec_dma && ref->instr != x->instr) m |= 1u << F_INSTR;
  return m;
}

static const char *classe(uint32_t i) {
  switch (i >> 28) {
    case 0: case 1: case 2: case 3: return "operation";
    case 8: case 9: case 10: case 11: return "MVI";
    case 12: return "DMA";
    case 13: return "JMP";
    case 14: return (i & 0x08000000u) ? "LPS" : "BTM";
    case 15: return "END";
    default: return "code indefini";
  }
}

/* Tableau des sortes d'écart : (catégorie, classe de la première instruction, masque). */
typedef struct { int cat; const char *cl; unsigned masque; uint64_t nombre; uint64_t essai; char exemple[400]; } Sorte;
static Sorte sortes[2][4096];
static int nb_sortes[2];

static void decrire(char *s, size_t n, const Essai *e, const ResI *ref, const ResI *x, unsigned m) {
  const int pc = e->depart.r.pc;
  size_t k = (size_t)snprintf(s, n, "pc=%02X %08X %08X %08X |", pc, e->depart.prog[pc], e->depart.prog[(pc + 1) & 255], e->depart.prog[(pc + 2) & 255]);
#define V(f, fmt, a, b) do { if ((m >> (f) & 1) && k + 60 < n) k += (size_t)snprintf(s + k, n - k, " %s " fmt "/" fmt, nom_f[f], a, b); } while (0)
  V(F_AC, "%012llX", (unsigned long long)ref->ac, (unsigned long long)x->ac);
  V(F_P, "%012llX", (unsigned long long)ref->p, (unsigned long long)x->p);
  V(F_RX, "%08X", ref->rx, x->rx); V(F_RY, "%08X", ref->ry, x->ry);
  if ((m >> F_CT & 1) && k + 60 < n) k += (size_t)snprintf(s + k, n - k, " CT %02X.%02X.%02X.%02X/%02X.%02X.%02X.%02X", ref->ct[0], ref->ct[1], ref->ct[2], ref->ct[3], x->ct[0], x->ct[1], x->ct[2], x->ct[3]);
  V(F_PC, "%02X", ref->pc, x->pc); V(F_TOP, "%02X", ref->top, x->top); V(F_LOP, "%03X", ref->lop, x->lop);
  V(F_S, "%d", ref->s, x->s); V(F_Z, "%d", ref->z, x->z); V(F_C, "%d", ref->c, x->c); V(F_V, "%d", ref->v, x->v);
  V(F_E, "%d", ref->e, x->e); V(F_EX, "%d", ref->ex, x->ex);
  V(F_STATUT_PC, "%02X", ref->statut & 0xFF, x->statut & 0xFF);
  V(F_STATUT_DRAPEAUX, "%06X", ref->statut & 0xFF0000, x->statut & 0xFF0000);
  V(F_STATUT_MILIEU, "%06X", ref->statut_milieu & 0x7F0000, x->statut_milieu & 0x7F0000);
  V(F_DONNEES, "%d", ref->nmots, x->nmots);
  V(F_INSTR, "%d", ref->instr, x->instr);
  if (m >> F_MD & 1) { int i, j; for (i = 0; i < 4; i++) for (j = 0; j < 64; j++) if (ref->md[i][j] != x->md[i][j]) { if (k + 60 < n) k += (size_t)snprintf(s + k, n - k, " MD%d[%02X] %08X/%08X", i, j, ref->md[i][j], x->md[i][j]); i = 4; break; } }
  if (m >> F_PRG & 1) { int i; for (i = 0; i < 256; i++) if (ref->prog[i] != x->prog[i]) { if (k + 60 < n) k += (size_t)snprintf(s + k, n - k, " PRG[%02X] %08X/%08X", i, ref->prog[i], x->prog[i]); break; } }
#undef V
}

static void noter(int qui, int cat, const Essai *e, uint64_t num, const ResI *ref, const ResI *x, unsigned m) {
  const char *cl = classe(e->depart.prog[e->depart.r.pc]);
  int i;
  for (i = 0; i < nb_sortes[qui]; i++)
    if (sortes[qui][i].cat == cat && sortes[qui][i].cl == cl && sortes[qui][i].masque == m) { sortes[qui][i].nombre++; return; }
  if (nb_sortes[qui] >= 4096) return;
  sortes[qui][i].cat = cat; sortes[qui][i].cl = cl; sortes[qui][i].masque = m; sortes[qui][i].nombre = 1; sortes[qui][i].essai = num;
  decrire(sortes[qui][i].exemple, sizeof sortes[qui][i].exemple, e, ref, x, m);
  nb_sortes[qui]++;
}

static int par_nombre(const void *a, const void *b) {
  const Sorte *x = a, *y = b;
  if (x->cat != y->cat) return x->cat - y->cat;
  return x->nombre < y->nombre ? 1 : x->nombre > y->nombre ? -1 : 0;
}

static void masque_en_texte(unsigned m, char *s, size_t n) {
  size_t k = 0; int f;
  s[0] = 0;
  for (f = 0; f < NB_F; f++) if (m >> f & 1) k += (size_t)snprintf(s + k, n - k, "%s%s", k ? ", " : "", nom_f[f]);
}

int main(int argc, char **argv) {
  int cat_seule = -1, detail = 1000, mednafen = 1, cat, i;
  uint64_t debut = 0, nombre = 0, pas = 1, empreinte = 0;
  const char *resume = NULL;
  static Essai e; static Resultat rm; static ResI ref, rk, rn; static DspRef modele;
  const Dispositif dr = dispositif_ref(&modele);
  uint64_t tot = 0, tot_k = 0, tot_n = 0;
  for (i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--cat")) cat_seule = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--debut")) debut = strtoull(argv[++i], 0, 0);
    else if (!strcmp(argv[i], "--nombre")) nombre = strtoull(argv[++i], 0, 0);
    else if (!strcmp(argv[i], "--pas")) pas = strtoull(argv[++i], 0, 0);
    else if (!strcmp(argv[i], "--detail")) detail = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--resume")) resume = argv[++i];
    else if (!strcmp(argv[i], "--sans-mednafen")) mednafen = 0;
    else if (!strcmp(argv[i], "--vitesse")) {
      /* Temps d'une boucle de calcul sur le DSP de Kronos seul. */
      const long n = 200000000L;
      struct timespec t0, t1;
      double s;
      clock_gettime(CLOCK_MONOTONIC, &t0);
      kronos_vitesse(n);
      clock_gettime(CLOCK_MONOTONIC, &t1);
      s = (double)(t1.tv_sec - t0.tv_sec) + (double)(t1.tv_nsec - t0.tv_nsec) * 1e-9;
      printf("%ld instructions en %.2f s : %.2f ns par instruction (controle %012llX)\n", n, s, s * 1e9 / (double)n, kronos_vitesse_empreinte());
      return 0;
    }
    else { fprintf(stderr, "option inconnue %s\n", argv[i]); return 2; }
  }
  printf("Banc du DSP de la SCU : Kronos et Mednafen contre le modele de reference\n\n");
  printf("%-58s %10s %10s %10s %10s %10s\n", "categorie", "essais", "sans fin", "selon duree", "Kronos", "Mednafen");
  for (cat = 0; cat < NB_CAT; cat++) {
    uint64_t n = 0, ek = 0, en = 0, coupes = 0, selon_duree = 0, k;
    const uint64_t fin = nombre ? debut + nombre * pas : taille_cat[cat];
    if (cat_seule >= 0 && cat != cat_seule) continue;
    for (k = debut; k < fin && k < taille_cat[cat]; k += pas, n++) {
      unsigned m;
      int avec_dma;
      tirer(cat, k, &e);
      memset(&modele, 0, sizeof modele);
      executer(&dr, &e, &rm);
      kronos_executer(&e, &rk);
      empreinte = mel(empreinte, mel(mel(rk.ac, rk.p), mel(rk.rx, rk.ry)));
      empreinte = mel(empreinte, mel(mel(rk.statut, rk.lop), mel(rk.pc | rk.top << 8, rk.ct[0] | rk.ct[1] << 8 | rk.ct[2] << 16 | (uint32_t)rk.ct[3] << 24)));
      empreinte = mel(empreinte, mel(mel(rk.hdonnees, rk.hadresses), mel((uint64_t)rk.instr, rk.ra0 ^ ((uint64_t)rk.wa0 << 32))));
      { int a, b; uint64_t h = 0; for (a = 0; a < 4; a++) for (b = 0; b < 64; b++) h = mel(h, rk.md[a][b]); for (a = 0; a < 256; a++) h = mel(h, rk.prog[a]); empreinte = mel(empreinte, h); }
      if (rm.cycles < 0) { coupes++; continue; }   /* programme sans fin : pas d'état d'arrêt à comparer */
      depuis_modele(&rm, &ref);
      avec_dma = rm.ndma != 0;
      if (avec_dma) {
        /* Le résultat dépend-il de la durée du DMA (condition sur T0, chargement de programme
           pendant que le programme tourne...) ? On rejoue le modèle avec un bus plus lent ou
           plus rapide : si l'état d'arrêt change, l'essai n'a pas de résultat unique. */
        static Essai e2; static Resultat rm2; static ResI ref2;
        /* Arrêt ou pause par le SH-2 à un cycle donné, avec un DMA : le point d'arrêt dépend de la durée du transfert. */
        int v, change = rm.prg_libre != 0 || e.arret_a >= 0 || e.pause_a >= 0;
        for (v = 0; v < 3 && !change; v++) {
          e2 = e;
          if (v == 0) { e2.latence = 0; e2.fin = 0; }
          else if (v == 1) { e2.latence = e.latence >= 2 ? 1 : 3; e2.fin = e.fin >= 2 ? 0 : 3; }
          else { e2.latence = 9; e2.fin = 7; e2.maxc = e.maxc * 4; }
          memset(&modele, 0, sizeof modele);
          executer(&dr, &e2, &rm2);
          depuis_modele(&rm2, &ref2);
          change = rm2.cycles < 0 || ecart(&ref, &ref2, 1, 0);
        }
        if (change) { selon_duree++; continue; }
      }
      m = ecart(&ref, &rk, avec_dma, 0);
      if (m) { ek++; noter(0, cat, &e, k, &ref, &rk, m); }
      if (mednafen && !e.pas_a_pas) {
        mednafen_executer(&e, &rn);
        m = ecart(&ref, &rn, avec_dma, 0);
        if (m) { en++; noter(1, cat, &e, k, &ref, &rn, m); }
      }
    }
    printf("%-58s %10llu %10llu %10llu %10llu %10llu\n", nom_cat[cat], (unsigned long long)n, (unsigned long long)coupes,
           (unsigned long long)selon_duree, (unsigned long long)ek, (unsigned long long)en);
    fflush(stdout);
    tot += n; tot_k += ek; tot_n += en;
  }
  printf("%-58s %10llu %10s %10s %10llu %10llu\n\n", "TOTAL", (unsigned long long)tot, "", "", (unsigned long long)tot_k, (unsigned long long)tot_n);
  printf("sans fin : programme qui ne s'arrete pas dans le temps imparti (rien a comparer).\n"
         "selon duree : l'etat d'arret depend de la duree du DMA sur le bus (rien d'unique a comparer).\n\n");
  {
    int q;
    FILE *f = resume ? fopen(resume, "w") : NULL;
    for (q = 0; q < 2; q++) {
      char champs[300];
      if (q == 1 && !mednafen) break;
      qsort(sortes[q], (size_t)nb_sortes[q], sizeof(Sorte), par_nombre);
      printf("=== Sortes d'ecart de %s avec le modele (valeurs : modele/%s) ===\n", q ? "Mednafen" : "Kronos", q ? "Mednafen" : "Kronos");
      for (i = 0; i < nb_sortes[q]; i++) {
        const Sorte *s = &sortes[q][i];
        masque_en_texte(s->masque, champs, sizeof champs);
        if (i < detail) printf("cat %d %-13s %9llu  [%s]\n      essai %llu : %s\n", s->cat, s->cl, (unsigned long long)s->nombre, champs, (unsigned long long)s->essai, s->exemple);
        if (f && q == 0) fprintf(f, "%d\t%s\t%s\t%llu\n", s->cat, s->cl, champs, (unsigned long long)s->nombre);
      }
      printf("\n");
    }
    if (f) fclose(f);
  }
  printf("%016llX\n", (unsigned long long)empreinte);
  return tot_k ? 1 : 0;
}
