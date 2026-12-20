#!/usr/bin/env bash
# usage : mesure.sh <dossier bin> <extra args...> ; une campagne par prise du verrou
B="$1"; shift
R=/run/media/francois/Archives/Saturn
export MIMAS_RTC=915148800
ulimit -v 6000000
exec mimas-verrou /usr/bin/time -f "rss_max=%MkB" "$B/mimas-run" ${QUIET---quiet} --core "$B/mimas_libretro.so" \
  --bios "$R/Sega Saturn BIOS v1.01 (multinorm).bin" --disc "$R/Sega - Saturn - redump/Sega Rally Championship (USA).zip" "$@"
