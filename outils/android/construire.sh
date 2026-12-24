#!/bin/bash
# Compile le cœur libretro pour Android arm64-v8a (mimas_libretro_android.so, Android 8 et plus) avec le
# NDK, pour RetroArch pour Android (Installer ou restaurer un cœur). Voir docs/RETROARCH.md.
#   outils/android/construire.sh [--sortie <dossier>]   (défaut ~/.cache/mimas-android)
#   NDK : $ANDROID_NDK_HOME, sinon ~/Android/android-ndk-r27c
set -euo pipefail
ici=$(cd "$(dirname "$0")" && pwd)
racine=$(cd "$ici/../.." && pwd)
sortie=$HOME/.cache/mimas-android
[ "${1:-}" = --sortie ] && sortie=$2
ndk=${ANDROID_NDK_HOME:-$HOME/Android/android-ndk-r27c}
[ -f "$ndk/build/cmake/android.toolchain.cmake" ] || { echo "NDK introuvable : $ndk" >&2; exit 2; }
mkdir -p "$sortie"
cmake -S "$racine/yabause/src/libretro" -B "$sortie/build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_TOOLCHAIN_FILE="$ndk/build/cmake/android.toolchain.cmake" \
      -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-26 -DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON >"$sortie/cmake.log" 2>&1 || { tail -20 "$sortie/cmake.log"; exit 1; }
cmake --build "$sortie/build"
outils=$ndk/toolchains/llvm/prebuilt/linux-x86_64/bin
# rien d'autre que le système d'Android (libc++ liée en statique ; Vulkan chargé par volk)
"$outils/llvm-readelf" -d "$sortie/build/mimas_libretro.so" | grep NEEDED
"$outils/llvm-strip" -o "$sortie/mimas_libretro_android.so" "$sortie/build/mimas_libretro.so"
(cd "$sortie" && rm -f mimas_libretro_android.zip && zip -9 -q mimas_libretro_android.zip mimas_libretro_android.so)
echo "== $sortie/mimas_libretro_android.so ($sortie/mimas_libretro_android.zip)"
