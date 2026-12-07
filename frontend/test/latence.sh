#!/usr/bin/env bash
# Mesure de la latence d'entrée de l'interface autonome (fenêtre sur l'écran, sous kronos-verrou).
# usage : frontend/test/latence.sh <sortie hors dépôt> <nom> [options de l'interface...]
#   Variables : KRONOS_LATENCE_MODE=fifo|immediate|mailbox|fifo_latest_ready (mode de présentation imposé),
#               IMAGES (défaut 1500), JEU (défaut Sega Rally Championship (USA)), KRONOS_BIN (défaut build/frontend).
# Résultat : <sortie>/<nom>/{images,presentations,appuis}.csv ; analyse : frontend/test/latence_analyse.py <sortie>/<nom>
# Réglages isolés : copie de ~/.config/kronos/kronos.ini (ports en attribution automatique). La manette
# virtuelle de mesure, qui appuie au hasard sur un bouton, prend le premier port libre : l'analyse lit les
# boutons des deux ports, il ne faut donc pas toucher une vraie manette pendant la mesure.
set -euo pipefail
SORTIE="$1"; NOM="$2"; shift 2
DEPOT=$(cd "$(dirname "$0")/../.." && pwd)
BIN=${KRONOS_BIN:-$DEPOT/build/frontend}
CORE=${KRONOS_CORE:-$DEPOT/build/yabause/src/libretro/kronos_libretro.so}
R=/run/media/francois/Archives/Saturn
JEU=${JEU:-$R/Sega - Saturn - redump/Sega Rally Championship (USA).zip}
D="$SORTIE/$NOM"; mkdir -p "$D" "$SORTIE/xdg/kronos"
sed -e "s|^core=.*|core=$CORE|" -e "s|^input.1.device=.*|input.1.device=|" -e "s|^no_vsync=.*|no_vsync=0|" \
  ~/.config/kronos/kronos.ini > "$SORTIE/xdg/kronos/kronos.ini"
# La fenêtre n'a pas forcément la main : SDL doit lire la manette en arrière-plan.
export KRONOS_RTC=915148800 XDG_CONFIG_HOME="$SORTIE/xdg" KRONOS_LATENCE="$D" KRONOS_LATENCE_APPUI=1 SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS=1
export WAYLAND_DISPLAY=${WAYLAND_DISPLAY:-wayland-0} DISPLAY=${DISPLAY:-:0}
kronos-verrou "$BIN/kronos" --quit-after "${IMAGES:-1500}" "$@" "$JEU" > "$D/sortie.log" 2>&1
tail -2 "$D/sortie.log"
