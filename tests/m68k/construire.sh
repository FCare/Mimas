#!/bin/bash
# Construit le banc du 68000 contre une copie des sources de Kronos.
#
#   tests/m68k/construire.sh [racine des sources] [dossier de sortie]
#
# Musashi est compilé avec le m68kconf.h de Kronos ; ses fichiers d'instructions sont
# produits par m68kmake, comme dans le build de l'émulateur. Les tests SingleStepTests
# (M68K_TESTS, fichiers .json.gz) sont convertis une fois dans <sortie>/../sst2.
set -euo pipefail
ici="$(cd "$(dirname "$0")" && pwd)"
depot="$(cd "$ici/../.." && pwd)"
racine="$(cd "${1:-$depot}" && pwd)"
sortie="${2:-$depot/banc-m68k-build/$(basename "$racine")}"
mus="$racine/yabause/src/core/m68k/musashi"
M68K_TESTS="${M68K_TESTS:-$HOME/workspace/saturnVulkan-refs/m68k-tests}"
mkdir -p "$sortie/gen"
sortie="$(cd "$sortie" && pwd)"
CC="${CC:-gcc}"
read -ra OPT <<< "${OPT:--O2}"
"$CC" -O1 -w -o "$sortie/m68kmake" "$mus/m68kmake.c"
( cd "$sortie/gen" && "$sortie/m68kmake" . "$mus/m68k_in.c" > /dev/null )
objs=()
for f in "$mus/m68kcpu.c" "$sortie"/gen/m68kop*.c; do
  o="$sortie/$(basename "$f" .c).o"
  "$CC" "${OPT[@]}" -w -I"$mus" -I"$sortie/gen" -c "$f" -o "$o"
  objs+=("$o")
done
# Le 68000 de Mednafen (MEDNAFEN_M68K : src/hw_cpu/m68k de sa copie locale), s'il est là.
MEDNAFEN_M68K="${MEDNAFEN_M68K:-$HOME/workspace/mednafen-git/src/hw_cpu/m68k}"
CXX="${CXX:-g++}"
defs=()
if [ -f "$MEDNAFEN_M68K/m68k.cpp" ]; then
  defs+=(-DAVEC_MEDNAFEN)
  [ "$sortie/mdfn_m68k.o" -nt "$MEDNAFEN_M68K/m68k.cpp" ] || \
    "$CXX" -O2 -w -fpermissive -I"$ici/mednafen" -I"$MEDNAFEN_M68K" -c "$MEDNAFEN_M68K/m68k.cpp" -o "$sortie/mdfn_m68k.o"
  "$CXX" -O2 -w -fpermissive -I"$ici/mednafen" -I"$MEDNAFEN_M68K" -c "$ici/mednafen/colle.cpp" -o "$sortie/mdfn_colle.o"
  objs+=("$sortie/mdfn_m68k.o" "$sortie/mdfn_colle.o")
else
  echo "Mednafen absent ($MEDNAFEN_M68K) : banc construit sans lui."
fi
"$CC" "${OPT[@]}" -Wall -Wextra "${defs[@]}" -I"$mus" -I"$sortie/gen" -c "$ici/banc.c" -o "$sortie/banc.o"
"$CXX" ${LDFLAGS:-} -rdynamic -o "$sortie/banc" "$sortie/banc.o" "${objs[@]}" -lm -ldl
# Interruptions et STOP contre FX68K (mister/irq.cpp) : Musashi seul.
mus_objs=("$sortie/m68kcpu.o" "$sortie"/m68kop*.o)
"$CC" "${OPT[@]}" -Wall -I"$mus" -I"$sortie/gen" -c "$ici/irq_banc.c" -o "$sortie/irq_banc.o"
"$CC" -o "$sortie/irq_banc" "$sortie/irq_banc.o" "${mus_objs[@]}" -lm
python3 -I "$ici/convertir.py" "$M68K_TESTS" "$depot/banc-m68k-build/sst2"
echo "construit dans $sortie"
