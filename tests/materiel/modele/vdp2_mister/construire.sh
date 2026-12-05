#!/bin/bash
# Construit vdp2sim (VDP1 et VDP2 du cœur MiSTer simulés par Verilator) dans le dossier donné.
# Même principe que modele/vdp1_mister/construire.sh : copie locale du cœur (MISTER_SATURN), image
# Docker kronos-verilator.
set -e
ici="$(cd "$(dirname "$0")" && pwd)"
sortie="$(mkdir -p "$1" && cd "$1" && pwd)"
MISTER_SATURN="${MISTER_SATURN:-$HOME/workspace/saturnVulkan-refs/Saturn_MiSTer/rtl/Saturn}"
[ -x "$sortie/vdp2sim" ] && [ "$sortie/vdp2sim" -nt "$ici/vdp2sim.cpp" ] && [ "$sortie/vdp2sim" -nt "$ici/haut.sv" ] && [ "$sortie/vdp2sim" -nt "$ici/adapte.py" ] && exit 0
docker image inspect kronos-verilator >/dev/null 2>&1 || \
  printf 'FROM debian:trixie-slim\nRUN apt-get update && apt-get install -y --no-install-recommends verilator g++ make && rm -rf /var/lib/apt/lists/*\n' | docker build -t kronos-verilator - >/dev/null
rm -rf "$sortie/vdp2_sim" && mkdir -p "$sortie/vdp2_sim"
python3 "$ici/../vdp1_mister/adapte.py" "$MISTER_SATURN/VDP1" "$sortie/vdp2_sim"
python3 "$ici/adapte.py" "$MISTER_SATURN/VDP2/VDP2.sv" "$sortie/vdp2_sim/VDP2.sv"
cp "$MISTER_SATURN/VDP2/VDP2_pkg.sv" "$ici/memoires.sv" "$ici/haut.sv" "$ici/vdp2sim.cpp" "$sortie/vdp2_sim/"
docker run --rm -u "$(id -u):$(id -g)" -v "$sortie/vdp2_sim:/w" -w /w kronos-verilator sh -c \
  "verilator --cc --exe --build -O3 -Wno-fatal -Wno-lint -Wno-style -Wno-WIDTH --top-module haut \
     -CFLAGS -O2 -LDFLAGS '-static-libstdc++ -static-libgcc' VDP1_pkg.sv VDP2_pkg.sv VDP1.sv VDP2.sv memoires.sv haut.sv vdp2sim.cpp -o vdp2sim >/w/verilator.log 2>&1 \
   || (tail -30 /w/verilator.log; exit 1)"
cp "$sortie/vdp2_sim/obj_dir/vdp2sim" "$sortie/vdp2sim"
