/*  Sauvegarde d'état de Kronos : lecture de l'en-tête et de la table des sections.
    Ce fichier ne dépend pas de l'émulateur : il est aussi compilé dans kronos-run
    (--state-info) pour savoir quel commit a écrit un fichier. Format : docs/SAVESTATE.md. */
#include "savestate.h"

#include <stdio.h>
#include <string.h>

static uint32_t crc_table[256];

uint32_t KssCrc32(uint32_t crc, const void *data, size_t size) {
  const uint8_t *p = (const uint8_t *)data;
  size_t i;
  if (crc_table[1] == 0) {
    uint32_t n, k;
    for (n = 0; n < 256; n++) {
      uint32_t c = n;
      for (k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      crc_table[n] = c;
    }
  }
  crc = ~crc;
  for (i = 0; i < size; i++) crc = crc_table[(crc ^ p[i]) & 0xFF] ^ (crc >> 8);
  return ~crc;
}

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static uint64_t rd64(const uint8_t *p) { return (uint64_t)rd32(p) | ((uint64_t)rd32(p + 4) << 32); }

const char *KssErrorText(int err) {
  switch (err) {
    case 0: return "aucune erreur";
    case KSS_ERR_TRUNCATED: return "fichier tronqué";
    case KSS_ERR_MAGIC: return "ce n'est pas une sauvegarde d'état Kronos";
    case KSS_ERR_VERSION: return "version de format inconnue";
    case KSS_ERR_CRC: return "somme de contrôle fausse (fichier abîmé)";
    case KSS_ERR_GAME: return "sauvegarde d'un autre jeu";
    case KSS_ERR_SECTION: return "section illisible ou de version inconnue";
    case KSS_ERR_ABI: return "section héritée écrite par une autre architecture";
    case KSS_ERR_MEMORY: return "mémoire épuisée";
    case KSS_ERR_NOT_READY: return "machine pas prête";
    default: return "erreur inconnue";
  }
}

int KssParseHeader(const void *data, size_t size, KssHeader *h) {
  const uint8_t *p = (const uint8_t *)data;
  memset(h, 0, sizeof *h);
  if (size < 16) return KSS_ERR_TRUNCATED;
  if (memcmp(p, KSS_MAGIC, 8) != 0) return KSS_ERR_MAGIC;
  h->format = rd32(p + 8);
  h->header_size = rd32(p + 12);
  /* La version est lue avant tout le reste : un format futur peut avoir un autre en-tête. */
  if (h->format != KSS_FORMAT_VERSION) return KSS_ERR_VERSION;
  if (size < KSS_HEADER_SIZE || h->header_size != KSS_HEADER_SIZE) return KSS_ERR_TRUNCATED;
  memcpy(h->git_hash, p + 16, 20);
  h->git_dirty = p[36];
  h->sh2_core = p[37];
  h->is_pal = p[38];
  h->abi = p[39];
  h->git_diff_hash = rd64(p + 40);
  h->git_date = rd32(p + 48);
  memcpy(h->game_id, p + 52, 12); h->game_id[11] = 0;
  memcpy(h->game_version, p + 64, 8); h->game_version[7] = 0;
  h->game_crc = rd32(p + 72);
  h->bios_crc = rd32(p + 76);
  h->frame = rd32(p + 80);
  h->nb_sections = rd32(p + 84);
  h->master_cycles = rd64(p + 88);
  h->use_cache = p[96];
  h->cart_type = p[97];
  h->scsp_mode = p[98];
  h->is_stv = p[99];
  h->quantum = rd16(p + 100);
  h->signal_window = p[102];
  h->region = p[103];
  h->basetime = rd32(p + 104);
  h->file_size = rd32(p + 108);
  h->state_crc = rd32(p + 112);
  memcpy(h->git_branch, p + 116, 32); h->git_branch[31] = 0;
  h->header_crc = rd32(p + 156);
  if (KssCrc32(0, p, 156) != h->header_crc) return KSS_ERR_CRC;
  return 0;
}

int KssNextSection(const void *data, size_t size, size_t *pos, KssSection *s) {
  const uint8_t *p = (const uint8_t *)data + *pos;
  if (*pos + KSS_SECTION_HEADER_SIZE > size) return KSS_ERR_TRUNCATED;
  memcpy(s->tag, p, 4); s->tag[4] = 0;
  s->version = rd16(p + 4);
  s->flags = p[6];
  s->stored_size = rd32(p + 8);
  s->raw_size = rd32(p + 12);
  s->crc = rd32(p + 16);
  s->offset = *pos + KSS_SECTION_HEADER_SIZE;
  if (s->stored_size > size - s->offset) return KSS_ERR_TRUNCATED;
  *pos = s->offset + s->stored_size;
  return 0;
}

static int add(char *out, size_t out_size, size_t *n, const char *fmt, ...)
#if defined(__GNUC__)
  __attribute__((format(printf, 4, 5)))
#endif
  ;
#include <stdarg.h>
static int add(char *out, size_t out_size, size_t *n, const char *fmt, ...) {
  va_list ap;
  int w;
  if (*n >= out_size) return 0;
  va_start(ap, fmt);
  w = vsnprintf(out + *n, out_size - *n, fmt, ap);
  va_end(ap);
  if (w > 0) *n += (size_t)w;
  if (*n > out_size) *n = out_size;
  return w;
}

int KssDescribe(const void *data, size_t size, char *out, size_t out_size) {
  static const char *const cores[] = {"interpréteur", "recompilateur dynamique", "interpréteur de débogage"};
  static const char *const scsp[] = {"fil libre", "synchrone", "horizons d'une ligne"};
  KssHeader h;
  KssSection s;
  size_t n = 0, pos, raw = 0;
  uint32_t i;
  char hex[41];
  int err = KssParseHeader(data, size, &h);
  if (out_size) out[0] = 0;
  if (err == KSS_ERR_VERSION) {
    add(out, out_size, &n, "version de format %u (ce programme lit la version %u)\n", h.format, KSS_FORMAT_VERSION);
    return err;
  }
  if (err) return err;
  for (i = 0; i < 20; i++) snprintf(hex + i * 2, 3, "%02x", h.git_hash[i]);
  add(out, out_size, &n, "format        : version %u\n", h.format);
  add(out, out_size, &n, "commit        : %s%s\n", hex, h.git_dirty ? " (arbre sale)" : "");
  if (h.git_dirty) add(out, out_size, &n, "modifications : empreinte %016llx\n", (unsigned long long)h.git_diff_hash);
  add(out, out_size, &n, "branche       : %s\n", h.git_branch[0] ? h.git_branch : "?");
  add(out, out_size, &n, "date du commit: %u (secondes Unix)\n", h.git_date);
  add(out, out_size, &n, "jeu           : %s version %s, CRC du premier secteur %08X\n", h.game_id[0] ? h.game_id : "(aucun disque)", h.game_version, h.game_crc);
  add(out, out_size, &n, "BIOS          : CRC %08X\n", h.bios_crc);
  add(out, out_size, &n, "SH-2          : %s, cache émulé %s, quantum %u cycles, fenêtre de dialogue %s\n",
      h.sh2_core < 3 ? cores[h.sh2_core] : "?", h.use_cache ? "oui" : "non", h.quantum, h.signal_window ? "oui" : "non");
  add(out, out_size, &n, "machine       : %s%s, cartouche type %u, zone %u, son %s, horloge de départ %u\n", h.is_stv ? "ST-V " : "",
      h.is_pal ? "PAL" : "NTSC", h.cart_type, h.region, h.scsp_mode < 3 ? scsp[h.scsp_mode] : "?", h.basetime);
  add(out, out_size, &n, "instant       : image %u, cycle maître %llu\n", h.frame, (unsigned long long)h.master_cycles);
  add(out, out_size, &n, "hôte          : %s-boutiste, pointeurs de %u bits\n", (h.abi & 1) ? "gros" : "petit", ((h.abi >> 1) & 3) * 32);
  add(out, out_size, &n, "empreinte     : %08X (état), fichier de %u octets\n", h.state_crc, h.file_size);
  add(out, out_size, &n, "sections      : %u\n", h.nb_sections);
  pos = KSS_HEADER_SIZE;
  for (i = 0; i < h.nb_sections; i++) {
    if ((err = KssNextSection(data, size, &pos, &s)) != 0) return err;
    raw += s.raw_size;
    add(out, out_size, &n, "  %-4s v%-2u %8u octets (%8u décompressés) CRC %08X%s\n", s.tag, s.version, s.stored_size, s.raw_size, s.crc,
        (s.flags & KSS_SEC_LEGACY) ? " [héritée, structures brutes]" : "");
  }
  add(out, out_size, &n, "total décompressé : %zu octets\n", raw);
  if (pos + 8 > size || memcmp((const uint8_t *)data + pos, "KSSE", 4) != 0) return KSS_ERR_TRUNCATED;
  if (KssCrc32(0, data, pos) != rd32((const uint8_t *)data + pos + 4)) {
    add(out, out_size, &n, "ATTENTION : somme de contrôle globale fausse\n");
    return KSS_ERR_CRC;
  }
  return 0;
}
