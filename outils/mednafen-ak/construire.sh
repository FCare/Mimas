#!/bin/bash
# Mednafen (cœur Saturn seul) avec appuis de manette programmés et captures d'images, pour comparer une
# scène de jeu à Kronos sans jouer (voir LISEZMOI.md).
#
#   outils/mednafen-ak/construire.sh [dossier]     # défaut : ~/.cache/mednafen-ak
#
# Récupère Mednafen 1.32.1 (miroir libretro-mirrors/mednafen-git, commit figé), applique kak.patch,
# configure et compile ; le programme est <dossier>/build/src/mednafen.
set -euo pipefail
ici="$(cd "$(dirname "$0")" && pwd)"
dest="${1:-$HOME/.cache/mednafen-ak}"
depot=https://github.com/libretro-mirrors/mednafen-git.git
commit=f0ee9d595db68ad5247ba5ac6a8367fdced9c3fc   # Mednafen 1.32.1
mkdir -p "$dest"
if [ ! -d "$dest/src/.git" ]; then git clone -q "$depot" "$dest/src"; fi
cd "$dest/src"
git checkout -q --force "$commit"
git apply "$ici/kak.patch"
# dates des fichiers d'autotools dans l'ordre attendu (sinon make veut relancer aclocal)
touch aclocal.m4; sleep 1; touch configure; find . -name Makefile.in -exec touch {} +; find . -name config.h.in -exec touch {} +
mkdir -p "$dest/build"
cd "$dest/build"
[ -f Makefile ] || "$dest/src/configure" --without-libflac --disable-apple2 --disable-gb --disable-gba --disable-lynx \
  --disable-md --disable-nes --disable-ngp --disable-pce --disable-pce-fast --disable-pcfx --disable-psx --disable-sasplay \
  --disable-sms --disable-snes --disable-snes-faust --disable-ssfplay --disable-vb --disable-wswan --disable-jack > configure.log
nice make -j"$(nproc)" > make.log
echo "Mednafen : $dest/build/src/mednafen"
