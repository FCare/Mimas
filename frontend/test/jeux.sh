#!/usr/bin/env bash
# Lance une liste de jeux (un nom de fichier redump sans .zip par ligne), plusieurs à la fois.
# usage : frontend/test/jeux.sh <liste> <dossier de sortie> [images, défaut 6000]
# Sorties : j<n>.log, captures j<n>.<image>.ppm toutes les 2000 images, empreintes.txt, planche.png.
# Variables : les JANUS_* de l'environnement passent au cœur.
set -uo pipefail
cd "$(dirname "$0")/../.."
LISTE="${1:?liste}"; OUT="${2:?dossier}"; FRAMES="${3:-6000}"
R="${SATURN_DIR:-/run/media/francois/Archives/Saturn}"
BIOS="$R/Sega Saturn BIOS v1.01 (multinorm).bin"
export JANUS_RTC="${JANUS_RTC:-915148800}"
mkdir -p "$OUT"
ulimit -v 6000000   # garde-fou mémoire par exécution
# Jeux en même temps : un janus-run prend environ 1,2 Go (mesuré sur 6000 images) ; on en lance au
# plus 6, et pas plus que la mémoire disponible n'en loge à 3 Go chacun, marge comprise (la machine a
# saturé sa RAM le 6 décembre avec d'autres travaux en parallèle). JANUS_JEUX_PAR=<n> pour imposer.
# Délai par jeu : 5 min pour 6000 images (un jeu en prend de 30 s à 2 min à six en même temps) ; un jeu qui
# dépasse le délai est arrêté et noté « DÉLAI DÉPASSÉ ». JANUS_JEUX_DELAI=<s> pour changer.
DELAI="${JANUS_JEUX_DELAI:-$(( FRAMES / 20 > 60 ? FRAMES / 20 : 60 ))}"
PAR="${JANUS_JEUX_PAR:-$(awk '/MemAvailable/ { n = int($2 / 3000000); print (n < 1 ? 1 : (n > 6 ? 6 : n)) }' /proc/meminfo)}"
# Verrou des campagnes : chaque janus-run prend un des emplacements de janus-verrou (~/.local/bin,
# 8 emplacements, mémoire plafonnée), pour sa seule durée. JANUS_SANS_VERROU=1 pour s'en passer.
VERROU=(janus-verrou)
{ [ -n "${JANUS_SANS_VERROU:-}" ] || ! command -v janus-verrou >/dev/null; } && VERROU=()
# Binaires figés dans $OUT/bin (JANUS_BIN=<dossier> : les prendre là, sans compiler).
mkdir -p "$OUT/bin"
if [ -n "${JANUS_BIN:-}" ]; then
  cp "$JANUS_BIN/janus-run" "$JANUS_BIN/janus_libretro.so" "$OUT/bin/"
else
  cmake --build build >/dev/null
  cp build/frontend/janus-run build/yabause/src/libretro/janus_libretro.so "$OUT/bin/"
fi
i=0
while IFS= read -r g; do
  [ -z "$g" ] && continue
  i=$((i + 1))
  (
    t0=$(date +%s)
    "${VERROU[@]}" timeout "$DELAI" "$OUT/bin/janus-run" --quiet --core "$OUT/bin/janus_libretro.so" \
      --bios "$BIOS" --disc "$R/Sega - Saturn - redump/$g.zip" --frames "$FRAMES" --tap-start 300 \
      --screenshot "$OUT/j$i" --screenshot-every 2000 > "$OUT/j$i.log" 2>&1
    c=$?
    [ $c -eq 124 ] && echo "DÉLAI DÉPASSÉ ($DELAI s)" >> "$OUT/j$i.log"
    echo "durée $(( $(date +%s) - t0 )) s" >> "$OUT/j$i.log"
    echo "$g" >> "$OUT/j$i.log" ) &
  if (( i % PAR == 0 )); then wait; fi
done < "$LISTE"
wait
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
