#!/bin/bash
# Construit « valide » : le modèle de référence contre le DSP de la SCU du cœur MiSTer simulé
# par Verilator. Le source du cœur n'est pas dans le dépôt : MISTER désigne sa copie
# (MiSTer-devel/Saturn_MiSTer). Verilator tourne dans l'image Docker kronos-verilator.
set -e
ici="$(cd "$(dirname "$0")" && pwd)"
sortie="$(mkdir -p "$1" && cd "$1" && pwd)"
MISTER="${MISTER:-$HOME/workspace/saturnVulkan-refs/Saturn_MiSTer/rtl/Saturn/SCU}"
docker image inspect kronos-verilator >/dev/null 2>&1 || \
  printf 'FROM debian:trixie-slim\nRUN apt-get update && apt-get install -y --no-install-recommends verilator g++ make && rm -rf /var/lib/apt/lists/*\n' | docker build -t kronos-verilator - >/dev/null
rm -rf "$sortie/sim" && mkdir -p "$sortie/sim"
python3 "$ici/adapte.py" "$MISTER" "$sortie/sim"
cp "$ici/ram_sim.sv" "$ici/valide.cpp" "$ici"/../dspref.c "$ici"/../*.h "$sortie/sim/"
docker run --rm -u "$(id -u):$(id -g)" -v "$sortie/sim:/w" -w /w kronos-verilator sh -c \
  "verilator --cc --exe --build -j 8 -O3 -Wno-fatal -Wno-lint -Wno-style -Wno-WIDTH --public-flat-rw --top-module SCU_DSP \
     -CFLAGS '-O2 -I/w -fpermissive -w' -LDFLAGS '-static-libstdc++ -static-libgcc' DSP_PKG.sv DSP.sv ram_sim.sv valide.cpp -o valide >/w/verilator.log 2>&1 \
   || (tail -40 /w/verilator.log; exit 1)"
cp "$sortie/sim/obj_dir/valide" "$sortie/valide"
echo "construit : $sortie/valide"
