#!/bin/bash
# Compile le cœur libretro pour Windows 10/11 x64 (mimas_libretro.dll) depuis Linux, avec MinGW-w64
# dans Docker (image mimas-mingw, outils/windows/Dockerfile). Voir docs/RETROARCH.md.
#   outils/windows/construire.sh [--sortie <dossier>]   (défaut ~/.cache/mimas-windows)
set -euo pipefail
ici=$(cd "$(dirname "$0")" && pwd)
racine=$(cd "$ici/../.." && pwd)
sortie=$HOME/.cache/mimas-windows
[ "${1:-}" = --sortie ] && sortie=$2
mkdir -p "$sortie"
docker build -q -t mimas-mingw "$ici" >/dev/null
# le dépôt principal (objets git d'un worktree) doit aussi être visible dans le conteneur
commun=$(git -C "$racine" rev-parse --path-format=absolute --git-common-dir)
docker run --rm -u "$(id -u):$(id -g)" -e HOME=/tmp -v "$racine:$racine" -v "$commun:$commun:ro" -v "$sortie:/out" mimas-mingw sh -c "
  git config --global --add safe.directory '*'
  cmake -S '$racine/yabause/src/libretro' -B /out/build -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_TOOLCHAIN_FILE='$racine/outils/windows/mingw64.cmake' >/out/cmake.log 2>&1 || { tail -20 /out/cmake.log; exit 1; }
  cmake --build /out/build
  # la DLL ne doit dépendre que de Windows (KERNEL32, msvcrt) : MinGW lié en statique
  x86_64-w64-mingw32-objdump -p /out/build/mimas_libretro.dll | grep 'DLL Name'
  # mimas-run.exe : pour essayer la DLL sans RetroArch (sous Wine ou sur un PC Windows)
  cmake -S '$racine/frontend' -B /out/build-run -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_TOOLCHAIN_FILE='$racine/outils/windows/mingw64.cmake' >/out/cmake-run.log 2>&1 || { tail -20 /out/cmake-run.log; exit 1; }
  cmake --build /out/build-run --target mimas-run
  x86_64-w64-mingw32-objdump -p /out/build-run/mimas-run.exe | grep 'DLL Name'"
cp "$sortie/build/mimas_libretro.dll" "$sortie/build-run/mimas-run.exe" "$sortie/"
echo "== $sortie/mimas_libretro.dll $sortie/mimas-run.exe"
