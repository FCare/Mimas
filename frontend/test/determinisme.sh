#!/usr/bin/env bash
# Déterminisme : fait tourner deux fois la référence (huit jeux en même temps, donc sous
# charge) et compare les empreintes. Toute différence est un défaut de l'émulation.
# usage : frontend/test/determinisme.sh <dossier de travail> [images, défaut 3000]
# RENDU=vulkan pour le rendu Vulkan.
set -euo pipefail
cd "$(dirname "$0")/../.."
OUT="${1:?dossier de travail}"
FRAMES="${2:-3000}"
frontend/test/reference.sh "$OUT/a" "$FRAMES" > /dev/null
KRONOS_BIN="$OUT/a/bin" frontend/test/reference.sh "$OUT/b" "$FRAMES" > /dev/null  # mêmes binaires
status=0
while IFS= read -r la && IFS= read -r lb <&3; do
  ea="${la##* }"; eb="${lb##* }"; jeu="${la%% : *}"
  if [ "$ea" = "$eb" ]; then echo "stable    $jeu $ea"; else echo "INSTABLE  $jeu $ea $eb"; status=1; fi
done < "$OUT/a/empreintes.txt" 3< "$OUT/b/empreintes.txt"
exit $status
