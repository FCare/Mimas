/*  Tracé exact du VDP1 : port en C de l'automate de tracé du VDP1 du cœur MiSTer Saturn
    (rtl/Saturn/VDP1/VDP1.sv, MiSTer-devel commit 964714a), au niveau des points écrits.

    Référence du nouveau rendu VDP1 (docs/modernisation/VDP1_EXACT.md) : ce module ne dépend
    de rien d'autre dans Kronos, pour servir aussi aux bancs sur l'hôte (tests/vdp1).

    Deux étages, comme dans le rendu GPU :
      - le marcheur (v1x_commande) suit l'automate d'une commande jusqu'au début de chaque
        ligne et rend la ligne sous forme d'un enregistrement V1xLigne (avec sa commande,
        V1xCmd) ;
      - le tracé d'une ligne (v1x_tracer_ligne) refait la boucle de tracé de l'automate à
        partir de cet enregistrement. Le shader du GPU en est la transcription.
    Sans rappel de ligne, v1x_commande trace chaque ligne aussitôt : c'est le modèle de
    référence, identique à MiSTer écriture par écriture (tests/vdp1/lancer.sh).

    Les attentes de cycles (mémoires, divisions) n'existent pas ici : les points écrits, leur
    ordre et leurs valeurs sont ceux de MiSTer ; la durée est estimée à part (PROVISOIRE). */
#ifndef VDP1_EXACT_H
#define VDP1_EXACT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* État du VDP1 qui survit d'une commande à l'autre (registres de l'automate). */
typedef struct {
  /* registres écrits par le processeur */
  uint16_t tvmr;          /* TVM[2:0] */
  uint16_t fbcr;          /* DIE et DIL tels que pris au début du tracé, EOS */
  /* registres posés par les commandes de découpe et de coordonnées */
  int16_t ux1, uy1, ux2, uy2;   /* découpe utilisateur, 10 bits */
  int16_t sx2, sy2;             /* découpe système, 10 bits */
  int16_t locx, locy;           /* coordonnée locale, 12 bits */
  /* tables lues au début des commandes (gardées d'une commande à l'autre comme dans MiSTer) */
  uint16_t grd[4];
  uint16_t clt[16];
  /* mémoire de la file de motifs (deux mots, jamais effacée : une lecture au-delà de la
     rangée relit un ancien motif, comme dans MiSTer) */
  uint16_t fifo[2];
  int hss_en;             /* HSS_EN de la dernière ligne (départ de la file de la suivante) */
  uint32_t clip_h;        /* CLIP_H : posé par les quadrilatères, gardé pour les lignes */
  /* pour le banc */
  uint32_t adr_commande;  /* adresse (octets) de la commande en cours */
  long hors_file;         /* lectures au-delà de la file de motifs (motif périmé) */
  double stat[16];        /* grandeurs pour caler le modèle de temps (tests/vdp1/temps.py) */
} V1xEtat;

/* Ce que le tracé d'une ligne lit de sa commande. */
typedef struct {
  uint32_t comm;          /* CMDCTRL.COMM */
  uint32_t pmod;          /* CMDPMOD */
  uint32_t colr;          /* CMDCOLR */
  uint32_t w;             /* ORIG_WIDTH (largeur de texture en points, 9 bits) */
  uint32_t tvmr, fbcr;    /* TVMR, FBCR (DIE, DIL) */
  uint32_t sx2, sy2, ux1, uy1, ux2, uy2;   /* découpes (10 bits) */
  uint32_t locx, locy;    /* coordonnée locale (12 bits) */
  uint16_t clt[16];       /* table de couleurs lue au début de la commande */
} V1xCmd;

/* Une ligne, telle que l'automate la commence (état à la sortie de CMDS_GRD_CALC_LINE). */
typedef struct {
  uint32_t cmd;           /* rang de la commande dans le lot (pour le GPU) */
  uint32_t etat;          /* 0 sprite normal, 1 sprite agrandi, 2 ligne (déformé, polygone, lignes) */
  uint32_t ax, ay, bx, by;          /* LINE_VERTA, LINE_VERTB (12 bits) */
  uint32_t dirx, diry, line_s;      /* LINE_DIRX, LINE_DIRY, LINE_S */
  uint32_t le, lei, lea;            /* LINE_ERROR, _INC, _ADJ (14 bits) */
  uint32_t te, tei, tea;            /* TEXT_ERROR, _INC, _ADJ (14 bits) */
  uint32_t aaxi, aayi;              /* AA_X_INC, AA_Y_INC (12 bits) */
  uint32_t scx1, scy1, scx2, scy2;  /* découpe en coordonnées locales (13 bits) */
  uint32_t hss_en, dir0;            /* HSS_EN, DIR[0] */
  uint32_t g[3], gs[3], gdir[3];    /* LINE_GHCOLOR (5.12) et son pas, par composante */
  /* file de motifs : motif k = texel lu à PAT_CNT = depart + k * pas */
  uint32_t spr_read;                /* 0 : ligne sans texture (file vide, motif 0) */
  uint32_t tex_base;                /* SPR_ADDR (adresse en mots de la rangée) */
  uint32_t tex_depart, tex_pas, tex_total, tex_dirx;
  uint32_t perime[2];               /* mémoire de la file au début de la ligne (estimée par le marcheur) */
} V1xLigne;

/* Point que le VDP1 écrit dans le tampon de tracé, dans l'ordre. */
typedef struct {
  uint32_t adr;    /* adresse du mot dans le tampon (mots de 16 bits, 17 bits) */
  uint16_t val;    /* mot écrit */
  uint8_t  we;     /* octets écrits : bit 1 octet haut, bit 0 octet bas */
} V1xEcriture;

/* Écriture avant calcul de couleur (ce que le GPU range dans la liste d'un mot du tampon). */
typedef struct {
  uint32_t adr;    /* mot du tampon */
  uint32_t x;      /* coordonnée d'écran x (sa parité choisit l'octet en 8 bits) */
  uint16_t orig;   /* couleur d'origine */
  uint16_t gour;   /* couleur de Gouraud retenue (15 bits) */
  uint32_t rang;   /* rang de l'écriture dans la ligne */
} V1xFragment;

typedef void (*V1xRappel)(void* ctx, const V1xEcriture* e);
typedef void (*V1xRappelLigne)(void* ctx, const V1xCmd* c, const V1xLigne* l);
typedef void (*V1xRappelPoint)(void* ctx, const V1xFragment* f);

/* Accès mémoire : VRAM du VDP1 (512 Ko, octets dans l'ordre de la Saturn, gros-boutiste) et
   tampon de tracé (131 072 mots de 16 bits, valeurs natives). */
typedef struct {
  const uint8_t* vram;
  uint16_t* fb;
  V1xRappel rappel;        /* chaque écriture effective (modèle de référence) */
  void* ctx;
  V1xRappelLigne ligne;    /* si non NULL : marcheur seul, chaque ligne est rendue ici */
  void* ctx_ligne;
  long max_pas;            /* garde-fou : nombre maximal de pas de l'automate (0 = sans limite) */
} V1xMemoire;

void v1x_etat_init(V1xEtat* s);

/* Exécute la commande de 32 octets rangée à l'adresse `adr` (octets) de la VRAM, comme le
   VDP1 de MiSTer : commandes de tracé, de découpe et de coordonnée locale. Ne suit pas les
   sauts (voir v1x_liste). Rend une estimation de sa durée en cycles d'horloge du système
   (PROVISOIRE), -1 si le garde-fou est atteint. */
long v1x_commande(V1xEtat* s, const V1xMemoire* m, uint32_t adr);

/* Exécute toute une liste de commandes depuis l'adresse 0 (sauts, appels, fin), comme après
   une écriture de PTMR. Rend 0 si la fin est atteinte, -1 si la liste boucle sans fin ou
   contient une commande invalide (MiSTer la relit alors sans fin). */
int v1x_liste(V1xEtat* s, const V1xMemoire* m, long max_commandes);

/* Trace une ligne : appelle `point` pour chaque écriture, dans l'ordre (si `point` est NULL,
   applique le calcul de couleur et écrit dans m->fb, avec m->rappel). `perime` (deux mots) est
   la mémoire de la file de motifs ; elle est mise à jour en fin de ligne. Rend le nombre de
   motifs lus (pointeur de lecture final). */
uint32_t v1x_tracer_ligne(const V1xCmd* c, const V1xLigne* l, const V1xMemoire* m, uint16_t perime[2],
                          V1xRappelPoint point, void* ctx, long* hors_file);

/* Calcul de couleur d'un fragment sur le mot `fond` du tampon (étage d'écriture de MiSTer) ;
   rend le nouveau mot et, si e n'est pas NULL, l'écriture faite. */
uint16_t v1x_appliquer(const V1xCmd* c, const V1xFragment* f, uint16_t fond, V1xEcriture* e);

#ifdef __cplusplus
}
#endif

#endif
