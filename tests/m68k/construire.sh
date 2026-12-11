#!/bin/bash
# Construit les bancs du 68000 de Kronos (Moira, réglé comme dans l'émulateur) :
#   bus_banc (cycles de bus contre FX68K) et irq_moira (interruptions et STOP contre FX68K).
#
#   tests/m68k/construire.sh [racine des sources] [dossier de sortie]
#
# Les unités de Moira ne sont recompilées que si leurs sources ont changé.
set -euo pipefail
ici="$(cd "$(dirname "$0")" && pwd)"
depot="$(cd "$ici/../.." && pwd)"
racine="$(cd "${1:-$depot}" && pwd)"
sortie="${2:-$depot/banc-m68k-build/$(basename "$racine")}"
mkdir -p "$sortie"
sortie="$(cd "$sortie" && pwd)"
m68k="$racine/yabause/src/core/m68k"
M="$m68k/moira"
CXX="${CXX:-g++}"
# Mêmes réglages que yabause/src/libretro/CMakeLists.txt (MOIRA_DEFS)
DEFS=(-DMOIRA_PRECISE_TIMING=true -DMOIRA_EMULATE_ADDRESS_ERROR=true -DMOIRA_VIRTUAL_API=false -DMOIRA_ENABLE_DASM=false)
OPT=(-std=c++20 -O2)
entetes=$( (cat "$M"/*.h "$M"/*/*.h; echo "${DEFS[*]}") | md5sum | cut -c1-12)
sources=("$M"/*.cpp "$M"/Cache/*.cpp "$M"/FPU/*.cpp "$M"/MMU/*.cpp "$m68k/m68kbus.cpp")
objs=()
for f in "${sources[@]}"; do objs+=("$sortie/$(basename "$f" .cpp)-$entetes.o"); done
# objets compilés avec d'autres en-têtes : périmés
for o in "$sortie"/*-*.o; do [ -e "$o" ] || continue; case "$o" in *-"$entetes".o) ;; *) rm -f "$o" ;; esac; done
for f in "${sources[@]}"; do
  o="$sortie/$(basename "$f" .cpp)-$entetes.o"
  [ -f "$o" ] && [ "$o" -nt "$f" ] && continue
  echo "$CXX ${OPT[*]} -w ${DEFS[*]} -I$M -I$m68k -c $f -o $o"
done | xargs -P "${TRAVAUX:-8}" -I{} sh -c '{}'
"$CXX" "${OPT[@]}" -Wall -I"$m68k" -c "$ici/bus_banc.cpp" -o "$sortie/bus_banc.o"
"$CXX" -o "$sortie/bus_banc" "$sortie/bus_banc.o" "${objs[@]}"
# Débit du 68000 sur le bus du son avec les pièces de Kronos seules (tests/scsp-bus/debit_kronos.cpp)
scsp="$racine/yabause/src/sys/scsp"
gcc -O2 -Wall -I"$scsp/include" -c "$scsp/src/scspbus.c" -o "$sortie/scspbus.o"
"$CXX" "${OPT[@]}" -Wall -I"$m68k" -I"$scsp/include" -c "$ici/../scsp-bus/debit_kronos.cpp" -o "$sortie/debit_kronos.o"
"$CXX" -o "$sortie/debit_kronos" "$sortie/debit_kronos.o" "$sortie/scspbus.o" "${objs[@]}"
if [ -f "$ici/irq_moira.cpp" ]; then
  "$CXX" "${OPT[@]}" -Wall -I"$m68k" -c "$ici/irq_moira.cpp" -o "$sortie/irq_moira.o"
  "$CXX" -o "$sortie/irq_moira" "$sortie/irq_moira.o" "${objs[@]}"
fi
echo "construit dans $sortie"
