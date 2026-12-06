#!/usr/bin/env bash
# Trouve la première instruction où deux modes d'ordonnancement (frontend/test/sched-modes.inc)
# divergent pendant une image. Les deux modes passent par l'interpréteur (KRONOS_SCHED_INTERP=1) avec :
#   KRONOS_ITRACE   une ligne par instruction de l'image (temps, processeur, PC, condensé R0-R15, SR, R0) ;
#   KRONOS_BTRACE   les prises du bus partagé (quarts de cycle : demande, début, durée, PC) ;
#   KRONOS_ETRACE   les fenêtres du mode exact entre <de> et <à> (cycles de l'image) ;
#   KRONOS_AHEAD_TRACE les retours arrière de l'avance privée.
# L'image est yabsys.frame_count : le premier champ d'une ligne de KRONOS_SH2_TRACE plus 1 (la ligne
# « 1141 ... » de sched-jeux.sh est l'image 1142).
# usage : frontend/test/sched-ecart.sh <jeu> <image> <mode A> <mode B> [sortie] [de à]
#   ex. : frontend/test/sched-ecart.sh "Quake (USA)" 1236 exact avance ~/.cache/ecart-quake
# Sans <de à>, un premier passage trouve l'instant de l'écart et le second relève les fenêtres et le
# bus autour (300 cycles avant, 100 après). Résultats dans <sortie> (défaut : dossier temporaire).
set -uo pipefail
cd "$(dirname "$0")/../.."
. frontend/test/sched-modes.inc
G="${1:?jeu}"; I="${2:?image}"; A="${3:?mode A}"; B="${4:?mode B}"; O="${5:-}"; D0="${6:-}"; D1="${7:-}"
EA=$(sched_mode_env "$A") || exit 2; EB=$(sched_mode_env "$B") || exit 2
R="${SATURN_DIR:-/run/media/francois/Archives/Saturn}"
[ -z "$O" ] && O="$(mktemp -d -p "${TMPDIR_KRONOS:-$HOME/.cache}")"
mkdir -p "$O/bin"; W="$O/bin"
if [ -n "${KRONOS_BIN:-}" ]; then cp "$KRONOS_BIN/kronos-run" "$KRONOS_BIN/kronos_libretro.so" "$W/"
else cmake --build build >/dev/null && cp build/frontend/kronos-run build/yabause/src/libretro/kronos_libretro.so "$W/"; fi
ulimit -v 6000000
export KRONOS_RTC="${KRONOS_RTC:-915148800}"
V=(kronos-verrou); [ -n "${KRONOS_SANS_VERROU:-}" ] && V=()
run() { # $1 : mode ; le reste : variables
  local m="$1"; shift
  "${V[@]}" env "$@" KRONOS_SCHED_INTERP=1 KRONOS_ITRACE="$O/i.$m.txt" KRONOS_ITRACE_FRAME="$I" KRONOS_BTRACE="$O/b.$m.txt" \
    KRONOS_AHEAD_TRACE="$I" ${D0:+KRONOS_ETRACE=$I:$D0:$D1} "$W/kronos-run" --core "$W/kronos_libretro.so" \
    --bios "$R/Sega Saturn BIOS v1.01 (multinorm).bin" --disc "$R/Sega - Saturn - redump/$G.zip" --frames "$((I + 1))" --tap-start 300 2>&1 \
    | grep -a -E '^\[(exact|avance)' > "$O/e.$m.txt"
}
passe() {
  # shellcheck disable=SC2086
  run "$A" $EA & run "$B" $EB; wait
  for c in 0 1; do for m in "$A" "$B"; do awk -v c=$c '$2==c' "$O/i.$m.txt" > "$O/i$c.$m.txt"; done; done
}
premier() { # premier écart d'un processeur : numéro de ligne, ou rien
  cmp "$O/i$1.$A.txt" "$O/i$1.$B.txt" 2>/dev/null | grep -o 'ligne [0-9]*' | cut -d' ' -f2
}
passe
t=""
for c in 0 1; do
  n=$(premier $c); [ -z "$n" ] && continue
  tc=$(sed -n "$((n > 1 ? n - 1 : 1))p" "$O/i$c.$A.txt" | cut -d' ' -f1)
  if [ -z "$t" ] || [ "$tc" -lt "$t" ]; then t=$tc; fi
done
if [ -z "$t" ]; then echo "Aucun écart d'instruction dans l'image $I (l'écart est ailleurs : RAM, autre image)."; exit 0; fi
if [ -z "$D0" ]; then D0=$((t > 300 ? t - 300 : 0)); D1=$((t + 100)); passe; fi
for c in 0 1; do
  n=$(premier $c); [ -z "$n" ] && { echo "== processeur $c : pas d'écart"; continue; }
  echo "== processeur $c ($([ $c = 0 ] && echo maître || echo esclave)), ligne $n — $A | $B"
  paste -d'|' <(sed -n "$((n > 6 ? n - 6 : 1)),$((n + 3))p" "$O/i$c.$A.txt") <(sed -n "$((n > 6 ? n - 6 : 1)),$((n + 3))p" "$O/i$c.$B.txt")
done
echo "== bus partagé autour de $t (quarts de cycle)"
for m in "$A" "$B"; do echo "-- $m"; awk -v a=$(( (t - 40) * 4 )) -v b=$(( (t + 60) * 4 )) '$3>=a && $3<=b' "$O/b.$m.txt"; done
echo "Fenêtres du mode exact ($D0 à $D1) : $O/e.$A.txt et $O/e.$B.txt"
