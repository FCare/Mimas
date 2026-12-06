#!/usr/bin/env bash
# Temps de rendu du VDP1, ancien tracé contre tracé exact (docs/modernisation/VDP1_EXACT.md,
# section 9, « Mesures »). Chaque jeu tourne deux fois (KRONOS_VDP1=ancien, puis tracé exact) avec
# KRONOS_TIMING=1 ; on relève le temps GPU des lots VDP1 et RBG (le travail RBG est le même des deux
# côtés), sa pointe, le temps du marcheur dans le fil des SH-2 et l'attente du fil VDP1.
#
# usage : frontend/test/vdp1-mesure.sh <dossier de sortie> [images, défaut 4000] [jeu...]
#   jeu : nom d'archive redump sans .zip ; par défaut les huit jeux de référence.
#   KRONOS_BIN=<dossier> : kronos-run et kronos_libretro.so déjà compilés. Une prise de
#   kronos-verrou par lancement (outils/kronos-verrou).
set -uo pipefail
cd "$(dirname "$0")/../.."
OUT="${1:?dossier de sortie}"
FRAMES="${2:-4000}"
shift $(( $# > 2 ? 2 : $# ))
R="${SATURN_DIR:-/run/media/francois/Archives/Saturn}"
BIOS="$R/Sega Saturn BIOS v1.01 (multinorm).bin"
export KRONOS_RTC="${KRONOS_RTC:-915148800}"
GAMES=("$@")
[ ${#GAMES[@]} -eq 0 ] && GAMES=("NiGHTS into Dreams. (USA, Brazil)" "Daytona USA (USA)" "Guardian Heroes (USA)"
  "Virtua Fighter 2 (USA)" "Sega Rally Championship (USA)" "Virtual Hydlide (USA) (P5H)"
  "Alone in the Dark - One-Eyed Jack's Revenge (USA)" "3D Baseball (USA)")
mkdir -p "$OUT/bin"
if [ -n "${KRONOS_BIN:-}" ]; then
  cp "$KRONOS_BIN/kronos-run" "$KRONOS_BIN/kronos_libretro.so" "$OUT/bin/"
else
  cmake --build build --target kronos_libretro kronos-run >/dev/null || exit 2
  cp build/frontend/kronos-run build/yabause/src/libretro/kronos_libretro.so "$OUT/bin/"
fi
i=0
for g in "${GAMES[@]}"; do
  i=$((i + 1))
  for m in ancien exact; do
    if [ $m = ancien ]; then export KRONOS_VDP1=ancien; else unset KRONOS_VDP1; fi
    KRONOS_TIMING=1 outils/kronos-verrou "$OUT/bin/kronos-run" --core "$OUT/bin/kronos_libretro.so" --bios "$BIOS" \
      --disc "$R/Sega - Saturn - redump/$g.zip" --frames "$FRAMES" --tap-start 300 > "$OUT/$m-$i.log" 2>&1
  done
done
unset KRONOS_VDP1
python3 -I - "$OUT" "$FRAMES" "${GAMES[@]}" <<'PY'
import re, sys
out, frames, jeux = sys.argv[1], int(sys.argv[2]), sys.argv[3:]
def lire(f):
    t = open(f).read()
    a = re.search(r"lots VDP1 et RBG : (\d+) tampons de commandes, ([\d.]+) ms en moyenne, ([\d.]+) ms au plus", t)
    c = re.search(r"dont VDP1 \(commandes\) ([\d.]+) s", t)
    w = re.search(r"file de messages pleine\) ([\d.]+) s", t)
    if not a:
        return None
    return (int(a.group(1)) * float(a.group(2)) / frames, float(a.group(2)), float(a.group(3)),
            float(c.group(1)) * 1000 / frames if c else 0.0, float(w.group(1)) if w else 0.0)
print("| Jeu | GPU par image (ms) | GPU par lot (ms) | Pointe (ms) | Marcheur par image (ms) | Attente du fil VDP1 (s) |")
print("|---|---|---|---|---|---|")
for i, j in enumerate(jeux, 1):
    o, e = lire("%s/ancien-%d.log" % (out, i)), lire("%s/exact-%d.log" % (out, i))
    if not o or not e:
        print("| %s | mesure absente | | | | |" % j); continue
    print("| %s | %.2f → %.2f | %.2f → %.2f | %.1f → %.1f | %.2f → %.2f | %.2f |" % (j, o[0], e[0], o[1], e[1], o[2], e[2], o[3], e[3], e[4]))
PY
