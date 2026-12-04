# État de la modernisation

Dernière mise à jour : 4 décembre 2026.

## Fait

- Clone propre de FCare/Kronos (`extui-align`), branche `modernisation`, remotes `github`
  (lecture seule) et `caronboulme`.
- La branche ne compilait pas : `vidcs.c` ramené avant le commit 1d32cadb1, qui utilise des
  champs jamais déclarés (`Vdp1.userclipMode`, `vdp2draw_struct.bitmap_base`,
  `bitmap_wrap_size`). **À reprendre** quand le reste de ce travail sera retrouvé.
- Cœur libretro construit sous Linux (`make generate-files` d'abord : la génération du 68000
  n'est pas une dépendance du Makefile et une compilation parallèle échoue sans elle).

- **Frontal de test** `frontend/test/kronos_run.cpp` (`kronos-run`) : charge le cœur libretro,
  contexte OpenGL 4.3 hors écran (EGL sans surface), N images, Start pressé à intervalles,
  captures PPM, empreinte de la dernière image. Trois exécutions identiques donnent la même
  empreinte : le Kronos actuel est déterministe sur cet essai.
- **Tableau de référence** `frontend/test/reference.sh <sortie> [images]` : huit jeux en
  parallèle (environ 2 minutes pour 6000 images), planche et empreintes.

- **Hôte libretro commun** `frontend/host/libretro_host.{h,cpp}` : chargement du cœur, services,
  tampon d'image OpenGL hors écran, manettes, son, options. Il déclare la manette numérique sur
  les ports 1 et 2 (`retro_set_controller_port_device`) : sans cela le cœur ignorait les
  boutons. Start fait maintenant sortir des écrans titre.
- **Interface autonome** `frontend/app` (exécutable `kronos`) : SDL3 et Dear ImGui téléchargés
  et compilés par CMake. Menus Fichier (ouvrir, récents), Émulation (pause, réinitialiser,
  arrêter), Affichage (plein écran, échelle entière, images par seconde), Réglages (BIOS,
  cœur), glisser-déposer d'un disque, clavier et manettes, son par flux SDL. Réglages dans
  `~/.config/kronos/kronos.ini` ; le BIOS est lié (pas copié) dans `~/.config/kronos/system`.
  Vérifié sur Sega Rally (capture après 1500 images).
  - Pas de synchronisation verticale : sur ce bureau, une fenêtre non visible bloquait
    l'échange d'images plusieurs secondes. Le rythme vient de l'horloge (`SDL_DelayPrecise`).
  - Repli sur X11 quand la session Wayland n'annonce aucun écran à SDL.
  - `kronos --capture N fichier.ppm <disque>` : capture la fenêtre après N images et quitte.

- **Build unique** : `CMakeLists.txt` à la racine, qui construit le cœur
  (`yabause/src/libretro/CMakeLists.txt`, mêmes sources et options que le Makefile libretro) et
  les frontaux. Le cœur construit par CMake donne la même empreinte que celui du Makefile.
  Le Makefile et `jni/` restent pour RetroArch et le buildbot libretro : une source ajoutée
  d'un côté doit l'être de l'autre.
- **Supprimé (étape 3)** : ports Qt et Linux, traductions Qt (`l10n`), README des anciens ports,
  ancien build CMake (`yabause/CMakeLists.txt`, `src/CMakeLists.txt`, `CMake/`, `CMakeTests/`,
  `config.h.in`), pilotes son et manette propres aux ports (SDL, OpenAL, DirectX, Mac, WAV,
  joystick Linux), SH-2 « simple » qui n'était plus compilé, intégrations continues GitHub,
  Travis et AppVeyor (elles construisaient les ports Qt).

## Tableau de référence (6000 images, Start toutes les 300 images)

Planche de l'étape 3 : `/home/francois/workspace/kronos-deps/captures/reference-etape3.png`
(hors dépôt). Empreintes : `docs/modernisation/empreintes-reference.txt`. Une empreinte qui
change n'est pas forcément une régression : comparer les planches.

| Jeu | Résultat |
|---|---|
| NiGHTS into Dreams | menu de sauvegarde, niveau Spring Valley, démonstration en jeu |
| Daytona USA | titre, menu de sélection de mode |
| Guardian Heroes | logo puis **écran noir** : à examiner (sans pression de Start, l'introduction défilait) |
| Virtua Fighter 2 | titre, combats de démonstration |
| Sega Rally | menus, départ de course, course |
| Virtual Hydlide | écran titre, menu principal |
| Alone in the Dark | titre, menu de début de partie |
| 3D Baseball | titre, chargement, match |

## En cours

Étape 4 : gestion des cycles. D'abord comprendre et instrumenter la chronologie actuelle de
Kronos (boucle de `yabause.c`, SH-2, SCU, VDP1, SCSP), puis la remplacer progressivement.

## Notes

- Port Linux (GLFW) cassé dans la branche : correctif mis de côté dans
  `/home/francois/workspace/kronos-deps/patches/` (inutile si on supprime ce port, étape 3).
- Port Qt : demande Qt5, absent de la machine (Qt6 présent).
- Pas de sudo : dépendances téléchargées dans `/home/francois/workspace/kronos-deps`.
