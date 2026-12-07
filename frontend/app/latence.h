// Mesure de la latence d'entrée de l'interface autonome (outil de mesure, inactif par défaut).
//
// KRONOS_LATENCE=<dossier> : horodatage (CLOCK_MONOTONIC) de chaque étape de la chaîne, de la
// lecture des manettes à la présentation de l'image, écrit dans <dossier>/images.csv
// (une ligne par image émulée), <dossier>/presentations.csv (une ligne par image présentée)
// et <dossier>/appuis.csv. Analyse : frontend/test/latence_analyse.py <dossier>.
//
// KRONOS_LATENCE_APPUI=1 : une manette virtuelle SDL appuie sur un bouton à des instants
// tirés au hasard (fil à part), pour suivre un appui de son horodatage à l'écran.
// KRONOS_LATENCE_MODE=fifo|immediate|mailbox : impose le mode de présentation.
// La fin de présentation est lue par VK_KHR_present_wait quand le pilote le propose.
#pragma once

#include <cstdint>

namespace kronos::latence {

bool actif();
uint64_t maintenant();  // ns, CLOCK_MONOTONIC

// Fil principal de l'interface.
void demarrer();                                  // après SDL_Init (manette virtuelle, fil d'appuis)
void arreter();                                   // écrit les fichiers
void debut_boucle(uint64_t t_avant_sondage);      // juste après SDL_PollEvent
void debut_image(uint16_t boutons);              // juste avant retro_run (boutons des deux ports donnés au cœur)
void fin_image();                                 // retour de retro_run
void present_soumis(uint64_t id, uint64_t t_avant, uint64_t t_apres, const char* mode);
void present_affiche(uint64_t id, uint64_t t);     // fin de vkWaitForPresentKHR (autre fil)
int mode_impose();                                // VkPresentModeKHR imposé, ou -1

// Appelés par l'hôte libretro pendant retro_run.
void lecture_entree();                            // le cœur lit l'état d'un port (début d'image, INTBACK)
void image_rendue();                              // le cœur rend son image (video_cb)

}  // namespace kronos::latence
