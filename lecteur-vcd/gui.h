// Interface graphique du lecteur de Kronos : dessin dans une image de 512 x 256 points en 256 couleurs
// (NBG0 du VDP2), préparée en mémoire de travail puis recopiée par zones. Couleur 0 transparente
// (la vidéo de la carte ou la photo se voit dessous) ; les couleurs des panneaux ont le bit 15 de la
// CRAM à 1, ce qui les rend translucides (calcul de couleur du VDP2 selon le bit de poids fort).
#ifndef GUI_H
#define GUI_H

#include "socle.h"

#define L_ECRAN 352
#define H_ECRAN 240

// couleurs (indices de la palette)
#define C_VIDE    0
#define C_NOIR    1
#define C_BLANC   2
#define C_GRIS_C  3
#define C_GRIS    4
#define C_GRIS_F  5
#define C_ORANGE  6
#define C_ORANGE_F 7
#define C_JAUNE   8
#define C_BLEU_C  9
#define C_OMBRE   10
#define C_FOND    16     // 16 à 47 : dégradé du fond
#define C_PANNEAU 48     // 48 à 55 : panneaux translucides (du plus clair au plus sombre)
#define C_TOUCHE  56     // 56 à 63 : face des boutons (dégradé)
#define C_FOCUS   64     // 64 à 71 : bouton choisi (dégradé orange)
#define C_CARTE   72     // 72 à 79 : cartes des pistes (dégradé)

// icônes
enum { I_PRECEDENT, I_LECTURE, I_PAUSE, I_ARRET, I_SUIVANT, I_LISTE, I_RETOUR, I_VALIDE,
       I_GAUCHE, I_DROITE, I_HAUT, I_BAS, I_DIAPO, I_INFO, I_DISQUE, I_PHOTO };

void gui_init(void);                 // registres du VDP2 et palette (garde NBG1 tel quel)
void gui_photo(int oui);             // NBG1 : image point par point des photos (1) ou écran externe (0)
void gui_efface(int x, int y, int w, int h);
void gui_fond(int x, int y, int w, int h);       // dégradé du fond d'accueil
void gui_rect(int x, int y, int w, int h, u8 c);
void gui_arrondi(int x, int y, int w, int h, int r, u8 c);
void gui_arrondi_degrade(int x, int y, int w, int h, int r, u8 c0, int n);   // n teintes depuis c0, de haut en bas
void gui_cadre(int x, int y, int w, int h, int r, u8 c);
void gui_triangle(int x0, int y0, int x1, int y1, int x2, int y2, u8 c);
void gui_disque(int cx, int cy, int r, u8 c);
int  gui_texte(int x, int y, const char *t, u8 c, int taille);   // taille 1 (6 points par caractère) ou 2 (12) ; rend la largeur
int  gui_largeur(const char *t, int taille);
void gui_texte_ombre(int x, int y, const char *t, u8 c, int taille);
int  gui_chiffres(int x, int y, const char *t, u8 c);   // grands chiffres (14 x 24) et « : » ; rend la largeur
void gui_icone(int id, int cx, int cy, u8 c);            // icône de 20 x 20 centrée
void gui_bouton(int x, int y, int icone, int choisi);    // bouton de 30 x 30
void gui_maj(int x, int y, int w, int h);                // recopie la zone vers la VRAM
void gui_maj_tout(void);

#endif
