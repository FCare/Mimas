#!/usr/bin/env bash
# Compare la vitesse de plusieurs jeux de binaires sur un jeu, en les alternant.
# usage : frontend/test/vitesse.sh <jeu (nom redump sans .zip)> <images> <passes> <dossier binaires>...
# Chaque dossier contient kronos-run et kronos_libretro.so (ceux que reference.sh et jeux.sh
# figent dans <sortie>/bin conviennent). Pour chaque passe et chaque dossier : temps
# « SH-2+SCU » de la boucle principale, temps processeur de la boucle, empreinte.
# À lancer machine calme : garder le minimum des passes (sous charge, 10 % d'écart d'une
# passe à l'autre). Le script prend tous les emplacements de campagne (kronos-verrou --tout)
# pour qu'aucune ne tourne pendant la mesure (KRONOS_SANS_VERROU=1 pour s'en passer).
# Les KRONOS_* de l'environnement passent au cœur (KRONOS_TIMING vaut 1 par défaut).
set -uo pipefail
G="${1:?jeu}"; F="${2:?images}"; N="${3:?passes}"; shift 3
R="${SATURN_DIR:-/run/media/francois/Archives/Saturn}"
ulimit -v 6000000
export KRONOS_RTC="${KRONOS_RTC:-915148800}" KRONOS_TIMING="${KRONOS_TIMING:-1}"
if [ -z "${KRONOS_SANS_VERROU:-}" ] && [ -z "${KRONOS_VERROU_PRIS:-}" ]; then
  # Relance le script sous kronos-verrou --tout (une seule prise pour toute la mesure).
  KRONOS_VERROU_PRIS=1 exec kronos-verrou --tout "$0" "$G" "$F" "$N" "$@"
fi
for r in $(seq 1 "$N"); do
  for b in "$@"; do
    o=$("$b/kronos-run" --core "$b/kronos_libretro.so" --bios "$R/Sega Saturn BIOS v1.01 (multinorm).bin" \
          --disc "$R/Sega - Saturn - redump/$G.zip" --frames "$F" --tap-start 300 2>&1)
    sh=$(echo "$o" | grep -a -o "SH-2+SCU [0-9.]* s" | head -1)
    cpu=$(echo "$o" | grep -a -o "[0-9.]* s de processeur")
    e=$(echo "$o" | grep -a -o "empreinte .*")
    echo "$(basename "$b") : $sh ; boucle $cpu ; $e"
  done
done
