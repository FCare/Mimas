# Kronos : modernisation

Kronos est un émulateur Sega Saturn (et ST-V) dérivé de Yabause, écrit par Francois (FCare).
Ce dépôt est sa modernisation. Travailler et commenter en français ; le code existant reste
en anglais et on suit son style.

## Pour reprendre le fil

1. Lire `docs/modernisation/PLAN.md` (objectifs, décisions, étapes) puis
   `docs/modernisation/ETAT.md` (où on en est, ce qui est provisoire).
2. Compiler et lancer le test de non-régression (voir « Commandes ») avant de toucher au code.
3. Le skill `.claude/skills/reprendre-kronos` décrit ces gestes.

## Règles

- **Git** : branche de travail `modernisation`. Remotes : `github` (FCare/Kronos) en lecture
  seule, push désactivé exprès ; `caronboulme` (Forgejo de Francois). **Ne jamais pousser vers
  GitHub.** Pousser vers `caronboulme` seulement quand Francois le demande.
- **BIOS et jeux** : `/run/media/francois/Archives/Saturn`, lecture seule, jamais dans le dépôt.
- **Sources de référence** : téléchargement libre (GitHub, fork fafling/kronos pour la doc
  corrigée, doc japonaise sur techdocs.exodusemulator.com, cœur MiSTer Saturn). Le prototype
  arrêté `/home/francois/workspace/saturnVulkan` contient un ordonnanceur à horizons, un banc de
  test 68000 (SingleStepTests) et des outils de débogage réutilisables.
- **Une seule interface d'émulation : libretro.** Toute interface utilisateur passe par le cœur
  libretro, y compris l'interface autonome.
- **Non-régression** : chaque étape garde les jeux de référence au même niveau ou mieux
  (`docs/modernisation/ETAT.md`, tableau des jeux). Une régression connue est notée, jamais cachée.
- **Provisoire** : un comportement non confirmé sur le matériel porte `PROVISOIRE` ou `À FAIRE`
  en commentaire et une ligne dans `ETAT.md`.
- **Documents** : à chaque étape, mettre à jour `ETAT.md`, et `PLAN.md` si une décision change.

## Commandes

```bash
# Cœur libretro (Linux)
make -C yabause/src/libretro generate-files      # une fois : génère le 68000 Musashi
make -C yabause/src/libretro -j16                 # produit kronos_libretro.so

# Frontal de test et non-régression
cmake -S frontend -B frontend/build -G Ninja && cmake --build frontend/build
frontend/build/kronos-run --core yabause/src/libretro/kronos_libretro.so --bios <bios> --disc <image> \
  --frames 2700 --tap-start 300 --screenshot /tmp/jeu --screenshot-every 900
frontend/test/reference.sh /tmp/reference 6000   # huit jeux, planche et empreintes

# Interface autonome
frontend/build/kronos [--bios <bios>] [<disque>]
```
