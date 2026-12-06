#!/bin/bash
# Construit le joueur de scripts de la SCU de Kronos et le générateur de scripts.
#   tests/scu/construire.sh [racine des sources] [dossier de sortie]
set -euo pipefail
ici="$(cd "$(dirname "$0")" && pwd)"
depot="$(cd "$ici/../.." && pwd)"
racine="$(cd "${1:-$depot}" && pwd)"
sortie="${2:-$depot/banc-scu-build/$(basename "$racine")}"
mkdir -p "$sortie"; sortie="$(cd "$sortie" && pwd)"
src="$racine/yabause/src"
defs=(-DARCH_IS_LINUX=1 -DHAVE_C99_VARIADIC_MACROS=1 -DHAVE_STDINT_H=1 -DHAVE_SYS_TIME_H=1
      -DHAVE_GETTIMEOFDAY=1 -DHAVE_BUILTIN_BSWAP16=1 -DHAVE_BUILTIN_BSWAP32=1 -D__LIBRETRO__
      -DIMPROVED_SAVESTATES -DNO_CLI -DUSE_CACHE=1 "-DVERSION=\"banc\"")
incs=()
while IFS= read -r d; do incs+=("-I$d"); done < <(find "$src/sys" "$src/core" "$src/ctrl" "$src/utils" -type d \( -name include -o -name common \) | sort)
incs+=("-I$src" "-I$src/ctrl/threads" "-I$src/core/video" "-I$src/libretro/libretro-common/include")
objs=()
# savestate_io.c : primitives des sauvegardes d'état dont scu.c se sert (absent des copies plus anciennes)
for f in "$src/sys/scu/src/scu.c" "$src/sys/scu/src/scudsp.c" "$src/sys/state/src/savestate_io.c"; do
  [ -f "$f" ] || continue
  o="$sortie/$(basename "$f" .c).o"; gcc -O2 -w "${defs[@]}" "${incs[@]}" -c "$f" -o "$o"; objs+=("$o")
done
gcc -O2 -w "${defs[@]}" "${incs[@]}" -I"$ici" -c "$ici/kronos.c" -o "$sortie/kronos.o"
gcc -o "$sortie/kronos" "$sortie/kronos.o" "${objs[@]}"
echo "construit dans $sortie"

# Second avis : le moteur de DMA de Mednafen (facultatif, si ses sources sont là).
mednafen="${MEDNAFEN:-$HOME/workspace/mednafen-git/src/ss}"
if [ -f "$mednafen/scu.inc" ]; then
  python3 -I "$ici/mednafen/adapte.py" "$mednafen" "$sortie"
  g++ -O2 -w -I"$sortie" -I"$mednafen" -I"$ici/mednafen" "$ici/mednafen/colle.cpp" -o "$sortie/mednafen"
fi
