#!/usr/bin/env bash
# Deux modes d'ordonnancement (frontend/test/sched-modes.inc) sur une liste de jeux : état des deux
# SH-2 et de la RAM de travail à chaque image (KRONOS_SH2_TRACE), temps « SH-2+SCU », première image
# qui diffère. Liste par défaut : les huit jeux qui servent à l'étape D (docs/BUS_CYCLE_ETAPE_D.md).
# usage : frontend/test/sched-jeux.sh <mode A> <mode B> [images, défaut 1500] [sortie] [jeu...]
#   ex. : frontend/test/sched-jeux.sh exact avance 1500 ~/.cache/kronos-avance
#         frontend/test/sched-jeux.sh enr avance        (enr : traces de la référence à un cycle
#         enregistrées dans tests/ordonnanceur/references, 1500 images, sans la relancer)
# KRONOS_ENREGISTRE=1 avec le mode A ref : copie les traces de la référence dans tests/ordonnanceur/references.
# Les traces restent dans <sortie> (défaut : dossier temporaire sous ~/.cache). Rend 0 si tout est
# identique. KRONOS_BIN=<dossier> pour des binaires déjà compilés ; chaque exécution prend un
# emplacement de campagne (kronos-verrou) ; les jeux tournent les uns après les autres, les deux modes
# d'un jeu en même temps.
set -uo pipefail
cd "$(dirname "$0")/../.."
. frontend/test/sched-modes.inc
A="${1:?mode A}"; B="${2:?mode B}"; F="${3:-1500}"; O="${4:-}"; shift 4 2>/dev/null || shift $#
REF=tests/ordonnanceur/references
if [ "$A" = enr ]; then EA=""; else EA=$(sched_mode_env "$A") || exit 2; fi; EB=$(sched_mode_env "$B") || exit 2
JEUX=("$@")
[ ${#JEUX[@]} -eq 0 ] && JEUX=("Sega Rally Championship (USA)" "Virtua Fighter 2 (USA)" "Burning Rangers (Europe)" "Astal (USA)"
  "Mass Destruction (USA)" "Doom (Europe)" "Quake (USA)" "Grandia (Japan) (Disc 1) (1M)")
R="${SATURN_DIR:-/run/media/francois/Archives/Saturn}"
[ -z "$O" ] && O="$(mktemp -d -p "${TMPDIR_KRONOS:-$HOME/.cache}")"
mkdir -p "$O"
W="$O/bin"; mkdir -p "$W"
if [ -n "${KRONOS_BIN:-}" ]; then cp "$KRONOS_BIN/kronos-run" "$KRONOS_BIN/kronos_libretro.so" "$W/"
else cmake --build build >/dev/null && cp build/frontend/kronos-run build/yabause/src/libretro/kronos_libretro.so "$W/"; fi
ulimit -v 6000000
export KRONOS_RTC="${KRONOS_RTC:-915148800}" KRONOS_TIMING=1
V=(kronos-verrou); [ -n "${KRONOS_SANS_VERROU:-}" ] && V=()
run() { # $1 : jeu ; $2 : trace ; le reste : variables
  local g="$1" tr="$2"; shift 2
  "${V[@]}" env "$@" KRONOS_SH2_TRACE="$tr" "$W/kronos-run" --core "$W/kronos_libretro.so" \
    --bios "$R/Sega Saturn BIOS v1.01 (multinorm).bin" --disc "$R/Sega - Saturn - redump/$g.zip" --frames "$F" --tap-start 300 2>&1 \
    | grep -a -o "SH-2+SCU [0-9.]* s" | head -1
}
code=0
echo "== $A contre $B, $F images, traces dans $O"
for g in "${JEUX[@]}"; do
  ta="$O/$g.$A.trace"; tb="$O/$g.$B.trace"
  # shellcheck disable=SC2086
  if [ "$A" = enr ]; then cp "$REF/$g.trace" "$ta"; echo "(enregistrée)" > "$O/$g.$A.temps"; run "$g" "$tb" $EB > "$O/$g.$B.temps"
  else run "$g" "$ta" $EA > "$O/$g.$A.temps" & run "$g" "$tb" $EB > "$O/$g.$B.temps"; wait; fi
  if [ "$A" = ref ] && [ -n "${KRONOS_ENREGISTRE:-}" ]; then mkdir -p "$REF"; cp "$ta" "$REF/$g.trace"; fi
  if cmp -s "$ta" "$tb"; then r="identiques"; else r="DIFFÉRENTES dès la ligne $(cmp "$ta" "$tb" | grep -o 'ligne [0-9]*')"; code=1; fi
  echo "$g | $A $(cat "$O/$g.$A.temps") | $B $(cat "$O/$g.$B.temps") | $r"
done
exit $code
