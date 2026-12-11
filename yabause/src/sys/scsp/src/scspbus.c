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

static int64_t div_bas(int64_t a, int64_t d) { return a >= 0 ? a / d : -((-a + d - 1) / d); }
static int64_t ech_de(int64_t n) { return div_bas(n, 128); }
/* premier cycle n de la mémoire qui commence après h (g > h) */
static int64_t n_apres(const ScspBus *b, int64_t h) { return div_bas(h - b->grille, 4) + 1; }

/* Charge l'occupation de l'échantillon ech : générateur, DSP, et cycles laissés aux autres
   (libre) : ni générateur ni DSP, moins les deux premiers, pris par le rafraîchissement du
   manuel (il passe avant le DMA, la SCU et le 68000 : ce sont toujours les deux premiers). */
static void charge(ScspBus *b, int64_t ech)
{
  int k, r = b->refresh ? 2 : 0;
  if (ech == b->ech) return;
  b->ech = ech;
  if (b->occupation) b->occupation(b->grille + ech * 512, &b->pcm, &b->dsp);
  else memset(&b->pcm, 0, sizeof b->pcm), memset(&b->dsp, 0, sizeof b->dsp);
  for (k = 0; k < 4; k++) {
    uint32_t l = ~(b->pcm.m[k] | b->dsp.m[k]);
    while (r && l) { l &= l - 1; r--; }
    b->libre.m[k] = l;
  }
}

/* Premier cycle libre (pour DMA, SCU, 68000) à partir du cycle n0 */
static int64_t premier_libre(ScspBus *b, int64_t n0)
{
  int garde = 0;
  for (;;) {
    const int64_t ech = ech_de(n0);
    unsigned i = (unsigned)(n0 - ech * 128);
    charge(b, ech);
    while (i < 128) {
      const uint32_t m = b->libre.m[i >> 5] >> (i & 31);
      if (m) return ech * 128 + i + (unsigned)__builtin_ctz(m);
      i = (i | 31) + 1;
    }
    n0 = (ech + 1) * 128;
    if (++garde > 4096) return n0;   /* mémoire toute prise par le générateur et le DSP */
  }
}

/* Saut (accélération, sans effet sur le résultat) : tant que seuls le générateur, le DSP et le
   rafraîchissement agissent et que le 68000 n'attend que la mémoire (pas un registre), les
   cycles qui ne lui sont pas donnés ne changent rien : on passe directement au premier cycle
   libre où une de ses demandes compte, sans dépasser limite (cycles décidés au plus tard à
   cette date). Pas de saut quand une trace est demandée (banc). */
static void saut(ScspBus *b, int64_t limite)
{
  int64_t e = INT64_MAX, n_lim, cible;
  if (b->demi || b->trace || b->dma_exec || b->ecr_dma_mots || b->nscu || b->reg_dma || b->reg_scpu ||
      b->mem_dev_latch != DEV_RIEN || (b->lect_h >= 0 && b->lect_reg) || (b->ecr_h >= 0 && b->ecr_reg)) return;
  if (b->lect_h >= 0) e = b->lect_h;
  if (b->ecr_h >= 0 && b->ecr_h < e) e = b->ecr_h;
  /* un cycle sauté emporte aussi la décision du port des registres (g + 2) : elle doit être
     passée elle aussi (une demande faite après l'appel pourrait la prendre) */
  n_lim = limite == INT64_MAX ? INT64_MAX : n_apres(b, limite - 2);
  if (e == INT64_MAX) cible = n_lim;
  else {
    int64_t n_min = n_apres(b, e);   /* une demande compte au premier front après elle */
    if (n_min < b->n) n_min = b->n;
    cible = premier_libre(b, n_min);
    if (cible > n_lim) cible = n_lim;
  }
  if (cible > b->n) b->n = cible;
}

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
  const int64_t ech = ech_de(n);
  const unsigned i = (unsigned)(n - ech * 128);
  int dev = DEV_RIEN;
  char p = 'R';

  charge(b, ech);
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
  else if (!occupe(&b->libre, i)) p = 'R';   /* rafraîchissement du manuel (3.2) */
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
  saut(b, h);
  while (prochaine(b) <= h) { pas(b); saut(b, h); }
}

/* Rien d'autre que le générateur, le DSP et le rafraîchissement n'agit : ni DMA, ni SCU, ni
   suite d'un cycle servi au 68000 ou au DMA. (Une écriture postée du 68000 en mémoire peut
   attendre.) Les chemins directs ci-dessous sont alors exacts : ils donnent ce que les décisions
   pas à pas donneraient (tests/scsp-bus, deuxième passe de rejeu). */
static int calme(const ScspBus *b)
{
  return !b->trace && !b->dma_exec && !b->ecr_dma_mots && !b->nscu && !b->reg_dma && !b->reg_scpu &&
         b->mem_dev_latch == DEV_RIEN && b->lect_h < 0 && !(b->ecr_h >= 0 && b->ecr_reg);
}

/* Premier cycle n de la mémoire dont la décision (front g) n'est pas encore prise */
static int64_t n_libre_suivant(const ScspBus *b) { return b->n + (b->demi ? 1 : 0); }

int64_t ScspBus68kLecture(ScspBus *b, int64_t a, int reg)
{
  ScspBusAvance(b, a);
  if (calme(b)) {
    if (!reg) {
      /* l'écriture postée en attente passe d'abord, au premier cycle libre après sa prise */
      int64_t n0 = n_apres(b, a), ng;
      if (n0 < n_libre_suivant(b)) n0 = n_libre_suivant(b);
      if (b->ecr_h >= 0) {
        int64_t nw = n_apres(b, b->ecr_h);
        if (nw < n_libre_suivant(b)) nw = n_libre_suivant(b);
        nw = premier_libre(b, nw);
        b->ecr_h = -1; b->ecr_fin = b->grille + 4 * nw;
        if (n0 <= nw) n0 = nw + 1;
      }
      ng = premier_libre(b, n0);
      b->n = ng + 1; b->demi = 0;
      return b->grille + 4 * ng + 4;
    } else if (b->ecr_h < 0) {
      /* port des registres libre : premier front de décision (g + 2) après a */
      int64_t nr = n_apres(b, a - 2);
      if (nr < b->n) nr = b->n;   /* si demi = 1, la décision du port du cycle n est encore à prendre */
      b->n = nr + 1; b->demi = 0;
      return b->grille + 4 * nr + 3;
    }
  }
  b->lect_h = a; b->lect_reg = reg; b->lect_dtack = -1;
  while (b->lect_dtack < 0) { saut(b, INT64_MAX); pas(b); }
  return b->lect_dtack;
}

int64_t ScspBus68kEcriture(ScspBus *b, int64_t a, int reg)
{
  /* les signaux de données d'une écriture tombent un demi-cycle après AS */
  const int64_t c = a + 1;
  int64_t dtack = c + 1;
  ScspBusAvance(b, c);
  /* l'écriture précédente attend encore : prise (et DTACK) au front qui suit son exécution */
  if (b->ecr_h >= 0 && calme(b)) {
    int64_t nw = n_apres(b, b->ecr_h);
    if (nw < n_libre_suivant(b)) nw = n_libre_suivant(b);
    nw = premier_libre(b, nw);
    b->ecr_h = -1; b->ecr_fin = b->grille + 4 * nw;
    b->n = nw; b->demi = 1;   /* décision de la mémoire du cycle nw prise ; reste celle du port */
    if (b->ecr_fin + 1 > dtack) dtack = b->ecr_fin + 1;
  }
  while (b->ecr_h >= 0) { saut(b, INT64_MAX); pas(b); if (b->ecr_h < 0) dtack = b->ecr_fin + 1; }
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

int64_t ScspBusDmaFin(const ScspBus *b)
{
  /* sur une copie : le DMA passe avant la SCU et le 68000, seuls le générateur, le DSP et le
     rafraîchissement le retardent */
  ScspBus c = *b;
  c.trace = NULL; c.trace_scu = NULL;
  c.lect_h = -1;
  long garde = 0;
  while ((c.dma_exec || c.ecr_dma_mots) && garde++ < (1L << 22)) pas(&c);   /* toute la mémoire prise : jamais */
  return c.dma_exec || c.ecr_dma_mots ? c.grille + 4 * c.n : c.dma_fin;
}
