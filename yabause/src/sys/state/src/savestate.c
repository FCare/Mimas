/*  Sauvegarde d'état de Kronos : écriture et lecture du conteneur.
    Format et règles : docs/SAVESTATE.md.

    Une sauvegarde se prend entre deux images (retro_serialize), c'est-à-dire au point de
    synchronisation de la machine : ligne 0, tous les fils d'émulation au repos. Chaque
    unité décrit son état par une fonction XxxStateSync(StateIO *) qui sert à l'écriture et
    à la lecture ; tout ce qui se déduit du reste (code décodé des SH-2, blocs du
    recompilateur, textures, état Vulkan) est reconstruit au chargement et n'est pas écrit. */
#include "savestate.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "zlib.h"

#include "core.h"
#include "cs0.h"
#include "cs2.h"
#include "memory.h"
#include "scsp.h"
#include "scu.h"
#include "sh2core.h"
#include "sh2int_kronos.h"
#include "sh2dyn.h"
#include "smpc.h"
#include "vdp1.h"
#include "vdp2.h"
#include "yabause.h"
#include "yui.h"

#include "kronos_git_info.h"

uint64_t g_master_cycles = 0;
static int kss_level = 6;

void YabStateSetCompression(int level) { kss_level = level < 0 ? 0 : (level > 9 ? 9 : level); }

/* ------------------------------------------------------------------------------------ */
/* Primitives : petit-boutiste, largeur fixe.                                            */

static int io_room(StateIO *io, size_t n) {
  if (io->error) return 0;
  if (io->loading) {
    if (n > io->size - io->pos) { io->error = 1; return 0; }
    return 1;
  }
  if (io->pos + n > io->cap) {
    size_t cap = io->cap ? io->cap * 2 : 1 << 16;
    uint8_t *p;
    while (cap < io->pos + n) cap *= 2;
    p = (uint8_t *)realloc(io->buf, cap);
    if (p == NULL) { io->error = 1; return 0; }
    io->buf = p;
    io->cap = cap;
  }
  return 1;
}

void StateSync8(StateIO *io, uint8_t *v) {
  if (!io_room(io, 1)) { if (io->loading) *v = 0; return; }
  if (io->loading) *v = io->buf[io->pos]; else io->buf[io->pos] = *v;
  io->pos += 1;
}

void StateSync16(StateIO *io, uint16_t *v) {
  uint8_t *p;
  if (!io_room(io, 2)) { if (io->loading) *v = 0; return; }
  p = io->buf + io->pos;
  if (io->loading) *v = (uint16_t)(p[0] | (p[1] << 8));
  else { p[0] = (uint8_t)*v; p[1] = (uint8_t)(*v >> 8); }
  io->pos += 2;
}

void StateSync32(StateIO *io, uint32_t *v) {
  uint8_t *p;
  if (!io_room(io, 4)) { if (io->loading) *v = 0; return; }
  p = io->buf + io->pos;
  if (io->loading) *v = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
  else { p[0] = (uint8_t)*v; p[1] = (uint8_t)(*v >> 8); p[2] = (uint8_t)(*v >> 16); p[3] = (uint8_t)(*v >> 24); }
  io->pos += 4;
}

void StateSync64(StateIO *io, uint64_t *v) {
  uint32_t lo = (uint32_t)*v, hi = (uint32_t)(*v >> 32);
  StateSync32(io, &lo);
  StateSync32(io, &hi);
  if (io->loading) *v = (uint64_t)lo | ((uint64_t)hi << 32);
}

void StateSyncBytes(StateIO *io, void *p, size_t n) {
  if (!io_room(io, n)) { if (io->loading) memset(p, 0, n); return; }
  if (io->loading) memcpy(p, io->buf + io->pos, n); else memcpy(io->buf + io->pos, p, n);
  io->pos += n;
}

void StateSyncArray16(StateIO *io, void *p, size_t n) {
  uint16_t *a = (uint16_t *)p;
  size_t i;
  for (i = 0; i < n; i++) StateSync16(io, &a[i]);
}

void StateSyncArray32(StateIO *io, void *p, size_t n) {
  uint32_t *a = (uint32_t *)p;
  size_t i;
  for (i = 0; i < n; i++) StateSync32(io, &a[i]);
}

void StateSyncLegacy(StateIO *io, const char *tag, int (*save)(void **), int (*load)(const void *, int, int)) {
  if (io->loading) {
    int version = 0, chunk = 0;
    const void *stream = io->buf + io->pos;
    if (io->size - io->pos < 12) { io->error = 1; return; }
    MemStateSetOffset(0);
    if (MemStateCheckRetrieveHeader(stream, tag, &version, &chunk) != 0 || chunk < 0 || (size_t)chunk > io->size - io->pos - 12) { io->error = 1; return; }
    load(stream, version, chunk);
    io->pos += 12 + (size_t)chunk;
  } else {
    size_t n;
    void *stream;
    MemStateSetOffset(0);
    save(NULL);   /* première passe : taille */
    n = (size_t)MemStateGetOffset();
    if (!io_room(io, n)) return;
    stream = io->buf + io->pos;
    MemStateSetOffset(0);
    save(&stream);
    io->pos += n;
    io->flags |= KSS_SEC_LEGACY;
  }
}

/* ------------------------------------------------------------------------------------ */
/* Table des unités. L'ordre est celui de l'écriture et du chargement.                   */

void YabauseStateSync(StateIO *io);      /* yabause.c : ligne de temps de la machine */
void MemoryStateSync(StateIO *io);       /* memory.c : RAM de travail, mémoire de sauvegarde */
void SH2StateSync(SH2_struct *context, StateIO *io);   /* sh2core.c */
/* Unités pas encore migrées : pont vers leur ancien bloc (structures brutes). */
static void ScuStateSync(StateIO *io) { StateSyncLegacy(io, "SCU ", ScuSaveState, ScuLoadState); }
static void SmpcStateSync(StateIO *io) { StateSyncLegacy(io, "SMPC", SmpcSaveState, SmpcLoadState); }
static void Vdp1StateSync(StateIO *io) { StateSyncLegacy(io, "VDP1", Vdp1SaveState, Vdp1LoadState); }
static void Vdp2StateSync(StateIO *io) { StateSyncLegacy(io, "VDP2", Vdp2SaveState, Vdp2LoadState); }
static void CartStateSync(StateIO *io) { StateSyncLegacy(io, "CART", CartSaveState, CartLoadState); }
static void Cs2StateSync(StateIO *io) { StateSyncLegacy(io, "CS2 ", Cs2SaveState, Cs2LoadState); }
static void SoundStateSync(StateIO *io) { StateSyncLegacy(io, "SCSP", SoundSaveState, SoundLoadState); }
int YabauseStateQuantum(int *signal_on);

static void msh2_sync(StateIO *io) { SH2StateSync(MSH2, io); }
static void ssh2_sync(StateIO *io) { SH2StateSync(SSH2, io); }

typedef struct {
  const char *tag;
  uint16_t version;
  void (*sync)(StateIO *io);
} Unit;

static const Unit units[] = {
  {"SYS ", 1, YabauseStateSync},
  {"MEM ", 1, MemoryStateSync},
  {"CART", 1, CartStateSync},
  {"CS2 ", 1, Cs2StateSync},
  {"MSH2", 1, msh2_sync},
  {"SSH2", 1, ssh2_sync},
  {"SCSP", 1, SoundStateSync},
  {"SCU ", 1, ScuStateSync},
  {"SMPC", 1, SmpcStateSync},
  {"VDP1", 1, Vdp1StateSync},
  {"VDP2", 1, Vdp2StateSync},
};
#define NB_UNITS (sizeof(units) / sizeof(units[0]))

/* ------------------------------------------------------------------------------------ */

static void wr16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static void wr64(uint8_t *p, uint64_t v) { wr32(p, (uint32_t)v); wr32(p + 4, (uint32_t)(v >> 32)); }

static uint8_t host_abi(void) {
  const uint16_t one = 1;
  const uint8_t big = *(const uint8_t *)&one ? 0 : 1;
  return (uint8_t)(big | ((sizeof(void *) / 4) << 1));
}

static uint8_t sh2_core_kind(void) {
  if (SH2Core == NULL) return 0xFF;
  if (SH2Core->id == SH2CORE_KRONOS_DYNAREC) return 1;
  if (SH2Core->id == SH2CORE_KRONOS_INTERPRETER) return 0;
  return 2;
}

static uint8_t scsp_mode(void) { return g_scsp_horizon ? 2 : (g_scsp_sync ? 1 : 0); }

static uint32_t bios_crc(void) {
  static uint32_t crc;
  static const u8 *seen;
  if (BiosRom == NULL) return 0;
  if (seen != BiosRom) { crc = KssCrc32(0, BiosRom, 0x80000); seen = BiosRom; }
  return crc;
}

static void fill_header(uint8_t *p, uint32_t nb_sections, uint32_t file_size, uint32_t state_crc) {
  static const uint8_t hash[20] = KRONOS_GIT_HASH_BYTES;
  int signal_on = 0;
  const int quantum = YabauseStateQuantum(&signal_on);
  memset(p, 0, KSS_HEADER_SIZE);
  memcpy(p, KSS_MAGIC, 8);
  wr32(p + 8, KSS_FORMAT_VERSION);
  wr32(p + 12, KSS_HEADER_SIZE);
  memcpy(p + 16, hash, 20);
  p[36] = KRONOS_GIT_DIRTY;
  p[37] = sh2_core_kind();
  p[38] = (uint8_t)(yabsys.IsPal != 0);
  p[39] = host_abi();
  wr64(p + 40, KRONOS_GIT_DIFF_HASH);
  wr32(p + 48, KRONOS_GIT_DATE);
  if (cdip != NULL) {
    strncpy((char *)p + 52, cdip->itemnum, 11);
    strncpy((char *)p + 64, cdip->version, 7);
    wr32(p + 72, cdip->ipcrc);
  }
  wr32(p + 76, bios_crc());
  wr32(p + 80, yabsys.frame_count);
  wr32(p + 84, nb_sections);
  wr64(p + 88, g_master_cycles);
  p[96] = (uint8_t)(yabsys.usecache != 0);
  p[97] = (uint8_t)(CartridgeArea ? CartridgeArea->carttype : 0);
  p[98] = scsp_mode();
  p[99] = yabsys.isSTV;
  wr16(p + 100, (uint16_t)quantum);
  p[102] = (uint8_t)signal_on;
  p[103] = SmpcInternalVars ? SmpcInternalVars->regionid : 0;
  wr32(p + 104, SmpcInternalVars ? SmpcInternalVars->basetime : 0);
  wr32(p + 108, file_size);
  wr32(p + 112, state_crc);
  strncpy((char *)p + 116, KRONOS_GIT_BRANCH, 31);
  wr32(p + 156, KssCrc32(0, p, 156));
}

/* Amène la machine au point de synchronisation : fils d'émulation au repos, compteurs
   paresseux rattrapés. Ne doit rien changer à la suite de l'émulation. */
static int quiesce(void) {
  if (MSH2 == NULL || SSH2 == NULL || HighWram == NULL) return KSS_ERR_NOT_READY;
  ScspHorizonIdle();
  return 0;
}

/* Charge utile brute de l'unité u dans io (écriture). */
static int unit_raw(const Unit *u, StateIO *io) {
  io->pos = 0;
  io->loading = 0;
  io->error = 0;
  io->version = u->version;
  io->flags = 0;
  u->sync(io);
  io->size = io->pos;
  return io->error ? KSS_ERR_MEMORY : 0;
}

int YabStateSave(void **buffer, size_t *size) {
  StateIO io = {0};
  uint8_t *out = NULL, *p;
  size_t cap = 1 << 20, n = KSS_HEADER_SIZE;
  uint32_t state_crc = 0;
  size_t i;
  int err = quiesce();
  *buffer = NULL;
  *size = 0;
  if (err) return err;
  out = (uint8_t *)malloc(cap);
  if (out == NULL) return KSS_ERR_MEMORY;
  for (i = 0; i < NB_UNITS; i++) {
    const Unit *u = &units[i];
    uint32_t crc;
    uLongf stored;
    uint8_t flags;
    uint8_t summary[8];
    if ((err = unit_raw(u, &io)) != 0) break;
    flags = (uint8_t)io.flags;
    crc = KssCrc32(0, io.buf, io.size);
    stored = compressBound((uLong)io.size);
    if (n + KSS_SECTION_HEADER_SIZE + stored + 8 > cap) {
      while (n + KSS_SECTION_HEADER_SIZE + stored + 8 > cap) cap *= 2;
      p = (uint8_t *)realloc(out, cap);
      if (p == NULL) { err = KSS_ERR_MEMORY; break; }
      out = p;
    }
    p = out + n;
    if (kss_level > 0 && io.size > 64 &&
        compress2(p + KSS_SECTION_HEADER_SIZE, &stored, io.buf, (uLong)io.size, kss_level) == Z_OK && stored < io.size) {
      flags |= KSS_SEC_DEFLATE;
    } else {
      stored = (uLongf)io.size;
      memcpy(p + KSS_SECTION_HEADER_SIZE, io.buf, io.size);
    }
    memcpy(p, u->tag, 4);
    wr16(p + 4, u->version);
    p[6] = flags;
    p[7] = 0;
    wr32(p + 8, (uint32_t)stored);
    wr32(p + 12, (uint32_t)io.size);
    wr32(p + 16, crc);
    n += KSS_SECTION_HEADER_SIZE + stored;
    memcpy(summary, u->tag, 4);
    wr32(summary + 4, crc);
    state_crc = KssCrc32(state_crc, summary, 8);
  }
  free(io.buf);
  if (err) { free(out); return err; }
  fill_header(out, (uint32_t)NB_UNITS, (uint32_t)(n + 8), state_crc);
  memcpy(out + n, "KSSE", 4);
  wr32(out + n + 4, KssCrc32(0, out, n));
  *buffer = out;
  *size = n + 8;
  return 0;
}

int YabStateFingerprint(char *out, size_t out_size) {
  StateIO io = {0};
  uint32_t state_crc = 0;
  size_t i, n = 0;
  int err = quiesce();
  if (out_size) out[0] = 0;
  if (err) return err;
  for (i = 0; i < NB_UNITS; i++) {
    uint8_t summary[8];
    uint32_t crc;
    if ((err = unit_raw(&units[i], &io)) != 0) break;
    crc = KssCrc32(0, io.buf, io.size);
    memcpy(summary, units[i].tag, 4);
    wr32(summary + 4, crc);
    state_crc = KssCrc32(state_crc, summary, 8);
    if (n < out_size) n += (size_t)snprintf(out + n, out_size - n, "%.4s=%08X ", units[i].tag, crc);
  }
  free(io.buf);
  if (!err && n < out_size) snprintf(out + n, out_size - n, "total=%08X", state_crc);
  return err;
}

/* ------------------------------------------------------------------------------------ */

static void hash_text(const uint8_t *h, char *hex) {
  int i;
  for (i = 0; i < 20; i++) snprintf(hex + i * 2, 3, "%02x", h[i]);
}

/* Affiche d'où vient le fichier et ce qui diffère du programme qui le charge. */
static void report_origin(const KssHeader *h) {
  static const uint8_t mine[20] = KRONOS_GIT_HASH_BYTES;
  char hex[41];
  int signal_on = 0;
  const int quantum = YabauseStateQuantum(&signal_on);
  hash_text(h->git_hash, hex);
  YuiMsg("Sauvegarde d'état : format %u, commit %s%s, image %u\n", h->format, hex, h->git_dirty ? " (arbre sale)" : "", h->frame);
  if (memcmp(h->git_hash, mine, 20) != 0)
    YuiMsg("ATTENTION : écrite par un autre commit que ce programme (%s%s) ; la suite peut différer\n", KRONOS_GIT_HASH, KRONOS_GIT_DIRTY ? ", arbre sale" : "");
  else if (h->git_dirty != KRONOS_GIT_DIRTY || h->git_diff_hash != KRONOS_GIT_DIFF_HASH)
    YuiMsg("ATTENTION : même commit, mais les modifications non commitées diffèrent (fichier %016llx, programme %016llx)\n",
           (unsigned long long)h->git_diff_hash, (unsigned long long)KRONOS_GIT_DIFF_HASH);
  if (h->bios_crc != bios_crc()) YuiMsg("ATTENTION : BIOS différent (fichier %08X, chargé %08X)\n", h->bios_crc, bios_crc());
  if (h->sh2_core != sh2_core_kind()) YuiMsg("Note : cœur SH-2 différent de celui de la sauvegarde (fichier %u, courant %u)\n", h->sh2_core, sh2_core_kind());
  if (h->use_cache != (uint8_t)(yabsys.usecache != 0)) YuiMsg("ATTENTION : réglage « cache émulé » différent de celui de la sauvegarde\n");
  if (h->scsp_mode != scsp_mode()) YuiMsg("ATTENTION : mode du fil son différent de celui de la sauvegarde\n");
  if (h->quantum != (uint16_t)quantum || h->signal_window != (uint8_t)signal_on)
    YuiMsg("ATTENTION : quantum des SH-2 différent (fichier %u/%u, courant %d/%d)\n", h->quantum, h->signal_window, quantum, signal_on);
}

int YabStateLoad(const void *buffer, size_t size) {
  const uint8_t *data = (const uint8_t *)buffer;
  KssHeader h;
  KssSection sec[64];
  uint8_t *raw[64];
  size_t pos = KSS_HEADER_SIZE;
  uint32_t i, k;
  int err = KssParseHeader(buffer, size, &h);
  if (err == KSS_ERR_VERSION) {
    YuiMsg("Sauvegarde d'état refusée : format version %u, ce programme lit la version %u\n", h.format, KSS_FORMAT_VERSION);
    return err;
  }
  if (err) { YuiMsg("Sauvegarde d'état refusée : %s\n", KssErrorText(err)); return err; }
  if ((err = quiesce()) != 0) return err;
  report_origin(&h);
  if (cdip != NULL && (strncmp(h.game_id, cdip->itemnum, 11) != 0 || h.game_crc != cdip->ipcrc)) {
    YuiMsg("Sauvegarde d'état refusée : elle vient du jeu %s (CRC %08X), le disque chargé est %s (CRC %08X)\n", h.game_id, h.game_crc,
           cdip->itemnum, cdip->ipcrc);
    return KSS_ERR_GAME;
  }
  if (h.nb_sections > 64) return KSS_ERR_SECTION;
  memset(raw, 0, sizeof raw);

  /* Première passe : tout vérifier et décompresser, sans toucher à la machine. */
  for (i = 0; i < h.nb_sections && !err; i++) {
    KssSection *s = &sec[i];
    if ((err = KssNextSection(buffer, size, &pos, s)) != 0) break;
    for (k = 0; k < NB_UNITS; k++)
      if (memcmp(units[k].tag, s->tag, 4) == 0) break;
    if (k == NB_UNITS) { YuiMsg("Sauvegarde d'état : section inconnue « %s » ignorée\n", s->tag); continue; }
    if (s->version > units[k].version || s->version == 0) {
      YuiMsg("Sauvegarde d'état refusée : section « %s » version %u, ce programme lit jusqu'à la version %u\n", s->tag, s->version, units[k].version);
      err = KSS_ERR_SECTION;
      break;
    }
    if ((s->flags & KSS_SEC_LEGACY) && h.abi != host_abi()) { err = KSS_ERR_ABI; break; }
    raw[i] = (uint8_t *)malloc(s->raw_size ? s->raw_size : 1);
    if (raw[i] == NULL) { err = KSS_ERR_MEMORY; break; }
    if (s->flags & KSS_SEC_DEFLATE) {
      uLongf got = s->raw_size;
      if (uncompress(raw[i], &got, data + s->offset, s->stored_size) != Z_OK || got != s->raw_size) { err = KSS_ERR_SECTION; break; }
    } else {
      if (s->stored_size != s->raw_size) { err = KSS_ERR_SECTION; break; }
      memcpy(raw[i], data + s->offset, s->raw_size);
    }
    if (KssCrc32(0, raw[i], s->raw_size) != s->crc) { YuiMsg("Sauvegarde d'état : section « %s » abîmée\n", s->tag); err = KSS_ERR_CRC; }
  }
  if (!err) {
    if (pos + 8 > size || memcmp(data + pos, "KSSE", 4) != 0) err = KSS_ERR_TRUNCATED;
    else if (KssCrc32(0, data, pos) != ((uint32_t)data[pos + 4] | ((uint32_t)data[pos + 5] << 8) | ((uint32_t)data[pos + 6] << 16) | ((uint32_t)data[pos + 7] << 24)))
      err = KSS_ERR_CRC;
  }

  /* Seconde passe : appliquer, dans l'ordre de la table des unités. */
  for (k = 0; k < NB_UNITS && !err; k++) {
    StateIO io = {0};
    for (i = 0; i < h.nb_sections; i++)
      if (raw[i] != NULL && memcmp(units[k].tag, sec[i].tag, 4) == 0) break;
    if (i == h.nb_sections) { YuiMsg("ATTENTION : la sauvegarde n'a pas de section « %s », cette unité garde son état courant\n", units[k].tag); continue; }
    io.buf = raw[i];
    io.size = sec[i].raw_size;
    io.loading = 1;
    io.version = sec[i].version;
    units[k].sync(&io);
    if (io.error || io.pos != io.size) {
      YuiMsg("Sauvegarde d'état : section « %s » incohérente (%zu octets lus sur %zu)\n", units[k].tag, io.pos, io.size);
      err = KSS_ERR_SECTION;   /* la machine est dans un état partiel : à redémarrer */
    }
  }
  for (i = 0; i < 64; i++) free(raw[i]);
  if (err) YuiMsg("Sauvegarde d'état : échec du chargement (%s)\n", KssErrorText(err));
  return err;
}
