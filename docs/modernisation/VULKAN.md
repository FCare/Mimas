# Passage du rendu à Vulkan

## OpenGL retiré (5 décembre 2026)

Le rendu OpenGL n'existe plus : cœur, hôte libretro, `mimas-run` et interface autonome ne
connaissent que Vulkan. Tout le rendu est dans `yabause/src/core/video/vulkan` :

| Fichiers | Rôle |
|---|---|
| `vk_nbg.c` | plans NBG0 à NBG3, RBG0 et RBG1 calculés par le GPU avec l'état de chaque ligne |
| `vidcs.c`, `vidshared.c`, `ygl_state.c` | relevés par ligne (fond, couleur de ligne, fenêtres), aiguillage du VDP1, état `_Ygl` |
| `vdp1_compute.c` | programmes d'écriture, de relecture et d'effacement du tampon VDP1 ; effet des commandes de découpage (le tracé est dans `vk_vdp1x.inc`, l'ancien tracé est retiré depuis le 21 décembre 2026) |
| `vk_core.c`, `vk_backend.c`, `vk_vdp1.c` | socle Vulkan : images, transferts, composition, sortie, compute du VDP1 |
| `vk_vdp2_snap.c`, `vk_vdp1_fil.c` | fils VDP2 et VDP1 et leurs messageries ; `vk_snap_names.h`, `vk_live_*.h` : la préparation lit la copie de l'état VDP2 du fil, le reste l'état vivant |
| `vdp2_compose_glsl.c`, `output_glsl.c`, `vdp1_prog_transfert.h`, `vdp1x_glsl.h`, `*_shader.h` | texte GLSL (compilé en SPIR-V par glslang à l'exécution) |

Il n'y a plus de seconde compilation ni de renommage `vk_*` des symboles : `vidcs.c` et les
autres sont compilés une fois. `ygl.h` garde quelques types `GLuint`, `GLint`... (simples
`typedef`) pour les structures héritées. Supprimés : `commongl.c`, `yglcs.c`,
`ogl_shader.c` et `common_glshader.c` (sauf leur texte GLSL et leurs fonctions de pur calcul),
`upscale_shader.c`, `vidogl.c`, `renderer.c`, glsm et glsym de libretro-common, le contexte
OpenGL de `libretro.c`, EGL dans `mimas-run`, le chemin OpenGL de l'interface (`--gl`,
`renderer=` dans `mimas.ini`), `Makefile.common` et `jni/` (le Makefile appelle CMake).
Vérifié : huit jeux de référence identiques sur 6000 images avant et après, banc matériel
identique à sa référence.

## Bonnes pratiques Vulkan (7 décembre 2026, branche `vulkan-pratiques`)

Analyse : rapport « Pipeline Vulkan de Mimas : pistes d'efficacité » (Claude Doc). Sur Sega Rally le
rendu pèse moins de 1 % de la boucle principale ; ces changements visent les à-coups, le GPU
mobile et la sobriété, sans changer un point de l'image.

**Cache des programmes** (`vk_core.c`) : le SPIR-V de glslang est rangé sous l'empreinte du texte
GLSL (texte gardé dans le fichier et comparé à la relecture), et le `VkPipelineCache` du pilote est
relu à l'initialisation (s'il vient du même GPU et du même pilote) et réécrit à la fin. Dossier :
`<sauvegardes>/mimas/vulkan` ; `MIMAS_VK_CACHE_DIR=<dossier>` le remplace (mimas-run, dont le
dossier de sauvegarde est temporaire), `MIMAS_VK_CACHE=0` le coupe. Écritures par fichier
temporaire puis renommage (plusieurs mimas-run peuvent partager le dossier). Les pipelines de la
composition exacte et des plans NBG/RBG sont créés dans `YglInit` au lieu de la première image.
Sega Rally : 15 programmes, 0,164 s de glslang au premier lancement, 0,001 s ensuite ; images
identiques (1500 images, cinq captures) sans cache, cache froid et cache chaud.

**Horodatages par passe** (`kvk_marks_begin`, `kvk_mark`, `vk_core.c`) : avec `MIMAS_TIMING=1`,
temps GPU de chaque passe de la commande de l'image (données par ligne, plans NBG et RBG,
composition, sortie). Sega Rally, 1500 images, machine chargée : 0,012 ms, 0,174 ms, 0,183 ms et
0,000 ms en moyenne. Les pics de la commande de l'image (9 à 22 ms) sont mesurés par le GPU : ce ne
sont pas des compilations de pipelines (faites par le processeur, hors de ces horodatages).

**Barrières regroupées** (`upload_frame`) : les huit images de données par ligne changent de
disposition en une barrière avant leurs copies et une après, au lieu de deux par image (16 appels).
Gain GPU négligeable sur PC (la passe prend 0,012 ms) ; images identiques.

Horodatages aussi dans les lots du VDP1 exact (premier lot de chaque tampon de commandes). Sega
Rally, 2500 images : remise à zéro 0,030 ms, compte 0,575 ms, sommes préfixes 0,076 ms, dépôt
0,756 ms, résolution 0,245 ms, gros mots 0,009 ms en moyenne.

**Passe unique des plans NBG et RBG** (`vknbg_render`, `vw` dans `kPlaneCommon`) : au lieu d'une
passe de rendu par bande (copie de ses blocs de VRAM, barrière, passe), les blocs écrits après la
ligne 0 vont d'un coup dans un tampon de versions (`N.delta`), avec une table (`N.hist`) qui donne
la bande de chaque rangée (plans NBG, puis plans RBG à leur taille) et, pour chaque bloc de 256
octets, ses versions dans l'ordre des bandes. Chaque point lit la dernière version d'une bande qui
n'est pas après la sienne, sinon la VRAM de la carte : mêmes octets qu'avec une passe par bande.
La VRAM de la carte reçoit les blocs des bandes après la passe, pour l'image suivante ; la bande 0
(écritures d'avant la ligne 0) y est copiée avant, comme avant, et sans autre bande le shader ne
consulte pas la table. Vérifié : huit jeux de référence, 36 jeux (3000 images, captures et
empreintes) identiques. Temps GPU des plans, mesurés dos à dos : Sega Rally 0,348 → 0,105 ms en
moyenne (pic 72 → 1,4 ms), Panzer Dragoon II Zwei 0,210 → 0,087 ms (pic 35 → 0,3 ms).

Pistes non faites :
- coût des lots du VDP1 exact proportionnel à la zone touchée : la partie à taille fixe (remise à
  zéro, sommes préfixes, mots vides de la résolution) pèse environ 0,1 ms par lot ; le reste
  (compte, dépôt, tri des écritures) est le travail du tracé ;
- sémaphore de chronologie et descripteurs poussés (rendu dynamique aussi) : capacités de Vulkan
  1.2, 1.3 ou d'extensions que le périphérique créé par le frontal (RetroArch, interface autonome)
  n'active pas ; il faudrait que le cœur crée lui-même son périphérique (`create_device` de
  l'interface de négociation libretro). Gain : simplification du code, pas de vitesse.

## Rendu par ligne (5 décembre 2026)

Principe : le GPU calcule chaque point avec l'état que le VDP2 avait à cette ligne, sans
que le processeur prépare de texture ni attende la carte.

| Donnée | D'où elle vient |
|---|---|
| Registres | une rangée par ligne dans un tampon de stockage (`vk_nbg_regs.inc` : par adresse matérielle), plus les drapeaux de cycles d'accès VRAM de la ligne |
| VRAM | tampon de 1 Mo dans la carte ; le fil VDP2 note les blocs de 256 octets modifiés (`vknbg_rec_write`) et ferme une bande à chaque fin de ligne où il y en a (`vknbg_rec_line`) ; au rendu, copie des blocs puis tracé de la bande, dans l'ordre |
| CRAM | table par ligne déjà existante (`cram`, `cmap`) |
| Fond, couleur de ligne, fenêtres | relevés à chaque fin de ligne par le fil VDP2 (`vk_line_capture`) |
| Composition | état calculé par ligne, lignes voisines identiques réunies en bandes (`compose_state`) |

Une image sans changement en cours d'affichage se trace en une passe pour les quatre NBG
(quatre cibles) et une pour la composition. Chaque changement de VRAM ou d'état de
composition ajoute une bande, jamais une attente. Le fil principal ne relit jamais la mémoire
partagée avec la carte (lecture très lente : la table des registres est montée en mémoire
ordinaire puis copiée).

Rangée r de l'image = état relevé à la ligne r + 1 de l'émulation : la ligne 0 précède
l'image. Cette règle vaut pour les registres des NBG, les registres par ligne de la
composition, le décalage de couleur, la table de CRAM et les relevés.

RBG0 et RBG1 suivent le même principe depuis le 6 décembre 2026 : paramètres de rotation de
chaque ligne calculés par le fil VDP2 (`vknbg_rot_line`, mots 152 à 183 de la rangée ; fenêtres
en 184 et 185, mot de l'écran de couleur de ligne en 186), coordonnées et coefficients par point
dans le shader (`kRbgBody`), quatre cibles (RBG0, RBG1 et leurs couleurs de ligne). Le tracé
des cellules par le processeur n'existe plus.

L'ancien calcul des RBG (préparation par le processeur puis compute), l'atlas des motifs et
les quadrilatères sont retirés depuis le 6 décembre 2026 (dernière version qui les contient :
f73a85b40, `MIMAS_VDP2_RBG=cpu`).

Variables : `MIMAS_VDP2_COMPOSE=image`,
`MIMAS_VDP1_FLUSH=0`, `MIMAS_NBG_FULL=1` (toute la VRAM renvoyée à chaque image, pour
chercher un défaut de suivi), `MIMAS_NBG_TRACE=N` (registres des plans à la N-ième image
rendue), `MIMAS_TIMING=1` (temps GPU par tampon de commandes).

Vérifier un changement du programme NBG : banc matériel complet (branche `banc-materiel`),
puis `frontend/test/jeux.sh` avec et sans `MIMAS_VDP2_NBG=cpu`.

Ce qui suit est l'historique du portage (les chemins `opengl/...` n'existent plus).

## Mode sans synchro et relecture de l'image (6 décembre 2026)

**Mode sans synchro** de l'interface autonome (mesure des images par seconde réelles avec
affichage) : `mimas --no-vsync <disque>` pour une session, ou menu Affichage > « Sans synchro
(vitesse maximale) », enregistré dans `mimas.ini` (`no_vsync=1`). L'émulation n'est plus
cadencée (une image émulée par image affichée, pas d'attente dans la boucle) et la chaîne
d'images prend MAILBOX, sinon IMMEDIATE, repli FIFO ; elle est recréée à l'image suivante si
le mode retenu change (`VkDisplay::set_no_vsync`). Les images par seconde réelles s'affichent
dans le titre de la fenêtre et la barre de menus. Avec synchro, rien ne change : la boucle cadence
à 59,94/50 et la présentation ne bloque pas sur la synchronisation verticale (MAILBOX d'abord,
choix d'avant). Le son est joué trop vite et tronqué en mode sans synchro (au-delà de 0,15 s en
attente, il est jeté). Mesure scriptée : `mimas --no-vsync --quit-after N --fps-from M [--fps-log]`.
Sur la machine de Francois (RTX 2060 SUPER, Wayland), seul IMMEDIATE est proposé.

**File Vulkan partagée** : l'affichage de l'interface soumettait et présentait sur la file du
cœur sans tenir son verrou, alors que le fil VDP1 du cœur y soumet ses lots en même temps
(`VkQueue` doit être protégée par l'appelant). Il prend maintenant
`LibretroHost::vulkan_queue_mutex()` pour la soumission, la présentation, la recréation de la
chaîne d'images et les `vkDeviceWaitIdle`.

**Relecture (`read_rgb`, mimas-run)** : relire chaque image faisait tomber l'intro de Sega
Rally de ~138 à 22-37 im/s. Découpage (`MIMAS_TIMING=1`) : préparation 0,8 ms, attente du GPU
1,1 ms, **lecture de la mémoire mappée 17 ms**. La mémoire était `HOST_VISIBLE | HOST_COHERENT`
sans `HOST_CACHED` : combinée en écriture, chaque lecture du processeur traverse le bus. Ce
n'était donc ni du travail GPU en retard ni une synchronisation bloquante. Corrigé dans
`frontend/host/vulkan_host.cpp` : mémoire `HOST_CACHED` (invalidée si non cohérente), tampon,
mémoire mappée, tampon de commandes et barrière gardés d'une relecture à l'autre, attente de la
barrière de la copie au lieu de `vkQueueWaitIdle`. Mesuré dos à dos sur l'intro (images 1100 à
3650, machine chargée par d'autres campagnes, charge 10 à 20) : relecture 21,5 ms → 0,46 ms ;
mimas-run avec relecture 32,6 → 109 im/s ; sans relecture 156 (avant) et 148 (après), même
empreinte d'image. L'écart restant avec relecture (109 contre ~150) vient de l'attente du GPU à
chaque image, qui supprime le recouvrement CPU/GPU ; une relecture différée (barrière attendue
une image plus tard) le rattraperait mais demande que l'appelant accepte l'image N-1.
Interface en mode sans synchro, avec affichage : 116 im/s (IMMEDIATE, charge 16 à 26). Même choix de mémoire pour la capture de
fenêtre de l'interface (`--capture`).

Synchronisations du cœur par image, relevées (`MIMAS_VK_TRACE=1`, `MIMAS_TIMING=1`) sur
l'intro de Sega Rally : une soumission d'image par l'hôte, ~0,5 lot VDP1 par image soumis par
le fil VDP1 dès la fin de sa liste, attente de la barrière de l'image N-3 seulement
(`wait_sync_index`, 0,05 s en tout sur 3650 images), aucune attente dans la boucle sur les lots
VDP1 (10 attentes, toutes aux changements de taille). Les `vkDeviceWaitIdle` du cœur sont tous
hors de la boucle (création, changement de taille, sauvegarde d'état). Temps GPU : image
(plans NBG, composition, sortie) 0,1 ms ; lots VDP1 4,3 ms en moyenne, 21 ms au plus (horodatages
Vulkan) : c'est le prochain poste GPU à regarder, sans effet sur la cadence tant qu'il reste
sous le temps d'une image.

Outils : `mimas-run --fps-from N` (images par seconde de l'image N à la fin, fenêtres d'une
seconde) et `--readback` (relecture de chaque image, avec son temps moyen).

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
     Vulkan (SDL3 + ImGui Vulkan) ; `mimas-run` crée un périphérique Vulkan sans fenêtre et
     relit l'image.
   - Premier jalon : le cœur présente une image de test par Vulkan.
2. **VDP2** : textures des plans tracées par le processeur, composition finale (`ogl_shader.c`).
3. **VDP1** en compute, passerelles CPU vers tampon VDP1.
4. **RBG** en compute, filtres d'agrandissement.
5. Retrait d'OpenGL quand le tableau de référence est au même niveau.

Pendant la transition, une option du cœur choisit OpenGL ou Vulkan : le tableau de référence
compare les deux rendus image par image.

## Chemin de rendu actuel d'une image (relevé le 4 décembre 2026)

`VIDCSVdp2Draw` (vidcs.c, appelé à la fin de trame par `sys/vdp2`) puis `VIDCSRender` (yglcs.c) :

1. **Tracé des plans par le processeur** : `VIDCSVdp2DrawScreens` → `Vdp2DrawNBG0..3`,
   `Vdp2DrawRBG0`. Les points des cellules sont écrits par le processeur (fils `ASYNC_CELL`)
   dans un atlas de textures `YglTM_vdp2` (tampon mappé), avec des listes de quadrilatères par
   plan (`YglProgram`).
2. **Plans vers cibles de rendu** : pour chaque plan NBG, `DrawVDP2Screen` dessine ses
   quadrilatères texturés par l'atlas dans une attache de `_Ygl->screen_fbo` (une par plan) ; les
   RBG sont calculés en compute (`rbg_compute.cpp`) dans `_Ygl->rbg_compute_fbotex[0..1]`.
3. **Écran de fond** : `YglDrawBackScreen` (couleur unique ou par ligne).
4. **Composition** : `YglBlitTexture` (ogl_shader.c), un seul gros programme choisi parmi des
   variantes, qui lit jusqu'à 6 plans, le tampon VDP1 (`GetCSVDP1fb`), les fenêtres
   (`WinS`, `Win0`, `Win1`, opérateur), la couleur de ligne, le calcul de couleur (`modescreens`),
   les modes RVB, flou, ombre, priorités, et la table de lignes de la CRAM (`cram_map_tex`).
5. **Sortie** : `YglBlitFramebuffer` vers le tampon du frontal, avec filtre d'agrandissement.

### Portage prévu de cette partie

- Atlas `YglTM_vdp2` : tampon visible du processeur, copié dans une image à chaque trame.
- Étape 2 : passe de rendu par plan (quadrilatères texturés) vers des images ; mêmes listes de
  sommets que la version OpenGL.
- Étape 4 : programme de composition traduit de `ogl_shader.c` (uniformes vers tampon
  uniforme ou constantes poussées), même logique.
- Étape 5 : sortie et filtres.
- Le tampon VDP1 reste vide tant que le VDP1 n'est pas porté (étape 3 du plan Vulkan).

### Organisation retenue pour partager le code entre OpenGL et Vulkan (4 décembre 2026)

Constat : `vidcs.c` (4 500 lignes) est presque entièrement du code processeur (tracé des
cellules, fenêtres, lignes) ; il ne contient qu'une vingtaine d'appels OpenGL directs (relecture
des plans pour `getVdp2ScreenExtract`, ancien tracé de l'écran de fond, viewport). Tout le reste
passe par un « socle » d'environ 40 fonctions :

- `commongl.c` : atlas `YglTM*`, quadrilatères `YglQuad*`/`YglCachedQuad*`, `YglInit`,
  `YglReset`, `YglChangeResolution`, écran de fond, couleur de ligne, tampons par ligne ;
  ce fichier mélange lui-même du code processeur (allocation dans l'atlas, listes de sommets)
  et des appels OpenGL ;
- `yglcs.c` : `VIDCSRender`, gestion des tampons VDP1 (`VIDCSEraseWriteVdp1`, ...) ;
- `vdp1_compute.c` : 9 fonctions du VDP1 ; `rbg_compute.cpp` : 2 fonctions.

Plan :
1. Garder **un seul `vidcs.c`**, compilé deux fois : une fois tel quel pour OpenGL, une fois
   pour Vulkan avec un en-tête de renommage (`-include`) qui préfixe ses symboles globaux et
   ceux du socle par `vk_`. Les quelques appels OpenGL directs sont isolés derrière une macro.
2. **Séparer `commongl.c`** en une partie processeur commune (atlas, listes de quadrilatères)
   et une partie OpenGL ; la partie Vulkan ne réimplémente que les transferts et le tracé.
3. Réimplémenter en Vulkan `VIDCSRender` (passes par plan, composition, sortie), puis le VDP1
   et les RBG.

### Où en est le plan (4 décembre 2026)

Points 1 et 2 faits ; point 3 commencé :

| Fichier | Rôle |
|---|---|
| `vulkan/vidcs_vk.c` | inclut `vk_rename.h` puis `vidcs.c` : la seconde compilation |
| `vulkan/vk_rename.h` | `#define X vk_X` pour les symboles de `vidcs.c` et du socle ; à régénérer (`nm` sur `vidcs.o`) si `vidcs.c` gagne un symbole global |
| `vulkan/vk_backend.c` | socle Vulkan : `YglInit`, atlas, tampons par ligne, `VIDCSRender` (passes NBG, composition provisoire, présentation), bouchons VDP1/RBG |
| `vulkan/vidvk.c` | fonctions de `renderer.c` purement processeur (recopie de la CRAM) |
| `vulkan/vdp1_compute_vk.c` | seconde compilation de `vdp1_compute.c` (logique VDP1 commune) |
| `vulkan/vk_vdp1.c` | parties Vulkan du VDP1 : programmes compute, lots de commandes, anneau de transfert, relecture |
| `vulkan/rbg_compute_vk.cpp` | seconde compilation de `rbg_compute.cpp` (choix des programmes RBG communs) |
| `vulkan/vk_rbg.c` | parties Vulkan du générateur RBG |
| `opengl/compute_shader/include/vdp1_shader_uniforms.h` | uniformes des shaders VDP1 par rendu (constantes poussées en Vulkan) |

Correspondance avec OpenGL pour le tracé d'un plan : l'atlas est lu par `texelFetch` aux mêmes
coordonnées, le sommet est multiplié par `rbgModelView` puis `y` est inversé (Vulkan trace la
ligne 0 en haut, ce qui évite le retournement fait par OpenGL). Le shader CRAM lit la ligne de
la CRAM dans `colorRamIndexFull` avec la ligne d'écran `gl_FragCoord.y / (hauteur cible / rheight)`.

Composition : faite (jalon 3), même GLSL qu'OpenGL réassemblé par `getVDP2DrawCode`.

Suite : `vdp1_compute.c` (le shader compute du VDP1
est du GLSL 4.3, proche de ce que glslang accepte pour Vulkan), puis `rbg_compute.cpp`.
