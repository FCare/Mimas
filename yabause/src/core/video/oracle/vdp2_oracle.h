/*  Rendu « oracle » du VDP2 : modèle logiciel de référence, point par point, de la sortie du VDP2
    (docs/RENDU_ORACLE.md).

    Il rend une rangée de l'image à partir de ce que le VDP2 voit à cette ligne : ses registres,
    la VRAM, la CRAM, et les points que le VDP1 lui envoie. Il ne dépend de rien d'autre dans
    Kronos (C portable, sans état global caché), pour servir aussi bien dans le cœur (comparaison
    avec le rendu Vulkan, KRONOS_ORACLE) que sur l'hôte (bancs, tests/oracle).

    Sources de vérité, dans l'ordre (règle de Francois) : le cœur MiSTer Saturn (VDP2.sv,
    VDP2_pkg.sv), puis Mednafen (src/ss/vdp2_render.cpp), puis le manuel du VDP2 corrigé
    (« Kronos Team Fixes »). Quand MiSTer et Mednafen concordent ils l'emportent sur le manuel ;
    s'ils divergent, MiSTer gagne. Chaque choix discutable porte PROVISOIRE dans vdp2_oracle.c.

    Le modèle de référence du banc matériel (tests/materiel/modele/vdp2ref.c, écrit d'après le
    manuel puis aligné sur MiSTer) a servi de point de départ : l'oracle en reprend les règles,
    sans ses refus, et ajoute ce qui manquait (cycles d'accès à la VRAM, RBG en 16.16, tables de
    coefficients en CRAM, couleur de ligne des coefficients, motif de dépassement, haute
    résolution...). */
#ifndef VDP2_ORACLE_H
#define VDP2_ORACLE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VDP2O_NREGS 0x90   /* registres 000H à 11EH, un mot par adresse paire */
#define VDP2O_LMAX 704

/* Écran du dessus d'un point (diagnostic). */
enum {
  VDP2O_NBG0 = 0, VDP2O_NBG1, VDP2O_NBG2, VDP2O_NBG3,
  VDP2O_RBG0 = 4, VDP2O_RBG1 = 5, VDP2O_SPRITE = 6, VDP2O_FOND = 7, VDP2O_ETEINT = 8
};
extern const char* const vdp2o_noms[9];

/* État qui passe d'une ligne à l'autre : accumulateurs des paramètres de rotation
   (Xst, Yst, KAy), comme dans MiSTer (repartis de la table à la première ligne de l'image). */
typedef struct {
  int32_t xst[2], yst[2];
  int64_t kay[2];
} Vdp2oContexte;

typedef struct {
  const uint8_t* vram;    /* 512 Ko, octets dans l'ordre de la Saturn */
  const uint8_t* cram;    /* 4 Ko, octets dans l'ordre de la Saturn */
  const uint16_t* regs;   /* VDP2O_NREGS mots : regs[a >> 1] = registre d'adresse a */
  const uint16_t* vdp1;   /* points que le VDP1 envoie pour cette rangée (un mot par point
                             affiché, octet haut à FFH en mode 8 bits), ou NULL : pas de sprite */
  int ligne;              /* ligne du VDP2 (0 = première ligne affichée) */
  int y;                  /* rangée de l'image (= ligne, ou 2 x ligne + trame en double densité) */
  int trame;              /* 0 ou 1 (entrelacé) */
  const uint32_t* exbg;   /* écran externe (carte MPEG) : 32 mots d'en-tête puis plans Y, Cb, Cr
                             (format de vk_nbg.c, vknbg_exbg_capture), ou NULL */
} Vdp2oEntree;

typedef struct {
  int w;                          /* largeur de la rangée */
  uint32_t rgb[VDP2O_LMAX];       /* 0x00BBGGRR, 8 bits par composante */
  uint8_t couche[VDP2O_LMAX];     /* écran du dessus (VDP2O_*) */
} Vdp2oSortie;

/* Taille de l'image d'après TVMD (et TVSTAT : PAL). */
void vdp2o_dimensions(const uint16_t* regs, int* w, int* h, int* double_densite);

void vdp2o_init(Vdp2oContexte* c);

/* Rend une rangée. Les rangées d'une image doivent venir dans l'ordre des lignes (ligne 0 en
   premier) : les accumulateurs de rotation en dépendent. */
void vdp2o_ligne(Vdp2oContexte* c, const Vdp2oEntree* e, Vdp2oSortie* s);

/* Diagnostic : si vdp2o_detail_x >= 0, vdp2o_ligne écrit dans vdp2o_detail la pile du point x
   (données du sprite, écrans présents triés par priorité, couleur, calcul de couleur). */
extern int vdp2o_detail_x;
extern char vdp2o_detail[1024];

#ifdef __cplusplus
}
#endif

#endif
