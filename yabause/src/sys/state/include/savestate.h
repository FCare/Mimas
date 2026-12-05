/*  Sauvegarde d'état de Kronos : conteneur à sections, versionné, compressé.
    Format décrit dans docs/SAVESTATE.md. Tout est écrit en petit-boutiste, champ par champ. */
#ifndef SAVESTATE_H
#define SAVESTATE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Version du format : incrémentée à toute rupture (en-tête ou conteneur). Les unités ont
   chacune leur version de section. */
#define KSS_FORMAT_VERSION 1
#define KSS_MAGIC "KRONOSST"
#define KSS_HEADER_SIZE 160
#define KSS_SECTION_HEADER_SIZE 20

/* Drapeaux de section */
#define KSS_SEC_DEFLATE 0x01   /* charge utile compressée (zlib, flux deflate) */
#define KSS_SEC_LEGACY  0x02   /* charge utile héritée de Yabause : structures brutes, dépend de l'ABI */

/* En-tête décodé (savestate_info.c, sans dépendance à l'émulateur). */
typedef struct {
  uint32_t format;        /* version du format */
  uint32_t header_size;
  uint8_t  git_hash[20];  /* commit du binaire qui a écrit le fichier */
  uint8_t  git_dirty;     /* sources modifiées par rapport à ce commit */
  uint8_t  sh2_core;      /* 0 interpréteur, 1 recompilateur, 2 interpréteur de débogage */
  uint8_t  is_pal;
  uint8_t  abi;           /* bit 0 : hôte gros-boutiste ; bits 1-2 : taille des pointeurs / 4 */
  uint64_t git_diff_hash; /* empreinte des modifications non commitées (0 si arbre propre) */
  uint32_t git_date;      /* date du commit (secondes Unix) */
  char     game_id[12];   /* numéro de produit du disque */
  char     game_version[8];
  uint32_t game_crc;      /* CRC32 du premier secteur du disque (IP.BIN) */
  uint32_t bios_crc;      /* CRC32 du BIOS */
  uint32_t frame;         /* numéro d'image */
  uint64_t master_cycles; /* cycles SH-2 maître demandés depuis la mise sous tension */
  uint8_t  use_cache;     /* réglages qui influencent l'exécution */
  uint8_t  cart_type;
  uint8_t  scsp_mode;     /* 0 fil libre, 1 synchrone, 2 horizons d'une ligne */
  uint8_t  is_stv;
  uint16_t quantum;       /* quantum d'entrelacement des SH-2 (cycles) */
  uint8_t  signal_window; /* fenêtre de dialogue maître/esclave active */
  uint8_t  region;
  uint32_t basetime;      /* date de départ de l'horloge de la console */
  uint32_t nb_sections;
  uint32_t file_size;
  uint32_t state_crc;     /* CRC32 des sommes de contrôle des sections : empreinte de l'état */
  char     git_branch[32];
  uint32_t header_crc;
} KssHeader;

typedef struct {
  char     tag[5];
  uint16_t version;
  uint8_t  flags;
  uint32_t stored_size;
  uint32_t raw_size;
  uint32_t crc;           /* CRC32 de la charge utile décompressée */
  size_t   offset;        /* position de la charge utile dans le fichier */
} KssSection;

/* Décodage sans émulateur. Retour : 0, ou un code négatif (KSS_ERR_*). */
#define KSS_ERR_TRUNCATED  (-1)
#define KSS_ERR_MAGIC      (-2)
#define KSS_ERR_VERSION    (-3)
#define KSS_ERR_CRC        (-4)
#define KSS_ERR_GAME       (-5)
#define KSS_ERR_SECTION    (-6)
#define KSS_ERR_ABI        (-7)
#define KSS_ERR_MEMORY     (-8)
#define KSS_ERR_NOT_READY  (-9)
int KssParseHeader(const void *data, size_t size, KssHeader *h);
/* Section n (à partir de 0) ; pos = position de son en-tête, mise à jour vers la suivante. */
int KssNextSection(const void *data, size_t size, size_t *pos, KssSection *s);
/* Texte lisible de l'en-tête et de la table des sections. */
int KssDescribe(const void *data, size_t size, char *out, size_t out_size);
uint32_t KssCrc32(uint32_t crc, const void *data, size_t size);
const char *KssErrorText(int err);

/* ------------------------------------------------------------------------------------ */
/* Sérialisation d'une unité : la même fonction écrit et relit (io->loading).            */

typedef struct StateIO {
  uint8_t *buf;
  size_t pos, size, cap;
  int loading;
  int error;      /* lecture au-delà de la section, mémoire épuisée */
  int version;    /* version de la section en cours */
  int flags;      /* drapeaux de section posés par l'unité à l'écriture (KSS_SEC_LEGACY) */
} StateIO;

void StateSync8(StateIO *io, uint8_t *v);
void StateSync16(StateIO *io, uint16_t *v);
void StateSync32(StateIO *io, uint32_t *v);
void StateSync64(StateIO *io, uint64_t *v);
void StateSyncBytes(StateIO *io, void *p, size_t n);
void StateSyncArray16(StateIO *io, void *p, size_t n);   /* n éléments de 16 bits */
void StateSyncArray32(StateIO *io, void *p, size_t n);   /* n éléments de 32 bits */
/* Pont vers une unité pas encore migrée : son ancien bloc Yabause (structures brutes) est
   rangé tel quel dans la section, marquée KSS_SEC_LEGACY. */
void StateSyncLegacy(StateIO *io, const char *tag, int (*save)(void **), int (*load)(const void *, int, int));

/* La largeur écrite est dans le nom : indépendante du type C du champ (int, enum, champ de
   bits, booléen...). */
#define ST8(io, x)  do { uint8_t  st_ = (uint8_t)(x);  StateSync8((io), &st_);  if ((io)->loading) (x) = st_; } while (0)
#define ST16(io, x) do { uint16_t st_ = (uint16_t)(x); StateSync16((io), &st_); if ((io)->loading) (x) = st_; } while (0)
#define ST32(io, x) do { uint32_t st_ = (uint32_t)(x); StateSync32((io), &st_); if ((io)->loading) (x) = st_; } while (0)
#define ST64(io, x) do { uint64_t st_ = (uint64_t)(x); StateSync64((io), &st_); if ((io)->loading) (x) = st_; } while (0)
/* Champs signés plus étroits que int : relus avec leur signe. */
#define STS8(io, x)  do { uint8_t  st_ = (uint8_t)(x);  StateSync8((io), &st_);  if ((io)->loading) (x) = (int8_t)st_; } while (0)
#define STS16(io, x) do { uint16_t st_ = (uint16_t)(x); StateSync16((io), &st_); if ((io)->loading) (x) = (int16_t)st_; } while (0)
#define STS32(io, x) do { uint32_t st_ = (uint32_t)(x); StateSync32((io), &st_); if ((io)->loading) (x) = (int32_t)st_; } while (0)
#define STS64(io, x) do { uint64_t st_ = (uint64_t)(x); StateSync64((io), &st_); if ((io)->loading) (x) = (int64_t)st_; } while (0)
#define STBYTES(io, p, n) StateSyncBytes((io), (p), (n))
#define STA16(io, p, n) StateSyncArray16((io), (p), (n))
#define STA32(io, p, n) StateSyncArray32((io), (p), (n))
/* Flottant simple précision : son image binaire IEEE 754. */
#define STF32(io, x) do { uint32_t st_; float stf_ = (x); memcpy(&st_, &stf_, 4); StateSync32((io), &st_); \
                          if ((io)->loading) { memcpy(&stf_, &st_, 4); (x) = stf_; } } while (0)
/* Pointeur dans un tableau : écrit comme un indice (0xFFFFFFFF pour NULL). */
#define STPTR(io, p, base, count) do { uint32_t st_ = (p) ? (uint32_t)((p) - (base)) : 0xFFFFFFFFu; StateSync32((io), &st_); \
                          if ((io)->loading) (p) = (st_ < (uint32_t)(count)) ? (base) + st_ : NULL; } while (0)

/* ------------------------------------------------------------------------------------ */
/* Interface de l'émulateur (savestate.c).                                               */

/* Sauvegarde dans un tampon alloué (à libérer par free). Retour 0 ou KSS_ERR_*. */
int YabStateSave(void **buffer, size_t *size);
/* Chargement. Le fichier est vérifié en entier avant de toucher à la machine. */
int YabStateLoad(const void *buffer, size_t size);
/* Niveau de compression zlib (0 : sans, 1 à 9). */
void YabStateSetCompression(int level);
/* Empreinte de l'état complet, sans compresser : une ligne « ETIQ=crc ... total=crc ». */
int YabStateFingerprint(char *out, size_t out_size);
/* À appeler à la fin de chaque intervalle d'émulation. */
extern uint64_t g_master_cycles;

#ifdef __cplusplus
}
#endif

#endif
