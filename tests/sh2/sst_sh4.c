/* Validation du modèle de référence (sh2ref) contre le jeu de tests SingleStepTests/sh4.

   Ces tests viennent de l'interpréteur de Reicast (SH-4 de la Dreamcast). Les instructions
   entières du SH-4 sont un sur-ensemble de celles du SH-2 : on rejoue tous les fichiers dont
   le code est une instruction SH-2 et dont le comportement est le même sur les deux
   processeurs. Sont écartés, et comptés : les codes illégaux sur SH-2 (instructions propres
   au SH-4, flottants), et les instructions dont le SR ou le modèle d'exception diffère
   (STC/LDC SR, RTE, TRAPA, SLEEP). MAC.L et MAC.W ne sont pas dans le jeu de tests.

   Usage : sst_sh4 <dossier des fichiers .json.bin> [-v]

   Format binaire (voir transcode_json.py du dépôt des tests) : 500 tests par fichier ;
   chaque test = état initial, état final, 4 « cycles » (une instruction lue par cycle, avec
   au plus une lecture et une écriture de donnée), 5 codes d'instruction. */
#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sh2ref.h"

typedef struct {
  uint32_t r[16], pc, gbr, sr, vbr, macl, mach, pr;
} State;

typedef struct {
  uint32_t actions, fetch_addr, fetch_val, write_addr;
  uint64_t write_val;
  uint32_t write_size, read_addr;
  uint64_t read_val;
  uint32_t read_size;
} Cycle;

typedef struct {
  State ini, fin;
  Cycle cyc[4];
  uint32_t opcodes[5];
  /* suivi pendant l'exécution */
  int fetches;
  int bad;          /* accès inattendu */
  int writes_seen;
  char why[160];
} Test;

static uint32_t u32at(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint64_t u64at(const uint8_t *p) { uint64_t v; memcpy(&v, p, 8); return v; }

static size_t load_state(const uint8_t *p, State *s) {
  const uint32_t sz = u32at(p);
  const uint8_t *v = p + 8;
  int i;
  for (i = 0; i < 16; i++) s->r[i] = u32at(v + 4 * i);
  s->pc = u32at(v + 4 * 56);
  s->gbr = u32at(v + 4 * 57);
  s->sr = u32at(v + 4 * 58);
  s->vbr = u32at(v + 4 * 61);
  s->macl = u32at(v + 4 * 64);
  s->mach = u32at(v + 4 * 65);
  s->pr = u32at(v + 4 * 66);
  return sz;
}

static size_t load_test(const uint8_t *p, Test *t) {
  const uint32_t full = u32at(p);
  const uint8_t *q = p + 4;
  uint32_t sz;
  int i;
  memset(t, 0, sizeof(*t));
  q += load_state(q, &t->ini);
  q += load_state(q, &t->fin);
  sz = u32at(q);
  for (i = 0; i < 4; i++) {
    const uint8_t *c = q + 12 + 44 * i;
    t->cyc[i].actions = u32at(c);
    t->cyc[i].fetch_addr = u32at(c + 4);
    t->cyc[i].fetch_val = u32at(c + 8);
    t->cyc[i].write_addr = u32at(c + 12);
    t->cyc[i].write_val = u64at(c + 16);
    t->cyc[i].write_size = u32at(c + 24);
    t->cyc[i].read_addr = u32at(c + 28);
    t->cyc[i].read_val = u64at(c + 32);
    t->cyc[i].read_size = u32at(c + 40);
  }
  q += sz;
  for (i = 0; i < 5; i++) t->opcodes[i] = u32at(q + 8 + 4 * i);
  return full;
}

static uint16_t bus_fetch(void *bus, uint32_t addr) {
  Test *t = bus;
  const uint32_t idx = (addr - t->ini.pc) / 2;
  if (t->fetches < 4 && t->cyc[t->fetches].fetch_addr != addr && !t->bad) {
    t->bad = 1;
    snprintf(t->why, sizeof(t->why), "lecture d'instruction %d à %08X, attendue à %08X", t->fetches, addr, t->cyc[t->fetches].fetch_addr);
  }
  t->fetches++;
  return (uint16_t)((idx <= 3) ? t->opcodes[idx] : t->opcodes[4]);
}

static uint32_t bus_read(void *bus, uint32_t addr, int size) {
  Test *t = bus;
  int i;
  for (i = 0; i < 4; i++)
    if ((t->cyc[i].actions & 1) && t->cyc[i].read_addr == addr && (int)t->cyc[i].read_size == size)
      return (uint32_t)t->cyc[i].read_val & (size == 1 ? 0xFFu : size == 2 ? 0xFFFFu : 0xFFFFFFFFu);
  if (!t->bad) { t->bad = 1; snprintf(t->why, sizeof(t->why), "lecture inattendue de %d octet(s) à %08X", size, addr); }
  return 0;
}

static void bus_write(void *bus, uint32_t addr, int size, uint32_t value) {
  Test *t = bus;
  const uint32_t mask = size == 1 ? 0xFFu : size == 2 ? 0xFFFFu : 0xFFFFFFFFu;
  int i;
  for (i = 0; i < 4; i++)
    if ((t->cyc[i].actions & 2) && t->cyc[i].write_addr == addr && (int)t->cyc[i].write_size == size &&
        ((uint32_t)t->cyc[i].write_val & mask) == (value & mask)) {
      t->writes_seen++;
      return;
    }
  if (!t->bad) { t->bad = 1; snprintf(t->why, sizeof(t->why), "écriture inattendue de %d octet(s) à %08X = %08X", size, addr, value); }
}

/* Classes écartées : comportement différent entre SH-2 et SH-4. */
static int differs_on_sh4(const char *name) {
  static const char *const skip[] = { "STC SR,Rn", "STC.L SR,@-Rn", "LDC Rm,SR", "LDC.L @Rm+,SR",
                                      "RTE", "TRAPA #imm", "SLEEP", "(illegal)" };
  size_t i;
  for (i = 0; i < sizeof(skip) / sizeof(skip[0]); i++)
    if (strcmp(name, skip[i]) == 0) return 1;
  return 0;
}

int main(int argc, char **argv) {
  const char *dir = argc > 1 ? argv[1] : NULL;
  const int verbose = argc > 2 && strcmp(argv[2], "-v") == 0;
  DIR *d;
  struct dirent *e;
  long files = 0, files_skipped = 0, tests = 0, fails = 0;
  static unsigned char seen[512];
  int cls_seen = 0, i;

  if (!dir || !(d = opendir(dir))) {
    fprintf(stderr, "usage : %s <dossier SingleStepTests/sh4> [-v]\n", argv[0]);
    return 2;
  }
  while ((e = readdir(d)) != NULL) {
    char path[1024];
    FILE *f;
    long len;
    uint8_t *buf;
    size_t off = 0;
    int k, file_fails = 0, cls = -1;
    const size_t nl = strlen(e->d_name);
    if (nl < 9 || strcmp(e->d_name + nl - 9, ".json.bin") != 0) continue;
    snprintf(path, sizeof(path), "%s/%s", dir, e->d_name);
    f = fopen(path, "rb");
    if (!f) continue;
    fseek(f, 0, SEEK_END); len = ftell(f); fseek(f, 0, SEEK_SET);
    buf = malloc((size_t)len);
    if (fread(buf, 1, (size_t)len, f) != (size_t)len) { fclose(f); free(buf); continue; }
    fclose(f);
    for (k = 0; k < 500 && off < (size_t)len; k++) {
      Test t;
      Sh2Ref c;
      int j, bad = 0, expected_writes = 0;
      char why[200] = "";
      off += load_test(buf + off, &t);
      if (k == 0) {
        cls = sh2ref_class((uint16_t)t.opcodes[1]);
        if (differs_on_sh4(sh2ref_class_name(cls))) { cls = -1; break; }
        if (!seen[cls]) { seen[cls] = 1; cls_seen++; }
      }
      memset(&c, 0, sizeof(c));
      for (j = 0; j < 16; j++) c.g.r[j] = t.ini.r[j];
      c.g.pc = t.ini.pc; c.g.gbr = t.ini.gbr; c.g.vbr = t.ini.vbr;
      c.g.mach = t.ini.mach; c.g.macl = t.ini.macl; c.g.pr = t.ini.pr;
      c.g.sr = t.ini.sr & SH2REF_SR_MASK;
      c.bus = &t; c.read = bus_read; c.write = bus_write; c.fetch = bus_fetch;
      while (t.fetches < 4) sh2ref_step(&c);
      for (j = 0; j < 4; j++) if (t.cyc[j].actions & 2) expected_writes++;
      if (t.bad) { bad = 1; snprintf(why, sizeof(why), "%s", t.why); }
      else if (t.writes_seen != expected_writes) { bad = 1; snprintf(why, sizeof(why), "%d écriture(s), %d attendue(s)", t.writes_seen, expected_writes); }
      else {
        for (j = 0; j < 16 && !bad; j++)
          if (c.g.r[j] != t.fin.r[j]) { bad = 1; snprintf(why, sizeof(why), "R%d = %08X, attendu %08X", j, c.g.r[j], t.fin.r[j]); }
#define CHK(field, name) if (!bad && c.g.field != t.fin.field) { bad = 1; snprintf(why, sizeof(why), name " = %08X, attendu %08X", c.g.field, t.fin.field); }
        CHK(pc, "PC") CHK(gbr, "GBR") CHK(vbr, "VBR") CHK(mach, "MACH") CHK(macl, "MACL") CHK(pr, "PR")
#undef CHK
        if (!bad && c.g.sr != (t.fin.sr & SH2REF_SR_MASK)) { bad = 1; snprintf(why, sizeof(why), "SR = %03X, attendu %03X", c.g.sr, t.fin.sr & SH2REF_SR_MASK); }
      }
      tests++;
      if (bad) {
        fails++;
        if (file_fails++ < 3 || verbose)
          printf("ÉCHEC %s test %d (%s, code %04X) : %s\n", e->d_name, k, sh2ref_class_name(cls), t.opcodes[1], why);
      }
    }
    free(buf);
    if (cls < 0) files_skipped++; else files++;
  }
  closedir(d);
  printf("SingleStepTests/sh4 : %ld fichiers rejoués (%ld écartés : propres au SH-4 ou différents sur SH-2), %ld tests, %ld échecs\n",
         files, files_skipped, tests, fails);
  printf("Classes d'instruction SH-2 couvertes : %d sur %d. Non couvertes :", cls_seen, sh2ref_class_count() - 1);
  for (i = 1; i < sh2ref_class_count(); i++) if (!seen[i]) printf(" [%s]", sh2ref_class_name(i));
  printf("\n");
  return fails ? 1 : 0;
}
