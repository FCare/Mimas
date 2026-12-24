// Fichiers choisis avec le sélecteur d'Android : l'application n'a pas de chemin, seulement des descripteurs
// ouverts par Java. Le cœur les voit sous saf://jeu/<nom> (yabause/src/libretro/vfs_fopen.c).
#pragma once
#include <libretro.h>
#include <string>

namespace mimas {
void fichiers_ajouter(const std::string& nom, int fd);
retro_vfs_interface* fichiers_vfs();
}  // namespace mimas
