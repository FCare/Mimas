# Passage du rendu à Vulkan

## Recensement du rendu OpenGL actuel (4 décembre 2026)

Tout le rendu vit dans `yabause/src/core/video/opengl` : environ 16 800 lignes, dont

| Fichier | Lignes | Rôle |
|---|---|---|
| `compute_shader/src/vidcs.c` | 4 500 | cœur vidéo « CS » : tracé des plans NBG du VDP2 sur le processeur (fils `ASYNC_CELL`), fenêtres, lignes, aiguillage VDP1 |
| `compute_shader/src/vdp1_compute.c` + `include/vdp1_prog_compute*.h` | 1 800 + 6 shaders | VDP1 en shaders compute : liste de commandes en tampon, tracé dans une image |
| `common/src/rbg_compute.cpp` | 2 500 | plans de rotation RBG0/RBG1 en compute |
| `common/src/ogl_shader.c` | 2 300 | 18 programmes : composition finale (priorités, calcul de couleur, fenêtres), variantes générées à l'exécution |
| `common/src/common_glshader.c` | 2 000 | 14 programmes : passerelles CPU vers tampon VDP1 (`vdp1_write_f`, `vdp1_read_f`), utilitaires |
| `common/src/commongl.c` | 2 100 | textures des plans, atlas, tampons (PBO mappés), FBO, état global `_Ygl` |
| `common/src/upscale_shader.c` + `include/*xbrz*`, `hq4x*`, `bicubic*`, `scanline*` | 200 + 8 shaders | filtres d'agrandissement |
| `common/src/vidshared.c`, `core/src/*` | 950 | code partagé, cache |

Environ 90 fonctions OpenGL différentes sont réellement appelées (textures, tampons, images en
lecture/écriture, `glDispatchCompute`, `glMemoryBarrier`, FBO, `glReadPixels` /
`glGetTexImage` pour les lectures du tampon VDP1 par le processeur). Hors de ce dossier : une
lecture d'écran dans `sys/memory/src/memory.c` (capture) et le contexte dans `libretro/libretro.c`
(`glsm`, `get_current_framebuffer`).

Les shaders sont en GLSL 4.3 et souvent assemblés à l'exécution à partir de morceaux (variantes
selon le mode de couleur, l'agrandissement, etc.).

## Approche

Portage fidèle, sans repenser l'architecture (ce sera le rôle du rendu par ligne, étape 6) :

1. **Infrastructure**
   - Cœur : contexte `RETRO_HW_CONTEXT_VULKAN` négocié avec le frontal, fonctions Vulkan
     chargées par `vkGetInstanceProcAddr` du frontal (volk), petite couche d'aide (mémoire,
     tampons, images, pipelines compute et graphiques, barrières), compilation GLSL vers SPIR-V
     à l'exécution (glslang) pour garder les shaders et leurs variantes.
   - Frontaux : l'hôte libretro sait fournir un contexte Vulkan ; l'interface autonome passe en
     Vulkan (SDL3 + ImGui Vulkan) ; `kronos-run` crée un périphérique Vulkan sans fenêtre et
     relit l'image.
   - Premier jalon : le cœur présente une image de test par Vulkan.
2. **VDP2** : textures des plans tracées par le processeur, composition finale (`ogl_shader.c`).
3. **VDP1** en compute, passerelles CPU vers tampon VDP1.
4. **RBG** en compute, filtres d'agrandissement.
5. Retrait d'OpenGL quand le tableau de référence est au même niveau.

Pendant la transition, une option du cœur choisit OpenGL ou Vulkan : le tableau de référence
compare les deux rendus image par image.
