/* Journal de démarrage et de plantage (Android) : un téléphone n'a pas de console, et RetroArch se ferme
   sans un mot. Le cœur note chaque étape du démarrage, et le signal reçu s'il plante ; au chargement
   suivant, il montre la raison à l'écran et copie le journal à côté du jeu. */
#ifndef MIMAS_JOURNAL_PLANTAGE_H
#define MIMAS_JOURNAL_PLANTAGE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Lit le journal du lancement précédent. Rend 1 s'il a planté ou s'est arrêté avant la fin du démarrage
   (resume : une phrase ; copie : où ranger le journal entier, NULL pour non), puis l'oublie. */
int journal_precedent(char *resume, size_t taille, const char *copie);
void journal_ouvrir(void);                     /* nouveau journal, et gestionnaire de signaux */
void journal_etape(const char *fmt, ...);
void journal_image(void);                      /* une image rendue ; à la 300e, le démarrage est réussi */
void journal_fermer(void);                     /* arrêt normal */

#ifdef __cplusplus
}
#endif

#endif
