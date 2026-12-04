/*  Opérations propres au rendu (OpenGL ou Vulkan) utilisées par la partie
    commune ygl_quads.c. Chaque rendu remplit g_ygl_backend à son initialisation.
*/
#ifndef KRONOS_YGL_BACKEND_H
#define KRONOS_YGL_BACKEND_H

#include "ygl.h"

typedef struct {
  /* Agrandit l'atlas (texture et tampon de transfert) en gardant son contenu. */
  void (*tm_realloc)(YglTextureManager* tm, unsigned int width, unsigned int height);
  /* Passe au programme de tracé prgid dans un niveau de priorité. */
  int (*program_change)(YglLevel* level, int prgid);
} YglBackend;

extern YglBackend g_ygl_backend;

#endif
