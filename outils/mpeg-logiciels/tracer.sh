#!/bin/bash
# Trace un logiciel MPEG dans Kronos, carte MPEG branchée : commandes du bloc CD avec PC, PR et
# pile approchée (KRONOS_CD_LOG=2), journal de la carte (KRONOS_MPEG_LOG), captures et états.
#
# Usage : tracer.sh <nom> <disque.cue> [images] [options de kronos-run...]
#   ex. tracer.sh gungriffon-jp ".../Gungriffon (Japan).cue" 2400 --tap start:900:300
# Sortie : ~/.cache/kronos-mpeg-etude/traces/<nom>/ (trace.log, img.N.ppm, etat.N.kss)
# Binaires : KRONOS_BIN (dossier de compilation), build/ du dépôt par défaut.
# KRONOS_SH2=kronos pour le recompilateur (plus rapide, PC et PR moins exacts).
# BIOS : BIOS (multinorm v1.01 par défaut ; le BIOS EU pour une console PAL).
set -euo pipefail
nom=$1; disque=$2; images=${3:-3000}; shift 3 || shift $#
depot=$(cd "$(dirname "$0")/../.." && pwd)
B=${KRONOS_BIN:-$depot/build}
BIOS=${BIOS:-/run/media/francois/Archives/Saturn/Sega Saturn BIOS v1.01 (multinorm).bin}
sortie=$HOME/.cache/kronos-mpeg-etude/traces/$nom
mkdir -p "$sortie"; cd "$sortie"
KRONOS_SH2=${KRONOS_SH2:-interp} KRONOS_CD_LOG=2 KRONOS_MPEG_LOG=1 KRONOS_MPEG_CARTE=1 KRONOS_MEM=2G \
  kronos-verrou "$B/frontend/kronos-run" --core "$B/yabause/src/libretro/kronos_libretro.so" \
  --bios "$BIOS" --disc "$disque" --frames "$images" --screenshot img --screenshot-every 300 \
  --state-out etat --state-every 600 --quiet "$@" 2> trace.log | tail -1
