#!/usr/bin/env bash
# Étape D de l'ordonnanceur (docs/BUS_CYCLE_ETAPE_D.md) : compare le mode exact (KRONOS_SCHED=exact)
# à la référence à un cycle (KRONOS_STEP=1 KRONOS_SIGNAL=0) sur un jeu : état des deux SH-2 et de la
# RAM de travail à chaque image (KRONOS_SH2_TRACE), temps « SH-2+SCU ». Donne aussi le temps du
# mode par défaut (quantum) pour comparer.
# usage : frontend/test/sched-exact.sh <jeu (nom redump sans .zip)> [images, défaut 1500]
# Rend 0 si les traces sont identiques. KRONOS_BIN=<dossier> pour des binaires déjà compilés ;
# chaque exécution prend un emplacement de campagne (kronos-verrou).
set -uo pipefail
cd "$(dirname "$0")/../.."
G="${1:?jeu}"; F="${2:-1500}"
R="${SATURN_DIR:-/run/media/francois/Archives/Saturn}"
W="$(mktemp -d -p "${TMPDIR_KRONOS:-$HOME/.cache}")"
if [ -n "${KRONOS_BIN:-}" ]; then cp "$KRONOS_BIN/kronos-run" "$KRONOS_BIN/kronos_libretro.so" "$W/"
else cmake --build build >/dev/null && cp build/frontend/kronos-run build/yabause/src/libretro/kronos_libretro.so "$W/"; fi
ulimit -v 6000000
export KRONOS_RTC="${KRONOS_RTC:-915148800}" KRONOS_TIMING=1
V=(kronos-verrou)   # un emplacement de campagne par exécution (~/.local/bin/kronos-verrou)
[ -n "${KRONOS_SANS_VERROU:-}" ] && V=()
run() { # $1 : nom ; $2 : trace ; le reste : variables
  local n="$1" tr="$2"; shift 2
  "${V[@]}" env "$@" KRONOS_SH2_TRACE="$tr" "$W/kronos-run" --core "$W/kronos_libretro.so" \
    --bios "$R/Sega Saturn BIOS v1.01 (multinorm).bin" --disc "$R/Sega - Saturn - redump/$G.zip" --frames "$F" --tap-start 300 2>&1
}
echo "== $G, $F images"
for m in ref exact quantum; do
  case $m in
    ref) o=$(run ref "$W/ref.trace" KRONOS_STEP=1 KRONOS_SIGNAL=0 2>&1) ;;
    exact) o=$(run exact "$W/exact.trace" KRONOS_SCHED=exact 2>&1) ;;
    quantum) o=$(run quantum "" 2>&1) ;;
  esac
  echo "$m : $(echo "$o" | grep -a -o "SH-2+SCU [0-9.]* s" | head -1)"
done
if cmp -s "$W/ref.trace" "$W/exact.trace"; then
  echo "Traces identiques sur $(wc -l < "$W/ref.trace") images : le mode exact suit la référence."; code=0
else
  echo "TRACES DIFFÉRENTES : $(cmp "$W/ref.trace" "$W/exact.trace" | head -1)"
  diff "$W/ref.trace" "$W/exact.trace" | head -4; code=1
fi
rm -rf "$W"
exit $code
