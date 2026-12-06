#!/bin/bash
# Construit vdp1ref (VDP1 du cœur MiSTer simulé par Verilator) dans le dossier donné.
# Le source du cœur n'est pas dans le dépôt : MISTER désigne sa copie (MiSTer-devel/Saturn_MiSTer).
# Verilator tourne dans l'image Docker kronos-verilator (Debian, paquet verilator), construite si besoin.
set -e
ici="$(cd "$(dirname "$0")" && pwd)"
sortie="$(mkdir -p "$1" && cd "$1" && pwd)"
MISTER="${MISTER:-$HOME/workspace/saturnVulkan-refs/Saturn_MiSTer/rtl/Saturn/VDP1}"
[ -x "$sortie/vdp1ref" ] && [ "$sortie/vdp1ref" -nt "$ici/vdp1ref.cpp" ] && [ "$sortie/vdp1ref" -nt "$ici/adapte.py" ] && exit 0
docker image inspect kronos-verilator >/dev/null 2>&1 || \
  printf 'FROM debian:trixie-slim\nRUN apt-get update && apt-get install -y --no-install-recommends verilator g++ make && rm -rf /var/lib/apt/lists/*\n' | docker build -t kronos-verilator - >/dev/null
rm -rf "$sortie/vdp1_sim" && mkdir -p "$sortie/vdp1_sim"
python3 "$ici/adapte.py" "$MISTER" "$sortie/vdp1_sim"
cp "$ici/vdp1ref.cpp" "$sortie/vdp1_sim/"
docker run --rm -u "$(id -u):$(id -g)" -v "$sortie/vdp1_sim:/w" -w /w kronos-verilator sh -c \
  "verilator --cc --exe --build -O3 -Wno-fatal -Wno-lint -Wno-style -Wno-WIDTH --top-module VDP1 \
     -CFLAGS -O2 -LDFLAGS '-static-libstdc++ -static-libgcc' VDP1_pkg.sv VDP1.sv vdp1ref.cpp -o vdp1ref >/w/verilator.log 2>&1 \
   || (tail -30 /w/verilator.log; exit 1)"
cp "$sortie/vdp1_sim/obj_dir/vdp1ref" "$sortie/vdp1ref"
