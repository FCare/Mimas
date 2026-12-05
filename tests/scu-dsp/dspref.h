/* Modèle de référence du DSP de la SCU, au cycle près.

   Écrit d'après le manuel de la SCU (ST-097-R5-072694, chapitre 4) et aligné sur le cœur
   MiSTer (rtl/Saturn/SCU/DSP.sv), référence prioritaire, puis sur Mednafen
   (src/ss/scu_dsp_*.cpp). Voir LISEZMOI.md pour la liste des points où le manuel ne dit
   rien ou est contredit par les deux.

   Le temps est découpé comme dans la SCU : un cycle du SH-2 a un front montant (dspref_r)
   et un front descendant (dspref_f) ; le DSP exécute une instruction un front montant sur
   deux (ce = 1). */
#ifndef DSPREF_H
#define DSPREF_H
#include <stdint.h>

typedef struct {
  uint8_t st, dir, ramw, prgw, ramr, rams, cntm, cnts, cti;
} DspDma;

typedef struct {
  uint64_t ac, p;           /* 48 bits */
  uint32_t rx, ry;
  uint8_t ct[4];            /* 6 bits */
  uint8_t pc, top;
  uint16_t lop;             /* 12 bits */
  uint32_t ic;              /* instruction en cours d'exécution (la suivante est déjà lue) */
  uint8_t s, z, c, v, e;
  uint8_t ex, ep, es, le;
  uint8_t t0, paused, lps_exe;
  uint8_t tn0;
  DspDma dmai;
  uint8_t dma_req, dma_end_pend, dma_end_old;
  /* ports */
  uint8_t prg_trans_we, data_trans_we, data_trans_re, data_trans_addr;
  uint32_t di_tenu;         /* dernière donnée écrite sur un port (tenue sur le bus) */
} DspRegs;

typedef struct {
  uint32_t prog[256];
  uint32_t md[4][64];
  DspRegs r;
} DspRef;

/* Entrées d'un front. */
typedef struct {
  int ce;                   /* front montant où le DSP avance */
  int we, a;                /* écriture d'un port (a = 0..3 pour 25FE0080..8C) */
  uint32_t di;
  int re, ra;               /* lecture d'un port (front descendant) */
  int dma_ack, dma_end;
  uint32_t dma_di;
} DspIn;

/* Sorties combinatoires, vues avant le front. */
typedef struct {
  int dma_req, dma_we, dma_run, dma_last;
  uint32_t dma_do;
  int ra0w, wa0w, dmaw;     /* écritures de RA0, WA0, lancement d'un DMA (valables si ce) */
  uint32_t dso;
  int irq;
} DspOut;

void dspref_reset(DspRef *m);
void dspref_sorties(const DspRef *m, const DspIn *in, DspOut *out);
void dspref_r(DspRef *m, const DspIn *in);                 /* front montant */
uint32_t dspref_f(DspRef *m, const DspIn *in);             /* front descendant ; rend la donnée lue si re */

#endif
