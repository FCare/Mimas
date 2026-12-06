#!/usr/bin/env bash
# Sauvegardes d'état : déterminisme du chargement et aller-retour (docs/SAVESTATE.md).
#
# Pour chaque jeu et chaque cœur SH-2 (recompilateur, interpréteur) :
#   A. le jeu tourne N + K images ; l'état est sauvé après l'image N ; une ligne par image
#      de N + 1 à N + K donne l'empreinte de l'état (par section), de l'image et du son ;
#   B. un autre processus charge la sauvegarde, la réécrit aussitôt, puis joue K images
#      avec les mêmes empreintes.
# Réussi si les K lignes de B sont celles de A (la suite après chargement est bit à bit
# celle de l'exécution qui a continué) et si le fichier réécrit est identique au premier.
#
# usage : frontend/test/savestate.sh <dossier de travail> [N, défaut 900] [K, défaut 300] [jeu...]
#   jeu : nom d'archive redump sans .zip ; par défaut trois jeux de la campagne.
#   Pour le BIOS : N = 200 (l'animation de démarrage), sur n'importe quel disque.
#   COEURS="dynarec interp" (défaut), KRONOS_BIN=<dossier> pour des binaires déjà compilés,
#   PARALLELE=<n> essais en même temps (défaut 2).
set -uo pipefail
cd "$(dirname "$0")/../.."
OUT="${1:?dossier de travail}"
N="${2:-900}"
K="${3:-300}"
shift $(( $# > 3 ? 3 : $# ))
R="${SATURN_DIR:-/run/media/francois/Archives/Saturn}"
BIOS="$R/Sega Saturn BIOS v1.01 (multinorm).bin"
export KRONOS_RTC="${KRONOS_RTC:-915148800}"
GAMES=("$@")
[ ${#GAMES[@]} -eq 0 ] && GAMES=("Virtua Fighter 2 (USA)" "Guardian Heroes (USA)" "Daytona USA (USA)")
COEURS="${COEURS:-dynarec interp}"
# Essais en même temps (1,3 Go de mémoire chacun ; la machine est partagée avec d'autres fils)
PARALLELE="${PARALLELE:-2}"
mkdir -p "$OUT/bin"
ulimit -v 8000000
if [ -n "${KRONOS_BIN:-}" ]; then
  cp "$KRONOS_BIN/kronos-run" "$KRONOS_BIN/kronos_libretro.so" "$OUT/bin/"
else
  cmake --build build --target kronos_libretro kronos-run >/dev/null || exit 2
  cp build/frontend/kronos-run build/yabause/src/libretro/kronos_libretro.so "$OUT/bin/"
fi
CORE="$OUT/bin/kronos_libretro.so"
RUN="$OUT/bin/kronos-run"

# Emplacements communs aux campagnes (kronos-verrou, ou à défaut ~/.cache/kronos-campagne.lock) :
# pris pour chaque essai et relâchés aussitôt, pour laisser passer les autres fils entre deux essais.
if command -v kronos-verrou >/dev/null; then VERROU=(kronos-verrou); else VERROU=(flock "$HOME/.cache/kronos-campagne.lock"); fi
[ -n "${KRONOS_SANS_VERROU:-}" ] && VERROU=()
mkdir -p "$HOME/.cache"

un_essai() {  # $1 jeu, $2 cœur, $3 préfixe
  local g="$1" c="$2" p="$3"
  KRONOS_SH2="$c" "${VERROU[@]}" "$RUN" --quiet --core "$CORE" --bios "$BIOS" --disc "$R/Sega - Saturn - redump/$g.zip" \
    --frames $((N + K)) --tap-start 300 --state-save "$p.kss" --state-save-at "$N" \
    --state-trace "$p.a.trace" --state-trace-from $((N + 1)) > "$p.a.log" 2>&1
  KRONOS_SH2="$c" "${VERROU[@]}" "$RUN" --quiet --core "$CORE" --bios "$BIOS" --disc "$R/Sega - Saturn - redump/$g.zip" \
    --state-load "$p.kss" --frame-base "$N" --frames "$K" --tap-start 300 --state-resave "$p.resave.kss" \
    --state-trace "$p.b.trace" > "$p.b.log" 2>&1
}

i=0
for g in "${GAMES[@]}"; do
  for c in $COEURS; do
    i=$((i + 1))
    echo "$g|$c" > "$OUT/e$i.nom"
    while [ "$(jobs -rp | wc -l)" -ge "$PARALLELE" ]; do wait -n; done
    un_essai "$g" "$c" "$OUT/e$i" &
  done
done
wait

status=0
for n in $(seq 1 $i); do
  IFS='|' read -r g c < "$OUT/e$n.nom"
  p="$OUT/e$n"
  if [ ! -s "$p.kss" ] || [ ! -s "$p.b.trace" ]; then
    echo "ÉCHEC      $g [$c] : pas de sauvegarde ou pas de trace (voir $p.a.log, $p.b.log)"; status=1; continue
  fi
  taille=$(stat -c %s "$p.kss")
  if cmp -s "$p.kss" "$p.resave.kss"; then ar="aller-retour identique"; else ar="ALLER-RETOUR DIFFÉRENT"; status=1; fi
  # première image qui diffère, et les champs en cause
  ecart=$(awk 'NR==FNR { a[$1] = $0; next }
               { if (!($1 in a)) next; if (a[$1] != $0) { n = split(a[$1], x, " "); split($0, y, " "); s = "";
                   for (k = 2; k <= n; k++) if (x[k] != y[k]) { split(x[k], t, "="); s = s " " t[1] }
                   print $1 ":" s; exit } }' "$p.a.trace" "$p.b.trace")
  lignes=$(wc -l < "$p.b.trace")
  if [ -z "$ecart" ] && [ "$lignes" -eq "$K" ]; then
    echo "identique  $g [$c] : $K images après chargement ; $ar ; $taille octets"
  else
    echo "DIVERGE    $g [$c] : image ${ecart:-?} ($lignes lignes) ; $ar ; $taille octets"; status=1
  fi
done
exit $status
