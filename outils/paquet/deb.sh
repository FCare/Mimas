#!/bin/bash
# Construit un paquet Debian/Ubuntu (.deb) de Mimas à partir de l'arbre git courant :
# interface autonome (mimas), cœur libretro (mimas_libretro.so), mimas-run, entrée de menu
# et icône. Ni BIOS ni jeux : l'utilisateur les fournit (Réglages de l'interface).
#
#   outils/paquet/deb.sh [--build <dossier>] [--sortie <dossier>] [--propre]
#
#   --build   dossier de compilation (défaut ~/.cache/mimas-paquet/build, réutilisé d'un appel
#             à l'autre ; --propre le vide d'abord)
#   --sortie  où écrire le .deb (défaut ~/.cache/mimas-paquet)
#
# Version : tirée de git describe (dernière étiquette *_official_release) et de l'Ubuntu de
# construction, par exemple 2.7.0+git748.ef2190746~ubuntu26.04 ; « +sale<empreinte> » si yabause/, frontend/ ou CMakeLists.txt ont
# des modifications non commitées. Dépendances : dpkg-shlibdeps pour les bibliothèques liées
# (libvulkan, libstdc++…) ; SDL3 est lié en statique et ouvre lui-même X11, Wayland, PipeWire,
# PulseAudio, ALSA… à l'exécution : ces bibliothèques sont déclarées en Recommends.
#
# Disposition :
#   /usr/lib/mimas/{mimas,mimas-run,mimas_libretro.so}   (l'interface trouve le cœur à côté d'elle)
#   /usr/bin/mimas, /usr/bin/mimas-run                     (liens symboliques)
#   /usr/lib/<multiarch>/libretro/mimas_libretro.so (lien), /usr/share/libretro/info/mimas_libretro.info
#                                                          (le cœur apparaît dans le RetroArch d'Ubuntu)
#   /usr/share/applications/mimas.desktop, /usr/share/icons/hicolor/scalable/apps/mimas.svg
#   /usr/share/doc/mimas/copyright
set -euo pipefail

ici=$(cd "$(dirname "$0")" && pwd)
racine=$(cd "$ici/../.." && pwd)
build="$HOME/.cache/mimas-paquet/build"
sortie="$HOME/.cache/mimas-paquet"
propre=0
while [ $# -gt 0 ]; do
  case "$1" in
    --build) build="$2"; shift 2 ;;
    --sortie) sortie="$2"; shift 2 ;;
    --propre) propre=1; shift ;;
    -h|--help) sed -n '2,25p' "$0"; exit 0 ;;
    *) echo "argument inconnu : $1" >&2; exit 2 ;;
  esac
done

for outil in cmake ninja dpkg-deb dpkg-shlibdeps fakeroot git; do
  command -v "$outil" >/dev/null || { echo "outil manquant : $outil" >&2; exit 1; }
done

# --- version -----------------------------------------------------------------------------
cd "$racine"
desc=$(git describe --tags --match '*_official_release' --long 2>/dev/null || true)
if [ -n "$desc" ]; then
  # 2.7.0_official_release-748-gef2190746 -> 2.7.0+git748.ef2190746
  base=${desc%%_official_release-*}
  reste=${desc#*_official_release-}
  n=${reste%%-g*}
  h=${reste##*-g}
  version="${base}+git${n}.${h}"
else
  version="0.0.0+git$(git rev-parse --short HEAD)"
fi
champ="yabause frontend CMakeLists.txt"
if [ -n "$(git status --porcelain -- $champ)" ]; then
  sale=$( { git diff HEAD -- $champ; git ls-files --others --exclude-standard -- $champ; } | git hash-object --stdin | cut -c1-8)
  version="${version}+sale${sale}"
  echo "attention : sources modifiées non commitées, version $version" >&2
fi
# Ubuntu de construction : le paquet exige sa libc ou plus récente (outils/paquet/conteneur.sh
# construit sur des Ubuntu plus anciennes). « ~ » : 26.04 > 24.04 > 22.04 à commit égal.
distro=$( . /etc/os-release && echo "${ID:-linux}${VERSION_ID:-}" )
version="${version}~${distro}"
arch=$(dpkg --print-architecture)
nom="mimas_${version}_${arch}"
echo "== Mimas $version ($arch)"

# --- compilation -------------------------------------------------------------------------
[ "$propre" = 1 ] && rm -rf "$build"
mkdir -p "$build" "$sortie"
cmake -S "$racine" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo >/dev/null
cmake --build "$build" --target mimas mimas-run mimas_libretro

app="$build/frontend/mimas"
run="$build/frontend/mimas-run"
so="$build/yabause/src/libretro/mimas_libretro.so"
for f in "$app" "$run" "$so"; do [ -f "$f" ] || { echo "manquant après compilation : $f" >&2; exit 1; }; done

# --- arborescence du paquet --------------------------------------------------------------
travail=$(mktemp -d "$sortie/.paquet.XXXXXX")
trap 'rm -rf "$travail"' EXIT
pk="$travail/$nom"
install -d "$pk/DEBIAN" "$pk/usr/lib/mimas" "$pk/usr/bin" "$pk/usr/share/applications" \
           "$pk/usr/share/icons/hicolor/scalable/apps" "$pk/usr/share/doc/mimas"
install -m 755 "$app" "$run" "$pk/usr/lib/mimas/"
install -m 644 "$so" "$pk/usr/lib/mimas/"
strip --strip-unneeded "$pk/usr/lib/mimas/mimas" "$pk/usr/lib/mimas/mimas-run" "$pk/usr/lib/mimas/mimas_libretro.so"
# Cœur pour le RetroArch d'Ubuntu (paquet retroarch) : il cherche les cœurs dans
# /usr/lib/<multiarch>/libretro et leurs fiches dans /usr/share/libretro/info (docs/RETROARCH.md).
multiarch=$(dpkg-architecture -qDEB_HOST_MULTIARCH 2>/dev/null || echo x86_64-linux-gnu)
install -d "$pk/usr/lib/$multiarch/libretro" "$pk/usr/share/libretro/info"
ln -s ../../mimas/mimas_libretro.so "$pk/usr/lib/$multiarch/libretro/mimas_libretro.so"
install -m 644 "$racine/yabause/src/libretro/mimas_libretro.info" "$pk/usr/share/libretro/info/"
ln -s ../lib/mimas/mimas "$pk/usr/bin/mimas"
ln -s ../lib/mimas/mimas-run "$pk/usr/bin/mimas-run"
install -m 644 "$ici/mimas.desktop" "$pk/usr/share/applications/mimas.desktop"
install -m 644 "$ici/mimas.svg" "$pk/usr/share/icons/hicolor/scalable/apps/mimas.svg"
{
  echo "Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/"
  echo "Upstream-Name: Mimas"
  echo "Source: https://github.com/FCare/Kronos"
  echo
  echo "Files: *"
  echo "License: GPL-2+"
  echo " Mimas est dérivé de Yabause. Texte complet de la licence :"
  echo " /usr/share/common-licenses/GPL-2"
  echo
  echo "Files: moira (68000)"
  echo "License: MIT"
  sed 's/^/ /; s/^ $/ ./' "$racine/yabause/src/core/m68k/moira/LICENSE.txt"
} > "$pk/usr/share/doc/mimas/copyright"
chmod 644 "$pk/usr/share/doc/mimas/copyright"
find "$pk" -type d -exec chmod 755 {} +   # mktemp et l'umask laissent 775 ou 700

# --- dépendances -------------------------------------------------------------------------
# dpkg-shlibdeps veut un debian/control : on lui en donne un minimal, à côté.
mkdir -p "$travail/debian"
printf 'Source: mimas\n\nPackage: mimas\nArchitecture: any\n' > "$travail/debian/control"
deps=$(cd "$travail" && dpkg-shlibdeps -O -e"$pk/usr/lib/mimas/mimas" -e"$pk/usr/lib/mimas/mimas-run" \
         -e"$pk/usr/lib/mimas/mimas_libretro.so" 2>/dev/null | sed -n 's/^shlibs:Depends=//p')
[ -n "$deps" ] || { echo "dpkg-shlibdeps n'a rien rendu" >&2; exit 1; }
# Pilote Vulkan : sans lui, libvulkan1 ne trouve aucun GPU.
deps="$deps, mesa-vulkan-drivers | vulkan-icd"
taille=$(du -sk "$pk/usr" | cut -f1)

cat > "$pk/DEBIAN/control" <<FIN
Package: mimas
Version: $version
Architecture: $arch
Maintainer: FCare <FCare@users.noreply.github.com>
Installed-Size: $taille
Depends: $deps
Recommends: libwayland-client0, libwayland-cursor0, libwayland-egl1, libxkbcommon0, libdecor-0-0,
 libx11-6, libxext6, libxcursor1, libxi6, libxrandr2, libxfixes3, libxss1,
 libpipewire-0.3-0t64 | libpipewire-0.3-0 | libpulse0 | libasound2t64 | libasound2, libudev1, libdbus-1-3
Suggests: retroarch
Section: games
Priority: optional
Homepage: https://github.com/FCare/Kronos
Description: émulateur Sega Saturn et ST-V (Vulkan)
 Mimas émule la Sega Saturn et le ST-V. Ce paquet contient l'interface
 autonome (SDL3 et Dear ImGui), le cœur libretro mimas_libretro.so et
 l'outil sans fenêtre mimas-run. Le rendu passe par Vulkan.
 Le cœur est aussi installé pour le RetroArch d'Ubuntu (pilote vidéo vulkan).
 .
 Aucun BIOS ni jeu n'est fourni : choisir le BIOS dans les Réglages.
FIN

# --- paquet ------------------------------------------------------------------------------
fakeroot dpkg-deb --build --root-owner-group -Zxz "$pk" "$sortie/$nom.deb" >/dev/null
echo "== $sortie/$nom.deb"
