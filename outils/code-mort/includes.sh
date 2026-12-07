#!/bin/bash
# Retire les includes que clang-tidy (misc-include-cleaner) juge inutilisés dans les sources
# de Kronos (fichiers .c/.cpp principaux seulement : un en-tête n'est jamais modifié, donc rien ne
# change pour les autres unités de compilation). Les bibliothèques tierces ne sont pas touchées.
#
#   outils/code-mort/includes.sh <dossier de build CMake avec compile_commands.json> [fichier...]
#
# Aucun include n'est ajouté (MissingIncludes=false). Après : recompiler toutes les configurations
# (CMake, bancs, ARM64) ; un include qui ne sert que dans une branche #if inactive ici (ARM64,
# options de débogage) est invisible pour l'outil : le remettre à la main, avec un commentaire.
set -euo pipefail
B="$(realpath "${1:?dossier de build}")"; shift
DEPOT=$(cd "$(dirname "$0")/../.." && pwd); cd "$DEPOT"
C=${KRONOS_CODE_MORT_CACHE:-$HOME/.cache/kronos-code-mort}/py
[ -x "$C/bin/clang-tidy" ] || pip install -q --target "$C" cppcheck==1.5.3 clang-tidy==23.1.6
export PYTHONPATH=$C
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
python3 - "$B" "$T" "$DEPOT" "$@" <<'PY'
import json, os, sys
b, t, depot, *choix = sys.argv[1:]
cc = json.load(open(b + '/compile_commands.json'))
garde = []
for e in cc:
    f = os.path.normpath(os.path.join(e['directory'], e['file']))
    r = os.path.relpath(f, depot)
    if r.startswith('..') or '/_deps/' in f or '/tools/' in r or 'libretro-common' in r or '/musashi/' in r \
       or r.endswith('m68kmake.c'):
        continue
    if choix and r not in choix:
        continue
    garde.append(e)
json.dump(garde, open(t + '/compile_commands.json', 'w'))
print(len(garde), 'fichiers', file=sys.stderr)
PY
cat > "$T/.clang-tidy" <<'EOF'
Checks: '-*,misc-include-cleaner'
CheckOptions:
  misc-include-cleaner.MissingIncludes: false
EOF
python3 "$C/bin/run-clang-tidy.py" -clang-tidy-binary "$C/bin/clang-tidy" -p "$T" -j "${JOBS:-8}" -quiet \
  -config-file="$T/.clang-tidy" -fix -clang-apply-replacements-binary "$C/bin/clang-apply-replacements" 2>&1 | tee "${JOURNAL:-/dev/null}" | grep -c "warning:" || true
