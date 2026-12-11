/* Bus de la mémoire du son : arbitrage des cycles de la mémoire du SCSP entre le générateur
   (PCM), le DSP, le DMA, la SCU (SH-2) et le 68000, et ports des registres. Portage en C de
   l'arbitrage de SCSP.sv (cœur MiSTer), validé contre SCSP.sv et FX68K simulés ensemble
   (tests/scsp-bus). Ordre de priorité du manuel (ST-077-R2, 3.2) : PCM et DSP, rafraîchissement,
   DMA, processeur principal, 68000.

   Temps : demi-cycles du 68000 (h). Un cycle de la mémoire dure 4 h (2 cycles du 68000) ; un
   échantillon en compte 128 (512 h). La grille est fixée par la date d'un début d'échantillon. */
#ifndef SCSPBUS_H
#define SCSPBUS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Occupation d'un échantillon par le générateur et le DSP : bit i (0-127) = cycle i de la
   mémoire, compté depuis le début de l'échantillon, pris. */
typedef struct { uint32_t m[4]; } ScspBusMasque;

/* Fournit l'occupation de l'échantillon qui commence à la date h (appelée une fois par
   échantillon, dans l'ordre). */
typedef void (*ScspBusOccupation)(int64_t h, ScspBusMasque *pcm, ScspBusMasque *dsp);

typedef struct {
  int64_t grille;         /* date (h) d'un début d'échantillon : cycle 0 de la mémoire */
  int64_t n;              /* cycle de la mémoire en cours de décision (numéro depuis la grille) */
  int demi;               /* 0 : décision de la mémoire (front g) ; 1 : du port des registres (g + 2) */
  ScspBusMasque pcm, dsp; /* occupation de l'échantillon en cours */
  ScspBusMasque libre;    /* cycles laissés au DMA, à la SCU et au 68000 (ni voix, ni DSP, ni rafraîchissement) */
  int64_t ech;            /* numéro de l'échantillon dont l'occupation est chargée */
  int refresh;            /* rafraîchissement du manuel : 2 cycles réservés par échantillon */
  /* 68000 */
  int64_t lect_h;         /* lecture en attente : date de la chute de AS ; -1 aucune */
  int lect_reg;
  int64_t lect_dtack;     /* date de DTACK de la lecture en cours ; -1 pas encore */
  int64_t ecr_h;          /* écriture postée en attente (SCPU_WPEND) : date de sa prise ; -1 aucune */
  int ecr_reg;
  int64_t ecr_fin;        /* date où la dernière écriture postée a été faite */
  uint32_t ecr_dma_mots;  /* l'écriture en attente lance le DMA (DEXE) : mots ; 0 non */
  int ecr_dma_dir;
  /* DMA */
  int dma_exec, dma_wr, dma_dir;
  uint32_t dma_len;
  int64_t dma_debut;      /* date (h) où DMA_EXEC passe à 1 */
  int64_t dma_fin;        /* date de la fin du dernier transfert ; -1 en cours */
  /* SCU (bus B) : demandes en file, dans l'ordre des dates ; la tête est servie */
  struct { int64_t h; uint8_t ecr, reg; } scu[32];
  int nscu;
  int scu_latch;          /* la tête a été vue au dernier MEM_START (écriture) ou REG_START (registre) */
  int64_t scu_fin;        /* fin du dernier accès de la SCU servi */
  int mem_dev_latch;      /* propriétaire du cycle précédent (MEM_DEV_LATCH) */
  int reg_dma;            /* le port des registres sert le DMA dans le cycle en cours */
  int reg_scpu;           /* ... ou le 68000 */
  uint8_t proprio;        /* propriétaire du dernier cycle décidé : 'P' 'D' 'A' 'U' 'C' 'R' */
  ScspBusOccupation occupation;
  /* trace (banc) : appelé pour chaque cycle de la mémoire décidé */
  void (*trace)(int64_t h, char proprio);
  void (*trace_scu)(int64_t demande, int64_t fin);   /* accès de la SCU servi */
} ScspBus;

void ScspBusInit(ScspBus *b, int64_t grille, ScspBusOccupation occ, int refresh);
/* 68000 : cycle de bus dont AS tombe à la date a (h, impaire) ; rend la date où DTACK est vu
   (h). Le nombre d'états d'attente est (dtack - a - 1) / 2. */
int64_t ScspBus68kLecture(ScspBus *b, int64_t a, int reg);
int64_t ScspBus68kEcriture(ScspBus *b, int64_t a, int reg);
/* DMA du SCSP lancé (DMA_EXEC) à la date h : mots, sens (0 : mémoire vers registres) */
void ScspBusDma(ScspBus *b, int64_t h, uint32_t mots, int dir);
/* L'écriture du 68000 qui vient d'être passée (ScspBus68kEcriture) met DEXE à 1 : le DMA part
   quand elle est faite */
void ScspBusDmaEcriture(ScspBus *b, uint32_t mots, int dir);
/* Date (h) de la fin du DMA en cours ou demandé */
int64_t ScspBusDmaFin(const ScspBus *b);
/* Accès de la SCU (bus B) à la date h : rend la date où il est fait */
int64_t ScspBusScu(ScspBus *b, int64_t h, int ecriture, int reg);
/* Avance l'arbitrage jusqu'à la date h (cycles décidés avant h) */
void ScspBusAvance(ScspBus *b, int64_t h);

#ifdef __cplusplus
}
#endif
#endif
