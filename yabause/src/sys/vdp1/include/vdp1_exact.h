/*  Tracé exact du VDP1 : port en C de l'automate de tracé du VDP1 du cœur MiSTer Saturn
    (rtl/Saturn/VDP1/VDP1.sv, MiSTer-devel commit 964714a), au niveau des points écrits.

    Référence du nouveau rendu VDP1 (docs/modernisation/VDP1_EXACT.md) : ce module ne dépend
    de rien d'autre dans Kronos, pour servir aussi aux bancs sur l'hôte (tests/vdp1).

    Il suit l'automate état par état sans les attentes de cycles (mémoires, divisions) : les
    points écrits, leur ordre et leurs valeurs sont ceux de MiSTer ; la durée vient à part
    (vdp1_exact_temps, PROVISOIRE). */
#ifndef VDP1_EXACT_H
#define VDP1_EXACT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* État du VDP1 qui survit d'une commande à l'autre (registres de l'automate). */
typedef struct {
  /* registres écrits par le processeur */
  uint16_t tvmr;          /* TVM[2:0] */
  uint16_t fbcr;          /* DIE et DIL tels que pris au début du tracé */
  /* registres posés par les commandes de découpe et de coordonnées */
  int16_t ux1, uy1, ux2, uy2;   /* découpe utilisateur, 11 bits (bit 10 nul) */
  int16_t sx2, sy2;             /* découpe système, 11 bits */
  int16_t locx, locy;           /* coordonnée locale, 12 bits */
  /* tables lues au début des commandes (gardées d'une commande à l'autre comme dans MiSTer) */
  uint16_t grd[4];
  uint16_t clt[16];
  /* mémoire de la file de motifs (deux mots, jamais effacée : une lecture au-delà de la
     rangée relit un ancien motif, comme dans MiSTer) */
  uint16_t fifo[2];
  int fifo_null;
  /* parité de trame pour le maillage « flou » (BLUR_MESH, éteint par défaut) */
  int frame_odd;
  uint32_t adr_commande;   /* adresse (octets) de la commande en cours, pour le débogage */
  long hors_file;        /* nombre de lectures au-delà de la file de motifs (motif périmé), pour le banc */
  int hss_en;           /* HSS_EN de la dernière ligne (sert au départ de la file de motifs suivante) */
  uint32_t clip_h;      /* CLIP_H : posé par les quadrilatères, gardé pour les lignes et polylignes */
} V1xEtat;

/* Point que le VDP1 écrit (ou essaie d'écrire) dans le tampon de tracé, dans l'ordre. */
typedef struct {
  uint32_t adr;    /* adresse du mot dans le tampon (mots de 16 bits, 17 bits) */
  uint16_t val;    /* mot écrit */
  uint8_t  we;     /* octets écrits : bit 1 octet haut, bit 0 octet bas */
} V1xEcriture;

/* Rappel pour chaque écriture effective ; si NULL, seul le tampon change. */
typedef void (*V1xRappel)(void* ctx, const V1xEcriture* e);

/* Accès mémoire : VRAM du VDP1 (512 Ko, octets dans l'ordre de la Saturn, gros-boutiste) et
   tampon de tracé (131 072 mots de 16 bits, valeurs natives). */
typedef struct {
  const uint8_t* vram;
  uint16_t* fb;
  V1xRappel rappel;
  void* ctx;
  long max_pas;     /* garde-fou : nombre maximal de pas de l'automate (0 = sans limite) */
} V1xMemoire;

void v1x_etat_init(V1xEtat* s);

/* Exécute la commande de 32 octets rangée à l'adresse `adr` (octets) de la VRAM, comme le
   VDP1 de MiSTer : commandes de tracé, de découpe et de coordonnée locale. Ne suit pas les
   sauts (voir v1x_liste). Rend le nombre de pas de l'automate (0 si rien n'est tracé). */
long v1x_commande(V1xEtat* s, const V1xMemoire* m, uint32_t adr);

/* Exécute toute une liste de commandes depuis l'adresse 0 (sauts, appels, fin), comme après
   une écriture de PTMR. Rend 0 si la fin est atteinte, -1 si la liste boucle sans fin ou
   contient une commande invalide (MiSTer la relit alors sans fin). */
int v1x_liste(V1xEtat* s, const V1xMemoire* m, long max_commandes);

#ifdef __cplusplus
}
#endif

#endif
