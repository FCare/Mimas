#!/bin/bash
# Durées du multiplieur et du diviseur du SH-2 (rom/sh2_durees.c) dans les quatre réglages de Kronos :
# interpréteur ou recompilateur, ordonnancement par défaut (tranches) ou exact. Passe partielle du
# banc (tranche 512 : SH7604), un kronos-run à la fois sous kronos-verrou.
#
#   tests/materiel/durees.sh [racine des sources]      (binaires de <racine>/build, déjà compilés)
#
# Sortie : une ligne par vérification de la section « SH7604 DUREES MULT DIVU » et par réglage.
# Ce n'est pas la passe de référence : le banc complet (lancer.sh) reste la vérification.
set -uo pipefail
ici="$(cd "$(dirname "$0")" && pwd)"
depot="$(cd "$ici/../.." && pwd)"
racine="$(cd "${1:-$depot}" && pwd)"
sortie="$depot/banc-materiel-build/durees-$(basename "$racine")"
BIOS="${BIOS:-/run/media/francois/Archives/Saturn/Sega Saturn BIOS v1.01 (multinorm).bin}"
mkdir -p "$sortie"
BANC_TRANCHES=512 "$ici/construire.sh" "$sortie" > "$sortie.construction.txt" 2>&1 || { tail "$sortie.construction.txt"; exit 2; }
run="$racine/build/frontend/kronos-run"; so="$racine/build/yabause/src/libretro/kronos_libretro.so"
for reglage in "dynarec defaut" "interp defaut" "dynarec exact" "interp exact"; do
  set -- $reglage
  env=()
  [ "$1" = interp ] && env+=(KRONOS_SH2=interp)
  [ "$2" = exact ] && env+=(KRONOS_SCHED=exact)
  rm -f "$sortie/$1-$2.bin"
  kronos-verrou env "${env[@]}" "$run" --quiet --core "$so" --bios "$BIOS" --disc "$sortie/banc.cue" --frames 20000 \
    --option kronos_usecache=enabled --option kronos_addon_cartridge=512K_backup_ram \
    --sauvegardes "$sortie/sauvegardes-$1-$2" --banc "$sortie/$1-$2" > /dev/null 2>&1
  echo "== $1 $2"
  [ -f "$sortie/$1-$2.bin" ] || { echo "  pas de résultats"; continue; }
  python3 "$ici/outils/rapport.py" "$sortie/$1-$2.bin" | grep -F "[SH7604 7/10]" | sed 's/  */ /g'
done
