/* Ouverture de fichiers du cœur : fopen, puis les fichiers du frontal (VFS libretro) pour les chemins que
   le système ne sait pas ouvrir. RetroArch pour Android (1.22 et plus) donne des chemins « saf://… » pour un
   dossier choisi avec le sélecteur d'Android : seul le frontal sait les lire. */
#ifndef MIMAS_VFS_FOPEN_H
#define MIMAS_VFS_FOPEN_H

#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

struct retro_vfs_interface;

void mimas_vfs_interface(const struct retro_vfs_interface *iface);
FILE *mimas_fopen(const char *chemin, const char *mode);

#ifdef __cplusplus
}
#endif

#endif
