---
name: reprendre-mimas
description: Reprendre la modernisation de Mimas (Vulkan, cycles, rendu par ligne, libretro et interface autonome) après une interruption ou une compression du contexte.
---

# Reprendre

1. `CLAUDE.md` (règles), `docs/modernisation/PLAN.md` (objectifs et étapes),
   `docs/modernisation/ETAT.md` (où on en est).
2. `git status`, `git log --oneline -10` sur la branche `master`.
3. Compiler le cœur libretro (commandes dans `CLAUDE.md`) et lancer le test de non-régression
   s'il existe déjà (voir `ETAT.md`).
4. Continuer l'étape « En cours » de `ETAT.md`.

# Finir une étape

1. Non-régression sur le tableau des jeux de `ETAT.md` : `frontend/test/reference.sh`
   (empreintes comparées à `docs/modernisation/empreintes-reference.txt`), et
   `frontend/test/determinisme.sh` (deux exécutions identiques).
2. Mettre à jour `ETAT.md` (et `PLAN.md` si une décision change).
3. Commit local. Push vers `caronboulme` ou GitHub (`outils/publier-github.sh`, jamais `git push`) seulement sur demande.

# Banc de test matériel

`tests/materiel` (lire son `LISEZMOI.md`) : un disque de test Saturn qui vérifie les capacités
documentées de la machine contre les manuels Sega, au lieu de chercher les défauts dans des jeux.

1. `tests/materiel/lancer.sh` après tout changement du matériel émulé : il
   réussit si les résultats sont ceux de `tests/materiel/reference`. Après une correction
   voulue : `--enregistrer`, et mettre à jour `tests/materiel/ECARTS.md`.
2. Ajouter une tranche : un fichier `rom/<puce>.c` appelé depuis `principal()` dans
   `rom/banc.c`, chaque vérification avec sa section de manuel (`bm_ref`), `bm_provisoire()`
   si l'attendu est une lecture personnelle. Suivre l'ordre de `COUVERTURE.md` et y cocher ce
   qui est fait.
3. Manuels Sega : `~/workspace/saturnVulkan-refs/sega-docs` (PDF et texte). Compilateur
   croisé : `~/workspace/mimas-deps/sh-elf/install` (hors dépôt).
