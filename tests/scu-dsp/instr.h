/* Résultat d'un essai pour une mise en œuvre au niveau de l'instruction (Kronos, Mednafen) :
   pas d'états intermédiaires, seulement l'état à l'arrêt du programme et les accès aux bus. */
#ifndef INSTR_H
#define INSTR_H
#include "essai.h"

#define NACC 40
typedef struct {
  uint64_t ac, p;
  uint32_t rx, ry;
  uint8_t ct[4], pc, top;      /* pc : adresse de la prochaine instruction exécutée à la reprise */
  uint16_t lop;
  uint8_t s, z, c, v, e, ex, t0;
  uint32_t statut;             /* port d'état relu après l'arrêt */
  uint32_t statut_milieu;
  uint32_t ra0, wa0;
  uint32_t md[4][64], prog[256];
  int instr;                   /* instructions exécutées jusqu'à l'arrêt compris ; -1 : pas arrêté */
  int nmots;                   /* mots de 32 bits échangés avec les bus */
  uint64_t hdonnees;           /* empreinte des mots, dans l'ordre (1 : écrit, 0 : lu) */
  uint64_t hadresses;          /* empreinte des adresses */
  struct { uint8_t ecrit, taille; uint32_t adr, val; } acc[NACC];
  int nacc;
} ResI;

/* Journal des accès, commun aux colles. Les accès de 16 bits du bus B vont par deux. */
typedef struct { const Essai *e; ResI *r; int lus; int demi_e, demi_l; uint32_t haut_e, cur_l; } Journal;
static inline void j_mot(Journal *j, int ecrit, uint32_t val) {
  j->r->hdonnees = mel(j->r->hdonnees, ((uint64_t)(ecrit + 1) << 32) | val);
  j->r->nmots++;
}
static inline void j_acces(Journal *j, int ecrit, int taille, uint32_t adr, uint32_t val) {
  ResI *r = j->r;
  if (r->nacc < NACC) { r->acc[r->nacc].ecrit = (uint8_t)ecrit; r->acc[r->nacc].taille = (uint8_t)taille; r->acc[r->nacc].adr = adr; r->acc[r->nacc].val = val; }
  r->nacc++;
  r->hadresses = mel(r->hadresses, ((uint64_t)(ecrit * 8 + taille) << 32) | adr);
}
static inline void j_ecrit(Journal *j, uint32_t adr, int taille, uint32_t val) {
  j_acces(j, 1, taille, adr, val);
  if (taille == 4) j_mot(j, 1, val);
  else if (!j->demi_e) { j->haut_e = val & 0xFFFF; j->demi_e = 1; }
  else { j_mot(j, 1, j->haut_e << 16 | (val & 0xFFFF)); j->demi_e = 0; }
}
static inline uint32_t j_lit(Journal *j, uint32_t adr, int taille) {
  uint32_t v;
  if (taille == 4) { v = mot_bus(j->e->graine_bus, j->lus++); j_mot(j, 0, v); }
  else if (!j->demi_l) { j->cur_l = mot_bus(j->e->graine_bus, j->lus++); j_mot(j, 0, j->cur_l); v = j->cur_l >> 16; j->demi_l = 1; }
  else { v = j->cur_l & 0xFFFF; j->demi_l = 0; }
  j_acces(j, 0, taille, adr, v);
  return v;
}

/* Cycle SH-2 d'un événement de port -> nombre d'instructions exécutées avant lui. */
static inline int instr_avant(int cycle) { return cycle < 5 ? 0 : (cycle - 3) / 2; }

/* Événements de port d'un essai, dans l'ordre des cycles. type : 0 lecture de l'état,
   1 arrêt, 2 pause, 3 reprise. Comme dans le pilote du modèle : une seule écriture par
   cycle (l'arrêt d'abord, puis la pause, puis la reprise), et la lecture d'un cycle vient
   après son écriture. */
typedef struct { int cycle, type; } EvPort;
static inline int evenements_port(const Essai *e, EvPort ev[4]) {
  const int c[4] = { e->arret_a, e->pause_a, e->reprise_a, e->lecture_a };
  static const int type[4] = { 1, 2, 3, 0 };
  int n = 0, i, j;
  for (i = 0; i < 4; i++) {
    if (c[i] < 0) continue;
    if (i < 3) { int pris = 0; for (j = 0; j < i; j++) if (c[j] == c[i]) pris = 1; if (pris) continue; }
    ev[n].cycle = c[i]; ev[n].type = type[i]; n++;
  }
  for (i = 1; i < n; i++) for (j = i; j > 0 && ev[j - 1].cycle > ev[j].cycle; j--) { EvPort x = ev[j]; ev[j] = ev[j - 1]; ev[j - 1] = x; }
  return n;
}

#ifdef __cplusplus
extern "C" {
#endif
void mednafen_executer(const Essai *e, ResI *r);
void kronos_executer(const Essai *e, ResI *r);
long kronos_vitesse(long instructions);
unsigned long long kronos_vitesse_empreinte(void);
#ifdef __cplusplus
}
#endif
#endif
