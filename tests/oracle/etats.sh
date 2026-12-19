#!/bin/bash
# Sauvegardes d'état de jeux pour l'oracle et le VDP2 de MiSTer simulé (données de jeu : jamais dans
# le dépôt ; rangées par défaut dans ~/workspace/janus-deps/etats).
#
#   tests/oracle/etats.sh [dossier]
#
#   akumajou-nom.jss : Akumajou Dracula X, écran Name Entry (décalage de 8 points des NBG quand les
#                      motifs sont lus hors de la fenêtre du manuel ; image 3440)
#   sonicr-1170.jss  : Sonic R, « PRESS START » (même règle, NBG3)
#   doom-2320.jss    : Doom (même règle, NBG1)
#
# Puis : outils/jss2kbe.py <état.jss> <scène.kbe> ; vdp2sim <scène.kbe> mister.ppm ;
# tests/oracle/scene <scène.kbe> oracle.ppm (tests/oracle/lancer.sh construit scene et copie vdp2sim).
set -uo pipefail
ici="$(cd "$(dirname "$0")" && pwd)"; d="$(cd "$ici/../.." && pwd)"
E="${1:-$HOME/workspace/janus-deps/etats}"; mkdir -p "$E"
R="${SATURN_DIR:-/run/media/francois/Archives/Saturn}"; export JANUS_RTC="${JANUS_RTC:-915148800}"
if command -v janus-verrou >/dev/null; then verrou=(janus-verrou); else verrou=(flock "$HOME/.cache/janus-campagne.lock"); fi
run() { "${verrou[@]}" "$d/build/frontend/janus-run" --quiet --core "$d/build/yabause/src/libretro/janus_libretro.so" \
          --bios "$R/Sega Saturn BIOS v1.01 (multinorm).bin" --disc "$R/Sega - Saturn - redump/$1.zip" "${@:2}" > /dev/null 2>&1; }
run "Akumajou Dracula X - Gekka no Yasoukyoku (Japan) (2M)" --frames 3450 --tap start:2600:100000 --tap c:2900:250 \
    --state-save "$E/akumajou-nom.jss" --state-save-at 3440
run "Sonic R (Europe)" --frames 1180 --tap-start 300 --state-save "$E/sonicr-1170.jss" --state-save-at 1170
run "Doom (Europe)" --frames 2330 --tap-start 300 --state-save "$E/doom-2320.jss" --state-save-at 2320
ls -la "$E"
