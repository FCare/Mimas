#!/bin/bash
# Section SCSP du banc seule (tranche 256 : mémoire du son, minuteries, DMA, 68000, débits du 68000
# sur le bus du son), passe partielle sous kronos-verrou, réglages par défaut.
#
#   tests/materiel/son.sh [racine des sources]      (binaires de <racine>/build, déjà compilés)
#
# Ce n'est pas la passe de référence : le banc complet (lancer.sh) reste la vérification.
set -uo pipefail
ici="$(cd "$(dirname "$0")" && pwd)"
depot="$(cd "$ici/../.." && pwd)"
racine="$(cd "${1:-$depot}" && pwd)"
sortie="$depot/banc-materiel-build/son-$(basename "$racine")"
BIOS="${BIOS:-/run/media/francois/Archives/Saturn/Sega Saturn BIOS v1.01 (multinorm).bin}"
mkdir -p "$sortie"
BANC_TRANCHES=256 "$ici/construire.sh" "$sortie" > "$sortie.construction.txt" 2>&1 || { tail "$sortie.construction.txt"; exit 2; }
run="$racine/build/frontend/kronos-run"; so="$racine/build/yabause/src/libretro/kronos_libretro.so"
rm -f "$sortie/son.bin"
kronos-verrou "$run" --quiet --core "$so" --bios "$BIOS" --disc "$sortie/banc.cue" --frames 20000 \
  --option kronos_usecache=enabled --option kronos_addon_cartridge=512K_backup_ram \
  --sauvegardes "$sortie/sauvegardes" --banc "$sortie/son" > /dev/null 2>&1
[ -f "$sortie/son.bin" ] || { echo "pas de résultats"; exit 2; }
python3 "$ici/outils/rapport.py" "$sortie/son.bin" | grep -F "SCSP" | sed 's/  */ /g'
