#!/bin/bash
# Comparaison oracle / Vulkan sur des jeux (docs/RENDU_ORACLE.md).
#
#   tests/oracle/jeux.sh <dossier de sortie> [images] [pas] -- "<jeu>" ["<jeu>"...]
#   tests/oracle/jeux.sh <dossier de sortie> [images] [pas] -- @tests/oracle/jeux-oracle.txt
#   (liste des 19 jeux comparés le 6 décembre 2026, un par ligne)
#
# Pour chaque jeu (nom de fichier sans .zip dans l'archive redump), mimas-run tourne avec
# MIMAS_ORACLE : chaque image composée sur `pas` (10 par défaut) est rendue par l'oracle et comparée
# au point près. Un jeu par prise d'un emplacement (mimas-verrou, règle de la machine). Résumé à la fin :
# images comparées, identiques, en écart, et la première image en écart de chaque jeu.
set -uo pipefail
ici="$(cd "$(dirname "$0")" && pwd)"
depot="$(cd "$ici/../.." && pwd)"
sortie="${1:?dossier de sortie}"; shift
images=3000; pas=10
[ $# -gt 0 ] && [ "$1" != "--" ] && { images="$1"; shift; }
[ $# -gt 0 ] && [ "$1" != "--" ] && { pas="$1"; shift; }
[ "${1:-}" = "--" ] && shift
if [ $# -eq 1 ] && [ "${1:0:1}" = "@" ]; then mapfile -t liste < "${1:1}"; set -- "${liste[@]}"; fi
R="${SATURN_DIR:-/run/media/francois/Archives/Saturn}"
BIOS="$R/Sega Saturn BIOS v1.01 (multinorm).bin"
export MIMAS_RTC="${MIMAS_RTC:-915148800}"
if command -v mimas-verrou >/dev/null; then verrou=(mimas-verrou); else verrou=(flock "$HOME/.cache/mimas-campagne.lock"); fi
mkdir -p "$sortie/bin"
cp "$depot/build/frontend/mimas-run" "$depot/build/yabause/src/libretro/mimas_libretro.so" "$sortie/bin/"
for g in "$@"; do
  d="$sortie/$(echo "$g" | tr -c 'A-Za-z0-9\n' '_')"
  rm -rf "$d"; mkdir -p "$d"
  "${verrou[@]}" env MIMAS_ORACLE="$d" MIMAS_ORACLE_PAS="$pas" \
    "$sortie/bin/mimas-run" --quiet --core "$sortie/bin/mimas_libretro.so" --bios "$BIOS" \
    --disc "$R/Sega - Saturn - redump/$g.zip" --frames "$images" --tap-start 300 > "$d/mimas-run.log" 2>&1
  echo "$g : $(tail -n 1 "$d/oracle.log" 2>/dev/null)"
  grep -m 1 "points en écart" "$d/oracle.log" | sed 's/^/    /'
done
