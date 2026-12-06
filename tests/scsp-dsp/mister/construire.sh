#!/bin/bash
# Construit « dspsim » : le DSP du SCSP du cœur MiSTer (SCSP.sv) simulé par Verilator, sur les
# essais du banc (voir dspsim.cpp). Le source du cœur n'est pas dans le dépôt : MISTER désigne sa
# copie (rtl/Saturn/SCSP de MiSTer-devel/Saturn_MiSTer). Les mémoires Altera sont remplacées par
# leur équivalent comportemental (altera_sim.sv). Verilator tourne dans l'image Docker kronos-verilator.
#   tests/scsp-dsp/mister/construire.sh <dossier de sortie>
set -e
ici="$(cd "$(dirname "$0")" && pwd)"
sortie="$(mkdir -p "$1" && cd "$1" && pwd)"
MISTER="${MISTER:-$HOME/workspace/saturnVulkan-refs/Saturn_MiSTer/rtl/Saturn/SCSP}"
[ -x "$sortie/dspsim" ] && [ "$sortie/dspsim" -nt "$ici/dspsim.cpp" ] && [ "$sortie/dspsim" -nt "$ici/altera_sim.sv" ] && exit 0
docker image inspect kronos-verilator >/dev/null 2>&1 || \
  printf 'FROM debian:trixie-slim\nRUN apt-get update && apt-get install -y --no-install-recommends verilator g++ make && rm -rf /var/lib/apt/lists/*\n' | docker build -t kronos-verilator - >/dev/null
rm -rf "$sortie/sim" && mkdir -p "$sortie/sim/w"
cp "$MISTER/SCSP_pkg.sv" "$MISTER/SCSP.sv" "$ici/altera_sim.sv" "$ici/dspsim.cpp" "$sortie/sim/w/"
cp "$ici/../etat.h" "$sortie/sim/"
# chemin FPGA (mémoires Altera, remplacées par altera_sim.sv) plutôt que le modèle « SIM » du
# fichier, dont les mémoires n'ont qu'un mot (1**addr_width) et une lecture non registrée
sed -i 's/^`define SIM$//' "$sortie/sim/w/SCSP.sv"
# sorties affectées dans des blocs « always » : Verilator les veut déclarées « reg »
sed -i 's/^\toutput     \[15: 0\] DO,/\toutput reg [15: 0] DO,/; s/^\toutput     \[15: 0\] SCDO,/\toutput reg [15: 0] SCDO,/' "$sortie/sim/w/SCSP.sv"
docker run --rm -u "$(id -u):$(id -g)" -v "$sortie/sim:/s" -w /s/w kronos-verilator sh -c \
  "verilator --cc --exe --build -j 4 -O3 -Wno-fatal -Wno-lint -Wno-style -Wno-WIDTH -Wno-UNOPTFLAT -Wno-BLKANDNBLK -Wno-MULTIDRIVEN \
     --public-flat-rw --top-module SCSP -CFLAGS '-O2 -w' -LDFLAGS '-static-libstdc++ -static-libgcc' \
     SCSP_pkg.sv altera_sim.sv SCSP.sv dspsim.cpp -o dspsim >/s/verilator.log 2>&1 \
   || (grep -B2 -A6 '%Error' /s/verilator.log | head -60; exit 1)"
cp "$sortie/sim/w/obj_dir/dspsim" "$sortie/dspsim"
echo "construit : $sortie/dspsim"
