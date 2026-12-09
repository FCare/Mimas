/* Banc de test du jeu d'instructions SH-2 : l'interpréteur testé contre le modèle de référence.

   Pour chacun des 65 536 codes de 16 bits, dans chaque contexte (seul, puis dans la case de
   retard de chaque branchement retardé), on tire plusieurs états de départ (valeurs limites
   et aléatoires), on exécute un pas des deux côtés sur la même mémoire, et on compare tout :
   R0-R15, SR, GBR, VBR, MACH, MACL, PR, PC, la suite des accès mémoire (sens, taille,
   adresse, valeur) et le nombre de cycles.

   Les écarts sont regroupés par contexte, classe d'instruction et liste des champs qui
   diffèrent, avec un exemple complet par groupe. Les écarts de cycles sont comptés à part.

   Une empreinte de tous les résultats de l'interpréteur testé est affichée à la fin : deux
   constructions qui donnent la même empreinte se comportent de façon identique sur tous
   les tests (utile pour vérifier qu'une optimisation ne change rien).

   Voir LISEZMOI.md pour l'usage. */
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dut.h"
#include "sh2ref.h"

/* ---------------------------------------------------------------- tirages -------- */

typedef struct { uint64_t s; } Rng;

static uint64_t mix64(uint64_t z) {
  z += 0x9E3779B97F4A7C15ull;
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
  return z ^ (z >> 31);
}
static uint32_t rnd(Rng *r) { r->s += 0x9E3779B97F4A7C15ull; return (uint32_t)(mix64(r->s) >> 16); }
static uint32_t rnd_below(Rng *r, uint32_t n) { return rnd(r) % n; }

static const uint32_t limits[] = {
  0x00000000, 0x00000001, 0x00000002, 0x0000007F, 0x00000080, 0x000000FF, 0x00000100,
  0x00007FFF, 0x00008000, 0x0000FFFF, 0x00010000, 0x7FFFFFFF, 0x80000000, 0x80000001,
  0xFFFFFFFE, 0xFFFFFFFF, 0xFFFF8000, 0xFFFFFF80, 0x7FFF0000, 0x00FF00FF, 0x55555555,
  0xAAAAAAAA, 0x40000000, 0xC0000000
};
#define NLIMITS (sizeof(limits) / sizeof(limits[0]))

static uint32_t pick(Rng *r) {
  const uint32_t p = rnd_below(r, 100);
  if (p < 35) return limits[rnd_below(r, NLIMITS)];
  if (p < 45) return rnd_below(r, 512) - 256; /* petites valeurs, des deux signes */
  return rnd(r);
}

/* ---------------------------------------------------------------- mémoire de test - */

/* Mémoire plate de 4 Go : le contenu de départ est une fonction de l'adresse et d'une
   graine. S'y superposent le code du test, quelques octets posés par le test (pile de
   RTE), puis les écritures faites pendant le pas. La zone 0x2xxxxxxx double la zone
   0x0xxxxxxx, comme sur le SH7604 (accès sans cache). */
typedef struct { uint32_t addr; uint8_t val; } ByteAt;
typedef struct { uint8_t kind, size; uint32_t addr, val; } Access; /* kind : 'R', 'W' */
typedef struct {
  Access a[48];
  int n, overflow;
  int fetches;
  int misaligned, wrote_code;
} Log;

static uint32_t mem_seed;
static int mem_limit_mode;
static ByteAt code_bytes[32]; static int n_code;
static ByteAt poke_bytes[32]; static int n_poke;
static ByteAt written[256]; static int n_written;
static uint32_t code_lo, code_hi; /* zone du programme, pour repérer une écriture dans le code */
static Log *cur_log;

/* Mode séquence : la mémoire de test est un petit programme et sa RAM de données (plus bas). */
static int seq_mode;
static uint32_t seq_read(uint32_t addr, int size);
static void seq_write(uint32_t addr, int size, uint32_t v);

static uint32_t canon(uint32_t addr) { return ((addr >> 29) == 1) ? (addr & 0x1FFFFFFFu) : addr; }

static uint8_t base_byte(uint32_t addr) {
  uint32_t w = (uint32_t)mix64(((uint64_t)mem_seed << 32) | (addr >> 2));
  if (mem_limit_mode && (w & 0x300) == 0) w = limits[(w >> 10) % NLIMITS];
  return (uint8_t)(w >> (8 * (3 - (addr & 3))));
}

static uint8_t mem_byte(uint32_t addr) {
  int i;
  for (i = n_written - 1; i >= 0; i--) if (written[i].addr == addr) return written[i].val;
  for (i = 0; i < n_poke; i++) if (poke_bytes[i].addr == addr) return poke_bytes[i].val;
  for (i = 0; i < n_code; i++) if (code_bytes[i].addr == addr) return code_bytes[i].val;
  return base_byte(addr);
}

static void log_access(uint8_t kind, int size, uint32_t addr, uint32_t val) {
  Log *l = cur_log;
  if (!l) return;
  if ((size == 2 && (addr & 1)) || (size == 4 && (addr & 3))) l->misaligned = 1;
  if (l->n < (int)(sizeof(l->a) / sizeof(l->a[0]))) {
    l->a[l->n].kind = kind; l->a[l->n].size = (uint8_t)size; l->a[l->n].addr = addr; l->a[l->n].val = val;
    l->n++;
  } else l->overflow = 1;
}

uint32_t tm_read(uint32_t addr, int size) {
  uint32_t v = 0;
  int i;
  if (seq_mode) return seq_read(addr, size);
  addr = canon(addr);
  for (i = 0; i < size; i++) v = (v << 8) | mem_byte(canon(addr + (uint32_t)i));
  log_access('R', size, addr, v);
  return v;
}

void tm_write(uint32_t addr, int size, uint32_t value) {
  int i;
  if (seq_mode) { seq_write(addr, size, value); return; }
  addr = canon(addr);
  if (size < 4) value &= (1u << (8 * size)) - 1;
  for (i = 0; i < size; i++) {
    const uint32_t a = canon(addr + (uint32_t)i);
    if (a >= code_lo && a < code_hi && cur_log) cur_log->wrote_code = 1;
    if (n_written < (int)(sizeof(written) / sizeof(written[0]))) {
      written[n_written].addr = a;
      written[n_written].val = (uint8_t)(value >> (8 * (size - 1 - i)));
      n_written++;
    } else if (cur_log) cur_log->overflow = 1;
  }
  log_access('W', size, addr, value);
}

uint16_t tm_fetch(uint32_t addr) {
  if (seq_mode) return (uint16_t)seq_read(addr, 2);
  addr = canon(addr);
  if (cur_log) cur_log->fetches++;
  return (uint16_t)((mem_byte(addr) << 8) | mem_byte(canon(addr + 1)));
}

static void put_code(uint32_t addr, uint16_t op) {
  addr = canon(addr);
  code_bytes[n_code].addr = addr; code_bytes[n_code++].val = (uint8_t)(op >> 8);
  code_bytes[n_code].addr = addr + 1; code_bytes[n_code++].val = (uint8_t)op;
}
static void poke_long(uint32_t addr, uint32_t v) {
  int i;
  for (i = 0; i < 4; i++) { poke_bytes[n_poke].addr = canon(addr + (uint32_t)i); poke_bytes[n_poke++].val = (uint8_t)(v >> (8 * (3 - i))); }
}

static uint32_t ref_read(void *bus, uint32_t a, int size) { (void)bus; return tm_read(a, size); }
static void ref_write(void *bus, uint32_t a, int size, uint32_t v) { (void)bus; tm_write(a, size, v); }
static uint16_t ref_fetch(void *bus, uint32_t a) { (void)bus; return tm_fetch(a); }

/* ---------------------------------------------------------------- contextes ------ */

enum { M_ALONE, M_BRA, M_BSR, M_JMP, M_JSR, M_RTS, M_BRAF, M_BSRF, M_BTS, M_BFS, M_RTE, M_COUNT };
static const char *const mode_names[M_COUNT] = {
  "seul", "case de BRA", "case de BSR", "case de JMP", "case de JSR", "case de RTS",
  "case de BRAF", "case de BSRF", "case de BT/S", "case de BF/S", "case de RTE"
};

/* Zones où Kronos accepte du code : RAM haute, RAM basse, et leurs doubles sans cache. */
static const uint32_t code_bases[] = { 0x06000000, 0x00200000, 0x26000000, 0x20200000 };

#define FILL_SLOT 0x7101   /* ADD #1,R1 : rend visible l'exécution de la case de retard */
#define FILL_TARGET 0x7201 /* ADD #1,R2 : rend visible une instruction exécutée en trop à la destination */
#define NOP 0x0009

typedef struct {
  Sh2RefRegs g0;
  uint16_t op;
  int mode;
} Case;

/* Construit l'état de départ et le programme. aligned : registres multiples de 4, pour
   que les accès sur mot et mot long tombent sur des adresses valides. */
static void build_case(Case *t, Rng *r, uint16_t op, int mode, int aligned) {
  Sh2RefRegs *g = &t->g0;
  const unsigned n = (op >> 8) & 0xF, m = (op >> 4) & 0xF;
  uint32_t pc, target, p;
  unsigned j;
  int i;

  t->op = op; t->mode = mode;
  for (i = 0; i < 16; i++) g->r[i] = pick(r);
  p = rnd_below(r, 100);
  if (p < 10) g->r[n] = g->r[m];
  else if (p < 15) g->r[n] = g->r[m] + 1;
  else if (p < 20) g->r[n] = g->r[m] - 1;
  g->sr = rnd(r) & SH2REF_SR_MASK;
  g->gbr = pick(r); g->vbr = pick(r); g->pr = pick(r); g->mach = pick(r); g->macl = pick(r);
  if (aligned) {
    for (i = 0; i < 16; i++) g->r[i] &= ~3u;
    g->gbr &= ~3u; g->vbr &= ~3u; g->pr &= ~1u;
  }
  mem_seed = rnd(r);
  mem_limit_mode = rnd_below(r, 3) == 0;

  pc = code_bases[rnd_below(r, 4)] + 0x1000 + (rnd(r) & 0xFDFFE);
  g->pc = pc;
  n_code = 0; n_poke = 0;
  code_lo = canon(pc) - 0x10; code_hi = canon(pc) + 0x220;

  if (mode == M_ALONE) {
    put_code(pc, op);
    put_code(pc + 2, FILL_SLOT);
    put_code(pc + 4, NOP);
    return;
  }
  /* Le code testé est dans la case de retard d'un branchement vers `target`. */
  target = pc + 4 + 2 * (8 + rnd_below(r, 100));
  j = rnd_below(r, 15); /* registre d'adresse du branchement, hors R15 */
  switch (mode) {
    case M_BRA: put_code(pc, (uint16_t)(0xA000 | (((target - (pc + 4)) >> 1) & 0xFFF))); break;
    case M_BSR: put_code(pc, (uint16_t)(0xB000 | (((target - (pc + 4)) >> 1) & 0xFFF))); break;
    case M_JMP: put_code(pc, (uint16_t)(0x402B | (j << 8))); g->r[j] = target; break;
    case M_JSR: put_code(pc, (uint16_t)(0x400B | (j << 8))); g->r[j] = target; break;
    case M_RTS: put_code(pc, 0x000B); g->pr = target; break;
    case M_BRAF: put_code(pc, (uint16_t)(0x0023 | (j << 8))); g->r[j] = target - (pc + 4); break;
    case M_BSRF: put_code(pc, (uint16_t)(0x0003 | (j << 8))); g->r[j] = target - (pc + 4); break;
    case M_BTS: put_code(pc, (uint16_t)(0x8D00 | (((target - (pc + 4)) >> 1) & 0xFF))); g->sr |= SH2REF_SR_T; break;
    case M_BFS: put_code(pc, (uint16_t)(0x8F00 | (((target - (pc + 4)) >> 1) & 0xFF))); g->sr &= ~SH2REF_SR_T; break;
    case M_RTE:
      put_code(pc, 0x002B);
      g->r[15] &= ~3u;
      poke_long(g->r[15], target);
      poke_long(g->r[15] + 4, rnd(r)); /* SR dépilé : 32 bits quelconques, seuls 0x3F3 doivent rester */
      break;
    default: break;
  }
  put_code(pc + 2, op);
  put_code(pc + 4, NOP);
  put_code(target, FILL_TARGET);
  put_code(target + 2, NOP);
}

/* ---------------------------------------------------------------- exécution ------ */

typedef struct {
  Sh2RefRegs g;
  Log log;
  int cycles;           /* interpréteur testé : cycles consommés */
  int cyc_min, cyc_max; /* référence : intervalle du manuel ; -1 : non donné */
  int event;
  int ambiguous;        /* référence : le manuel ne tranche pas ce cas */
  /* Référence seulement : état après la première instruction quand elle retient les
     interruptions et qu'une seconde a donc été exécutée dans le même pas. */
  int has_first;
  Sh2RefRegs first_g;
  int first_log_n, first_min, first_max;
} Result;

/* Attente d'une lecture mémoire (manuel de programmation SH-1/SH-2, 7.5 et table 7.2) : la
   donnée n'arrive dans le registre qu'à l'étage WB, et l'instruction qui suit immédiatement et
   lit ce registre attend un état. ref_load_dest : registre général chargé par une lecture
   (MOV.B/W/L de la mémoire, adresses PC et GBR comprises, et STS MACH/MACL,Rn), -1 sinon.
   ref_reads : l'instruction lit-elle Rd ? Seules les instructions que le banc place après le
   code testé sont décodées (ADD #imm,Rn, NOP) ; le décodage complet est celui de Kronos
   (sh2LoadUse, sh2_opcodes.c), vérifié par les jeux et par MiSTer (outils/temps-sh7604/scu,
   prog_charge.S). */
static int ref_load_dest(uint16_t op) {
  const int n = (op >> 8) & 15;
  switch (op >> 12) {
    case 0x0: if ((op & 0xF) >= 0xC && (op & 0xF) <= 0xE) return n;            /* MOV @(R0,Rm),Rn */
              if ((op & 0xEF) == 0x0A) return n;                                 /* STS MACH/MACL,Rn */
              return -1;
    case 0x5: case 0x9: case 0xD: return n;                                    /* @(disp,Rm), @(disp,PC) */
    case 0x6: return ((op & 0xF) <= 2 || ((op & 0xF) >= 4 && (op & 0xF) <= 6)) ? n : -1;
    case 0x8: return (n == 4 || n == 5) ? 0 : -1;                              /* MOV @(disp,Rm),R0 */
    case 0xC: return (n >= 4 && n <= 6) ? 0 : -1;                              /* MOV @(disp,GBR),R0 */
    default: return -1;
  }
}
static int ref_reads(uint16_t op, int d) {
  if ((op >> 12) == 0x7) return ((op >> 8) & 15) == d;                         /* ADD #imm,Rn */
  return 0;                                                                    /* NOP */
}

static int ref_delayed(uint16_t op) {   /* branchement à case de retard : la case est exécutée dans le même pas */
  switch (op >> 12) {
    case 0xA: case 0xB: return 1;                                              /* BRA, BSR */
    case 0x8: return ((op >> 8) & 0xF) == 0xD || ((op >> 8) & 0xF) == 0xF;     /* BT/S, BF/S */
    case 0x0: return (op & 0xFF) == 0x03 || (op & 0xFF) == 0x23 || op == 0x000B || op == 0x002B;   /* BSRF, BRAF, RTS, RTE */
    case 0x4: return (op & 0xFF) == 0x0B || (op & 0xFF) == 0x2B;               /* JSR, JMP */
    default: return 0;
  }
}

static void run_ref(const Case *t, Result *res) {
  Sh2Ref c;
  int steps = 0, cmin = 0, cmax = 0;
  memset(&c, 0, sizeof(c));
  c.g = t->g0;
  c.read = ref_read; c.write = ref_write; c.fetch = ref_fetch;
  memset(&res->log, 0, sizeof(res->log));
  n_written = 0;
  cur_log = &res->log;
  res->event = SH2REF_EV_NONE;
  res->has_first = 0;
  res->ambiguous = 0;
  /* Une instruction qui retient les interruptions est indivisible de la suivante : le
     processeur ne peut pas s'arrêter entre les deux, l'interpréteur testé non plus. */
  do {
    const uint16_t op0 = tm_fetch(c.g.pc), op = ref_delayed(op0) ? tm_fetch(c.g.pc + 2) : op0;
    sh2ref_step(&c);
    if (c.cycles_min < 0 || cmin < 0) cmin = cmax = -1; else { cmin += c.cycles_min; cmax += c.cycles_max; }
    if (cmin >= 0 && c.event == SH2REF_EV_NONE && ref_load_dest(op) >= 0 && ref_reads(tm_fetch(c.g.pc), ref_load_dest(op))) { cmin++; cmax++; }
    if (c.ambiguous) res->ambiguous = 1;
    if (c.event != SH2REF_EV_NONE) res->event = c.event;
    if (steps == 0 && c.int_inhibit && c.event == SH2REF_EV_NONE) {
      res->has_first = 1; res->first_g = c.g; res->first_log_n = res->log.n; res->first_min = cmin; res->first_max = cmax;
    }
    steps++;
  } while (c.int_inhibit && c.event == SH2REF_EV_NONE && steps < 16);
  cur_log = NULL;
  res->g = c.g;
  /* Pendant le sommeil le PC n'est pas observable : seule compte l'adresse de retour
     empilée au réveil (l'instruction qui suit SLEEP). Le listing du manuel laisse son PC
     deux octets plus bas que la convention de Kronos, qui reste sur le SLEEP et avance au
     réveil ; on compare dans la convention de Kronos. */
  if (res->event == SH2REF_EV_SLEEP) res->g.pc += 2;
  res->cyc_min = cmin; res->cyc_max = cmax;
}

static void run_dut(const Case *t, Result *res) {
  int i;
  memset(&res->log, 0, sizeof(res->log));
  n_written = 0;
  for (i = 0; i < n_code; i += 2) dut_invalidate(code_bytes[i].addr, 2);
  dut_set(&t->g0);
  cur_log = &res->log;
  res->cycles = (int)dut_run(1);
  cur_log = NULL;
  dut_get(&res->g);
  res->event = 0;
}

/* ---------------------------------------------------------------- comparaison ---- */

enum { F_R0 = 0, F_SR = 16, F_GBR, F_VBR, F_MACH, F_MACL, F_PR, F_PC, F_MEM, F_INHIBIT, F_COUNT };
static const char *const field_names[F_COUNT] = {
  "R0", "R1", "R2", "R3", "R4", "R5", "R6", "R7", "R8", "R9", "R10", "R11", "R12", "R13", "R14", "R15",
  "SR", "GBR", "VBR", "MACH", "MACL", "PR", "PC", "mémoire",
  "interruptions non retenues après l'instruction (arrêt possible avant la suivante)"
};

static uint32_t reg_field(const Sh2RefRegs *g, int f) {
  if (f < 16) return g->r[f];
  switch (f) {
    case F_SR: return g->sr; case F_GBR: return g->gbr; case F_VBR: return g->vbr;
    case F_MACH: return g->mach; case F_MACL: return g->macl; case F_PR: return g->pr;
    default: return g->pc;
  }
}

static int logs_differ(const Log *a, const Log *b) {
  if (a->n != b->n || a->overflow || b->overflow) return 1;
  return memcmp(a->a, b->a, sizeof(Access) * (size_t)a->n) != 0;
}

static uint32_t diff_mask(const Result *ref, const Result *dut) {
  uint32_t mask = 0;
  int f;
  for (f = 0; f < F_MEM; f++) if (reg_field(&ref->g, f) != reg_field(&dut->g, f)) mask |= 1u << f;
  if (logs_differ(&ref->log, &dut->log)) mask |= 1u << F_MEM;
  if (mask && ref->has_first) {
    /* L'interpréteur s'est peut-être arrêté juste après la première instruction, sans
       retenir les interruptions : c'est alors le seul écart. */
    int same = dut->log.n == ref->first_log_n && !dut->log.overflow &&
               memcmp(dut->log.a, ref->log.a, sizeof(Access) * (size_t)dut->log.n) == 0;
    for (f = 0; f < F_MEM && same; f++) if (reg_field(&ref->first_g, f) != reg_field(&dut->g, f)) same = 0;
    if (same) return 1u << F_INHIBIT;
  }
  return mask;
}

typedef struct {
  int mode, cls, amb;
  uint32_t mask;
  long count;
  Case first; Result ref, dut;
  uint32_t first_seed; int first_limit;
  ByteAt first_poke[32]; int first_npoke;
} Group;

typedef struct { int mode, cls, ref_cycles, ref_max, dut_cycles; long count; uint16_t first_op; } CycleGroup;

static Group *groups; static int n_groups, cap_groups;
static CycleGroup *cgroups; static int n_cgroups, cap_cgroups;

static void mask_text(uint32_t mask, char *buf, size_t len) {
  int f;
  size_t used = 0;
  buf[0] = 0;
  for (f = 0; f < F_COUNT; f++)
    if (mask & (1u << f)) used += (size_t)snprintf(buf + used, used < len ? len - used : 0, "%s%s", used ? "," : "", field_names[f]);
}

static void record_diff(const Case *t, const Result *ref, const Result *dut, uint32_t mask) {
  const int amb = ref->ambiguous;
  const int cls = sh2ref_class(t->op);
  int i;
  for (i = 0; i < n_groups; i++)
    if (groups[i].mode == t->mode && groups[i].cls == cls && groups[i].mask == mask && groups[i].amb == amb) { groups[i].count++; return; }
  if (n_groups == cap_groups) { cap_groups = cap_groups ? cap_groups * 2 : 64; groups = realloc(groups, sizeof(Group) * (size_t)cap_groups); }
  groups[n_groups].mode = t->mode; groups[n_groups].cls = cls; groups[n_groups].mask = mask; groups[n_groups].count = 1; groups[n_groups].amb = amb;
  groups[n_groups].first = *t; groups[n_groups].ref = *ref; groups[n_groups].dut = *dut;
  groups[n_groups].first_seed = mem_seed; groups[n_groups].first_limit = mem_limit_mode;
  memcpy(groups[n_groups].first_poke, poke_bytes, sizeof(poke_bytes)); groups[n_groups].first_npoke = n_poke;
  n_groups++;
}

static void record_cycles(const Case *t, int ref_cycles, int ref_max, int dut_cycles) {
  const int cls = sh2ref_class(t->op);
  int i;
  for (i = 0; i < n_cgroups; i++)
    if (cgroups[i].mode == t->mode && cgroups[i].cls == cls && cgroups[i].ref_cycles == ref_cycles && cgroups[i].dut_cycles == dut_cycles) { cgroups[i].count++; return; }
  if (n_cgroups == cap_cgroups) { cap_cgroups = cap_cgroups ? cap_cgroups * 2 : 64; cgroups = realloc(cgroups, sizeof(CycleGroup) * (size_t)cap_cgroups); }
  cgroups[n_cgroups].mode = t->mode; cgroups[n_cgroups].cls = cls; cgroups[n_cgroups].ref_cycles = ref_cycles; cgroups[n_cgroups].ref_max = ref_max;
  cgroups[n_cgroups].dut_cycles = dut_cycles; cgroups[n_cgroups].count = 1; cgroups[n_cgroups].first_op = t->op;
  n_cgroups++;
}

static void print_log(const char *who, const Log *l) {
  int i;
  printf("      accès %s :", who);
  if (l->n == 0) printf(" aucun");
  for (i = 0; i < l->n; i++)
    printf(" %s%d @%08X=%0*X", l->a[i].kind == 'R' ? "lit" : "écrit", l->a[i].size * 8, l->a[i].addr, l->a[i].size * 2, l->a[i].val);
  printf("\n");
}

/* Affiche les groupes gr[0..n-1], qui ne diffèrent que par le contexte : une ligne pour la
   classe et les champs, le nombre de cas par contexte, et l'exemple du premier contexte. */
static void print_groups(const Group *gr, int n) {
  char fields[256];
  const Sh2RefRegs *g = &gr->first.g0;
  long total = 0;
  int f, i;
  mask_text(gr->mask, fields, sizeof(fields));
  for (i = 0; i < n; i++) total += gr[i].count;
  printf("  %-22s champs : %s  (%ld cas)\n", sh2ref_class_name(gr->cls), fields, total);
  printf("    contextes :");
  for (i = 0; i < n; i++) printf(" %s %ld%s", mode_names[gr[i].mode], gr[i].count, i + 1 < n ? " ;" : "");
  printf("\n    exemple [%s] : code %04X à PC=%08X  SR=%03X GBR=%08X VBR=%08X MACH=%08X MACL=%08X PR=%08X\n",
         mode_names[gr->mode], gr->first.op, g->pc, g->sr, g->gbr, g->vbr, g->mach, g->macl, g->pr);
  printf("      R0-7  %08X %08X %08X %08X %08X %08X %08X %08X\n", g->r[0], g->r[1], g->r[2], g->r[3], g->r[4], g->r[5], g->r[6], g->r[7]);
  printf("      R8-15 %08X %08X %08X %08X %08X %08X %08X %08X\n", g->r[8], g->r[9], g->r[10], g->r[11], g->r[12], g->r[13], g->r[14], g->r[15]);
  for (f = 0; f < F_MEM; f++)
    if (gr->mask & (1u << f))
      printf("      %-5s attendu %08X, obtenu %08X\n", field_names[f], reg_field(&gr->ref.g, f), reg_field(&gr->dut.g, f));
  if (gr->mask & (1u << F_MEM)) { print_log("attendus", &gr->ref.log); print_log("obtenus ", &gr->dut.log); }
}

/* Affiche tous les groupes triés, en réunissant ceux de même classe et mêmes champs. */
static int print_all_groups(int amb) {
  int i = 0, lines = 0;
  while (i < n_groups) {
    int j = i + 1;
    if (groups[i].amb != amb) { i++; continue; }
    while (j < n_groups && groups[j].amb == amb && groups[j].cls == groups[i].cls && groups[j].mask == groups[i].mask) j++;
    print_groups(&groups[i], j - i);
    lines++;
    i = j;
  }
  return lines;
}

/* ---------------------------------------------------------------- empreinte ------ */

static uint64_t fingerprint = 0xCBF29CE484222325ull;
static void fp_u32(uint32_t v) {
  int i;
  for (i = 0; i < 4; i++) { fingerprint ^= (v >> (8 * i)) & 0xFF; fingerprint *= 0x100000001B3ull; }
}
static void fp_result(const Result *r) {
  int f, i;
  for (f = 0; f < F_MEM; f++) fp_u32(reg_field(&r->g, f));
  fp_u32((uint32_t)r->cycles);
  fp_u32((uint32_t)r->log.n);
  for (i = 0; i < r->log.n; i++) { fp_u32(((uint32_t)r->log.a[i].kind << 8) | r->log.a[i].size); fp_u32(r->log.a[i].addr); fp_u32(r->log.a[i].val); }
}

/* ---------------------------------------------------------------- séquences ------ */

/* Programmes de plusieurs instructions (code droit, boucles de décompte, boucles d'attente
   sur une case mémoire, sauts conditionnels), exécutés de deux façons par l'interpréteur
   testé : instruction par instruction, puis par tranches de cycles de taille quelconque,
   comme dans l'émulateur. Un « autre processeur » simulé écrit dans la case d'attente à des
   dates fixées en cycles. Vérifie :
   - pas à pas : chaque état contre le modèle de référence ;
   - par tranches : même état et même mémoire que le pas à pas à chaque date d'événement
     et à la fin (exécution par blocs, avance rapide des boucles). */
#define SEQ_CODE 0x06004000u
#define SEQ_DATA 0x06010000u
#define SEQ_DATA_SIZE 0x2000u
#define SEQ_WAIT_CELL 0x3F0u /* case d'attente, à (0x3F0,GBR) */

static uint16_t seq_code[512];
static int seq_len;
static uint8_t seq_mem_a[SEQ_DATA_SIZE], seq_mem_b[SEQ_DATA_SIZE], seq_mem0[SEQ_DATA_SIZE];
static uint8_t *seq_mem = seq_mem_a; /* mémoire de données active */
static int seq_fault;

static uint32_t seq_read(uint32_t addr, int size) {
  uint32_t v = 0;
  int i;
  addr = canon(addr);
  for (i = 0; i < size; i++) {
    const uint32_t a = addr + (uint32_t)i;
    if (a >= SEQ_CODE && a < SEQ_CODE + 2u * (uint32_t)seq_len) v = (v << 8) | (uint8_t)(seq_code[(a - SEQ_CODE) >> 1] >> ((a & 1) ? 0 : 8));
    else if (a >= SEQ_DATA && a < SEQ_DATA + SEQ_DATA_SIZE) v = (v << 8) | seq_mem[a - SEQ_DATA];
    else { v = (v << 8) | 0xFF; seq_fault = 1; }
  }
  return v;
}

static void seq_write(uint32_t addr, int size, uint32_t v) {
  int i;
  addr = canon(addr);
  for (i = 0; i < size; i++) {
    const uint32_t a = addr + (uint32_t)i;
    if (a >= SEQ_DATA && a < SEQ_DATA + SEQ_DATA_SIZE) seq_mem[a - SEQ_DATA] = (uint8_t)(v >> (8 * (size - 1 - i)));
    else seq_fault = 1;
  }
}

static uint32_t seq_bus_read(void *bus, uint32_t a, int size) { (void)bus; return seq_read(a, size); }
static void seq_bus_write(void *bus, uint32_t a, int size, uint32_t v) { (void)bus; seq_write(a, size, v); }
static uint16_t seq_bus_fetch(void *bus, uint32_t a) { (void)bus; return (uint16_t)seq_read(a, 2); }

/* Instructions sans branchement ni exception : R0-R7 sont des données, R8-R11 des
   pointeurs alignés dans la RAM de données (jamais modifiés). */
static uint16_t seq_random_op(Rng *r) {
  const unsigned d = rnd_below(r, 8), s = rnd_below(r, 8);
  const unsigned p = 8 + rnd_below(r, 4);
  switch (rnd_below(r, 40)) {
    case 0: return (uint16_t)(0x300C | (d << 8) | (s << 4)); /* ADD */
    case 1: return (uint16_t)(0x7000 | (d << 8) | rnd_below(r, 256)); /* ADD #imm */
    case 2: return (uint16_t)(0x300E | (d << 8) | (s << 4)); /* ADDC */
    case 3: return (uint16_t)(0x300F | (d << 8) | (s << 4)); /* ADDV */
    case 4: return (uint16_t)(0x3008 | (d << 8) | (s << 4)); /* SUB */
    case 5: return (uint16_t)(0x300A | (d << 8) | (s << 4)); /* SUBC */
    case 6: return (uint16_t)(0x2009 | (d << 8) | (s << 4)); /* AND */
    case 7: return (uint16_t)(0x200A | (d << 8) | (s << 4)); /* XOR */
    case 8: return (uint16_t)(0x200B | (d << 8) | (s << 4)); /* OR */
    case 9: return (uint16_t)(0x3000 | (d << 8) | (s << 4)); /* CMP/EQ */
    case 10: return (uint16_t)(0x3003 | (d << 8) | (s << 4)); /* CMP/GE */
    case 11: return (uint16_t)(0x3006 | (d << 8) | (s << 4)); /* CMP/HI */
    case 12: return (uint16_t)(0x4000 | (d << 8)); /* SHLL */
    case 13: return (uint16_t)(0x4001 | (d << 8)); /* SHLR */
    case 14: return (uint16_t)(0x4024 | (d << 8)); /* ROTCL */
    case 15: return (uint16_t)(0x4025 | (d << 8)); /* ROTCR */
    case 16: return (uint16_t)(0x6003 | (d << 8) | (s << 4)); /* MOV */
    case 17: return (uint16_t)(0xE000 | (d << 8) | rnd_below(r, 256)); /* MOV #imm */
    case 18: return (uint16_t)(0x6002 | (d << 8) | (p << 4)); /* MOV.L @Rp,Rd */
    case 19: return (uint16_t)(0x2002 | (p << 8) | (s << 4)); /* MOV.L Rs,@Rp */
    case 20: return (uint16_t)(0x6001 | (d << 8) | (p << 4)); /* MOV.W @Rp,Rd */
    case 21: return (uint16_t)(0x2001 | (p << 8) | (s << 4)); /* MOV.W Rs,@Rp */
    case 22: return (uint16_t)(0x6000 | (d << 8) | (p << 4)); /* MOV.B @Rp,Rd */
    case 23: return (uint16_t)(0x2000 | (p << 8) | (s << 4)); /* MOV.B Rs,@Rp */
    case 24: return (uint16_t)(0x5000 | (d << 8) | (p << 4) | rnd_below(r, 16)); /* MOV.L @(disp,Rp),Rd */
    case 25: return (uint16_t)(0x1000 | (p << 8) | (s << 4) | rnd_below(r, 16)); /* MOV.L Rs,@(disp,Rp) */
    case 26: return (uint16_t)(0x3004 | (d << 8) | (s << 4)); /* DIV1 */
    case 27: return (uint16_t)(0x2007 | (d << 8) | (s << 4)); /* DIV0S */
    case 28: return (uint16_t)(0x0007 | (d << 8) | (s << 4)); /* MUL.L */
    case 29: return (uint16_t)(0x300D | (d << 8) | (s << 4)); /* DMULS.L */
    case 30: return (uint16_t)(0x000A | (d << 8) | (rnd_below(r, 2) << 4)); /* STS MACH/MACL (retient les interruptions) */
    case 31: return (uint16_t)(0x0029 | (d << 8)); /* MOVT */
    case 32: return (uint16_t)(0x600B | (d << 8) | (s << 4)); /* NEG */
    case 33: return (uint16_t)(0x6008 | (d << 8) | (s << 4)); /* SWAP.B */
    case 34: return (uint16_t)(0x200D | (d << 8) | (s << 4)); /* XTRCT */
    case 35: return (uint16_t)(0x2008 | (d << 8) | (s << 4)); /* TST */
    case 36: return (uint16_t)(0x0002 | (d << 8)); /* STC SR,Rd (retient les interruptions) */
    case 37: return (uint16_t)(0x401B | (p << 8)); /* TAS.B @Rp */
    case 38: return (uint16_t)(0x600E | (d << 8) | (s << 4)); /* EXTS.B */
    default: return NOP;
  }
}

static void emit(uint16_t op) { if (seq_len < 500) seq_code[seq_len++] = op; }

static void seq_build(Rng *r) {
  const int blocks = 3 + (int)rnd_below(r, 7);
  int b, i;
  seq_len = 0;
  for (b = 0; b < blocks; b++) {
    const int kind = (int)rnd_below(r, 7);
    const int body = 1 + (int)rnd_below(r, 6);
    int start;
    switch (kind) {
      case 0: /* boucle de décompte serrée : DT R12 ; BF sur le DT */
        emit((uint16_t)(0xEC00 | (1 + rnd_below(r, 120))));
        emit(0x4C10);
        emit(0x8BFD);
        break;
      case 1: /* boucle de décompte avec corps : corps ; DT R13 ; BF début */
        emit((uint16_t)(0xED00 | (1 + rnd_below(r, 40))));
        start = seq_len;
        for (i = 0; i < body; i++) emit(seq_random_op(r));
        emit(0x4D10);
        emit((uint16_t)(0x8B00 | ((start - (seq_len + 2)) & 0xFF)));
        break;
      case 2: /* boucle d'attente pure : relit la case d'attente tant qu'elle vaut zéro, puis la remet à zéro */
        emit(0xC6FC); /* MOV.L @(0x3F0,GBR),R0 */
        emit(0x2008); /* TST R0,R0 */
        emit(0x89FC); /* BT -> MOV.L */
        emit(0xE000); /* MOV #0,R0 */
        emit(0xC2FC); /* MOV.L R0,@(0x3F0,GBR) */
        break;
      case 3: /* boucle d'attente avec décompte de garde */
        emit((uint16_t)(0xEE00 | (2 + rnd_below(r, 60))));
        start = seq_len;
        emit(0xC6FC);
        emit(0x8801); /* CMP/EQ #1,R0 */
        emit(0x4E10); /* DT R14 */
        emit((uint16_t)(0x8B00 | ((start - (seq_len + 2)) & 0xFF)));
        break;
      case 4: /* saut conditionnel vers l'avant par-dessus un corps */
        emit((uint16_t)((rnd_below(r, 2) ? 0x8900 : 0x8B00) | (body - 1)));
        for (i = 0; i < body; i++) emit(seq_random_op(r));
        emit(NOP);
        break;
      case 5: /* BT/S ou BF/S vers l'avant, avec sa case de retard */
        emit((uint16_t)((rnd_below(r, 2) ? 0x8D00 : 0x8F00) | body));
        emit((uint16_t)(0x7001 | (rnd_below(r, 8) << 8))); /* case : ADD #1,Rd */
        for (i = 0; i < body; i++) emit(seq_random_op(r));
        emit(NOP);
        break;
      default: /* code droit */
        for (i = 0; i < body + 4; i++) emit(seq_random_op(r));
        break;
    }
  }
  emit(0xAFFE); /* BRA sur place */
  emit(NOP);
}

static void seq_state_init(Sh2RefRegs *g, Rng *r) {
  int i;
  memset(g, 0, sizeof(*g));
  for (i = 0; i < 8; i++) g->r[i] = pick(r);
  for (i = 8; i < 12; i++) g->r[i] = SEQ_DATA + 0x100 + 4 * rnd_below(r, 64);
  for (i = 12; i < 15; i++) g->r[i] = pick(r);
  g->r[15] = SEQ_DATA + 0x1000;
  g->sr = rnd(r) & SH2REF_SR_MASK;
  g->gbr = SEQ_DATA; g->vbr = 0; g->pr = SEQ_CODE;
  g->mach = pick(r); g->macl = pick(r);
  g->pc = SEQ_CODE;
}

static void print_regs(const char *who, const Sh2RefRegs *g) {
  printf("      %s PC=%08X SR=%03X PR=%08X MACH=%08X MACL=%08X\n        R0-7  %08X %08X %08X %08X %08X %08X %08X %08X\n        R8-15 %08X %08X %08X %08X %08X %08X %08X %08X\n",
         who, g->pc, g->sr, g->pr, g->mach, g->macl, g->r[0], g->r[1], g->r[2], g->r[3], g->r[4], g->r[5], g->r[6], g->r[7],
         g->r[8], g->r[9], g->r[10], g->r[11], g->r[12], g->r[13], g->r[14], g->r[15]);
}

static void print_program(void) {
  int k;
  printf("      programme à %08X :", SEQ_CODE);
  for (k = 0; k < seq_len; k++) printf(" %04X", seq_code[k]);
  printf("\n");
}

static void wake(uint8_t *mem) { mem[SEQ_WAIT_CELL + 3] = 1; }

#define SEQ_MAX_EVENTS 64

static long run_sequences(long count, uint64_t seed, int verbose) {
  long n, failed = 0, shown = 0;
  seq_mode = 1;
  for (n = 0; n < count; n++) {
    Rng r;
    Sh2RefRegs g0, dut_g, step_end;
    Sh2Ref c;
    uint32_t total, done, next_event, final_done;
    uint32_t event_at[SEQ_MAX_EVENTS];
    int n_events = 0, e, bad = 0, steps = 0, i;
    static uint8_t step_mem[SEQ_DATA_SIZE];

    r.s = mix64(seed * 0x9E37ull + 0x5E0000000ull + (uint64_t)n);
    seq_build(&r);
    seq_state_init(&g0, &r);
    for (i = 0; i < (int)SEQ_DATA_SIZE; i++) seq_mem0[i] = (uint8_t)rnd(&r);
    memset(seq_mem0 + SEQ_WAIT_CELL, 0, 4);
    total = 600 + rnd_below(&r, 4000);

    /* 1. Pas à pas, contre le modèle de référence (chacun sa mémoire). */
    memcpy(seq_mem_a, seq_mem0, SEQ_DATA_SIZE);
    memcpy(seq_mem_b, seq_mem0, SEQ_DATA_SIZE);
    seq_fault = 0;
    memset(&c, 0, sizeof(c));
    c.g = g0; c.read = seq_bus_read; c.write = seq_bus_write; c.fetch = seq_bus_fetch;
    dut_invalidate(SEQ_CODE, 2u * (uint32_t)seq_len + 4);
    dut_set(&g0);
    done = 0;
    next_event = 100 + rnd_below(&r, 500);
    while (done < total && !bad) {
      int guard = 0;
      if (done >= next_event && n_events < SEQ_MAX_EVENTS) {
        event_at[n_events++] = done;
        wake(seq_mem_a); wake(seq_mem_b);
        next_event = done + 100 + rnd_below(&r, 600);
      }
      seq_mem = seq_mem_b;
      do { sh2ref_step(&c); guard++; } while (c.int_inhibit && guard < 256);
      seq_mem = seq_mem_a;
      done += dut_run(1);
      dut_get(&dut_g);
      steps++;
      if (seq_fault) { bad = 2; break; }
      /* La boucle finale (BRA sur place) est traitée à part par Kronos : on s'arrête là. */
      if (c.g.pc == SEQ_CODE + 2u * (uint32_t)(seq_len - 2) && memcmp(&c.g, &dut_g, sizeof(dut_g)) == 0) { break; }
      if (memcmp(&c.g, &dut_g, sizeof(dut_g)) != 0) bad = 1;
    }
    if (!bad && memcmp(seq_mem_a, seq_mem_b, SEQ_DATA_SIZE) != 0) bad = 3;
    if (bad) {
      failed++;
      if (shown++ < 5 || verbose) {
        printf("  séquence %ld, pas à pas, instruction n° %d : %s\n", n, steps,
               bad == 1 ? "état différent du modèle de référence" : bad == 2 ? "accès hors du programme et de ses données" : "mémoire différente du modèle de référence");
        print_program();
        print_regs("attendu", &c.g); print_regs("obtenu ", &dut_g);
      }
      continue;
    }
    step_end = dut_g;
    final_done = done;
    memcpy(step_mem, seq_mem_a, SEQ_DATA_SIZE);
    fp_u32(final_done);
    for (i = 0; i < F_MEM; i++) fp_u32(reg_field(&step_end, i));

    /* 2. Par tranches : mêmes événements aux mêmes dates, même arrivée. */
    memcpy(seq_mem_a, seq_mem0, SEQ_DATA_SIZE);
    seq_mem = seq_mem_a;
    seq_fault = 0;
    dut_invalidate(SEQ_CODE, 2u * (uint32_t)seq_len + 4);
    dut_set(&g0);
    done = 0;
    for (e = 0; e <= n_events && !bad; e++) {
      const uint32_t until = e < n_events ? event_at[e] : final_done;
      while (done < until) {
        uint32_t ask = 1 + rnd_below(&r, 96);
        if (done + ask > until) ask = until - done;
        done += dut_run(ask);
      }
      if (done != until) { bad = 4; break; }
      if (e < n_events) wake(seq_mem_a);
    }
    dut_get(&dut_g);
    for (i = 0; i < F_MEM; i++) fp_u32(reg_field(&dut_g, i));
    fp_u32(done);
    if (!bad && memcmp(&dut_g, &step_end, sizeof(dut_g)) != 0) bad = 5;
    if (!bad && memcmp(seq_mem_a, step_mem, SEQ_DATA_SIZE) != 0) bad = 6;
    if (bad) {
      failed++;
      if (shown++ < 5 || verbose) {
        printf("  séquence %ld, par tranches : %s (cycles %u, pas à pas %u)\n", n,
               bad == 4 ? "une tranche ne s'arrête pas au même cycle que le pas à pas" : bad == 5 ? "état final différent du pas à pas" : "mémoire finale différente du pas à pas",
               done, final_done);
        print_program();
        print_regs("pas à pas   ", &step_end); print_regs("par tranches", &dut_g);
      }
    }
  }
  seq_mode = 0;
  return failed;
}

/* ---------------------------------------------------------------- principal ------ */

static int parse_hex(const char *s, unsigned *lo, unsigned *hi) {
  char *end;
  *lo = (unsigned)strtoul(s, &end, 16);
  *hi = *lo;
  if (*end == '-') *hi = (unsigned)strtoul(end + 1, &end, 16);
  return *end == 0 && *lo <= *hi && *hi <= 0xFFFF;
}

static int cmp_group(const void *a, const void *b) {
  const Group *x = a, *y = b;
  if (x->amb != y->amb) return x->amb - y->amb;
  if (x->cls != y->cls) return x->cls - y->cls;
  if (x->mask != y->mask) return (x->mask > y->mask) - (x->mask < y->mask);
  return x->mode - y->mode;
}
static int cmp_cgroup(const void *a, const void *b) {
  const CycleGroup *x = a, *y = b;
  if (x->cls != y->cls) return x->cls - y->cls;
  if (x->ref_cycles - x->dut_cycles != y->ref_cycles - y->dut_cycles) return (x->ref_cycles - x->dut_cycles) - (y->ref_cycles - y->dut_cycles);
  return x->mode - y->mode;
}

int main(int argc, char **argv) {
  long states_alone = 256, states_slot = 24, sequences = 20000;
  unsigned op_lo = 0, op_hi = 0xFFFF;
  uint64_t seed = 1;
  const char *summary_path = NULL;
  int slots = 1, verbose_seq = 0, only_sequences = 0;
  long tests = 0, failed = 0, skipped = 0, cycle_tests = 0, cycle_diffs = 0, ambiguous_tests = 0, ambiguous_diffs = 0, seq_failed;
  unsigned op;
  int i, mode;

  for (i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--etats") && i + 1 < argc) states_alone = atol(argv[++i]);
    else if (!strcmp(argv[i], "--etats-case") && i + 1 < argc) states_slot = atol(argv[++i]);
    else if (!strcmp(argv[i], "--graine") && i + 1 < argc) seed = strtoull(argv[++i], NULL, 0);
    else if (!strcmp(argv[i], "--code") && i + 1 < argc) { if (!parse_hex(argv[++i], &op_lo, &op_hi)) { fprintf(stderr, "--code : XXXX ou XXXX-YYYY en hexadécimal\n"); return 2; } }
    else if (!strcmp(argv[i], "--sans-cases")) slots = 0;
    else if (!strcmp(argv[i], "--sequences") && i + 1 < argc) sequences = atol(argv[++i]);
    else if (!strcmp(argv[i], "--seulement-sequences")) only_sequences = 1;
    else if (!strcmp(argv[i], "--detail-sequences")) verbose_seq = 1;
    else if (!strcmp(argv[i], "--resume") && i + 1 < argc) summary_path = argv[++i];
    else {
      fprintf(stderr,
              "usage : %s [--etats N] [--etats-case N] [--graine G] [--code XXXX[-YYYY]] [--sans-cases]\n"
              "          [--sequences N] [--seulement-sequences] [--detail-sequences] [--resume fichier]\n", argv[0]);
      return 2;
    }
  }

  dut_init();
  printf("Interpréteur testé : %s\n", dut_name());

  if (!only_sequences)
  for (op = op_lo; op <= op_hi; op++) {
    for (mode = 0; mode < (slots ? M_COUNT : 1); mode++) {
      const long states = mode == M_ALONE ? states_alone : states_slot;
      long k;
      for (k = 0; k < states; k++) {
        Rng r;
        Case t;
        Result ref, dut;
        uint32_t mask;
        int attempt, valid = 0;
        r.s = mix64(seed * 0x10001ull + ((uint64_t)op << 24) + ((uint64_t)mode << 20) + (uint64_t)k);
        /* Un test n'est gardé que s'il est valide sur la console : accès alignés, PC pair,
           pas d'écriture dans le code du test. Sinon on retire, registres alignés. */
        for (attempt = 0; attempt < 12 && !valid; attempt++) {
          build_case(&t, &r, (uint16_t)op, mode, attempt > 0);
          run_ref(&t, &ref);
          valid = !ref.log.misaligned && !ref.log.wrote_code && !ref.log.overflow && !(ref.g.pc & 1);
        }
        if (!valid) { skipped++; continue; }
        run_dut(&t, &dut);
        fp_result(&dut);
        tests++;
        mask = diff_mask(&ref, &dut);
        if (ref.ambiguous) ambiguous_tests++;
        if (mask) { if (ref.ambiguous) ambiguous_diffs++; else failed++; record_diff(&t, &ref, &dut, mask); }
        if (mask == (1u << F_INHIBIT)) { ref.cyc_min = ref.first_min; ref.cyc_max = ref.first_max; }
        if (ref.cyc_min >= 0) {
          cycle_tests++;
          if (dut.cycles < ref.cyc_min || dut.cycles > ref.cyc_max) { cycle_diffs++; record_cycles(&t, ref.cyc_min, ref.cyc_max, dut.cycles); }
        }
      }
    }
  }

  qsort(groups, (size_t)n_groups, sizeof(Group), cmp_group);
  qsort(cgroups, (size_t)n_cgroups, sizeof(CycleGroup), cmp_cgroup);

  if (!only_sequences) {
    printf("\n== Écarts de comportement ==\n");
    printf("(%d sortes d'écart)\n", print_all_groups(0));
    printf("\n== Cas que le manuel ne tranche pas (MAC.L avec S = 1 et MACH hors 48 bits), non comptés comme écarts ==\n");
    printf("(%d sortes de différence)\n", print_all_groups(1));
    printf("\n== Écarts de cycles (%d groupes ; référence = colonne « State » du manuel, plus l'attente d'une lecture (7.5), sans contention de bus) ==\n", n_cgroups);
    for (i = 0; i < n_cgroups;) {
      int j = i;
      long total = 0;
      while (j < n_cgroups && cgroups[j].cls == cgroups[i].cls && cgroups[j].ref_cycles - cgroups[j].dut_cycles == cgroups[i].ref_cycles - cgroups[i].dut_cycles) total += cgroups[j++].count;
      printf("  %-22s manuel %d à %d, obtenu %d  (%ld cas dans %d contexte(s), ex. [%s] code %04X)\n", sh2ref_class_name(cgroups[i].cls),
             cgroups[i].ref_cycles, cgroups[i].ref_max, cgroups[i].dut_cycles, total, j - i, mode_names[cgroups[i].mode], cgroups[i].first_op);
      i = j;
    }
  }

  seq_failed = sequences > 0 ? run_sequences(sequences, seed, verbose_seq) : 0;

  if (summary_path) {
    FILE *f = fopen(summary_path, "w");
    if (f) {
      char fields[256];
      for (i = 0; i < n_groups; i++) { mask_text(groups[i].mask, fields, sizeof(fields)); fprintf(f, "%s\t%s\t%s%s\t%ld\n", mode_names[groups[i].mode], sh2ref_class_name(groups[i].cls), fields, groups[i].amb ? " (non tranché par le manuel)" : "", groups[i].count); }
      fclose(f);
    }
  }
  printf("\n== Bilan ==\n");
  if (!only_sequences) {
    printf("Codes %04X à %04X, %ld tests exécutés, %ld tirages écartés (pas de cas valide trouvé)\n", op_lo, op_hi, tests, skipped);
    printf("Comportement : %ld tests en écart avec le manuel\n", failed);
    printf("Non tranché par le manuel : %ld tests concernés, %ld où l'interpréteur diffère de la lecture retenue\n", ambiguous_tests, ambiguous_diffs);
    printf("Cycles : %ld tests en écart sur %ld comparés, en %d groupes\n", cycle_diffs, cycle_tests, n_cgroups);
  }
  if (sequences > 0) printf("Séquences : %ld programmes, %ld en écart\n", sequences, seq_failed);
  printf("Empreinte des résultats de l'interpréteur testé : %016" PRIX64 "\n", fingerprint);
  /* 1 : écarts sur le pas unique (il y en a de connus) ; 4 : séquences en écart. */
  return (failed ? 1 : 0) | (seq_failed ? 4 : 0);
}
