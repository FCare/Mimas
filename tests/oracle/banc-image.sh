#!/bin/bash
# Passe complète du banc matériel avec l'oracle, comparaison à partir d'une image composée donnée.
#
#   tests/oracle/banc-image.sh <sortie> <depuis> [captures, défaut 4] [racine des sources]
#
# Pour regarder de près un écart relevé par `ORACLE=1 tests/materiel/lancer.sh` : les numéros
# d'image du journal de l'oracle sont des images composées (pas des images de mimas-run), d'où une
# passe complète (le programme de test s'arrête de lui-même). Le disque doit avoir été construit
# par tests/materiel/lancer.sh (banc-materiel-build/<copie>/banc.iso). Les binaires sont copiés
# dans <sortie> (on peut recompiler pendant la passe). Un emplacement mimas-verrou.
set -uo pipefail
ici="$(cd "$(dirname "$0")" && pwd)"
O="${1:?sortie}"; depuis="${2:?image composée de départ}"; captures="${3:-4}"
d="$(cd "${4:-$ici/../..}" && pwd)"
R="${SATURN_DIR:-/run/media/francois/Archives/Saturn}"
rm -rf "$O"; mkdir -p "$O"
cp "$d/build/frontend/mimas-run" "$d/build/yabause/src/libretro/mimas_libretro.so" "$O/"
if command -v mimas-verrou >/dev/null; then verrou=(mimas-verrou); else verrou=(flock "$HOME/.cache/mimas-campagne.lock"); fi
"${verrou[@]}" env MIMAS_ORACLE="$O/o" MIMAS_ORACLE_DEPUIS="$depuis" MIMAS_ORACLE_CAPTURES="$captures" "$O/mimas-run" --quiet --vulkan \
  --core "$O/mimas_libretro.so" --bios "$R/Sega Saturn BIOS v1.01 (multinorm).bin" \
  --disc "$d/banc-materiel-build/$(basename "$d")/banc.iso" --frames 60000 --option mimas_usecache=enabled --banc "$O/b" > "$O/log" 2>&1
grep -v identique "$O/o/oracle.log" | head -30
