#!/usr/bin/env bash
# Compare la vitesse de plusieurs jeux de binaires sur un jeu, en les alternant.
# usage : frontend/test/vitesse.sh <jeu (nom redump sans .zip)> <images> <passes> <dossier binaires>...
# Chaque dossier contient janus-run et janus_libretro.so (ceux que reference.sh et jeux.sh
# figent dans <sortie>/bin conviennent). Pour chaque passe et chaque dossier : temps
# « SH-2+SCU » de la boucle principale, temps processeur de la boucle, empreinte.
# À lancer machine calme : garder le minimum des passes (sous charge, 10 % d'écart d'une
# passe à l'autre). Le script prend tous les emplacements de campagne (janus-verrou --tout)
# pour qu'aucune ne tourne pendant la mesure (JANUS_SANS_VERROU=1 pour s'en passer).
# Les JANUS_* de l'environnement passent au cœur (JANUS_TIMING vaut 1 par défaut).
set -uo pipefail
G="${1:?jeu}"; F="${2:?images}"; N="${3:?passes}"; shift 3
R="${SATURN_DIR:-/run/media/francois/Archives/Saturn}"
ulimit -v 6000000
export JANUS_RTC="${JANUS_RTC:-915148800}" JANUS_TIMING="${JANUS_TIMING:-1}"
if [ -z "${JANUS_SANS_VERROU:-}" ] && [ -z "${JANUS_VERROU_PRIS:-}" ]; then
  # Relance le script sous janus-verrou --tout (une seule prise pour toute la mesure).
  JANUS_VERROU_PRIS=1 exec janus-verrou --tout "$0" "$G" "$F" "$N" "$@"
fi
for r in $(seq 1 "$N"); do
  for b in "$@"; do
    o=$("$b/janus-run" --core "$b/janus_libretro.so" --bios "$R/Sega Saturn BIOS v1.01 (multinorm).bin" \
          --disc "$R/Sega - Saturn - redump/$G.zip" --frames "$F" --tap-start 300 2>&1)
    sh=$(echo "$o" | grep -a -o "SH-2+SCU [0-9.]* s" | head -1)
    cpu=$(echo "$o" | grep -a -o "[0-9.]* s de processeur")
    e=$(echo "$o" | grep -a -o "empreinte .*")
    echo "$(basename "$b") : $sh ; boucle $cpu ; $e"
  done
done
