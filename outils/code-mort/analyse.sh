#!/bin/bash
# Recherche du code mort de Kronos (cœur libretro + frontaux), outils libres.
#   outils/code-mort/analyse.sh <sortie hors dépôt>
# Outils (versions figées) installés par pip dans ${KRONOS_CODE_MORT_CACHE:-~/.cache/kronos-code-mort}.
# KRONOS_DEPS=<build>/_deps évite de retélécharger volk, glslang, SDL3, imgui.
set -euo pipefail
SORTIE=$(realpath -m "${1:?dossier de sortie}"); mkdir -p "$SORTIE"
DEPOT=$(cd "$(dirname "$0")/../.." && pwd); cd "$DEPOT"
C=${KRONOS_CODE_MORT_CACHE:-$HOME/.cache/kronos-code-mort}/py
[ -x "$C/bin/cppcheck" ] || pip install -q --target "$C" cppcheck==1.5.3 clang-tidy==23.1.6
export PYTHONPATH=$C
B=$SORTIE/build
W="-Wunused -Wunused-function -Wunused-variable -Wunused-macros -Wunused-but-set-variable -Wunused-const-variable=1 -ffunction-sections -fdata-sections"
L="-Wl,--gc-sections -Wl,--print-gc-sections"
DEPS=()
if [ -n "${KRONOS_DEPS:-}" ]; then
  for d in volk glslang sdl3 imgui; do DEPS+=("-DFETCHCONTENT_SOURCE_DIR_${d^^}=$KRONOS_DEPS/$d-src"); done
fi
cmake -S . -B "$B" -G Ninja -DCMAKE_EXPORT_COMPILE_COMMANDS=ON "${DEPS[@]}" \
  -DCMAKE_C_FLAGS="$W" -DCMAKE_CXX_FLAGS="$W" -DCMAKE_MODULE_LINKER_FLAGS="$L" \
  -DCMAKE_SHARED_LINKER_FLAGS="$L" -DCMAKE_EXE_LINKER_FLAGS="$L" > "$SORTIE/cmake.log"
ninja -C "$B" -t clean > /dev/null
ninja -C "$B" -j"${JOBS:-8}" > "$SORTIE/build.log" 2>&1

# 1. Avertissements du compilateur (hors dépendances téléchargées)
grep "warning:" "$SORTIE/build.log" | grep -v "/_deps/" | sort -u > "$SORTIE/avertissements.txt" || true
# 2. Sections retirées par l'éditeur de liens dans le cœur (fonctions/données jamais atteintes)
grep "removing unused section" "$SORTIE/build.log" | grep "kronos_libretro.dir" \
  | sed -E "s/.*section '([^']*)' in file '([^']*)'.*/\2 \1/; s|.*kronos_libretro.dir/yabause/src/libretro/__/|yabause/src/|; s|\.o | |" \
  | sort -u > "$SORTIE/sections-retirees.txt" || true
# 3. Sources suivies par git jamais compilées ni incluses par le build
ninja -C "$B" -t deps > "$SORTIE/deps.txt"
python3 - "$B" "$SORTIE" <<'PY'
import json, os, subprocess, sys
b, s = sys.argv[1:]; root = os.getcwd(); used = set()
for l in open(s + '/deps.txt'):
    if l.startswith('    '): used.add(os.path.normpath(os.path.join(b, l.strip())))
cc = json.load(open(b + '/compile_commands.json'))
for e in cc: used.add(os.path.normpath(os.path.join(e['directory'], e['file'])))
src = [f for f in subprocess.check_output(['git', 'ls-files', 'yabause'], text=True).split()
       if f.rsplit('.', 1)[-1] in ('c', 'cpp', 'h', 'hpp', 'inc', 's', 'S')]
open(s + '/fichiers-non-compiles.txt', 'w').write(''.join(f + '\n' for f in src if os.path.join(root, f) not in used))
cc = [e for e in cc if '/_deps/' not in e['file'] and '/musashi/m68kop' not in e['file']
      and not e['file'].endswith(('m68kmake.c', 'sh2_opcodes.c'))]   # sh2_opcodes.c : généré, trop long pour cppcheck
os.makedirs(s + '/cc', exist_ok=True); json.dump(cc, open(s + '/cc/compile_commands.json', 'w'))
PY
# 4. cppcheck (fonctions inutilisées, style)
mkdir -p "$SORTIE/cppcheck-build"
"$C/bin/cppcheck" --project="$SORTIE/cc/compile_commands.json" --cppcheck-build-dir="$SORTIE/cppcheck-build" \
  -j"${JOBS:-8}" --enable=style,unusedFunction --suppress=missingIncludeSystem -q \
  --template='{file}:{line}:{column}: {severity}: {message} [{id}]' 2> "$SORTIE/cppcheck.txt" || true
# 5. clang-tidy (déclarations, includes et variables inutiles)
python3 "$C/bin/run-clang-tidy.py" -clang-tidy-binary "$C/bin/clang-tidy" -p "$SORTIE/cc" -j "${JOBS:-8}" -quiet \
  -checks='-*,misc-unused-*,misc-include-cleaner,readability-redundant-declaration,readability-redundant-preprocessor,readability-duplicate-include,clang-diagnostic-unused-*' \
  > "$SORTIE/clang-tidy.txt" 2> /dev/null || true
# Résumé
{
  echo "== Compilateur"; grep -oE "\[-W[a-z0-9=-]+\]" "$SORTIE/avertissements.txt" | sort | uniq -c | sort -rn
  echo "== Sections retirées (cœur) : $(wc -l < "$SORTIE/sections-retirees.txt")"
  echo "== Fichiers non compilés : $(wc -l < "$SORTIE/fichiers-non-compiles.txt")"
  echo "== cppcheck"; grep -oE "\[[A-Za-z]+\]$" "$SORTIE/cppcheck.txt" | sort | uniq -c | sort -rn
  echo "== clang-tidy"; grep -oE "\[[a-z.,-]+\]$" "$SORTIE/clang-tidy.txt" | sort | uniq -c | sort -rn
} > "$SORTIE/resume.txt"
cat "$SORTIE/resume.txt"
