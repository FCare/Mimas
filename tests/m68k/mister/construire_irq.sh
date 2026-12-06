#!/bin/bash
# Construit « irq » : interruptions et STOP du 68000 du cœur MiSTer (FX68K) simulé par Verilator (voir irq.cpp).
# par Verilator. Le source du cœur n'est pas dans le dépôt : FX68K désigne sa copie
# (rtl/FX68K de MiSTer-devel/Saturn_MiSTer). Verilator tourne dans l'image Docker kronos-verilator.
# Le programme lit microrom.mem et nanorom.mem dans le dossier courant : le lancer depuis <sortie>.
set -e
ici="$(cd "$(dirname "$0")" && pwd)"
sortie="$(mkdir -p "$1" && cd "$1" && pwd)"
FX68K="${FX68K:-$HOME/workspace/saturnVulkan-refs/Saturn_MiSTer/rtl/FX68K}"
docker image inspect kronos-verilator >/dev/null 2>&1 || \
  printf 'FROM debian:trixie-slim\nRUN apt-get update && apt-get install -y --no-install-recommends verilator g++ make && rm -rf /var/lib/apt/lists/*\n' | docker build -t kronos-verilator - >/dev/null
rm -rf "$sortie/sim-irq" && mkdir -p "$sortie/sim-irq"
cp "$FX68K"/fx68k.sv "$FX68K"/fx68kAlu.sv "$FX68K"/uaddrPla.sv "$ici/irq.cpp" "$sortie/sim-irq/"
cp "$FX68K"/microrom.mem "$FX68K"/nanorom.mem "$sortie/"
docker run --rm -u "$(id -u):$(id -g)" -v "$sortie/sim-irq:/w" -w /w kronos-verilator sh -c \
  "verilator --cc --exe --build -j 8 -O3 -Wno-fatal -Wno-lint -Wno-style -Wno-WIDTH -Wno-UNOPTFLAT -Wno-BLKANDNBLK --public-flat-rw --top-module fx68k \
     -CFLAGS '-O2 -w' -LDFLAGS '-static-libstdc++ -static-libgcc' fx68k.sv fx68kAlu.sv uaddrPla.sv irq.cpp -o irq >/w/verilator.log 2>&1 \
   || (grep -B2 -A8 'rror' /w/verilator.log | head -60; exit 1)"
cp "$sortie/sim-irq/obj_dir/irq" "$sortie/irq"
echo "construit : $sortie/irq"
