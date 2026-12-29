#!/bin/bash
# Construit le banc du DSP du SCSP contre une copie des sources de Mimas.
#   tests/scsp-dsp/construire.sh [racine des sources] [dossier de sortie]
# MEDNAFEN : src/ss de la copie locale de Mednafen (son DSP du SCSP est extrait à la construction).
set -euo pipefail
ici="$(cd "$(dirname "$0")" && pwd)"
depot="$(cd "$ici/../.." && pwd)"
racine="$(cd "${1:-$depot}" && pwd)"
sortie="${2:-$depot/banc-scsp-dsp-build/$(basename "$racine")}"
mkdir -p "$sortie"; sortie="$(cd "$sortie" && pwd)"
src="$racine/yabause/src"
MEDNAFEN="${MEDNAFEN:-$HOME/workspace/mednafen-git/src/ss}"
defs=(-DARCH_IS_LINUX=1 -DHAVE_C99_VARIADIC_MACROS=1 -DHAVE_STDINT_H=1 -DHAVE_SYS_TIME_H=1
      -DHAVE_GETTIMEOFDAY=1 -DHAVE_BUILTIN_BSWAP16=1 -DHAVE_BUILTIN_BSWAP32=1 -D__LIBRETRO__
      -DIMPROVED_SAVESTATES -DNO_CLI -DUSE_CACHE=1 "-DVERSION=\"banc\"")
incs=()
while IFS= read -r d; do incs+=("-I$d"); done < <(find "$src/sys" "$src/core" "$src/ctrl" "$src/utils" -type d \( -name include -o -name common \) | sort)
incs+=("-I$src" "-I$src/ctrl/threads" "-I$src/core/video" "-I$src/libretro/libretro-common/include")
gcc -O2 -w ${SCSPDSP_DEFS:-} "${defs[@]}" "${incs[@]}" -c "$src/sys/scsp/src/scspdsp.c" -o "$sortie/scspdsp.o"
# Les copies d'avant la correction arrêtaient le programme au dernier pas non nul (dans scsp.c).
tronque=()
grep -q "scsp_dsp.last_step = i + 1" "$src/sys/scsp/src/scsp.c" && tronque=(-DMIMAS_DSP_TRONQUE)
grep -q ScspDspEchantillon "$src/sys/scsp/include/scspdsp.h" && tronque=(-DMIMAS_DSP_ECHANTILLON)
gcc -O2 -w ${SCSPDSP_DEFS:-} "${defs[@]}" "${incs[@]}" "${tronque[@]}" -I"$ici" -c "$ici/banc.c" -o "$sortie/banc.o"
python3 "$ici/adapte.py" "$MEDNAFEN" "$sortie"
g++ -O2 -w -fpermissive -I"$ici" -I"$sortie" -c "$ici/mednafen_colle.cpp" -o "$sortie/mednafen.o"
g++ -o "$sortie/banc" "$sortie/banc.o" "$sortie/scspdsp.o" "$sortie/mednafen.o" 2>&1
echo "construit dans $sortie"
