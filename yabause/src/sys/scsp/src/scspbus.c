/* Bus de la mémoire du son (voir scspbus.h) : portage de l'arbitrage de SCSP.sv (cœur MiSTer).

   Grille (demi-cycles du 68000, h) : le cycle n de la mémoire commence à g = grille + 4n. Au
   front g (CYCLE1_CE du cycle précédent) se terminent le cycle précédent de la mémoire et celui
   du port des registres ; juste après (MEM_START) le cycle n est donné, dans l'ordre :
   générateur (PCM), DSP, [rafraîchissement du manuel], DMA, SCU (lecture, puis écriture),
   68000 (écriture postée, puis lecture), sinon rafraîchissement (repos). Au front g + 2
   (CYCLE0_CE, REG_START) le port des registres est donné : DMA, SCU, 68000 (écriture, puis
   lecture). Une demande compte si elle a été faite avant le front (strictement).

   68000 (SCPU) : une lecture de la mémoire donne DTACK à la fin de son cycle (g + 4) ; une
   lecture de registre au front qui suit l'attribution du port (g + 3). Les écritures sont
   postées : DTACK un demi-cycle après les signaux de données (a + 2), sauf si l'écriture
   précédente attend encore (SCPU_WPEND) : DTACK alors au front qui suit son exécution. */
#include "scspbus.h"
#include <string.h>

enum { DEV_RIEN = 0, DEV_DMA = 3, DEV_SCU = 4, DEV_SCPU = 5 };

void ScspBusInit(ScspBus *b, int64_t grille, ScspBusOccupation occ, int refresh)
{
  memset(b, 0, sizeof *b);
  b->grille = grille;
  b->occupation = occ;
  b->refresh = refresh;
  b->ech = -1;
  b->lect_h = b->ecr_h = -1;
  b->ecr_fin = b->scu_fin = -1;
  b->dma_fin = -1;
}

static int occupe(const ScspBusMasque *m, unsigned i) { return (m->m[i >> 5] >> (i & 31)) & 1; }

/* Prochaine décision : celle du cycle n de la mémoire (front g), ou du port des registres au
   milieu de ce cycle (front g + 2). Rend la date du front. */
static int64_t prochaine(const ScspBus *b) { return b->grille + 4 * b->n + (b->demi ? 2 : 0); }

void ScspBusDma(ScspBus *b, int64_t h, uint32_t mots, int dir);

/* La demande de tête de la SCU est servie : fin à la date f */
static void scu_fait(ScspBus *b, int64_t f)
{
  b->scu_fin = f;
  b->scu_latch = 0;
  if (b->trace_scu) b->trace_scu(b->scu[0].h, f);
  b->nscu--;
  memmove(&b->scu[0], &b->scu[1], (size_t)b->nscu * sizeof b->scu[0]);
}

static void decide_memoire(ScspBus *b)
{
  const int64_t n = b->n;
  const int64_t g = b->grille + 4 * n;
  const int64_t ech = n >= 0 ? n / 128 : -((-n + 127) / 128);
  const unsigned i = (unsigned)(n - ech * 128);
  int dev = DEV_RIEN;
  char p = 'R';

  if (ech != b->ech) {
    b->ech = ech;
    b->refresh_pris = 0;
    if (b->occupation) b->occupation(b->grille + ech * 512, &b->pcm, &b->dsp);
    else memset(&b->pcm, 0, sizeof b->pcm), memset(&b->dsp, 0, sizeof b->dsp);
  }
  /* fin du cycle précédent de la mémoire (front g, CYCLE1_CE) */
  if (b->mem_dev_latch == DEV_SCPU) { b->lect_dtack = g; b->lect_h = -1; }
  if (b->dma_exec && b->mem_dev_latch == DEV_DMA) {
    if (!b->dma_dir) b->dma_wr = 1;
    else { b->dma_wr = 0; if (--b->dma_len == 0) { b->dma_exec = 0; b->dma_fin = g; } }
  }
  /* fin du cycle précédent du port des registres (même front) */
  if (b->reg_scpu) {
    /* SCSP.sv efface SCPU_RPEND à la fin de tout cycle du port servi au 68000, écriture
       comprise : une lecture déjà demandée est reprise au front d'horloge suivant (elle ne
       compte pas pour ce cycle-ci). Comportement de MiSTer (le manuel n'en dit rien). */
    b->reg_scpu = 0;
    if (b->lect_h >= 0) b->lect_h = g;
  }
  if (b->reg_dma) {
    b->reg_dma = 0;
    if (!b->dma_dir) { b->dma_wr = 0; if (--b->dma_len == 0) { b->dma_exec = 0; b->dma_fin = g; } }
    else b->dma_wr = 1;
  }

  /* cycle n de la mémoire */
  if (occupe(&b->pcm, i)) p = 'P';
  else if (occupe(&b->dsp, i)) p = 'D';
  else if (b->refresh && b->refresh_pris < 2) { p = 'R'; b->refresh_pris++; }   /* manuel 3.2 */
  else if (b->dma_exec && b->dma_debut < g && (!b->dma_wr ^ b->dma_dir)) { p = 'A'; dev = DEV_DMA; }
  else if (b->nscu && !b->scu[0].reg && !b->scu[0].ecr && b->scu[0].h <= g && b->mem_dev_latch != DEV_SCU) {
    p = 'U'; dev = DEV_SCU; scu_fait(b, g + 6);           /* SCU_RRDY au CYCLE0_CE qui suit */
  } else if (b->nscu && !b->scu[0].reg && b->scu[0].ecr && b->scu_latch) {
    p = 'U'; scu_fait(b, g + 4);                          /* SCU_WRDY à la fin du cycle */
  } else if (b->ecr_h >= 0 && b->ecr_h < g && !b->ecr_reg) {
    p = 'C'; b->ecr_h = -1; b->ecr_fin = g;
  } else if (b->lect_h >= 0 && b->lect_h < g && !b->lect_reg) {
    p = 'C'; dev = DEV_SCPU;
  }
  /* MEM_START : SCU_MEM_WPEND prend SCU_WPEND (écriture vue au cycle suivant) */
  if (b->nscu && !b->scu[0].reg && b->scu[0].ecr && b->scu[0].h <= g) b->scu_latch = 1;
  b->proprio = (uint8_t)p;
  if (b->trace) b->trace(g, p);
  b->mem_dev_latch = dev;
}

static void decide_registres(ScspBus *b)
{
  const int64_t r = b->grille + 4 * b->n + 2;
  if (b->dma_exec && b->dma_debut < r && (b->dma_wr ^ b->dma_dir)) b->reg_dma = 1;
  else if (b->nscu && b->scu[0].reg && b->scu_latch) scu_fait(b, r + 2);   /* RDY à la fin du cycle du port */
  else if (b->ecr_h >= 0 && b->ecr_h < r && b->ecr_reg) {
    b->ecr_h = -1; b->ecr_fin = r; b->reg_scpu = 1;
    /* écriture de DEXE : le registre est écrit à la fin du cycle du port (r + 2) ; DMA_EXEC
       monte au front d'horloge suivant */
    if (b->ecr_dma_mots) { ScspBusDma(b, r + 2, b->ecr_dma_mots, b->ecr_dma_dir); b->ecr_dma_mots = 0; }
  }
  else if (b->lect_h >= 0 && b->lect_h < r && b->lect_reg) { b->lect_dtack = r + 1; b->lect_h = -1; b->reg_scpu = 1; }
  /* REG_START : SCU_REG_RPEND / WPEND prennent la demande (servie au cycle suivant du port) */
  if (b->nscu && b->scu[0].reg && b->scu[0].h <= r) b->scu_latch = 1;
}

static void pas(ScspBus *b)
{
  if (!b->demi) { decide_memoire(b); b->demi = 1; }
  else { decide_registres(b); b->demi = 0; b->n++; }
}

void ScspBusAvance(ScspBus *b, int64_t h)
{
  while (prochaine(b) <= h) pas(b);
}

int64_t ScspBus68kLecture(ScspBus *b, int64_t a, int reg)
{
  ScspBusAvance(b, a);
  b->lect_h = a; b->lect_reg = reg; b->lect_dtack = -1;
  while (b->lect_dtack < 0) pas(b);
  return b->lect_dtack;
}

int64_t ScspBus68kEcriture(ScspBus *b, int64_t a, int reg)
{
  /* les signaux de données d'une écriture tombent un demi-cycle après AS */
  const int64_t c = a + 1;
  int64_t dtack = c + 1;
  ScspBusAvance(b, c);
  /* l'écriture précédente attend encore : prise (et DTACK) au front qui suit son exécution */
  while (b->ecr_h >= 0) { pas(b); if (b->ecr_h < 0) dtack = b->ecr_fin + 1; }
  b->ecr_h = dtack - 1;
  b->ecr_reg = reg;
  return dtack;
}

void ScspBusDmaEcriture(ScspBus *b, uint32_t mots, int dir)
{
  b->ecr_dma_mots = mots;
  b->ecr_dma_dir = dir;
}

void ScspBusDma(ScspBus *b, int64_t h, uint32_t mots, int dir)
{
  b->dma_exec = mots != 0;
  b->dma_wr = 0;
  b->dma_dir = dir;
  b->dma_len = mots;
  b->dma_debut = h;
  b->dma_fin = mots ? -1 : h;
}

int64_t ScspBusScu(ScspBus *b, int64_t h, int ecriture, int reg)
{
  /* La demande est mise en file ; sa fin est calculée sur une copie de l'arbitre menée jusqu'à
     elle : les accès du 68000 à venir, moins prioritaires, ne la retardent pas. */
  ScspBus c;
  int k;
  if (b->nscu == (int)(sizeof b->scu / sizeof b->scu[0])) {   /* file pleine : on sert la tête */
    while (b->nscu == (int)(sizeof b->scu / sizeof b->scu[0])) pas(b);
  }
  k = b->nscu++;
  b->scu[k].h = h; b->scu[k].ecr = (uint8_t)(ecriture != 0); b->scu[k].reg = (uint8_t)(reg != 0);
  c = *b;
  c.trace = NULL; c.trace_scu = NULL;
  while (c.nscu > b->nscu - 1 - k) pas(&c);
  return c.scu_fin;
}
