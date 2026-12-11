#!/bin/bash
# Construit « bussim » : SCSP.sv et FX68K du cœur MiSTer simulés ensemble par Verilator (son.sv).
# Les sources du cœur ne sont pas dans le dépôt : MISTER désigne sa copie (rtl de
# MiSTer-devel/Saturn_MiSTer). Mémoires Altera remplacées comme pour tests/scsp-dsp.
#   tests/scsp-bus/mister/construire.sh <dossier de sortie>
set -e
ici="$(cd "$(dirname "$0")" && pwd)"
sortie="$(mkdir -p "$1" && cd "$1" && pwd)"
MISTER="${MISTER:-$HOME/workspace/saturnVulkan-refs/Saturn_MiSTer/rtl}"
[ -x "$sortie/bussim" ] && [ "$sortie/bussim" -nt "$ici/bussim.cpp" ] && [ "$sortie/bussim" -nt "$ici/son.sv" ] && exit 0
docker image inspect kronos-verilator >/dev/null 2>&1 || \
  printf 'FROM debian:trixie-slim\nRUN apt-get update && apt-get install -y --no-install-recommends verilator g++ make && rm -rf /var/lib/apt/lists/*\n' | docker build -t kronos-verilator - >/dev/null
rm -rf "$sortie/sim" && mkdir -p "$sortie/sim"
cp "$MISTER/Saturn/SCSP/SCSP_pkg.sv" "$MISTER/Saturn/SCSP/SCSP.sv" "$ici/../../scsp-dsp/mister/altera_sim.sv" \
   "$MISTER"/FX68K/fx68k.sv "$MISTER"/FX68K/fx68kAlu.sv "$MISTER"/FX68K/uaddrPla.sv "$ici/son.sv" "$ici/bussim.cpp" "$sortie/sim/"
cp "$MISTER"/FX68K/microrom.mem "$MISTER"/FX68K/nanorom.mem "$sortie/"
sed -i 's/^`define SIM$//' "$sortie/sim/SCSP.sv"
sed -i 's/^\toutput     \[15: 0\] DO,/\toutput reg [15: 0] DO,/; s/^\toutput     \[15: 0\] SCDO,/\toutput reg [15: 0] SCDO,/' "$sortie/sim/SCSP.sv"
docker run --rm -u "$(id -u):$(id -g)" -v "$sortie/sim:/w" -w /w kronos-verilator sh -c \
  "verilator --cc --exe --build -j 8 -O3 -Wno-fatal -Wno-lint -Wno-style -Wno-WIDTH -Wno-UNOPTFLAT -Wno-BLKANDNBLK -Wno-MULTIDRIVEN \
     --public-flat-rw --top-module son -CFLAGS '-O2 -w' -LDFLAGS '-static-libstdc++ -static-libgcc' \
     SCSP_pkg.sv altera_sim.sv SCSP.sv fx68k.sv fx68kAlu.sv uaddrPla.sv son.sv bussim.cpp -o bussim >/w/verilator.log 2>&1 \
   || (grep -B2 -A6 '%Error' /w/verilator.log | head -60; exit 1)"
cp "$sortie/sim/obj_dir/bussim" "$sortie/bussim"
echo "construit : $sortie/bussim"
