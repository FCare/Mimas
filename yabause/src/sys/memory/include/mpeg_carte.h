/*  Carte MPEG (Video CD / Movie Card) vue du bloc CD : commandes 90H-AFH, E0H-E2H (sous-code 1),
    états, interruptions, alimentation des décodeurs depuis les partitions, image et son produits.

    Émulation haut niveau : la carte n'exécute pas son code SH-1. Son comportement suit le guide
    Sega (CD communication I/F, MPEG part ; MPEG library) et la rétro-ingénierie du firmware du bloc
    CD et du code des cartes (LysergicWarp, Sega-Saturn-CDblock-Reverse-Engineering-Documentation).
    Voir docs/ETUDE_CARTE_MPEG.md et docs/modernisation/CARTE_MPEG.md.

    This file is part of Kronos (GPL v2 or later, see cs2.c).
*/

#ifndef MPEG_CARTE_H
#define MPEG_CARTE_H

#include "core.h"
#include "mpeg_dec.h"

#ifdef __cplusplus
extern "C" {
#endif

struct StateIO;

/* presente : 0 absente, 1 carte NTSC (code SH-1 version 1), 2 MK-80310 PAL (version 2) ; rom : fichier de la ROM de la carte (512 Ko), facultatif
   (seule la commande E2H, lecteur Video CD, en a besoin). */
void MpegCarteInit(int presente, const char *rom);
void MpegCarteDeInit(void);
void MpegCarteReset(void);

int  MpegCartePresente(void);
u8   MpegCarteVersion(void);          /* version renvoyée par Get Hardware Info (0 avant E0H) */

/* Commandes 90H-AFH et E0H/E1H (sous-code 1)/E2H. Retourne 1 si la commande est traitée. */
int  MpegCarteCommande(u8 commande);

/* Intervalle de la carte : un par VSYNC (VBLANK-IN). PROVISOIRE : moment exact non mesuré. */
void MpegCarteIntervalle(void);
/* Travail de fond (préparations des connexions), appelé avec le bloc CD. */
void MpegCarteExec(void);

/* Registre MPEGRGB (sortie vers l'hôte) */
u16  MpegCarteLitRGB(void);

/* Ce que le VDP2 reçoit sur l'entrée externe (EXBG) */
typedef struct {
   int actif;               /* la carte sort une image (affichage allumé) */
   const MpegImage *image;  /* image affichée, ou NULL (bord seul) */
   u16 bord;                /* couleur du bord, RVB 555 + bit 15 */
   u16 fen[5][2];           /* fenêtres telles que la commande A1H les a reçues */
   u16 controle;            /* mot de contrôle (fondu dans l'octet haut, effets) */
   u16 effets[3];           /* A4H : CR2, CR3, CR4 */
   u8  haute_def;
} MpegSortie;
const MpegSortie *MpegCarteSortie(void);

void MpegCarteStateSync(struct StateIO *io);

#ifdef __cplusplus
}
#endif

#endif
