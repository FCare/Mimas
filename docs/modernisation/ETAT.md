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

## En cours

Étape 1 : frontal de test sans fenêtre et tableau de référence des jeux.

## Notes

- Port Linux (GLFW) cassé dans la branche : correctif mis de côté dans
  `/home/francois/workspace/kronos-deps/patches/` (inutile si on supprime ce port, étape 3).
- Port Qt : demande Qt5, absent de la machine (Qt6 présent).
- Pas de sudo : dépendances téléchargées dans `/home/francois/workspace/kronos-deps`.
