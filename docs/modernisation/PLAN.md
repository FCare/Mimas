# Plan de modernisation de Kronos

Décidé par Francois le 4 décembre 2026 : améliorer Kronos plutôt que réécrire un émulateur.
Le prototype saturnVulkan a été arrêté parce qu'il retombait dans les mêmes problèmes
(chronologie approximative, courses maître/esclave réglées par des délais).

## Objectifs

1. **Vulkan** : remplacer le rendu OpenGL par Vulkan.
2. **Gestion des cycles** : revoir la chronologie (SH-2, bus, périphériques) pour qu'elle soit
   exacte et déterministe au lieu d'être réglée par des délais.
3. **Rendu par ligne** : composer l'image ligne après ligne, à l'instant où le matériel le fait,
   au lieu de rendre l'image entière en fin de trame.
4. **Interface** : supprimer les interfaces existantes (Qt, port Linux, etc.). Le cœur est
   exposé uniquement par libretro, utilisé par RetroArch et par une nouvelle interface autonome
   moderne et légère.

## Décisions

| Sujet | Choix | Raison |
|---|---|---|
| Interface d'émulation | libretro, seule | une seule API à maintenir ; RetroArch gratuit |
| Interface autonome | petit frontal libretro : SDL3 + Dear ImGui, charge `kronos_libretro.so` | léger, multiplateforme (Linux, Android), Vulkan natif |
| Vulkan dans libretro | `RETRO_HW_CONTEXT_VULKAN` | même chemin pour RetroArch et l'interface autonome |
| Tests | frontal sans fenêtre (EGL puis Vulkan) qui lance N images, capture, empreinte | mesurer chaque étape sur les mêmes jeux |
| Build | CMake unique (cœur + frontaux) ; Makefile libretro gardé pour RetroArch | une commande pour tout ; compatibilité buildbot |
| Chronologie | ordonnanceur à horizons (repris du prototype saturnVulkan) | déterminisme, parallélisme |
| Rendu | file de commandes par ligne ; rendu logiciel de référence puis Vulkan | comparaison pixel à pixel |

Les choix d'outils (SDL3, Dear ImGui) sont les miens par défaut : Francois peut les changer.

## Étapes

Ordre revu le 4 décembre 2026 à la demande de Francois : Vulkan avant les cycles.

1. **Socle** : la branche compile ; cœur libretro construit sous Linux ; frontal de test sans
   fenêtre ; tableau de référence des jeux. Fait.
2. **Interface autonome** (SDL3 + ImGui) sur le cœur libretro, encore en OpenGL. Fait.
3. **Suppression des anciennes interfaces** et build CMake unique. Fait.
4. **Vulkan** : portage fidèle du rendu actuel (vidcs : VDP1 et VDP2 en compute) vers Vulkan,
   contexte `RETRO_HW_CONTEXT_VULKAN` ; l'interface autonome et l'outil de test passent en
   Vulkan. Le tableau de référence compare ancien et nouveau rendu image par image.
   Décision de Francois (4 décembre 2026) : à terme on ne garde que Vulkan, puis on optimise
   le rendu Vulkan pour les performances. OpenGL reste pour l'instant comme référence de
   comparaison image par image. **OpenGL retiré le 5 décembre 2026** (demande de Francois) :
   voir `VULKAN.md`.
5. **Chronologie** : instrumentation, puis ordonnanceur à horizons, SH-2 et bus au cycle ;
   supprimer la dépendance au temps réel des fils d'exécution (Kronos n'est pas déterministe
   sous charge, voir ETAT.md).
6. **Rendu par ligne** : fait pour les NBG, le fond, la couleur de ligne, les fenêtres et la
   composition (5 décembre 2026, `VULKAN.md`, « Rendu par ligne ») : le GPU calcule chaque
   point avec l'état de sa ligne, par bandes de lignes au même état. L'ancien tracé par le
   processeur est retiré. RBG faits le 6 décembre 2026 (l'ancien calcul reste en référence).
