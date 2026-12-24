#!/bin/bash
# Application Android autonome (mimas.apk, arm64, Android 10 et plus) : cœur libretro, hôte commun, manette tactile.
# Sans Gradle : NDK pour le natif, aapt2, javac, d8 et apksigner du SDK. Voir docs/ANDROID.md.
#   outils/android/construire-apk.sh [--sortie <dossier>] [--abi arm64-v8a|x86_64] [--debug]   (défaut ~/.cache/mimas-apk/<abi>)
#   $ANDROID_NDK_HOME (~/Android/android-ndk-r27c), $ANDROID_SDK (~/Android/sdk), $JAVA17 (~/Android/jdk-17*)
# Signature : ~/.android/mimas-apk.jks, créée au premier passage. La garder : Android n'installe une mise à jour
# par-dessus l'ancienne version que si la clé est la même.
set -euo pipefail
ici=$(cd "$(dirname "$0")" && pwd)
racine=$(cd "$ici/../.." && pwd)
abi=arm64-v8a sortie= debug=
while [ $# -gt 0 ]; do
  case $1 in --debug) debug=--debug-mode; shift;; --sortie) sortie=$2; shift 2;; --abi) abi=$2; shift 2;; *) echo "option inconnue : $1" >&2; exit 2;; esac
done
sortie=${sortie:-$HOME/.cache/mimas-apk/$abi}
ndk=${ANDROID_NDK_HOME:-$HOME/Android/android-ndk-r27c}
sdk=${ANDROID_SDK:-$HOME/Android/sdk}
bt=$(ls -d "$sdk"/build-tools/* | tail -1)
plate=$(ls -d "$sdk"/platforms/*/android.jar | tail -1)
JAVA_HOME=${JAVA17:-$(ls -d "$HOME"/Android/jdk-17* | tail -1)}
export JAVA_HOME PATH="$JAVA_HOME/bin:$PATH"
src=$racine/frontend/android
mkdir -p "$sortie"
natif() {  # <sources> <dossier de compilation>
  cmake -S "$1" -B "$2" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE="$ndk/build/cmake/android.toolchain.cmake" \
        -DANDROID_ABI=$abi -DANDROID_PLATFORM=android-29 -DANDROID_STL=c++_static -DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON >"$2.cmake.log" 2>&1 ||
    { tail -20 "$2.cmake.log"; exit 1; }
  cmake --build "$2" >"$2.log" 2>&1 || { grep -m20 -A5 -E "error|FAILED" "$2.log"; exit 1; }
}
natif "$racine/yabause/src/libretro" "$sortie/coeur"
natif "$src/jni" "$sortie/app"
p=$sortie/paquet
rm -rf "$p"; mkdir -p "$p/lib/$abi" "$p/res/mipmap-xxxhdpi" "$p/classes" "$p/gen"
strip=$ndk/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-strip
"$strip" -o "$p/lib/$abi/libmimas_libretro.so" "$sortie/coeur/mimas_libretro.so"
"$strip" -o "$p/lib/$abi/libmimas_app.so" "$sortie/app/libmimas_app.so"
cp -r "$src/res/." "$p/res/"
grep -v '<rect' "$racine/outils/paquet/mimas.svg" >"$p/dessin.svg"   # Android pose le fond et la forme
magick -background none -density 384 "$p/dessin.svg" -resize 300x300 -gravity center -extent 432x432 "$p/res/mipmap-xxxhdpi/dessin.png"
code=$(git -C "$racine" rev-list --count HEAD)
nom=$(git -C "$racine" rev-parse --short HEAD)$(git -C "$racine" diff --quiet HEAD || echo +)
"$bt/aapt2" compile --dir "$p/res" -o "$p/res.zip"
"$bt/aapt2" link -o "$p/base.apk" -I "$plate" --manifest "$src/AndroidManifest.xml" --java "$p/gen" $debug \
    --version-code "$code" --version-name "$nom" "$p/res.zip"
javac -nowarn -Xlint:-options -source 11 -target 11 -classpath "$plate" -d "$p/classes" $(find "$src/java" "$p/gen" -name '*.java')
(cd "$p" && jar cf classes.jar -C classes . && "$bt/d8" --release --min-api 29 --lib "$plate" --output . classes.jar)
(cd "$p" && cp base.apk brut.apk && zip -q -9 brut.apk classes.dex lib/$abi/*.so)
"$bt/zipalign" -f -P 16 4 "$p/brut.apk" "$p/aligne.apk"
cle=$HOME/.android/mimas-apk.jks
[ -f "$cle" ] || { mkdir -p "$(dirname "$cle")"; keytool -genkeypair -keystore "$cle" -storepass mimas-apk -alias mimas -keyalg RSA -keysize 3072 \
    -validity 20000 -dname "CN=Mimas" >/dev/null 2>&1; chmod 600 "$cle"; }
"$bt/apksigner" sign --ks "$cle" --ks-pass pass:mimas-apk --out "$sortie/mimas.apk" "$p/aligne.apk"
"$bt/apksigner" verify "$sortie/mimas.apk"
echo "== $sortie/mimas.apk ($(du -h "$sortie/mimas.apk" | cut -f1), version $nom ; symboles : $sortie/coeur, $sortie/app)"
