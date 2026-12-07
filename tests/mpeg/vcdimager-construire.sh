#!/bin/bash
# Construit vcdimager (outil libre qui fabrique des Video CD conformes : MPEGAV, PSD, segments) et
# libcdio, depuis leurs sources GitHub, sans droits d'administrateur, dans un dossier hors dépôt.
#
#   tests/mpeg/vcdimager-construire.sh [dossier, défaut ~/workspace/kronos-deps/vcd]
#
# Résultat : <dossier>/install/bin/vcdimager (utilisé par tests/mpeg/vcd-conforme.sh).
# Il faut : git, gcc, autoconf, automake, libtool, pkg-config, les en-têtes de libxml2.
set -euo pipefail
d="${1:-$HOME/workspace/kronos-deps/vcd}"
mkdir -p "$d"
cd "$d"
[ -d libcdio ] || git clone -q --depth 1 https://github.com/libcdio/libcdio
[ -d vcdimager ] || git clone -q --depth 1 https://github.com/rocky/vcdimager
pre="$d/install"
if [ ! -x "$pre/lib/libcdio.so" ] && [ ! -f "$pre/lib/libcdio.a" ]; then
  (cd libcdio && { [ -x configure ] || autoreconf -fi >/dev/null 2>&1; } \
     && ./configure -q --prefix="$pre" --disable-cxx --disable-example-progs --without-cd-drive \
        --without-cd-info --without-cd-read --without-cdda-player --without-iso-info --without-iso-read \
        --disable-cddb --disable-vcd-info >/dev/null \
     && make -s -j8 >/dev/null && make -s install >/dev/null)
fi
export PKG_CONFIG_PATH="$pre/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"
if [ ! -x "$pre/bin/vcdimager" ]; then
  (cd vcdimager && { [ -x configure ] || autoreconf -fi >/dev/null 2>&1; } \
     && ./configure -q --prefix="$pre" --without-cli-frontend >/dev/null 2>&1 || ./configure -q --prefix="$pre" >/dev/null)
  (cd vcdimager && make -s -j8 >/dev/null && make -s install >/dev/null)
fi
ls -la "$pre/bin/vcdimager"
