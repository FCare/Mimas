#!/usr/bin/env bash
# Tableau de référence : fait tourner les jeux de référence dans le cœur libretro,
# une capture toutes les 1000 images, et écrit une planche et les empreintes finales.
# usage : frontend/test/reference.sh <dossier de sortie> [images, défaut 6000]
set -euo pipefail
cd "$(dirname "$0")/../.."
OUT="${1:?dossier de sortie}"
FRAMES="${2:-6000}"
R="${SATURN_DIR:-/run/media/francois/Archives/Saturn}"
BIOS="$R/Sega Saturn BIOS v1.01 (multinorm).bin"
# Horloge de la Saturn fixée (1er janvier 1999) : sinon elle suit l'heure réelle et deux
# exécutions ne démarrent pas à la même date.
export KRONOS_RTC="${KRONOS_RTC:-915148800}"
# Rendu : RENDU=vulkan pour le rendu Vulkan.
RENDU_OPT=""
[ "${RENDU:-}" = "vulkan" ] && RENDU_OPT="--vulkan"
GAMES=(
  "NiGHTS into Dreams. (USA, Brazil)"
  "Daytona USA (USA)"
  "Guardian Heroes (USA)"
  "Virtua Fighter 2 (USA)"
  "Sega Rally Championship (USA)"
  "Virtual Hydlide (USA) (P5H)"
  "Alone in the Dark - One-Eyed Jack's Revenge (USA)"
  "3D Baseball (USA)"
)
mkdir -p "$OUT"
# Garde-fou : chaque exécution est plafonnée (une fuite ne doit pas faire tuer la session
# par le noyau, qui a déjà vu un kronos-run monter à 58 Go).
ulimit -v 6000000
# Une seule campagne lourde à la fois sur la machine (plusieurs copies de travail) : on
# attend la précédente. KRONOS_SANS_VERROU=1 pour s'en passer.
if [ -z "${KRONOS_SANS_VERROU:-}" ]; then
  mkdir -p "$HOME/.cache"
  exec 9>"$HOME/.cache/kronos-campagne.lock"
  flock 9
fi
# Binaires figés dans $OUT/bin : on peut recompiler pendant que le test tourne.
# KRONOS_BIN=<dossier> : prendre kronos-run et kronos_libretro.so de ce dossier, sans compiler.
mkdir -p "$OUT/bin"
if [ -n "${KRONOS_BIN:-}" ]; then
  cp "$KRONOS_BIN/kronos-run" "$KRONOS_BIN/kronos_libretro.so" "$OUT/bin/"
else
  cmake --build build >/dev/null
  cp build/frontend/kronos-run build/yabause/src/libretro/kronos_libretro.so "$OUT/bin/"
fi
CORE="$OUT/bin/kronos_libretro.so"
RUN="$OUT/bin/kronos-run"
i=0
for g in "${GAMES[@]}"; do
  i=$((i + 1))
  ( "$RUN" --quiet $RENDU_OPT --core "$CORE" --bios "$BIOS" --disc "$R/Sega - Saturn - redump/$g.zip" \
      --frames "$FRAMES" --tap-start 300 --screenshot "$OUT/j$i" --screenshot-every 1000 > "$OUT/j$i.log" 2>&1 || true
    echo "$g" >> "$OUT/j$i.log" ) &
done
wait
for n in $(seq 1 $i); do printf "%s : %s\n" "$(tail -1 "$OUT/j$n.log")" "$(tail -2 "$OUT/j$n.log" | head -1)"; done | tee "$OUT/empreintes.txt"
python3 -I - "$OUT" "$i" <<'PY'
import glob, sys
from PIL import Image
out, n = sys.argv[1], int(sys.argv[2])
rows = []
for j in range(1, n + 1):
    fs = sorted(glob.glob(f"{out}/j{j}.*.ppm"), key=lambda f: int(f.split(".")[-2]))
    rows.append([Image.open(f).convert("RGB").resize((320, 224)) for f in fs])
w = max((len(r) for r in rows), default=1)
sheet = Image.new("RGB", (320 * w, 224 * len(rows)))
for y, r in enumerate(rows):
    for x, im in enumerate(r):
        sheet.paste(im, (x * 320, y * 224))
sheet.save(f"{out}/planche.png")
print(f"{out}/planche.png")
PY
