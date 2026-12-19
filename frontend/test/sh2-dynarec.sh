#!/usr/bin/env bash
# Compare le recompilateur dynamique SH-2 à l'interpréteur sur un jeu : état des deux SH-2
# et de la RAM de travail à chaque image (JANUS_SH2_TRACE), puis temps « SH-2+SCU ».
# usage : frontend/test/sh2-dynarec.sh <jeu (nom redump sans .zip)> [images, défaut 3000] [passes de mesure, défaut 1]
# Rend 0 si les traces sont identiques. Les binaires sont figés dans un dossier temporaire
# (JANUS_BIN=<dossier> pour en prendre d'autres) ; chaque lancement prend un emplacement de janus-verrou.
# Les temps ne valent que machine calme : prendre le minimum de plusieurs passes.
set -uo pipefail
cd "$(dirname "$0")/../.."
G="${1:?jeu}"; F="${2:-3000}"; N="${3:-1}"
R="${SATURN_DIR:-/run/media/francois/Archives/Saturn}"
W="$(mktemp -d)"
if [ -n "${JANUS_BIN:-}" ]; then cp "$JANUS_BIN/janus-run" "$JANUS_BIN/janus_libretro.so" "$W/"
else cmake --build build >/dev/null && cp build/frontend/janus-run build/yabause/src/libretro/janus_libretro.so "$W/"; fi
ulimit -v 6000000
export JANUS_RTC="${JANUS_RTC:-915148800}" JANUS_TIMING=1 JANUS_SH2DYN_STATS=1
# Verrou des campagnes : chaque janus-run prend un des emplacements de janus-verrou (~/.local/bin,
# 8 emplacements, mémoire plafonnée), pour sa seule durée. JANUS_SANS_VERROU=1 pour s'en passer.
VERROU=(janus-verrou)
{ [ -n "${JANUS_SANS_VERROU:-}" ] || ! command -v janus-verrou >/dev/null; } && VERROU=()
run() { # $1 : interp ou dynarec ; $2 : fichier de trace ou vide
  JANUS_SH2="$1" JANUS_SH2_TRACE="$2" "${VERROU[@]}" "$W/janus-run" --core "$W/janus_libretro.so" \
    --bios "$R/Sega Saturn BIOS v1.01 (multinorm).bin" --disc "$R/Sega - Saturn - redump/$G.zip" --frames "$F" --tap-start 300 2>&1
}
echo "== $G, $F images"
for r in $(seq 1 "$N"); do
  for k in interp dynarec; do
    t=""; [ "$r" = 1 ] && t="$W/$k.trace"
    o=$(run "$k" "$t")
    echo "$k : $(echo "$o" | grep -a -o "SH-2+SCU [0-9.]* s" | head -1) ; $(echo "$o" | grep -a -o "empreinte .*")"
    [ "$k" = dynarec ] && [ "$r" = 1 ] && echo "$o" | grep -a "SH2 dynarec"
  done
done
if cmp -s "$W/interp.trace" "$W/dynarec.trace"; then
  echo "Traces identiques sur $(wc -l < "$W/interp.trace") images : même comportement."; code=0
else
  echo "TRACES DIFFÉRENTES : $(cmp "$W/interp.trace" "$W/dynarec.trace" | head -1)"
  echo "(première image différente, interpréteur puis dynarec)"; diff "$W/interp.trace" "$W/dynarec.trace" | head -4; code=1
fi
rm -rf "$W"
exit $code
