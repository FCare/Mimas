/* Modèle de référence du jeu d'instructions SH-2 (SH7604), pour le banc de test.

   Le modèle exécute le listing C que le manuel de programmation SH-1/SH-2 de Hitachi donne
   pour chaque instruction (manuel_listing.inc), complété par le manuel matériel du SH7604
   pour les exceptions. Aucune autre source : ni code de Kronos, ni autre émulateur. Les
   endroits où le manuel se contredit sont signalés par `ambiguous` (voir sh2ref.c).

   Le modèle ne connaît ni le cache, ni les périphériques internes, ni les interruptions,
   ni les erreurs d'adresse : il exécute une instruction sur une mémoire plate fournie par
   l'appelant. Les cycles rendus sont ceux de la colonne « State » du manuel (sans états
   d'attente ni contention), sous forme d'intervalle quand le manuel en donne un. */
#ifndef SH2REF_H
#define SH2REF_H

#include <stdint.h>

#define SH2REF_SR_T 0x001u
#define SH2REF_SR_S 0x002u
#define SH2REF_SR_Q 0x100u
#define SH2REF_SR_M 0x200u
#define SH2REF_SR_MASK 0x3F3u /* bits du SR qui existent : M, Q, I3-I0, S, T */

typedef struct {
  uint32_t r[16];
  uint32_t sr, gbr, vbr, mach, macl, pr;
  uint32_t pc; /* adresse de la prochaine instruction à exécuter */
} Sh2RefRegs;

/* Événements signalés par un pas. */
enum {
  SH2REF_EV_NONE = 0,
  SH2REF_EV_ILLEGAL,      /* instruction illégale générale, vecteur 4 */
  SH2REF_EV_SLOT_ILLEGAL, /* instruction illégale en case de retard, vecteur 6 */
  SH2REF_EV_TRAP,         /* TRAPA */
  SH2REF_EV_SLEEP         /* SLEEP : le listing fait « PC -= 2 ; Wait_for_exception » */
};

typedef struct Sh2Ref {
  Sh2RefRegs g;
  void *bus;
  /* size = 1, 2 ou 4 ; valeur non signée. fetch lit un code d'instruction. */
  uint32_t (*read)(void *bus, uint32_t addr, int size);
  void (*write)(void *bus, uint32_t addr, int size, uint32_t value);
  uint16_t (*fetch)(void *bus, uint32_t addr);

  /* Résultat du dernier pas. */
  int cycles_min;  /* états d'exécution du manuel, case de retard comprise ; -1 : non donné */
  int cycles_max;  /* (intervalle : le manuel écrit « 2 to 4 » pour les multiplications) */
  int event;       /* SH2REF_EV_* */
  int int_inhibit; /* 1 : aucune interruption n'est acceptée avant l'instruction suivante */
  int delayed;     /* 1 : un branchement retardé a été pris, sa case a été exécutée */
  int ambiguous;   /* 1 : le manuel ne tranche pas ce cas (MAC.L avec S = 1, MACH hors 48 bits) */
} Sh2Ref;

/* Exécute une instruction ; si c'est un branchement retardé pris, exécute aussi sa case
   de retard (les deux sont indivisibles sur le processeur). */
void sh2ref_step(Sh2Ref *c);

/* Classe d'instruction d'un code de 16 bits. 0 = illégal. */
int sh2ref_class(uint16_t op);
/* Nom de la classe (mnémonique et mode d'adressage). */
const char *sh2ref_class_name(int cls);
int sh2ref_class_count(void);
/* 1 si le code provoque « instruction illégale en case de retard » quand il suit un
   branchement retardé pris (codes indéfinis, branchements, TRAPA). */
int sh2ref_slot_illegal(uint16_t op);

#endif
