#!/bin/bash
# Campagne de non-régression des jeux par parties rejouées, en un appel (tests/parties/LISEZMOI.md).
#
#   tests/campagne.sh [--accepter] [--sortie <dossier>] [--parallele N] [--sans-compiler] [--sans-cache] [partie...]
#
# Compile (sauf --sans-compiler ou KRONOS_BIN=<dossier de binaires>), fige les binaires dans le dossier
# de sortie, rejoue chaque partie de tests/parties/ sans fenêtre (un kronos-run par prise de
# kronos-verrou, mémoire plafonnée par KRONOS_MEM), compare les empreintes aux attendus versionnés,
# et en cas d'écart cherche la première image qui diverge contre les binaires de référence (planche
# avant/après, extraits WAV). Rapport : <sortie>/rapport.html.
# Sortie par défaut : ~/.cache/kronos-campagne/<date> (pas /tmp : en RAM). Lien ~/.cache/kronos-campagne/dernier.
#
# Résultats gardés : une partie déjà jouée en entier par les mêmes binaires (même empreinte sha256)
# et les mêmes entrées n'est pas rejouée (~/.cache/kronos-campagne/resultats, tests/parties/LISEZMOI.md).
# Sur des sources sans modification, les binaires utilisés sont ceux du dossier canonique de ces
# sources (tests/parties/binaires.py) : un autre worktree au même état réutilise les mêmes résultats.
#
# Code de retour : 0 sans régression ; 1 au moins une partie diverge ; 2 erreur (disque absent,
# kronos-run planté, partie illisible). --accepter rejoue tout en entier et remplace les attendus
# (à faire seulement pour un changement voulu, montré à Francois).
set -uo pipefail
ici="$(cd "$(dirname "$0")" && pwd)"
depot="$(cd "$ici/.." && pwd)"
compiler=1
args=()
for a in "$@"; do
  if [ "$a" = "--sans-compiler" ]; then compiler=0; else args+=("$a"); fi
done
if [ -z "${KRONOS_BIN:-}" ] && [ $compiler = 1 ]; then
  echo "Compilation..."
  cmake --build "$depot/build" > /dev/null || { echo "erreur : la compilation a échoué (cmake --build build)" >&2; exit 2; }
  export KRONOS_COMPILE=1   # build/ est à jour : campagne.py peut prendre les binaires canoniques de ces sources
fi
exec python3 "$ici/parties/campagne.py" "${args[@]}"
