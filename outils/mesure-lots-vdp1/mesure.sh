#!/usr/bin/env bash
# usage : mesure.sh <dossier bin> <extra args...> ; une campagne par prise du verrou
B="$1"; shift
R=/run/media/francois/Archives/Saturn
export JANUS_RTC=915148800
ulimit -v 6000000
exec janus-verrou /usr/bin/time -f "rss_max=%MkB" "$B/janus-run" ${QUIET---quiet} --core "$B/janus_libretro.so" \
  --bios "$R/Sega Saturn BIOS v1.01 (multinorm).bin" --disc "$R/Sega - Saturn - redump/Sega Rally Championship (USA).zip" "$@"
