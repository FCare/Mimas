#!/bin/bash
# Attentes de la VRAM du VDP2 vues du bus B (bbus.cpp) sur le VDP2 du cœur MiSTer simulé.
#   outils/temps-sh7604/bbus/lancer_bbus.sh [pas]   ->  obj/bbus.txt
set -euo pipefail
ici="$(cd "$(dirname "$0")" && pwd)"
MISTER_SATURN="${MISTER_SATURN:-$HOME/workspace/saturnVulkan-refs/Saturn_MiSTer/rtl/Saturn}"
M="$ici/../../../tests/materiel/modele"
cd "$ici"
mkdir -p obj/src
python3 "$M/vdp2_mister/adapte.py" "$MISTER_SATURN/VDP2/VDP2.sv" obj/src/VDP2.sv
cp "$MISTER_SATURN/VDP2/VDP2_pkg.sv" "$M/vdp2_mister/memoires.sv" haut_bbus.sv bbus.cpp obj/src/
docker run --rm -u "$(id -u):$(id -g)" -v "$ici/obj/src:/w" -w /w kronos-verilator sh -c \
  "verilator --cc --exe --build -O3 -j 4 -Wno-fatal -Wno-lint -Wno-style -Wno-WIDTH --top-module haut_bbus \
     -CFLAGS -O2 -LDFLAGS '-static-libstdc++ -static-libgcc' VDP2_pkg.sv VDP2.sv memoires.sv haut_bbus.sv bbus.cpp -o bbus >/w/verilator.log 2>&1 \
   || (tail -30 /w/verilator.log; exit 1)"
obj/src/obj_dir/bbus "${1:-1}" > obj/bbus.txt
echo "obj/bbus.txt : $(wc -l < obj/bbus.txt) mesures"
