#!/bin/bash
# Construit et lance le banc de la SCU (registres, interruptions, minuteries, DMA).
#
#   tests/scu/lancer.sh [--mister] [--enregistrer] [racine des sources]
#
# 1. Avec --mister : rejoue les scripts sur le SH7604 et la SCU du cœur MiSTer simulés par
#    Verilator (5 minutes sur 16 fils, demande Docker, la copie locale du cœur MiSTer et le
#    compilateur sh-elf). Sans --mister, on reprend les résultats enregistrés
#    (reference/mister.bin.xz). Avec --enregistrer en plus, les nouveaux résultats les
#    remplacent : à faire quand generer.py ou le montage de simulation change.
# 2. La SCU de Kronos, et le moteur de DMA de Mednafen si sa copie locale est là, jouent les
#    mêmes scripts ; comparer.py range chaque script (conforme, second avis, écart).
#
# Réussit s'il n'y a aucun écart.
set -uo pipefail
ici="$(cd "$(dirname "$0")" && pwd)"
depot="$(cd "$ici/../.." && pwd)"
enregistrer=0; mister=0
while [ $# -gt 0 ]; do
  case "$1" in
    --enregistrer) enregistrer=1; shift ;;
    --mister) mister=1; shift ;;
    *) break ;;
  esac
done
racine="$(cd "${1:-$depot}" && pwd)"
sortie="$depot/banc-scu-build/$(basename "$racine")"
mkdir -p "$sortie"

"$ici/construire.sh" "$racine" "$sortie" > "$sortie/construction.txt" 2>&1 || { cat "$sortie/construction.txt"; exit 2; }
python3 -I "$ici/generer.py" "$sortie/scripts.bin" > /dev/null || exit 2

if [ $mister -eq 1 ]; then
  "$ici/sim/construire.sh" "$sortie/sim" || exit 2
  # Les scripts sont répartis en lots, un par fil ; chaque script repart d'une remise à zéro.
  lots=$(nproc)
  python3 -I - "$sortie" "$lots" <<'PY' || exit 2
import struct, sys
d, lots = sys.argv[1], int(sys.argv[2])
b = open(d + "/scripts.bin", "rb").read(); p = 0; s = []
while p < len(b):
    n = struct.unpack_from("<I", b, p)[0]; s.append(b[p:p + 4 + 4 * n]); p += 4 + 4 * n
t = (len(s) + lots - 1) // lots
for k in range(lots): open("%s/lot%02d.bin" % (d, k), "wb").write(b"".join(s[k * t:(k + 1) * t]))
PY
  for k in $(seq 0 $((lots - 1))); do
    l=$(printf "%s/lot%02d" "$sortie" "$k")
    "$sortie/sim/banc" "$sortie/sim/interp.bin" "$sortie/sim/amorce.bin" "$l.bin" "$l.res" > "$l.txt" 2>&1 &
  done
  wait
  : > "$sortie/mister.bin"
  for k in $(seq 0 $((lots - 1))); do cat "$(printf "%s/lot%02d.res" "$sortie" "$k")" >> "$sortie/mister.bin"; done
  if [ $enregistrer -eq 1 ]; then
    mkdir -p "$ici/reference"
    xz -9 -c "$sortie/mister.bin" > "$ici/reference/mister.bin.xz"
    sha256sum < "$sortie/scripts.bin" | cut -c1-16 > "$ici/reference/scripts.txt"
    echo "résultats de la simulation enregistrés"
  fi
else
  [ "$(sha256sum < "$sortie/scripts.bin" | cut -c1-16)" = "$(cat "$ici/reference/scripts.txt")" ] || \
    { echo "les scripts ne sont plus ceux des résultats enregistrés : relancer avec --mister --enregistrer"; exit 2; }
  xz -dc "$ici/reference/mister.bin.xz" > "$sortie/mister.bin" || exit 2
fi

"$sortie/kronos" "$sortie/scripts.bin" "$sortie/kronos.bin" 2> /dev/null || exit 2
med=()
if [ -x "$sortie/mednafen" ]; then "$sortie/mednafen" "$sortie/scripts.bin" "$sortie/mednafen.bin" && med=("$sortie/mednafen.bin"); fi
python3 -I "$ici/comparer.py" "$sortie/scripts.bin" "$sortie/mister.bin" "$sortie/kronos.bin" "${med[@]}" 10 | tee "$sortie/rapport.txt"
code=${PIPESTATUS[0]}
[ "$code" -eq 0 ] && echo "SCU de Kronos : aucun écart." || echo "SCU DE KRONOS : DES ÉCARTS (rapport : $sortie/rapport.txt)."
exit "$code"
