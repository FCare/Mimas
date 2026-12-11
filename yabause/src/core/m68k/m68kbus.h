/* 68000 du son, exact au cycle de bus : Moira (Dirk W. Hoffmann, licence MIT) en mode
   « précis » (PRECISE_TIMING), habillé pour Kronos et pour les bancs de tests/m68k.

   Le temps est celui de l'horloge du 68000 (11,2896 MHz sur Saturn), compté par
   M68kBusNow(). Chaque cycle de bus appelle les fonctions de lecture et d'écriture au
   milieu du cycle (2 cycles après son début) ; elles peuvent allonger le cycle par
   M68kBusWait (états d'attente : DTACK retardé). Avant chaque cycle de bus et à chaque
   pas de temps interne, le cœur appelle le crochet d'événements quand l'horloge atteint
   la date demandée par M68kBusSetEvent : le SCSP y produit ses échantillons et ses
   interruptions à leur date exacte, au milieu d'une instruction. */
#ifndef M68KBUS_H
#define M68KBUS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef uint32_t (*M68kBusRead)(uint32_t adr);
typedef void (*M68kBusWrite)(uint32_t adr, uint32_t val);
/* Au début de chaque cycle de bus (avant l'accès) : adresse, écriture, taille (1 ou 2),
   FC ; rend les cycles d'attente à ajouter au cycle (0 : DTACK tout de suite). */
typedef int (*M68kBusHook)(uint32_t adr, int ecriture, int taille, int fc);
#define M68KBUS_SUITE_RMW 0x80   /* ajouté à la taille : écriture de TAS, dans le même cycle */
typedef void (*M68kBusEventFn)(int64_t now);
/* Cycle d'acquittement d'une interruption (FC = 7) : rend les cycles d'attente. */
typedef int (*M68kBusIackFn)(int64_t now, int niveau);

typedef struct {
  uint32_t d[8], a[7];
  uint32_t usp, ssp;
  uint32_t pc;          /* adresse de l'instruction suivante (celle de ird) */
  uint16_t sr, ird, irc;
  uint8_t stopped;      /* arrêté par STOP (SetState : pris en compte) */
  uint8_t ipl;          /* niveau vu sur IPL0-2 (SetState : posé tout de suite, sans retard) */
} M68kBusState;

void M68kBusInit(M68kBusRead rd8, M68kBusRead rd16, M68kBusWrite wr8, M68kBusWrite wr16);
void M68kBusSetHook(M68kBusHook hook);
void M68kBusSetIack(M68kBusIackFn fn);
void M68kBusReset(void);             /* broche RESET : lit SSP et PC aux adresses 0 et 4 */
int64_t M68kBusNow(void);
void M68kBusSetNow(int64_t t);
void M68kBusWait(int cycles);        /* depuis une fonction d'accès : états d'attente */
void M68kBusStep(void);              /* une instruction (ou une exception, ou 2 cycles arrêté) */
int64_t M68kBusRunUntil(int64_t t);  /* jusqu'à t au moins (instructions entières) ; rend l'horloge */
void M68kBusSetIPL(int niveau);      /* niveau présenté sur IPL0-2 (0 : aucun), maintenant */
void M68kBusSetIPLAt(int niveau, int64_t date);   /* ... depuis la date donnée (passée ou future) */
int M68kBusGetIPL(void);
void M68kBusSetEvent(int64_t date, M68kBusEventFn fn);   /* fn(now) quand l'horloge atteint date */
int M68kBusStopped(void);            /* arrêté par STOP */
int M68kBusHalted(void);             /* double faute */
void M68kBusGetState(M68kBusState *s);
void M68kBusSetState(const M68kBusState *s);
/* Sauvegarde de tout l'état du cœur (registres, file de préchargement, horloge, IPL, niveaux
   IPL en route, origine de l'horloge E). La date de l'événement n'en fait pas partie : l'hôte
   la repose (M68kBusSetEvent) après le chargement. */
uint32_t M68kBusStateSize(void);
void M68kBusSave(uint8_t *dst);      /* M68kBusStateSize() octets */
int M68kBusLoad(const uint8_t *src, uint32_t n);
uint64_t M68kBusChecksum(void);

#ifdef __cplusplus
}
#endif
#endif
