#!/bin/bash
# Construit et lance smpcjeu (SMPC du cœur MiSTer simulé, piloté comme un jeu : chronologie d'un INTBACK).
#   jeu.sh <dossier de sortie> [ligne de l'INTBACK] [IREG1] [images]
set -e
ici="$(cd "$(dirname "$0")" && pwd)"
sortie="$(mkdir -p "$1" && cd "$1" && pwd)"; shift
MISTER="${MISTER:-$HOME/workspace/saturnVulkan-refs/Saturn_MiSTer/rtl/Saturn/SMPC}"
if ! { [ -x "$sortie/smpcjeu" ] && [ "$sortie/smpcjeu" -nt "$ici/smpcjeu.cpp" ]; }; then
  rm -rf "$sortie/smpc_jeu" && mkdir -p "$sortie/smpc_jeu"
  cp "$MISTER"/HMCS400_pkg.sv "$MISTER"/SMPC_pkg.sv "$MISTER"/HMCS400_core.sv "$MISTER"/HMCS400_mem.sv "$MISTER"/SMPC.sv "$sortie/smpc_jeu/"
  sed -i 's/bit         EXT_RTC64_OLD = 0;/bit         EXT_RTC64_OLD;/' "$sortie/smpc_jeu/SMPC.sv"
  python3 - "$MISTER/smpc.mif" "$sortie/smpc_jeu/smpc.hex" <<'PY'
import sys
out = []
for l in open(sys.argv[1]):
    l = l.strip().rstrip(';')
    if ':' in l and not l.startswith(('WIDTH', 'DEPTH', 'ADDRESS', 'DATA')):
        a, d = (x.strip() for x in l.split(':'))
        out.append('@%s %s' % (a, d))
open(sys.argv[2], 'w').write('\n'.join(out) + '\n')
PY
  cp "$ici/smpcjeu.cpp" "$sortie/smpc_jeu/"
  docker run --rm -u "$(id -u):$(id -g)" -v "$sortie/smpc_jeu:/w" -w /w kronos-verilator sh -c \
    "verilator --cc --exe --build -O3 -Wno-fatal -Wno-lint -Wno-style -Wno-WIDTH +define+SIM --top-module SMPC \
       -Grom_file='\"smpc.hex\"' -CFLAGS -O2 -LDFLAGS '-static-libstdc++ -static-libgcc' \
       HMCS400_pkg.sv SMPC_pkg.sv HMCS400_core.sv HMCS400_mem.sv SMPC.sv smpcjeu.cpp -o smpcjeu >/w/verilator.log 2>&1 \
     || (tail -30 /w/verilator.log; exit 1)"
  cp "$sortie/smpc_jeu/obj_dir/smpcjeu" "$sortie/smpcjeu"
fi
(cd "$sortie/smpc_jeu" && "$sortie/smpcjeu" "$@")
