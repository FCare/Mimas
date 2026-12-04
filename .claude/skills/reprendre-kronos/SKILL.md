---
name: reprendre-kronos
description: Reprendre la modernisation de Kronos (Vulkan, cycles, rendu par ligne, libretro et interface autonome) après une interruption ou une compression du contexte.
---

# Reprendre

1. `CLAUDE.md` (règles), `docs/modernisation/PLAN.md` (objectifs et étapes),
   `docs/modernisation/ETAT.md` (où on en est).
2. `git status`, `git log --oneline -10` sur la branche `modernisation`.
3. Compiler le cœur libretro (commandes dans `CLAUDE.md`) et lancer le test de non-régression
   s'il existe déjà (voir `ETAT.md`).
4. Continuer l'étape « En cours » de `ETAT.md`.

# Finir une étape

1. Non-régression sur le tableau des jeux de `ETAT.md` : `frontend/test/reference.sh`
   (empreintes comparées à `docs/modernisation/empreintes-reference.txt`), et
   `frontend/test/determinisme.sh` (deux exécutions identiques). Pour le rendu Vulkan :
   `RENDU=vulkan` devant ces scripts.
2. Mettre à jour `ETAT.md` (et `PLAN.md` si une décision change).
3. Commit local. **Jamais de push vers GitHub** ; vers `caronboulme` seulement sur demande.
