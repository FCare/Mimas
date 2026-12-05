/* Tirage des essais du DSP de la SCU. Chaque essai est déterminé par (catégorie, numéro). */
#ifndef TIRAGE_H
#define TIRAGE_H
#include "essai.h"

enum { CAT_OPERATION, CAT_ALEATOIRE, CAT_MVI, CAT_JMP, CAT_BOUCLE, CAT_DMA, CAT_PROGRAMME, CAT_PORTS, NB_CAT };
static const char *const nom_cat[NB_CAT] = {
  "commandes d'operation (tous les champs)", "instruction quelconque (32 bits au hasard)",
  "MVI (destinations x conditions)", "JMP (conditions, case de retard)", "LPS et BTM",
  "DMA (tous les modes)", "programmes au hasard", "programmes avec ports (arret, pause, pas a pas, lecture)" };
static const uint64_t taille_cat[NB_CAT] = {
  65536ull * 274, 2000000, 16 * 128 * 16 * 4, 128 * 16 * 4 * 4, 200000, 1024 * 64, 2000000, 500000 };

static inline uint32_t limite32(uint64_t *g) {
  static const uint32_t t[] = { 0, 1, 0xFFFFFFFFu, 0x7FFFFFFFu, 0x80000000u, 0x00FFFFFFu, 0xFF000000u, 0x01000000u,
                                0x00010000u, 0x0000FFFFu, 0x80000001u, 2 };
  const uint64_t a = alea(g);
  return (a & 3) ? (uint32_t)(a >> 8) : t[(a >> 8) % 12];
}
static inline uint64_t limite48(uint64_t *g) {
  static const uint64_t t[] = { 0, 1, 0xFFFFFFFFFFFFull, 0x7FFFFFFFFFFFull, 0x800000000000ull, 0x0000FFFFFFFFull,
                                0xFFFF00000000ull, 0x000100000000ull, 0x000080000000ull, 0xFFFF80000000ull };
  const uint64_t a = alea(g);
  if ((a & 3) == 0) return t[(a >> 8) % 10];
  if ((a & 3) == 1) return (uint64_t)(int64_t)(int32_t)limite32(g) & 0xFFFFFFFFFFFFull;
  return alea(g) & 0xFFFFFFFFFFFFull;
}

/* Une commande d'opération tirée au hasard, champs indépendants. */
static inline uint32_t op_hasard(uint64_t *g) {
  const uint64_t a = alea(g);
  uint32_t i = (uint32_t)a & 0x3FFFFFFFu;
  if (a >> 62 == 0) i &= ~0x03800000u;     /* souvent sans bus X */
  if ((a >> 60 & 3) == 0) i &= ~0x000E0000u;
  if ((a >> 58 & 3) == 0) i &= ~0x00003000u;
  return i;
}

/* Une instruction pour les programmes au hasard ; les sauts visent le voisinage de pc. */
static inline uint32_t instr_hasard(uint64_t *g, int pc, int etendue) {
  const uint64_t a = alea(g);
  const unsigned k = (unsigned)(a % 100);
  const uint32_t cible = (uint32_t)(pc + (int)((a >> 8) % (unsigned)(etendue + 2))) & 0xFF;
  if (k < 52) return op_hasard(g);
  if (k < 67) {   /* MVI */
    uint32_t i = 0x80000000u | ((uint32_t)alea(g) & 0x3FFFFFFFu);
    if (((i >> 26) & 15) == 12) i = (i & ~0x7Fu & ~0x1F80u) | cible | (i & 0x02000000u ? 0 : 0);
    if (((i >> 26) & 15) == 12 && !(i & 0x02000000u)) i &= 0xFE0000FFu | 0x80000000u | (12u << 26);
    if (((i >> 26) & 15) == 10 && (a >> 40 & 3)) i = (i & ~0x1FFFFFFu) | (i & 0x02000000u) | ((a >> 44) & 7);
    return i;
  }
  if (k < 75) return 0xD0000000u | ((uint32_t)alea(g) & 0x03F80000u) | cible;
  if (k < 83) {   /* DMA : comptes courts le plus souvent */
    uint32_t i = 0xC0000000u | ((uint32_t)alea(g) & 0x0003FFFFu);
    if (a >> 50 & 7) i = (i & ~0xFFu) | ((i & 0x2000u) ? (i & 7) : (1 + ((a >> 53) & 7)));
    return i;
  }
  if (k < 89) return (a >> 30 & 1) ? 0xE8000000u : 0xE0000000u;
  if (k < 91) return (a >> 30 & 1) ? I_END : I_ENDI;
  return (uint32_t)alea(g);
}

static inline void tirer(int cat, uint64_t n, Essai *e) {
  uint64_t g = mel((uint64_t)cat * 0x1234567ull + 99, n);
  int i, j, pc;
  memset(e, 0, sizeof *e);
  for (i = 0; i < 256; i++) e->depart.prog[i] = I_END;
  for (i = 0; i < 4; i++) for (j = 0; j < 64; j++) e->depart.md[i][j] = limite32(&g);
  e->depart.r.ac = limite48(&g); e->depart.r.p = limite48(&g);
  e->depart.r.rx = limite32(&g); e->depart.r.ry = limite32(&g);
  for (i = 0; i < 4; i++) e->depart.r.ct[i] = (uint8_t)(alea(&g) & 63);
  e->depart.r.top = (uint8_t)alea(&g);
  e->depart.r.lop = (uint16_t)(alea(&g) % 5);
  { const uint64_t a = alea(&g); e->depart.r.s = a & 1; e->depart.r.z = a >> 1 & 1; e->depart.r.c = a >> 2 & 1; e->depart.r.v = a >> 3 & 1; }
  pc = (int)(alea(&g) & 0xFF);
  if ((alea(&g) & 7) == 0) pc = 0xF8 + (int)(alea(&g) & 7);
  e->depart.r.pc = (uint8_t)pc;
  e->latence = (int)(alea(&g) % 4); e->fin = (int)(alea(&g) % 4);
  e->maxc = 400;
  e->lecture_a = e->arret_a = e->pause_a = e->reprise_a = -1;
  e->graine_bus = (uint32_t)alea(&g);
#define P(k) e->depart.prog[(pc + (k)) & 0xFF]
  switch (cat) {
    case CAT_OPERATION: {
      const uint32_t haut = (uint32_t)(n / 274), bas = (uint32_t)(n % 274);
      const uint32_t r = (uint32_t)alea(&g);
      uint32_t ins = ((haut >> 12) & 15) << 26 | ((haut >> 9) & 7) << 23 | ((haut >> 6) & 7) << 20 |
                     ((haut >> 3) & 7) << 17 | (haut & 7) << 14;
      if (bas == 0) ins |= (r & 1) ? (r & 0xFFF) : 0;
      else if (bas == 1) ins |= 2u << 12 | ((r & 1) ? (r & 0xFFF) : 0);
      else if (bas < 18) ins |= 1u << 12 | (bas - 2) << 8 | ((r >> 4) & 0xFF);
      else ins |= 3u << 12 | ((bas - 18) >> 4) << 8 | ((bas - 18) & 15) | ((r & 1) ? (r & 0xF0) : 0);
      P(0) = ins;
      break;
    }
    case CAT_ALEATOIRE:
      P(0) = (uint32_t)alea(&g);
      if (alea(&g) & 1) P(1) = op_hasard(&g);
      e->depart.r.lop = (uint16_t)(alea(&g) % 4);
      break;
    case CAT_MVI: {
      const uint32_t dst = (uint32_t)(n & 15), cond = (uint32_t)(n >> 4 & 127), dr = (uint32_t)(n >> 11 & 15);
      uint32_t ins = 0x80000000u | dst << 26 | cond << 19 | ((uint32_t)alea(&g) & 0x7FFFF);
      e->depart.r.s = dr & 1; e->depart.r.z = dr >> 1 & 1; e->depart.r.c = dr >> 2 & 1;
      if (dst == 12) ins = (ins & ~0xFFu) | ((pc + 3 + (alea(&g) & 3)) & 0xFF);
      if (dr & 8) { P(0) = 0xC0000303u; P(1) = ins; P(2) = op_hasard(&g); e->latence = 3; }   /* DMA en cours : T0 = 1 */
      else { P(0) = ins; P(1) = op_hasard(&g); }
      break;
    }
    case CAT_JMP: {
      const uint32_t cond = (uint32_t)(n & 127), dr = (uint32_t)(n >> 7 & 15), cr = (uint32_t)(n >> 11 & 3);
      const uint32_t cible = (pc + 4 + (alea(&g) & 7)) & 0xFF;
      const uint32_t ins = 0xD0000000u | cond << 19 | cible | ((alea(&g) & 1) ? ((uint32_t)alea(&g) & 0x7FF00) : 0);
      int k = 0;
      e->depart.r.s = dr & 1; e->depart.r.z = dr >> 1 & 1; e->depart.r.c = dr >> 2 & 1;
      if (dr & 8) { P(k++) = 0xC0000303u; e->latence = 3; }
      P(k++) = ins;
      if (cr == 0) P(k) = 0;
      else if (cr == 1) P(k) = I_END;
      else if (cr == 2) P(k) = 0xD0000000u | ((pc + 14) & 0xFF);       /* saut dans la case de retard */
      else P(k) = op_hasard(&g);
      P(k + 1) = op_hasard(&g);
      e->depart.prog[cible] = op_hasard(&g);
      break;
    }
    case CAT_BOUCLE: {
      static const uint16_t lops[] = { 0, 1, 2, 3, 5, 9, 0xFFF, 0x800, 64, 130 };
      const uint64_t a = alea(&g);
      e->depart.r.lop = lops[a % 10];
      e->maxc = 20000;
      if (n & 1) {            /* LPS suivi d'une instruction quelconque */
        P(0) = 0xE8000000u;
        P(1) = (a >> 8 & 3) ? op_hasard(&g) : instr_hasard(&g, pc, 4);
        P(2) = op_hasard(&g);
      } else {                /* boucle TOP ... BTM */
        const int corps = 1 + (int)(a >> 8 & 3);
        e->depart.r.top = (uint8_t)(pc + (int)(a >> 12 & 1));
        for (i = 0; i < corps; i++) P(i) = op_hasard(&g);
        P(corps) = 0xE0000000u;
        P(corps + 1) = (a >> 16 & 1) ? op_hasard(&g) : 0;
        if (a >> 20 & 1) P(0) = 0x80000000u | 10u << 26 | (uint32_t)(a >> 24 & 7);   /* MVI n,LOP en tête */
      }
      break;
    }
    case CAT_DMA: {
      const uint32_t champs = (uint32_t)(n & 1023), v = (uint32_t)(n >> 10 & 63);
      static const uint8_t comptes[] = { 1, 2, 3, 5, 0, 255, 64, 70 };
      uint32_t ins = 0xC0000000u | champs << 8;
      if (ins & 0x2000u) {
        ins |= v & 7;
        e->depart.md[v & 3][e->depart.r.ct[v & 3]] = (alea(&g) & 0xFFFFFF00u) | comptes[v >> 3 & 7];
      } else ins |= comptes[v >> 3 & 7];
      e->maxc = 4000;
      P(0) = ins;
      if (v & 1) {            /* le programme continue pendant le transfert */
        for (i = 1; i < 6; i++) P(i) = instr_hasard(&g, pc, 8);
      } else if (v & 2) {     /* chargement de programme : MVI vers PC juste après */
        P(1) = 0x80000000u | 12u << 26 | ((pc + 2) & 0xFF);
        P(2) = 0;
      }
      break;
    }
    default: {
      const int nb = 2 + (int)(alea(&g) % 29);
      for (i = 0; i < nb; i++) P(i) = instr_hasard(&g, pc, nb);
      e->maxc = 3000;
      if (cat == CAT_PORTS) {
        const uint64_t a = alea(&g);
        if (a & 1) e->lecture_a = 4 + (int)(a >> 8 & 63);
        if (a & 2) e->arret_a = 5 + (int)(a >> 16 & 127);
        if (a & 4) { e->pause_a = 5 + (int)(a >> 24 & 63); if (a & 8) e->reprise_a = e->pause_a + 1 + (int)(a >> 32 & 63); }
        if ((a >> 4 & 7) == 0) e->pas_a_pas = 1;
      }
      break;
    }
  }
#undef P
  {   /* adresses de DMA : RAM haute, bus B ou bus A, tirées à part pour ne pas déplacer le reste */
    uint64_t g2 = mel(0xADD0ull + (uint64_t)cat, n);
    static const uint32_t bases[] = { 0x06000000u, 0x06080000u, 0x05A00000u, 0x05C00000u, 0x05E00000u, 0x02000000u, 0x05800000u, 0x04000000u };
    e->ra0 = (bases[alea(&g2) % 8] + (uint32_t)(alea(&g2) & 0xFFFC)) >> 2;
    e->wa0 = (bases[alea(&g2) % 5] + (uint32_t)(alea(&g2) & 0xFFFC)) >> 2;
  }
}
#endif
