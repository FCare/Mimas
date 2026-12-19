#!/bin/bash
# Démonstration des cinq effets de l'écran externe et des copies de la carte (rom/effets.c) : disques NTSC et PAL, passage dans
# Kronos avec la carte MPEG, vidéos MP4 et images pour ODE (un BIN et sa CUE, ode.py).
#
#   tests/mpeg/effets.sh [dossier de sortie, défaut mpeg-effets-build] [durée de la vidéo en s, défaut 62]
#
# Sortie : effets.cue (NTSC) et effets-pal.cue (PAL) pour Kronos ; ode/effets-ntsc.{bin,cue} et
# ode/effets-pal.{bin,cue} à copier sur la carte de l'ODE ; effets-ntsc.mp4 et effets-pal.mp4.
set -euo pipefail
ici="$(cd "$(dirname "$0")" && pwd)"
depot="$(cd "$ici/../.." && pwd)"
sortie="${1:-$depot/mpeg-effets-build}"
duree="${2:-62}"
BIOS="${BIOS:-/run/media/francois/Archives/Saturn/Sega Saturn BIOS v1.01 (multinorm).bin}"
mkdir -p "$sortie/ode"
# vidéo : extrait de Big Buck Bunny (Blender Foundation, CC BY 3.0), téléchargé une fois hors du dépôt
film="$HOME/.cache/kronos-videos/bbb/BigBuckBunny_640x360.m4v"
if [ ! -f "$film" ]; then
  mkdir -p "$HOME/.cache/kronos-videos/bbb"
  curl -sSL -o "$HOME/.cache/kronos-videos/bbb.zip" https://download.blender.org/peach/bigbuckbunny_movies/BigBuckBunny_640x360.m4v.zip
  (cd "$HOME/.cache/kronos-videos/bbb" && unzip -o -q ../bbb.zip)
fi
cmake --build "$depot/build" --target kronos_libretro kronos-run >/dev/null
VERROU=(kronos-verrou); [ -n "${KRONOS_SANS_VERROU:-}" ] && VERROU=()
for region in ntsc pal; do
  d="$sortie/$region"
  mkdir -p "$d"
  PROGRAMME=effets REGION=$region SOURCE=film FILM="$film" "$ici/construire.sh" "$d" "$duree" >/dev/null
  nom=effets; [ $region = pal ] && nom=effets-pal
  python3 "$ici/ode.py" "$d/$nom.iso" "$d/$nom-piste2.bin" "$sortie/ode/effets-$region" 150
  # images une sur deux (30 ou 25 par seconde) et son, puis MP4
  ips=30; [ $region = pal ] && ips=25
  images=$(( (duree + 44) * ips * 2 ))   # vidéo, puis les copies de la carte (6 à 8)
  rm -rf "$d/v" && mkdir -p "$d/v"
  # carte NTSC (version 1) pour le disque NTSC, MK-80310 (version 2) pour le PAL : chacune rejette le
  # balayage de l'autre (94H)
  carte=1; [ $region = pal ] && carte=2
  KRONOS_RTC=915148800 KRONOS_MPEG_CARTE=$carte KRONOS_WAV="$d/son.wav" "${VERROU[@]}" "$depot/build/frontend/kronos-run" \
    --core "$depot/build/yabause/src/libretro/kronos_libretro.so" --bios "$BIOS" --disc "$d/$nom.cue" \
    --frames "$images" --screenshot "$d/v/i" --screenshot-every 2 --son > "$d/run.log" 2>&1 || true
  mkdir -p "$d/seq" && rm -f "$d"/seq/*.ppm
  # tri sur le numéro d'image du nom (le chemin peut contenir des points)
  n=0; for f in $(cd "$d/v" && ls i.*.ppm | sort -t. -k2 -n); do ln -sf "$d/v/$f" "$d/seq/$(printf %05d $n).ppm"; n=$((n + 1)); done
  ffmpeg -loglevel error -y -framerate $ips -i "$d/seq/%05d.ppm" -i "$d/son.wav" -shortest \
    -vf "scale=640:448:flags=neighbor" -c:v libx264 -pix_fmt yuv420p -crf 18 -c:a aac -b:a 192k "$sortie/effets-$region.mp4"
  rm -rf "$d/v" "$d/seq"
  echo "$region : $sortie/effets-$region.mp4, $sortie/ode/effets-$region.cue"
done
