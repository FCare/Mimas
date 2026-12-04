/*  Cœur vidéo Vulkan : c'est vidcs.c, compilé une seconde fois (vidcs_vk.c)
    au-dessus du socle Vulkan (vk_backend.c). Ici ne restent que les fonctions
    de renderer.c dont le travail est purement processeur et commun aux deux rendus.
*/
#include "vidvk.h"

#include "ygl.h"

extern void gl_syncVDP2ColorLine(int line);

/* Recopie de la CRAM dans la table par ligne : travail processeur, identique. */
void vk_syncVDP2ColorLine(int line) { gl_syncVDP2ColorLine(line); }
