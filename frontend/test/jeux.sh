#!/usr/bin/env bash
# Lance une liste de jeux (un nom de fichier redump sans .zip par ligne), plusieurs à la fois.
# usage : frontend/test/jeux.sh <liste> <dossier de sortie> [images, défaut 6000]
# Sorties : j<n>.log, captures j<n>.<image>.ppm toutes les 2000 images, empreintes.txt, planche.png.
# Variables : les KRONOS_* de l'environnement passent au cœur.
set -uo pipefail
cd "$(dirname "$0")/../.."
LISTE="${1:?liste}"; OUT="${2:?dossier}"; FRAMES="${3:-6000}"
R="${SATURN_DIR:-/run/media/francois/Archives/Saturn}"
BIOS="$R/Sega Saturn BIOS v1.01 (multinorm).bin"
export KRONOS_RTC="${KRONOS_RTC:-915148800}"
mkdir -p "$OUT"
ulimit -v 6000000   # garde-fou mémoire par exécution
# Jeux en même temps : un kronos-run prend environ 1,2 Go (mesuré sur 6000 images) ; on en lance au
# plus 6, et pas plus que la mémoire disponible n'en loge à 3 Go chacun, marge comprise (la machine a
# saturé sa RAM le 6 décembre avec d'autres travaux en parallèle). KRONOS_JEUX_PAR=<n> pour imposer.
# Délai par jeu : 5 min pour 6000 images (un jeu en prend de 30 s à 2 min à six en même temps) ; un jeu qui
# dépasse le délai est arrêté et noté « DÉLAI DÉPASSÉ ». KRONOS_JEUX_DELAI=<s> pour changer.
DELAI="${KRONOS_JEUX_DELAI:-$(( FRAMES / 20 > 60 ? FRAMES / 20 : 60 ))}"
PAR="${KRONOS_JEUX_PAR:-$(awk '/MemAvailable/ { n = int($2 / 3000000); print (n < 1 ? 1 : (n > 6 ? 6 : n)) }' /proc/meminfo)}"
# Verrou commun des lancements lourds (plusieurs copies de travail, plusieurs fils) : pris pour un
# lot de PAR jeux seulement et rendu entre deux lots, pour que les autres passent (règle de Francois :
# le tenir le moins longtemps possible). KRONOS_SANS_VERROU=1 pour s'en passer.
verrou_pris=0
prend_verrou() { [ -n "${KRONOS_SANS_VERROU:-}" ] && return; [ $verrou_pris -eq 1 ] && return; flock 9; verrou_pris=1; }
rend_verrou() { [ -n "${KRONOS_SANS_VERROU:-}" ] && return; [ $verrou_pris -eq 0 ] && return; flock -u 9; verrou_pris=0; sleep 2; }   # laisse aux autres le temps de le prendre
if [ -z "${KRONOS_SANS_VERROU:-}" ]; then
  mkdir -p "$HOME/.cache"
  exec 9>"$HOME/.cache/kronos-campagne.lock"
fi
# Binaires figés dans $OUT/bin (KRONOS_BIN=<dossier> : les prendre là, sans compiler).
mkdir -p "$OUT/bin"
if [ -n "${KRONOS_BIN:-}" ]; then
  cp "$KRONOS_BIN/kronos-run" "$KRONOS_BIN/kronos_libretro.so" "$OUT/bin/"
else
  cmake --build build >/dev/null
  cp build/frontend/kronos-run build/yabause/src/libretro/kronos_libretro.so "$OUT/bin/"
fi
i=0
while IFS= read -r g; do
  [ -z "$g" ] && continue
  i=$((i + 1))
  prend_verrou
  ( exec 9>&-
    t0=$(date +%s)
    timeout "$DELAI" "$OUT/bin/kronos-run" --quiet --core "$OUT/bin/kronos_libretro.so" \
      --bios "$BIOS" --disc "$R/Sega - Saturn - redump/$g.zip" --frames "$FRAMES" --tap-start 300 \
      --screenshot "$OUT/j$i" --screenshot-every 2000 > "$OUT/j$i.log" 2>&1
    c=$?
    [ $c -eq 124 ] && echo "DÉLAI DÉPASSÉ ($DELAI s)" >> "$OUT/j$i.log"
    echo "durée $(( $(date +%s) - t0 )) s" >> "$OUT/j$i.log"
    echo "$g" >> "$OUT/j$i.log" ) &
  if (( i % PAR == 0 )); then wait; rend_verrou; fi
done < "$LISTE"
wait
rend_verrou
for n in $(seq 1 $i); do printf "%s : %s ; %s\n" "$(tail -1 "$OUT/j$n.log")" "$(grep -a "empreinte\|DÉLAI" "$OUT/j$n.log" | tail -1)" "$(tail -2 "$OUT/j$n.log" | head -1)"; done > "$OUT/empreintes.txt"
python3 -I - "$OUT" "$i" <<'PY'
import glob, sys
from PIL import Image
out, n = sys.argv[1], int(sys.argv[2])
rows = []
for j in range(1, n + 1):
    fs = sorted(glob.glob(f"{out}/j{j}.*.ppm"), key=lambda f: int(f.split(".")[-2]))
    rows.append([Image.open(f).convert("RGB").resize((320, 224)) for f in fs])
w = max((len(r) for r in rows), default=1)
board = Image.new("RGB", (320 * w, 224 * n))
for y, r in enumerate(rows):
    for x, im in enumerate(r):
        board.paste(im, (320 * x, 224 * y))
board.save(f"{out}/planche.png")
PY
echo "$OUT/empreintes.txt, $OUT/planche.png"
