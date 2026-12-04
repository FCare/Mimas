#!/bin/bash
# Banc SH-2 sur ARM64, sans téléphone : compilation croisée et exécution sous qemu-aarch64,
# dans un conteneur Docker (image construite au premier lancement, rien n'est installé sur
# la machine). Vérifie que l'interpréteur et le recompilateur dynamique compilés pour ARM64
# donnent la même empreinte.
#
#   tests/sh2/arm64.sh [options du banc...]
#
# Sans option : tout le banc pour l'interpréteur et le dynarec en mode « seuil » (quelques
# minutes), et un extrait en mode « tout compiler » (ce mode est très lent sous qemu : le
# banc complet y prend plus d'une heure ; BANC_ARM64_COMPLET=1 pour le faire quand même).
# NDK=<dossier du NDK Android> : compile avec son clang (binaire Android statique) au lieu
# du gcc de l'image.
set -euo pipefail
ici="$(cd "$(dirname "$0")" && pwd)"
depot="$(cd "$ici/../.." && pwd)"
sortie="$depot/banc-sh2-build/arm64"
mkdir -p "$sortie"
docker build -q -t kronos-banc-arm64 "$ici/arm64" >/dev/null
if [ -n "${NDK:-}" ]; then
  CC="$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android29-clang" LDFLAGS=-static "$ici/construire.sh" "$depot" "$sortie" | tail -n 1
else
  docker run --rm -u "$(id -u):$(id -g)" -v "$depot:/src:ro" -v "$sortie:/out" -e CC=aarch64-linux-gnu-gcc -e LDFLAGS=-static \
    kronos-banc-arm64 bash -c 'cd /src && tests/sh2/construire.sh /src /out 2>&1 | tail -n 1'
fi
args="$*"
extrait="--code 4000-47FF --sequences 3000"
[ -n "${BANC_ARM64_COMPLET:-}" ] && extrait=""
docker run --rm -u "$(id -u):$(id -g)" -v "$sortie:/out" kronos-banc-arm64 bash -c "
  cd /out
  (qemu-aarch64 ./banc $args | tail -n 1 > e_interp.txt) &
  (BANC_SH2=dynarec BANC_DYN_SEUIL=2 qemu-aarch64 ./banc $args | tail -n 1 > e_seuil.txt) &
  (qemu-aarch64 ./banc $args $extrait | tail -n 1 > e_interp_extrait.txt) &
  (BANC_SH2=dynarec qemu-aarch64 ./banc $args $extrait | tail -n 1 > e_force.txt) &
  wait"
echec=0
cmp_e() { # \$1 référence, \$2 testé, \$3 libellé
  if [ "$(cat "$sortie/$1")" = "$(cat "$sortie/$2")" ] && [ -s "$sortie/$1" ]; then echo "ARM64, $3 : même empreinte que l'interpréteur ($(cut -d: -f2 "$sortie/$2"))"
  else echec=1; echo "ARM64, $3 : EMPREINTE DIFFÉRENTE : $(cat "$sortie/$1") / $(cat "$sortie/$2")"; fi
}
cmp_e e_interp.txt e_seuil.txt "dynarec, mode seuil"
cmp_e e_interp_extrait.txt e_force.txt "dynarec, mode tout compiler${extrait:+ (extrait)}"
if [ -z "$args" ]; then
  if [ "$(cat "$sortie/e_interp.txt")" = "$(cat "$ici/reference/empreinte.txt")" ]; then echo "ARM64, interpréteur : empreinte de la référence enregistrée."
  else echec=1; echo "ARM64, interpréteur : EMPREINTE DIFFÉRENTE de la référence enregistrée."; fi
fi
exit $echec
