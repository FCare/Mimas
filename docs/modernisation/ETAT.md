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

## Tableau de référence (Kronos d'origine, 6000 images, Start toutes les 300 images)

| Jeu | Résultat |
|---|---|
| NiGHTS into Dreams | logo Sonic Team, introduction, écran titre, démonstration |
| Daytona USA | démonstration de course en 3D, classement |
| Guardian Heroes | introduction animée |
| Virtua Fighter 2 | présentation des combattants, combat de démonstration |
| Sega Rally | démonstration de course en 3D, classement |
| Virtual Hydlide | introduction, écran titre |
| Alone in the Dark | logo, titre, scène en 3D |
| 3D Baseball | introduction, scène de jeu, écran titre |

Les empreintes finales de référence sont dans le journal de la première exécution
(`empreintes.txt` produit par le script) ; elles servent à repérer un changement, pas à le juger.
Les jeux restent en démonstration : la pression de Start ne fait pas sortir de l'écran titre
(la manette n'est sans doute pas déclarée au cœur : `retro_set_controller_port_device` À FAIRE).

## En cours

Étape 2 : interface autonome SDL3 + Dear ImGui sur le cœur libretro.

## Notes

- Port Linux (GLFW) cassé dans la branche : correctif mis de côté dans
  `/home/francois/workspace/kronos-deps/patches/` (inutile si on supprime ce port, étape 3).
- Port Qt : demande Qt5, absent de la machine (Qt6 présent).
- Pas de sudo : dépendances téléchargées dans `/home/francois/workspace/kronos-deps`.
