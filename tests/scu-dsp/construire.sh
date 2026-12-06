#!/bin/bash
# Construit le banc du DSP de la SCU contre une copie des sources de Kronos.
#
#   tests/scu-dsp/construire.sh [racine des sources] [dossier de sortie]
#
# Le code du DSP de Mednafen n'est pas dans le dépôt : MEDNAFEN désigne src/ss de sa copie
# locale. Sans elle, le banc est construit sans la comparaison à Mednafen.
set -euo pipefail
ici="$(cd "$(dirname "$0")" && pwd)"
depot="$(cd "$ici/../.." && pwd)"
racine="$(cd "${1:-$depot}" && pwd)"
sortie="${2:-$depot/banc-scu-dsp-build/$(basename "$racine")}"
src="$racine/yabause/src"
MEDNAFEN="${MEDNAFEN:-$HOME/workspace/mednafen-git/src/ss}"
mkdir -p "$sortie"
CC="${CC:-gcc}"; CXX="${CXX:-g++}"
read -ra OPT <<< "${OPT:--O2}"
defs=(-DARCH_IS_LINUX=1 -DHAVE_C99_VARIADIC_MACROS=1 -DHAVE_STDINT_H=1 -DHAVE_SYS_TIME_H=1
      -DHAVE_GETTIMEOFDAY=1 -DHAVE_BUILTIN_BSWAP16=1 -DHAVE_BUILTIN_BSWAP32=1 -D__LIBRETRO__
      -DIMPROVED_SAVESTATES -DNO_CLI -DUSE_CACHE=1 "-DVERSION=\"banc\"")
incs=()
while IFS= read -r d; do incs+=("-I$d"); done < <(find "$src/sys" "$src/core" "$src/ctrl" "$src/utils" -type d \( -name include -o -name common \) | sort)
incs+=("-I$src" "-I$src/ctrl/threads" "-I$src/core/video" "-I$src/libretro/libretro-common/include")
kflags=(-w "${defs[@]}" "${incs[@]}")

"$CC" "${OPT[@]}" "${kflags[@]}" -c "$src/sys/scu/src/scu.c" -o "$sortie/scu.o"
objs_k=("$sortie/scu.o")
# Le DSP réécrit vit dans scudsp.c ; les copies plus anciennes l'ont dans scu.c.
if [ -f "$src/sys/scu/src/scudsp.c" ]; then
  kflags+=(-DKRONOS_DSP_NOUVEAU)
  "$CC" "${OPT[@]}" "${kflags[@]}" -c "$src/sys/scu/src/scudsp.c" -o "$sortie/scudsp.o"
  objs_k+=("$sortie/scudsp.o")
fi
# Primitives des sauvegardes d'état dont scu.c se sert (absentes des copies plus anciennes).
if [ -f "$src/sys/state/src/savestate_io.c" ]; then
  "$CC" "${OPT[@]}" "${kflags[@]}" -c "$src/sys/state/src/savestate_io.c" -o "$sortie/savestate_io.o"
  objs_k+=("$sortie/savestate_io.o")
fi
"$CC" "${OPT[@]}" "${kflags[@]}" -I"$ici" -c "$ici/kronos_colle.c" -o "$sortie/kronos_colle.o"
"$CC" "${OPT[@]}" -Wall -Wextra -c "$ici/dspref.c" -o "$sortie/dspref.o"
"$CC" "${OPT[@]}" -Wall -Wextra -Wno-unused-function -c "$ici/banc.c" -o "$sortie/banc.o"
objs=("$sortie/banc.o" "$sortie/dspref.o" "$sortie/kronos_colle.o" "${objs_k[@]}")
if [ -f "$MEDNAFEN/scu_dsp_gen.cpp" ]; then
  python3 "$ici/mednafen/adapte.py" "$MEDNAFEN" "$sortie"
  "$CXX" -O2 -w -fpermissive -I"$ici/mednafen" -I"$MEDNAFEN" -c "$sortie/mednafen_dsp.cpp" -o "$sortie/mednafen_dsp.o"
  "$CXX" -O2 -w -fpermissive -I"$ici/mednafen" -I"$ici" -I"$MEDNAFEN" -c "$ici/mednafen/colle.cpp" -o "$sortie/mednafen_colle.o"
  objs+=("$sortie/mednafen_dsp.o" "$sortie/mednafen_colle.o")
else
  echo "Mednafen absent ($MEDNAFEN) : banc construit sans lui (lancer avec --sans-mednafen)."
  echo 'void mednafen_executer(const void *e, void *r) { (void)e; (void)r; }' | "$CC" -x c -c -o "$sortie/mednafen_vide.o" -
  objs+=("$sortie/mednafen_vide.o")
fi
"$CXX" ${LDFLAGS:-} -o "$sortie/banc" "${objs[@]}"
echo "construit dans $sortie"
