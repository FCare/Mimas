/*  Sauvegarde d'état de Mimas : écriture et lecture du conteneur.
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
#include "sh2core.h"
#include "sh2int_mimas.h"
#include "sh2dyn.h"
#include "smpc.h"
#include "yabause.h"
#include "yui.h"

#include "mimas_git_info.h"

uint64_t g_master_cycles = 0;
static int mss_level = 6;

/* ------------------------------------------------------------------------------------ */
/* Table des unités. L'ordre est celui de l'écriture et du chargement.                   */

void YabauseStateSync(StateIO *io);      /* yabause.c : ligne de temps de la machine */
void MemoryStateSync(StateIO *io);       /* memory.c : RAM de travail, mémoire de sauvegarde */
void SH2StateSync(SH2_struct *context, StateIO *io);   /* sh2core.c */
void ScuStateSync(StateIO *io);              /* scu.c */
void SmpcStateSync(StateIO *io);             /* smpc.c */
void Vdp1StateSync(StateIO *io);             /* vdp1.c */
void Vdp2StateSync(StateIO *io);             /* vdp2.c */
void CartStateSync(StateIO *io);             /* cs0.c */
void Cs2StateSync(StateIO *io);              /* cs2.c */
void MpegCarteStateSync(StateIO *io);        /* mpeg_carte.c : carte MPEG (Video CD) */
void SoundStateSync(StateIO *io);            /* scsp.c */
void DisplayStateSync(StateIO *io);          /* vdp2.c : image affichée (pas la machine) */
int YabauseStateQuantum(int *signal_on);

static void msh2_sync(StateIO *io) { SH2StateSync(MSH2, io); }
static void ssh2_sync(StateIO *io) { SH2StateSync(SSH2, io); }

typedef struct {
  const char *tag;
  uint16_t version;
  void (*sync)(StateIO *io);
  int machine;   /* 0 : hors de l'empreinte de l'état (affichage) */
} Unit;

static const Unit units[] = {
  {"SYS ", 2, YabauseStateSync, 1},   /* 2 : bus partagé des SH-2 (bus-cycle-exact) */
  {"MEM ", 1, MemoryStateSync, 1},
  {"CART", 1, CartStateSync, 1},
  {"CS2 ", 5, Cs2StateSync, 1},   /* 2 : recherche en cours (rapport périodique pendant la recherche) ; 3 : réglages des tâches 4 et 5 en attente ; 4 : porte des commandes de données (transfert ouvert, fin par la tâche 12) ; 5 : DRDY de 61H et 63H, EHST de 62H à venir, FIFO du port */
  {"MPEG", 3, MpegCarteStateSync, 1},   /* 2 : copies A7H-AAH et tampon de secteurs MPEG ; 3 : balayage, erreurs des décodeurs */
  {"MSH2", 4, msh2_sync, 1},   /* 3 : erreur d'adresse en attente ; 4 : multiplieur occupé */
  {"SSH2", 4, ssh2_sync, 1},
  {"SCSP", 3, SoundStateSync, 1},   /* 2 : SCSP au cycle (son-68k) ; 3 : 68000 exact au cycle de bus (Moira) */
  {"SCU ", 3, ScuStateSync, 1},   /* 2 : moteur de DMA daté (bus-cycle-exact) ; 3 : DMA vers les registres du VDP1 */
  {"SMPC", 2, SmpcStateSync, 1},   /* 2 : optimisation du temps de collecte des manettes */
  {"VDP1", 6, Vdp1StateSync, 1},
  {"VDP2", 1, Vdp2StateSync, 1},
  {"AFFI", 1, DisplayStateSync, 0},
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
  if (SH2Core->id == SH2CORE_MIMAS_DYNAREC) return 1;
  if (SH2Core->id == SH2CORE_MIMAS_INTERPRETER) return 0;
  return 2;
}

static uint8_t scsp_mode(void) { return g_scsp_exact ? 3 : (g_scsp_horizon ? 2 : (g_scsp_sync ? 1 : 0)); }

static uint32_t bios_crc(void) {
  static uint32_t crc;
  static const u8 *seen;
  if (BiosRom == NULL) return 0;
  if (seen != BiosRom) { crc = MssCrc32(0, BiosRom, 0x80000); seen = BiosRom; }
  return crc;
}

static void fill_header(uint8_t *p, uint32_t nb_sections, uint32_t file_size, uint32_t state_crc) {
  static const uint8_t hash[20] = MIMAS_GIT_HASH_BYTES;
  int signal_on = 0;
  const int quantum = YabauseStateQuantum(&signal_on);
  memset(p, 0, MSS_HEADER_SIZE);
  memcpy(p, MSS_MAGIC, 8);
  wr32(p + 8, MSS_FORMAT_VERSION);
  wr32(p + 12, MSS_HEADER_SIZE);
  memcpy(p + 16, hash, 20);
  p[36] = MIMAS_GIT_DIRTY;
  p[37] = sh2_core_kind();
  p[38] = (uint8_t)(yabsys.IsPal != 0);
  p[39] = host_abi();
  wr64(p + 40, MIMAS_GIT_DIFF_HASH);
  wr32(p + 48, MIMAS_GIT_DATE);
  if (cdip != NULL) {
    strncpy((char *)p + 52, cdip->itemnum, 11);
    strncpy((char *)p + 64, cdip->version, 7);
    wr32(p + 72, cdip->ipcrc);
  }
  wr32(p + 76, bios_crc());
  wr32(p + 80, yabsys.frame_count);
  wr32(p + 84, nb_sections);
  wr64(p + 88, g_master_cycles);
  p[96] = 1;   /* cache du SH-2 : toujours émulé (l'option n'existe plus) */
  p[97] = (uint8_t)(CartridgeArea ? CartridgeArea->carttype : 0);
  p[98] = scsp_mode();
  p[99] = yabsys.isSTV;
  wr16(p + 100, (uint16_t)quantum);
  p[102] = (uint8_t)signal_on;
  p[103] = SmpcInternalVars ? SmpcInternalVars->regionid : 0;
  wr32(p + 104, SmpcInternalVars ? SmpcInternalVars->basetime : 0);
  wr32(p + 108, file_size);
  wr32(p + 112, state_crc);
  strncpy((char *)p + 116, MIMAS_GIT_BRANCH, 31);
  wr32(p + 156, MssCrc32(0, p, 156));
}

/* Amène la machine au point de synchronisation : fils d'émulation au repos, compteurs
   paresseux rattrapés. Ne doit rien changer à la suite de l'émulation. */
static int quiesce(void) {
  if (MSH2 == NULL || SSH2 == NULL || HighWram == NULL) return MSS_ERR_NOT_READY;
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
  return io->error ? MSS_ERR_MEMORY : 0;
}

int YabStateSave(void **buffer, size_t *size) {
  StateIO io = {0};
  uint8_t *out = NULL, *p;
  size_t cap = 1 << 20, n = MSS_HEADER_SIZE;
  uint32_t state_crc = 0;
  size_t i;
  int err = quiesce();
  *buffer = NULL;
  *size = 0;
  if (err) return err;
  out = (uint8_t *)malloc(cap);
  if (out == NULL) return MSS_ERR_MEMORY;
  for (i = 0; i < NB_UNITS; i++) {
    const Unit *u = &units[i];
    uint32_t crc;
    uLongf stored;
    uint8_t flags;
    uint8_t summary[8];
    if ((err = unit_raw(u, &io)) != 0) break;
    flags = (uint8_t)io.flags;
    crc = MssCrc32(0, io.buf, io.size);
    stored = compressBound((uLong)io.size);
    if (n + MSS_SECTION_HEADER_SIZE + stored + 8 > cap) {
      while (n + MSS_SECTION_HEADER_SIZE + stored + 8 > cap) cap *= 2;
      p = (uint8_t *)realloc(out, cap);
      if (p == NULL) { err = MSS_ERR_MEMORY; break; }
      out = p;
    }
    p = out + n;
    if (mss_level > 0 && io.size > 64 &&
        compress2(p + MSS_SECTION_HEADER_SIZE, &stored, io.buf, (uLong)io.size, mss_level) == Z_OK && stored < io.size) {
      flags |= MSS_SEC_DEFLATE;
    } else {
      stored = (uLongf)io.size;
      memcpy(p + MSS_SECTION_HEADER_SIZE, io.buf, io.size);
    }
    memcpy(p, u->tag, 4);
    wr16(p + 4, u->version);
    p[6] = flags;
    p[7] = 0;
    wr32(p + 8, (uint32_t)stored);
    wr32(p + 12, (uint32_t)io.size);
    wr32(p + 16, crc);
    n += MSS_SECTION_HEADER_SIZE + stored;
    if (u->machine) {
      memcpy(summary, u->tag, 4);
      wr32(summary + 4, crc);
      state_crc = MssCrc32(state_crc, summary, 8);
    }
  }
  free(io.buf);
  if (err) { free(out); return err; }
  fill_header(out, (uint32_t)NB_UNITS, (uint32_t)(n + 8), state_crc);
  memcpy(out + n, "MSSE", 4);
  wr32(out + n + 4, MssCrc32(0, out, n));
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
    if (!units[i].machine) continue;   /* affichage : ni relu à chaque image ni compté */
    if ((err = unit_raw(&units[i], &io)) != 0) break;
    crc = MssCrc32(0, io.buf, io.size);
    memcpy(summary, units[i].tag, 4);
    wr32(summary + 4, crc);
    state_crc = MssCrc32(state_crc, summary, 8);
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
static void report_origin(const MssHeader *h) {
  static const uint8_t mine[20] = MIMAS_GIT_HASH_BYTES;
  char hex[41];
  int signal_on = 0;
  const int quantum = YabauseStateQuantum(&signal_on);
  hash_text(h->git_hash, hex);
  YuiMsg("Sauvegarde d'état : format %u, commit %s%s, image %u\n", h->format, hex, h->git_dirty ? " (arbre sale)" : "", h->frame);
  if (memcmp(h->git_hash, mine, 20) != 0)
    YuiMsg("ATTENTION : écrite par un autre commit que ce programme (%s%s) ; la suite peut différer\n", MIMAS_GIT_HASH, MIMAS_GIT_DIRTY ? ", arbre sale" : "");
  else if (h->git_dirty != MIMAS_GIT_DIRTY || h->git_diff_hash != MIMAS_GIT_DIFF_HASH)
    YuiMsg("ATTENTION : même commit, mais les modifications non commitées diffèrent (fichier %016llx, programme %016llx)\n",
           (unsigned long long)h->git_diff_hash, (unsigned long long)MIMAS_GIT_DIFF_HASH);
  if (h->bios_crc != bios_crc()) YuiMsg("ATTENTION : BIOS différent (fichier %08X, chargé %08X)\n", h->bios_crc, bios_crc());
  if (h->sh2_core != sh2_core_kind()) YuiMsg("Note : cœur SH-2 différent de celui de la sauvegarde (fichier %u, courant %u)\n", h->sh2_core, sh2_core_kind());
  if (h->scsp_mode != scsp_mode()) YuiMsg("ATTENTION : mode du fil son différent de celui de la sauvegarde\n");
  if (h->quantum != (uint16_t)quantum || h->signal_window != (uint8_t)signal_on)
    YuiMsg("ATTENTION : quantum des SH-2 différent (fichier %u/%u, courant %d/%d)\n", h->quantum, h->signal_window, quantum, signal_on);
}

int YabStateLoad(const void *buffer, size_t size) {
  const uint8_t *data = (const uint8_t *)buffer;
  MssHeader h;
  MssSection sec[64];
  uint8_t *raw[64];
  size_t pos = MSS_HEADER_SIZE;
  uint32_t i, k;
  int err = MssParseHeader(buffer, size, &h);
  if (err == MSS_ERR_VERSION) {
    YuiMsg("Sauvegarde d'état refusée : format version %u, ce programme lit la version %u\n", h.format, MSS_FORMAT_VERSION);
    return err;
  }
  if (err) { YuiMsg("Sauvegarde d'état refusée : %s\n", MssErrorText(err)); return err; }
  if ((err = quiesce()) != 0) return err;
  report_origin(&h);
  /* Les RAM sont écrites dans la disposition mémoire de l'hôte : même boutisme exigé. */
  if ((h.abi & 1) != (host_abi() & 1)) { YuiMsg("Sauvegarde d'état refusée : %s\n", MssErrorText(MSS_ERR_ABI)); return MSS_ERR_ABI; }
  if (cdip != NULL && (strncmp(h.game_id, cdip->itemnum, 11) != 0 || h.game_crc != cdip->ipcrc)) {
    YuiMsg("Sauvegarde d'état refusée : elle vient du jeu %s (CRC %08X), le disque chargé est %s (CRC %08X)\n", h.game_id, h.game_crc,
           cdip->itemnum, cdip->ipcrc);
    return MSS_ERR_GAME;
  }
  if (h.nb_sections > 64) return MSS_ERR_SECTION;
  memset(raw, 0, sizeof raw);

  /* Première passe : tout vérifier et décompresser, sans toucher à la machine. */
  for (i = 0; i < h.nb_sections && !err; i++) {
    MssSection *s = &sec[i];
    if ((err = MssNextSection(buffer, size, &pos, s)) != 0) break;
    for (k = 0; k < NB_UNITS; k++)
      if (memcmp(units[k].tag, s->tag, 4) == 0) break;
    if (k == NB_UNITS) { YuiMsg("Sauvegarde d'état : section inconnue « %s » ignorée\n", s->tag); continue; }
    if (s->version > units[k].version || s->version == 0) {
      YuiMsg("Sauvegarde d'état refusée : section « %s » version %u, ce programme lit jusqu'à la version %u\n", s->tag, s->version, units[k].version);
      err = MSS_ERR_SECTION;
      break;
    }
    raw[i] = (uint8_t *)malloc(s->raw_size ? s->raw_size : 1);
    if (raw[i] == NULL) { err = MSS_ERR_MEMORY; break; }
    if (s->flags & MSS_SEC_DEFLATE) {
      uLongf got = s->raw_size;
      if (uncompress(raw[i], &got, data + s->offset, s->stored_size) != Z_OK || got != s->raw_size) { err = MSS_ERR_SECTION; break; }
    } else {
      if (s->stored_size != s->raw_size) { err = MSS_ERR_SECTION; break; }
      memcpy(raw[i], data + s->offset, s->raw_size);
    }
    if (MssCrc32(0, raw[i], s->raw_size) != s->crc) { YuiMsg("Sauvegarde d'état : section « %s » abîmée\n", s->tag); err = MSS_ERR_CRC; }
  }
  if (!err) {
    if (pos + 8 > size || memcmp(data + pos, "MSSE", 4) != 0) err = MSS_ERR_TRUNCATED;
    else if (MssCrc32(0, data, pos) != ((uint32_t)data[pos + 4] | ((uint32_t)data[pos + 5] << 8) | ((uint32_t)data[pos + 6] << 16) | ((uint32_t)data[pos + 7] << 24)))
      err = MSS_ERR_CRC;
  }

  /* Une section peut encore se révéler incohérente pendant l'application (cartouche d'un autre
     type que celle branchée, par exemple) : la machine serait alors à moitié chargée. On garde
     l'état courant pour le remettre en cas d'échec ; RetroArch continue après un chargement raté. */
  void *avant = NULL;
  size_t avant_taille = 0;
  if (!err && YabStateSave(&avant, &avant_taille) != 0) avant = NULL;

  /* Seconde passe : appliquer, dans l'ordre de la table des unités. */
  for (k = 0; k < NB_UNITS && !err; k++) {
    StateIO io = {0};
    for (i = 0; i < h.nb_sections; i++)
      if (raw[i] != NULL && memcmp(units[k].tag, sec[i].tag, 4) == 0) break;
    if (i == h.nb_sections) {
      if (units[k].machine)  /* section d'affichage absente : normal hors entrelacé, fichiers anciens */
        YuiMsg("ATTENTION : la sauvegarde n'a pas de section « %s », cette unité garde son état courant\n", units[k].tag);
      continue;
    }
    io.buf = raw[i];
    io.size = sec[i].raw_size;
    io.loading = 1;
    io.version = sec[i].version;
    units[k].sync(&io);
    if (io.error || io.pos != io.size) {
      YuiMsg("Sauvegarde d'état : section « %s » incohérente (%zu octets lus sur %zu)\n", units[k].tag, io.pos, io.size);
      err = MSS_ERR_SECTION;   /* état partiel : l'état d'avant est remis plus bas */
    }
  }
  for (i = 0; i < 64; i++) free(raw[i]);
  if (err) YuiMsg("Sauvegarde d'état : échec du chargement (%s)\n", MssErrorText(err));
  if (err && avant != NULL) {
    if (YabStateLoad(avant, avant_taille) == 0) YuiMsg("Sauvegarde d'état : état d'avant le chargement remis\n");
  }
  free(avant);
  return err;
}
