---
name: vitesse-sh2
description: Travailler sur la vitesse ou le fonctionnement des SH-2 de Kronos (interpréteur, tranches, mémoire, fil son) sans changer le comportement émulé : où lire, comment mesurer, comment vérifier.
---

# Lire d'abord

1. `docs/modernisation/SH2_INTERPRETEUR.md` : comment marche l'interpréteur (table du code
   décodé, crochets d'interruption, tranches de 32 cycles, pièges).
2. `docs/modernisation/SH2_VITESSE.md` : le plan, ce qui est fait, **ce qui a été essayé sans
   gain** (ne pas le refaire), où va le temps, les suites possibles.
3. `docs/modernisation/ETAT.md`, entrée « Vitesse des SH-2 ».

# Règle

Le comportement émulé ne change pas : toute empreinte qui bouge est un défaut. On ne touche
ni à la taille de tranche (`MIN_STEP_RUN`, 32 cycles) ni à l'ordre maître, esclave, SCU.

# Mesurer

Les temps ne valent que machine calme (`uptime` ; une campagne de tests fausse tout de 10 %
et plus). Prendre le minimum de plusieurs passes, binaires alternés :

```bash
mkdir -p /tmp/avant && cp build/frontend/kronos-run build/yabause/src/libretro/kronos_libretro.so /tmp/avant/
# ... modifier, recompiler, copier dans /tmp/apres ...
frontend/test/vitesse.sh "Virtua Fighter 2 (USA)" 3000 3 /tmp/avant /tmp/apres
```

Jeux de mesure : `Virtua Fighter 2 (USA)`, `Sega Rally Championship (USA)`,
`Burning Rangers (USA)` (les deux derniers chargent l'esclave). Un gain doit se voir sur
les trois : l'avance rapide des boucles d'attente gagnait 5 % sur le premier et en perdait
10 sur le troisième.

- `KRONOS_TIMING=1` : temps par famille, temps processeur de la boucle, tranches, attente
  du fil son, compteurs de l'invalidation. `KRONOS_TIMING=2` : temps processeur par famille
  (ralentit, ne lire que les proportions).
- `frontend/test/profil/profil.sh <disque.zip> 3000` : profil par fonction (les
  proportions seulement ; `perf` est interdit sur cette machine, pas de valgrind).
- `build/frontend/kronos-run --pace ...` : 60 images par seconde, pour mesurer le
  processeur consommé au rythme réel (`/usr/bin/time`), utile pour les attentes de fils.
- Pour savoir si un coût est par tranche ou par instruction : compter (les tranches sont
  dans le rapport `KRONOS_TIMING`) avant d'optimiser. Les idées « évidentes » ont toutes
  été fausses ici ; mesurer d'abord.

# Vérifier (dans cet ordre, du plus rapide au plus long)

1. Trois jeux, 3000 images : empreintes identiques à celles d'avant (`vitesse.sh` les donne).
2. `tests/sh2/lancer.sh <racine des sources>` (40 s) : banc du jeu d'instructions,
   « Empreinte identique à la référence enregistrée ».
3. Modes de vérification à la compilation, en tête de `sh2int.c` le temps d'un essai :
   `#define SH2_CODE_PAGE_CHECK` (comptes de pages de code recomptés). Tout nouveau
   raccourci doit venir avec son mode de vérification croisée (exécuter l'ancien chemin et
   comparer), comme l'avaient les essais de l'étape 4.
4. `frontend/test/reference.sh <sortie> 6000`, comparer à
   `docs/modernisation/empreintes-reference.txt`.
5. `frontend/test/jeux.sh frontend/test/jeux-vdp2.txt <sortie> 6000` avec les binaires
   d'avant puis d'après (`KRONOS_BIN=<dossier>`), `diff` des `empreintes.txt`.
6. `frontend/test/determinisme.sh <sortie> 3000`.

Les scripts de jeux prennent un emplacement de campagne par kronos-run avec `kronos-verrou`
(`outils/kronos-verrou`, 16 emplacements partagés équitablement entre les fils) ;
`vitesse.sh` les prend tous (`kronos-verrou --tout`) pour mesurer sur une machine calme. `ulimit -v 6000000` est posé par les scripts.

# Finir

Mettre à jour `SH2_VITESSE.md` (résultat, y compris les essais sans gain, avec les chiffres)
et `ETAT.md`. Commit local, jamais de push sans demande.
