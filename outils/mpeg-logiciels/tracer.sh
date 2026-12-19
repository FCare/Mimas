#!/bin/bash
# Trace un logiciel MPEG dans Janus, carte MPEG branchée : commandes du bloc CD avec PC, PR et
# pile approchée (JANUS_CD_LOG=2), journal de la carte (JANUS_MPEG_LOG), captures et états.
#
# Usage : tracer.sh <nom> <disque.cue> [images] [options de janus-run...]
#   ex. tracer.sh gungriffon-jp ".../Gungriffon (Japan).cue" 2400 --tap start:900:300
# Sortie : ~/.cache/janus-mpeg-etude/traces/<nom>/ (trace.log, img.N.ppm, etat.N.jss)
# Binaires : JANUS_BIN (dossier de compilation), build/ du dépôt par défaut.
# JANUS_SH2=janus pour le recompilateur (plus rapide, PC et PR moins exacts).
# BIOS : BIOS (multinorm v1.01 par défaut ; le BIOS EU pour une console PAL).
set -euo pipefail
nom=$1; disque=$2; images=${3:-3000}; shift 3 || shift $#
depot=$(cd "$(dirname "$0")/../.." && pwd)
B=${JANUS_BIN:-$depot/build}
BIOS=${BIOS:-/run/media/francois/Archives/Saturn/Sega Saturn BIOS v1.01 (multinorm).bin}
sortie=$HOME/.cache/janus-mpeg-etude/traces/$nom
mkdir -p "$sortie"; cd "$sortie"
JANUS_SH2=${JANUS_SH2:-interp} JANUS_CD_LOG=2 JANUS_MPEG_LOG=1 JANUS_MPEG_CARTE=1 JANUS_MEM=2G \
  janus-verrou "$B/frontend/janus-run" --core "$B/yabause/src/libretro/janus_libretro.so" \
  --bios "$BIOS" --disc "$disque" --frames "$images" --screenshot img --screenshot-every 300 \
  --state-out etat --state-every 600 --quiet "$@" 2> trace.log | tail -1
