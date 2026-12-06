#!/bin/bash
# Jeux de référence (ceux de frontend/test/reference.sh) un par emplacement kronos-verrou, quatre à
# la fois, pour comparer deux binaires image par image (avant/après d'une correction du rendu).
#
#   tests/oracle/reference.sh <sortie> [racine des sources, défaut ce dépôt]
#
# Écrit <sortie>/jN.<image>.ppm toutes les 1000 images et <sortie>/empreintes.txt (même format que
# docs/modernisation/empreintes-reference.txt).
set -uo pipefail
ici="$(cd "$(dirname "$0")" && pwd)"
O="${1:?sortie}"; d="$(cd "${2:-$ici/../..}" && pwd)"
R="${SATURN_DIR:-/run/media/francois/Archives/Saturn}"; export KRONOS_RTC="${KRONOS_RTC:-915148800}"
mkdir -p "$O/bin"; cp "$d/build/frontend/kronos-run" "$d/build/yabause/src/libretro/kronos_libretro.so" "$O/bin/"
if command -v kronos-verrou >/dev/null; then verrou=(kronos-verrou); else verrou=(flock "$HOME/.cache/kronos-campagne.lock"); fi
mapfile -t GAMES < <(sed -n 's/^  "\(.*\)"$/\1/p' "$ici/../../frontend/test/reference.sh")
i=0
for g in "${GAMES[@]}"; do
  i=$((i+1))
  ( "${verrou[@]}" "$O/bin/kronos-run" --quiet --core "$O/bin/kronos_libretro.so" --bios "$R/Sega Saturn BIOS v1.01 (multinorm).bin" \
      --disc "$R/Sega - Saturn - redump/$g.zip" --frames 6000 --tap-start 300 --screenshot "$O/j$i" --screenshot-every 1000 > "$O/j$i.log" 2>&1
    echo "$g : $(tail -1 "$O/j$i.log")" > "$O/r$i.txt" ) &
  [ $((i % 4)) -eq 0 ] && wait
done
wait
cat "$O"/r*.txt | tee "$O/empreintes.txt"
