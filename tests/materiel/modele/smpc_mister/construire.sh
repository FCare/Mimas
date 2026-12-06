#!/bin/bash
# Construit smpcsim (SMPC du cœur MiSTer simulé par Verilator) dans le dossier donné et produit
# smpc_attendus.h. Le source du cœur et le programme du SMPC (smpc.mif) ne sont pas dans le dépôt :
# MISTER désigne la copie du cœur. Verilator tourne dans l'image Docker kronos-verilator.
set -e
ici="$(cd "$(dirname "$0")" && pwd)"
sortie="$(mkdir -p "$1" && cd "$1" && pwd)"
MISTER="${MISTER:-$HOME/workspace/saturnVulkan-refs/Saturn_MiSTer/rtl/Saturn/SMPC}"
scripts="$ici/../../rom/smpc_scripts.h"
if ! { [ -x "$sortie/smpcsim" ] && [ "$sortie/smpcsim" -nt "$ici/smpcsim.cpp" ] && [ "$sortie/smpcsim" -nt "$scripts" ]; }; then
  docker image inspect kronos-verilator >/dev/null 2>&1 || \
    printf 'FROM debian:trixie-slim\nRUN apt-get update && apt-get install -y --no-install-recommends verilator g++ make && rm -rf /var/lib/apt/lists/*\n' | docker build -t kronos-verilator - >/dev/null
  rm -rf "$sortie/smpc_sim" && mkdir -p "$sortie/smpc_sim/rom" "$sortie/smpc_sim/modele/smpc_mister"
  cp "$MISTER"/HMCS400_pkg.sv "$MISTER"/SMPC_pkg.sv "$MISTER"/HMCS400_core.sv "$MISTER"/HMCS400_mem.sv "$MISTER"/SMPC.sv "$sortie/smpc_sim/"
  # Verilator refuse l'initialisation d'une variable aussi écrite en non bloquant
  sed -i 's/bit         EXT_RTC64_OLD = 0;/bit         EXT_RTC64_OLD;/' "$sortie/smpc_sim/SMPC.sv"
  # programme du SMPC : format MIF vers $readmemh
  python3 - "$MISTER/smpc.mif" "$sortie/smpc_sim/smpc.hex" <<'PY'
import sys
out = []
for l in open(sys.argv[1]):
    l = l.strip().rstrip(';')
    if ':' in l and not l.startswith(('WIDTH', 'DEPTH', 'ADDRESS', 'DATA')):
        a, d = (x.strip() for x in l.split(':'))
        out.append('@%s %s' % (a, d))
open(sys.argv[2], 'w').write('\n'.join(out) + '\n')
PY
  cp "$ici/smpcsim.cpp" "$sortie/smpc_sim/modele/smpc_mister/"
  cp "$scripts" "$sortie/smpc_sim/rom/"
  docker run --rm -u "$(id -u):$(id -g)" -v "$sortie/smpc_sim:/w" -w /w kronos-verilator sh -c \
    "verilator --cc --exe --build -O3 -Wno-fatal -Wno-lint -Wno-style -Wno-WIDTH +define+SIM --top-module SMPC \
       -Grom_file='\"smpc.hex\"' -CFLAGS -O2 -LDFLAGS '-static-libstdc++ -static-libgcc' \
       HMCS400_pkg.sv SMPC_pkg.sv HMCS400_core.sv HMCS400_mem.sv SMPC.sv modele/smpc_mister/smpcsim.cpp -o smpcsim >/w/verilator.log 2>&1 \
     || (tail -30 /w/verilator.log; exit 1)"
  cp "$sortie/smpc_sim/obj_dir/smpcsim" "$sortie/smpcsim"
fi
(cd "$sortie/smpc_sim" && "$sortie/smpcsim" "$sortie/smpc_attendus.h")
