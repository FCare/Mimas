/* Scripts d'essai de la SCU : une suite d'opérations que jouent, chacun à sa façon, le SH7604
   et la SCU du cœur MiSTer simulés (sim/interp.c) et la SCU de Kronos (kronos.c).

   Mot d'opération : code sur 8 bits, argument sur 24. */
#ifndef SCRIPT_H
#define SCRIPT_H
#include <stdint.h>
enum {
  OP_FIN = 0,
  OP_ECRIT_REG = 1,   /* arg = adresse du registre (00H à CCH) ; mot suivant = valeur */
  OP_LIT_REG = 2,     /* arg = adresse du registre ; la valeur lue est un résultat */
  OP_ECRIT_MEM = 3,   /* mots suivants : adresse, valeur (32 bits) */
  OP_LIT_MEM = 4,     /* mot suivant : adresse ; la valeur lue est un résultat */
  OP_ATTEND = 5,      /* arg = nombre de tours d'attente */
  OP_LIGNE = 6,       /* arg = ligne d'interruption à faire bouger (voir L_*) */
  OP_MASQUE = 7       /* arg = masque d'interruption du SH-2 (0 à 15) */
};
enum { L_VBLANK_IN, L_VBLANK_OUT, L_HBLANK_IN, L_SCSP, L_VDP1, L_PAD, L_SMPC, NB_LIGNES };
#define OP(code, arg) (((uint32_t)(code) << 24) | ((uint32_t)(arg) & 0xFFFFFF))

/* Fichier de scripts : pour chacun, nombre de mots puis les mots. Fichier de résultats : pour
   chacun, nombre de valeurs lues, les valeurs, nombre d'interruptions prises, leurs vecteurs. */
#endif
