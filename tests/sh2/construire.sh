#!/bin/bash
# Construit le banc de test SH-2 contre une copie des sources de Kronos.
#
#   tests/sh2/construire.sh [racine des sources] [dossier de sortie]
#
# racine des sources : un dépôt Kronos (par défaut celui qui contient ce script). Donner une
#   autre copie de travail (par exemple .worktrees/sh2-vitesse) teste son interpréteur avec
#   le même banc.
# dossier de sortie : par défaut banc-sh2-build/<nom de la racine> à la racine de ce dépôt
#   (ignoré par git).
#
# Produit : banc (interpréteur de Kronos contre le modèle de référence), sst_sh4 (modèle de
# référence contre SingleStepTests/sh4), verif_decodage (décodage contre le tableau des codes du manuel).
set -euo pipefail

ici="$(cd "$(dirname "$0")" && pwd)"
depot="$(cd "$ici/../.." && pwd)"
racine="$(cd "${1:-$depot}" && pwd)"
sortie="${2:-$depot/banc-sh2-build/$(basename "$racine")}"
src="$racine/yabause/src"
mkdir -p "$sortie"

CC="${CC:-gcc}"
read -ra OPT <<< "${OPT:--O2}"   # options d'optimisation, par exemple OPT="-O1 -g"
defs=(-DARCH_IS_LINUX=1 -DHAVE_C99_VARIADIC_MACROS=1 -DHAVE_STDINT_H=1 -DHAVE_SYS_TIME_H=1
      -DHAVE_GETTIMEOFDAY=1 -DHAVE_BUILTIN_BSWAP16=1 -DHAVE_BUILTIN_BSWAP32=1 -D__LIBRETRO__
      -DIMPROVED_SAVESTATES -DNO_CLI -DUSE_CACHE=1 "-DVERSION=\"banc\"")
incs=()
while IFS= read -r d; do incs+=("-I$d"); done < <(find "$src/sys" "$src/core" "$src/ctrl" "$src/utils" -type d \( -name include -o -name common \) | sort)
incs+=("-I$src" "-I$src/ctrl/threads" "-I$src/core/video" "-I$src/libretro/libretro-common/include")
kflags=(-w "${defs[@]}" "${incs[@]}")

# La branche d'accélération compte les accès mémoire à effet de bord dans le contexte du
# SH-2 : la mémoire du banc doit alors les compter aussi.
if echo '#include "sh2core.h"
int probe(SH2_struct *c) { return (int)c->memEffects; }' | "$CC" "${kflags[@]}" -x c -c -o /dev/null - 2>/dev/null; then
  kflags+=(-DKRONOS_HAS_MEMEFFECTS)
  echo "sources avec compteur d'effets de bord mémoire (branche d'accélération)"
fi

# Les deux fichiers de l'interpréteur, tels quels. sh2_opcodes.c est long à compiler :
# on ne le refait que s'il a changé.
compile_kronos() {
  local in="$1" out="$2"
  if [ ! -f "$out" ] || [ "$in" -nt "$out" ] || [ "$src/sys/sh2/include/sh2core.h" -nt "$out" ]; then
    echo "compilation de ${in#$racine/}"
    "$CC" "${OPT[@]}" "${kflags[@]}" ${KRONOS_CFLAGS:-} -c "$in" -o "$out"
  fi
}
compile_kronos "$src/core/sh2/sh2_kronos/src/sh2_opcodes.c" "$sortie/sh2_opcodes.o"
compile_kronos "$src/core/sh2/sh2_kronos/src/sh2int.c" "$sortie/sh2int.o"
# Le recompilateur dynamique, s'il existe dans cette copie des sources (BANC_SH2=dynarec le choisit).
objs_dyn=()
if [ -f "$src/core/sh2/sh2_kronos/src/sh2dyn.c" ]; then
  kflags+=(-DKRONOS_HAS_DYNAREC)
  for f in "$src"/core/sh2/sh2_kronos/src/sh2dyn*.h "$src/core/sh2/sh2_kronos/include/sh2dyn.h"; do
    [ "$f" -nt "$sortie/sh2dyn.o" ] && rm -f "$sortie/sh2dyn.o" "$sortie/sh2int.o"
  done
  compile_kronos "$src/core/sh2/sh2_kronos/src/sh2int.c" "$sortie/sh2int.o"
  compile_kronos "$src/core/sh2/sh2_kronos/src/sh2dyn.c" "$sortie/sh2dyn.o"
  objs_dyn=("$sortie/sh2dyn.o")
fi

# Primitives des sauvegardes d'état dont sh2int.c se sert (absentes des copies plus anciennes).
objs_etat=()
if [ -f "$src/sys/state/src/savestate_io.c" ]; then
  compile_kronos "$src/sys/state/src/savestate_io.c" "$sortie/savestate_io.o"
  objs_etat=("$sortie/savestate_io.o")
fi

"$CC" "${OPT[@]}" "${kflags[@]}" -I"$ici" -c "$ici/kronos_glue.c" -o "$sortie/kronos_glue.o"
# Le listing du manuel accède à SR par une structure de champs de bits posée dessus et
# contient des instructions sans effet (fautes d'impression laissées telles quelles).
"$CC" "${OPT[@]}" -Wall -Wextra -Wno-unused-value -fno-strict-aliasing -c "$ici/sh2ref.c" -o "$sortie/sh2ref.o"
"$CC" "${OPT[@]}" -Wall -Wextra -c "$ici/banc.c" -o "$sortie/banc.o"
"$CC" ${LDFLAGS:-} -o "$sortie/banc" "$sortie/banc.o" "$sortie/sh2ref.o" "$sortie/kronos_glue.o" "$sortie/sh2int.o" "$sortie/sh2_opcodes.o" "${objs_dyn[@]}" "${objs_etat[@]}"
"$CC" ${LDFLAGS:-} "${OPT[@]}" -Wall -Wextra -o "$sortie/sst_sh4" "$ici/sst_sh4.c" "$sortie/sh2ref.o"
"$CC" ${LDFLAGS:-} "${OPT[@]}" -Wall -Wextra -o "$sortie/verif_decodage" "$ici/verif_decodage.c" "$sortie/sh2ref.o"
echo "construit dans $sortie"
