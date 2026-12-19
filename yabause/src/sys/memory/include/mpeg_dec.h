/*  Décodeurs de la carte MPEG (Video CD) : vidéo MPEG-1 et son MPEG-1 couche II.

    Enveloppe de pl_mpeg (yabause/src/tools/pl_mpeg, MIT). La carte reçoit des flux élémentaires
    (le bloc CD en retire les en-têtes de paquets) : ce module ne voit que ces flux, les découpe en
    images, garde pour chacune ce que la carte rapporte (type, référence temporelle, code temporel
    du GOP) et rend les images décodées dans l'ordre d'affichage.

    Aucune horloge de l'hôte : tout est appelé depuis l'émulation (intervalles de la carte), donc
    déterministe.

    This file is part of Kronos (GPL v2 or later, see cs2.c).
*/

#ifndef MPEG_DEC_H
#define MPEG_DEC_H

#include "core.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MPEGDEC_LARGEUR_MAX  768
#define MPEGDEC_HAUTEUR_MAX  576

/* Ce que la carte garde d'une image (mot 6 de la carte et code temporel du GOP). */
typedef struct {
   u8  type;        /* 1 I, 2 P, 3 B, 4 D */
   u16 tref;        /* référence temporelle, 10 bits */
   u32 timecode;    /* code temporel du dernier GOP : 25 bits tels que dans l'en-tête */
   u8  gop;         /* première image d'un GOP */
   u8  sequence;    /* première image après un en-tête de séquence */
} MpegImageInfo;

/* Image décodée, dans l'ordre d'affichage. Plans pleins (Y) et demi (Cb, Cr). */
typedef struct {
   int largeur, hauteur;
   MpegImageInfo info;
   u8 *y, *cb, *cr;
} MpegImage;

/* Événements d'un appel de décodage (ordre de décodage) */
typedef struct {
   int images;            /* images décodées pendant l'appel (0 à 2) */
   MpegImageInfo derniere;/* la dernière décodée */
   int gop;               /* un GOP a commencé */
   int sequence;          /* un en-tête de séquence est passé */
   int fin_sequence;      /* le code de fin de séquence est passé */
} MpegDecEvt;

void MpegDecInit(void);
void MpegDecDeInit(void);

/* ---- vidéo ---- */
void MpegDecVideoRaz(void);                      /* tampon vidé, décodeur remis à zéro */
void MpegDecVideoPousse(const u8 *d, u32 n);     /* ajoute au flux élémentaire */
u32  MpegDecVideoEnAttente(void);                /* octets reçus pas encore décodés */
void MpegDecVideoFin(void);                      /* plus de données : rendre les dernières images */
/* Décode jusqu'à une image affichable. Retourne 1 si une image est rendue (dans *img). */
int  MpegDecVideoDecode(MpegImage *img, MpegDecEvt *evt);
int  MpegDecVideoTaille(int *largeur, int *hauteur, int *code_cadence);
int  MpegDecVideoFinVue(void);                   /* un code de fin de séquence a été reçu */
int  MpegDecVideoErreurs(void);                  /* fautes vues dans le flux depuis l'appel précédent */

/* ---- son ---- */
void MpegDecSonRaz(void);
void MpegDecSonPousse(const u8 *d, u32 n);
u32  MpegDecSonEnAttente(void);
/* Rend jusqu'à n échantillons stéréo (s16 entrelacés) ; retourne le nombre rendu. */
u32  MpegDecSonEchantillons(s16 *dst, u32 n);
int  MpegDecSonFrequence(void);
int  MpegDecSonErreurs(void);                    /* trames sans synchronisation depuis l'appel précédent */
int  MpegDecSonIllegal(void);                    /* couche, débit ou fréquence de la dernière trame invalide */

/* Images de travail : quatre bancs comme la carte */
MpegImage *MpegDecBanc(int i);

struct StateIO;
void MpegDecStateSync(struct StateIO *io);

#ifdef __cplusplus
}
#endif

#endif
