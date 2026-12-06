#!/bin/bash
# Mesure de performance, machine calme : compare plusieurs jeux de binaires sur quelques jeux.
#   frontend/test/perf.sh <sortie> <nom>=<dossier binaires>... 
# Chaque dossier contient kronos-run et kronos_libretro.so (ceux que reference.sh et jeux.sh
# figent dans <sortie>/bin conviennent). Pour chaque passe et chaque jeu, le script prend les
# 8 emplacements de kronos-verrou (aucun autre kronos ne tourne pendant la mesure), fait
# tourner les versions l'une après l'autre (ordre inversé une passe sur deux), puis rend les
# emplacements : le verrou n'est tenu que le temps d'un jeu.
# Un journal par jeu, version et passe : temps réel et processeur (/usr/bin/time), compte rendu
# KRONOS_TIMING (boucle principale, fil VDP2, rendu, temps GPU par tampon de commandes), charge
# de la machine au départ. Synthèse : frontend/test/perf_analyse.py <sortie> <noms>.
# Variables : PERF_PASSES (3), PERF_IMAGES (3000), PERF_JEUX (noms redump séparés par « | »).
set -u
OUT="${1:?sortie}"; shift
[ $# -ge 1 ] || { echo "usage : $0 <sortie> <nom>=<dossier binaires>..." >&2; exit 2; }
PASSES=${PERF_PASSES:-3}
IMAGES=${PERF_IMAGES:-3000}
R="${SATURN_DIR:-/run/media/francois/Archives/Saturn}"
export KRONOS_RTC="${KRONOS_RTC:-915148800}" KRONOS_TIMING="${KRONOS_TIMING:-1}"
IFS='|' read -r -a JEUX <<< "${PERF_JEUX:-Virtua Fighter 2 (USA)|Sega Rally Championship (USA)|NiGHTS into Dreams. (USA, Brazil)|Grandia (Japan) (Disc 1) (1M)|Guardian Heroes (USA)}"
mkdir -p "$OUT"
D=$HOME/.cache
N=${KRONOS_EMPLACEMENTS:-8}
for p in $(seq 1 "$PASSES"); do
  for j in "${JEUX[@]}"; do
    (
      for i in $(seq 0 $((N - 1))); do
        f=$D/kronos-campagne.lock; [ "$i" -gt 0 ] && f=$D/kronos-campagne.$i.lock
        eval "exec $((20 + i))>>\"$f\""; flock $((20 + i))
      done
      vs=("$@"); [ $((p % 2)) -eq 0 ] && mapfile -t vs < <(printf '%s\n' "$@" | tac)
      for vb in "${vs[@]}"; do
        v=${vb%%=*}; b=${vb#*=}
        f="$OUT/$(echo "$j" | cut -c1-12 | tr ' ' '_').$v.$p.log"
        echo "CHARGE $(cut -d' ' -f1 /proc/loadavg)" > "$f"
        /usr/bin/time -f "TEMPS %e %U %S" "$b/kronos-run" --core "$b/kronos_libretro.so" \
          --bios "$R/Sega Saturn BIOS v1.01 (multinorm).bin" --disc "$R/Sega - Saturn - redump/$j.zip" \
          --frames "$IMAGES" --tap-start 300 >> "$f" 2>&1
      done
    )
  done
done
echo "$OUT ; synthèse : frontend/test/perf_analyse.py $OUT $(printf '%s\n' "$@" | sed 's/=.*//' | paste -sd,)"
