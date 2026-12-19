#!/bin/bash
# Démonstration et vérification de la carte MPEG : construit le disque (construire.sh), le joue
# dans kronos-run avec la carte branchée, puis affiche le rapport (tests/materiel/outils/rapport.py).
#
#   tests/mpeg/lancer.sh [dossier de sortie] [--video]
#
# --video : écrit aussi demo.mp4 (images et son de la démonstration, ffmpeg).
set -euo pipefail
ici="$(cd "$(dirname "$0")" && pwd)"
depot="$(cd "$ici/../.." && pwd)"
sortie="${1:-$depot/mpeg-demo-build}"
video="${2:-}"
# PAL par défaut : c'est la zone des consoles de test (la MK-80310 n'accepte que le balayage PAL)
region="${REGION:-pal}"
nom=mpeg; [ "$region" = pal ] && nom=mpeg-pal
BIOS="${BIOS:-/run/media/francois/Archives/Saturn/Sega Saturn BIOS v1.01 (multinorm).bin}"
REGION="$region" "$ici/construire.sh" "$sortie" >/dev/null
cmake --build "$depot/build" --target kronos_libretro kronos-run >/dev/null
opts=()
[ "$video" = "--video" ] && { rm -f "$sortie"/v.*.ppm; opts=(--screenshot "$sortie/v" --screenshot-every 2 --son); }
VERROU=(kronos-verrou); [ -n "${KRONOS_SANS_VERROU:-}" ] && VERROU=()
carte=1; [ "$region" = pal ] && carte=2   # MK-80310 en PAL : chaque carte rejette le balayage de l'autre
KRONOS_RTC=915148800 KRONOS_MPEG_CARTE=$carte KRONOS_WAV="$sortie/demo.wav" "${VERROU[@]}" "$depot/build/frontend/kronos-run" \
  --core "$depot/build/yabause/src/libretro/kronos_libretro.so" --bios "$BIOS" --disc "$sortie/$nom.cue" \
  --frames 3000 --banc "$sortie/res" "${opts[@]}" > "$sortie/run.log" 2>&1 || true
python3 "$depot/tests/materiel/outils/rapport.py" "$sortie/res.bin" --tsv "$sortie/res.tsv"
# référence : tests/mpeg/reference/resultats.tsv (MPEG_ENREGISTRER=1 l'écrit) ; code 1 si différent
ref="$ici/reference/resultats.tsv"
code=0
if [ -n "${MPEG_ENREGISTRER:-}" ]; then
  mkdir -p "$ici/reference"; python3 "$depot/tests/materiel/outils/reference.py" enregistrer "$sortie/res.tsv" "$ref"
elif [ -f "$ref" ]; then
  python3 "$depot/tests/materiel/outils/reference.py" comparer "$sortie/res.tsv" "$ref" || code=1
fi
if [ "$video" = "--video" ]; then
  mkdir -p "$sortie/seq"; rm -f "$sortie"/seq/*.ppm
  n=0; for f in $(cd "$sortie" && ls v.*.ppm | sort -t. -k2 -n); do ln -sf "$sortie/$f" "$sortie/seq/$(printf %05d $n).ppm"; n=$((n + 1)); done   # tri sur le numéro (le chemin peut contenir des points)
  ffmpeg -loglevel error -y -framerate 29.97 -i "$sortie/seq/%05d.ppm" -i "$sortie/demo.wav" -shortest \
    -vf "scale=640:448:flags=neighbor" -c:v libx264 -pix_fmt yuv420p -crf 18 -c:a aac -b:a 192k "$sortie/demo.mp4"
  echo "Vidéo : $sortie/demo.mp4"
fi
exit $code
