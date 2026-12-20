#!/usr/bin/env bash
# Compare la vitesse de plusieurs jeux de binaires sur un jeu, en les alternant.
# usage : frontend/test/vitesse.sh <jeu (nom redump sans .zip)> <images> <passes> <dossier binaires>...
# Chaque dossier contient mimas-run et mimas_libretro.so (ceux que reference.sh et jeux.sh
# figent dans <sortie>/bin conviennent). Pour chaque passe et chaque dossier : temps
# « SH-2+SCU » de la boucle principale, temps processeur de la boucle, empreinte.
# À lancer machine calme : garder le minimum des passes (sous charge, 10 % d'écart d'une
# passe à l'autre). Le script prend tous les emplacements de campagne (mimas-verrou --tout)
# pour qu'aucune ne tourne pendant la mesure (MIMAS_SANS_VERROU=1 pour s'en passer).
# Les MIMAS_* de l'environnement passent au cœur (MIMAS_TIMING vaut 1 par défaut).
set -uo pipefail
G="${1:?jeu}"; F="${2:?images}"; N="${3:?passes}"; shift 3
R="${SATURN_DIR:-/run/media/francois/Archives/Saturn}"
ulimit -v 6000000
export MIMAS_RTC="${MIMAS_RTC:-915148800}" MIMAS_TIMING="${MIMAS_TIMING:-1}"
if [ -z "${MIMAS_SANS_VERROU:-}" ] && [ -z "${MIMAS_VERROU_PRIS:-}" ]; then
  # Relance le script sous mimas-verrou --tout (une seule prise pour toute la mesure).
  MIMAS_VERROU_PRIS=1 exec mimas-verrou --tout "$0" "$G" "$F" "$N" "$@"
fi
for r in $(seq 1 "$N"); do
  for b in "$@"; do
    o=$("$b/mimas-run" --core "$b/mimas_libretro.so" --bios "$R/Sega Saturn BIOS v1.01 (multinorm).bin" \
          --disc "$R/Sega - Saturn - redump/$G.zip" --frames "$F" --tap-start 300 2>&1)
    sh=$(echo "$o" | grep -a -o "SH-2+SCU [0-9.]* s" | head -1)
    cpu=$(echo "$o" | grep -a -o "[0-9.]* s de processeur")
    e=$(echo "$o" | grep -a -o "empreinte .*")
    echo "$(basename "$b") : $sh ; boucle $cpu ; $e"
  done
done
