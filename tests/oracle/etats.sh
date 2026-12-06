#!/bin/bash
# Sauvegardes d'état de jeux pour l'oracle et le VDP2 de MiSTer simulé (données de jeu : jamais dans
# le dépôt ; rangées par défaut dans ~/workspace/kronos-deps/etats).
#
#   tests/oracle/etats.sh [dossier]
#
#   akumajou-nom.kss : Akumajou Dracula X, écran Name Entry (décalage de 8 points des NBG quand les
#                      motifs sont lus hors de la fenêtre du manuel ; image 3440)
#   sonicr-1170.kss  : Sonic R, « PRESS START » (même règle, NBG3)
#   doom-2320.kss    : Doom (même règle, NBG1)
#
# Puis : outils/kss2kbe.py <état.kss> <scène.kbe> ; vdp2sim <scène.kbe> mister.ppm ;
# tests/oracle/scene <scène.kbe> oracle.ppm (tests/oracle/lancer.sh construit scene et copie vdp2sim).
set -uo pipefail
ici="$(cd "$(dirname "$0")" && pwd)"; d="$(cd "$ici/../.." && pwd)"
E="${1:-$HOME/workspace/kronos-deps/etats}"; mkdir -p "$E"
R="${SATURN_DIR:-/run/media/francois/Archives/Saturn}"; export KRONOS_RTC="${KRONOS_RTC:-915148800}"
if command -v kronos-verrou >/dev/null; then verrou=(kronos-verrou); else verrou=(flock "$HOME/.cache/kronos-campagne.lock"); fi
run() { "${verrou[@]}" "$d/build/frontend/kronos-run" --quiet --core "$d/build/yabause/src/libretro/kronos_libretro.so" \
          --bios "$R/Sega Saturn BIOS v1.01 (multinorm).bin" --disc "$R/Sega - Saturn - redump/$1.zip" "${@:2}" > /dev/null 2>&1; }
run "Akumajou Dracula X - Gekka no Yasoukyoku (Japan) (2M)" --frames 3450 --tap start:2600:100000 --tap c:2900:250 \
    --state-save "$E/akumajou-nom.kss" --state-save-at 3440
run "Sonic R (Europe)" --frames 1180 --tap-start 300 --state-save "$E/sonicr-1170.kss" --state-save-at 1170
run "Doom (Europe)" --frames 2330 --tap-start 300 --state-save "$E/doom-2320.kss" --state-save-at 2320
ls -la "$E"
