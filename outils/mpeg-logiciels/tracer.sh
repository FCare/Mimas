#!/bin/bash
# Trace un logiciel MPEG dans Mimas, carte MPEG branchée : commandes du bloc CD avec PC, PR et
# pile approchée (MIMAS_CD_LOG=2), journal de la carte (MIMAS_MPEG_LOG), captures et états.
#
# Usage : tracer.sh <nom> <disque.cue> [images] [options de mimas-run...]
#   ex. tracer.sh gungriffon-jp ".../Gungriffon (Japan).cue" 2400 --tap start:900:300
# Sortie : ~/.cache/mimas-mpeg-etude/traces/<nom>/ (trace.log, img.N.ppm, etat.N.mss)
# Binaires : MIMAS_BIN (dossier de compilation), build/ du dépôt par défaut.
# MIMAS_SH2=mimas pour le recompilateur (plus rapide, PC et PR moins exacts).
# BIOS : BIOS (multinorm v1.01 par défaut ; le BIOS EU pour une console PAL).
set -euo pipefail
nom=$1; disque=$2; images=${3:-3000}; shift 3 || shift $#
depot=$(cd "$(dirname "$0")/../.." && pwd)
B=${MIMAS_BIN:-$depot/build}
BIOS=${BIOS:-/run/media/francois/Archives/Saturn/Sega Saturn BIOS v1.01 (multinorm).bin}
sortie=$HOME/.cache/mimas-mpeg-etude/traces/$nom
mkdir -p "$sortie"; cd "$sortie"
MIMAS_SH2=${MIMAS_SH2:-interp} MIMAS_CD_LOG=2 MIMAS_MPEG_LOG=1 MIMAS_MPEG_CARTE=1 MIMAS_MEM=2G \
  mimas-verrou "$B/frontend/mimas-run" --core "$B/yabause/src/libretro/mimas_libretro.so" \
  --bios "$BIOS" --disc "$disque" --frames "$images" --screenshot img --screenshot-every 300 \
  --state-out etat --state-every 600 --quiet "$@" 2> trace.log | tail -1
