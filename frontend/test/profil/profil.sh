#!/usr/bin/env bash
# Profil sans privilèges (perf est interdit sans root ici) : un échantillon par milliseconde
# de CPU, par fil, symbolisé ensuite par addr2line.
# usage : frontend/test/profil/profil.sh <disque.zip> [images, défaut 2500] [options de kronos-run...]
set -euo pipefail
cd "$(dirname "$0")/../../.."
DISC="${1:?disque}"; FRAMES="${2:-2500}"; shift 2 || true
R="${SATURN_DIR:-/run/media/francois/Archives/Saturn}"
W="$(mktemp -d)"
gcc -O2 -shared -fPIC -o "$W/libprof.so" frontend/test/profil/echantillonneur.c -ldl -lrt
( ulimit -v 6000000
  PROF_OUT="$W/profil.raw" LD_PRELOAD="$W/libprof.so" KRONOS_RTC=915148800 build/frontend/kronos-run --quiet "$@" \
    --core build/yabause/src/libretro/kronos_libretro.so --bios "$R/Sega Saturn BIOS v1.01 (multinorm).bin" \
    --disc "$DISC" --frames "$FRAMES" --tap-start 300 2>&1 | grep -v '^\[prof\]' | tail -n 1 )
python3 -I frontend/test/profil/rapport.py "$W/profil.raw" build/yabause/src/libretro/kronos_libretro.so 30
