#!/bin/bash
# Construit le disque de test et le fait tourner dans Kronos.
#
#   tests/materiel/lancer.sh [--enregistrer] [--vulkan] [--pal] [racine des sources]
#
# --pal : disque en zone E (console PAL) ; référence reference/resultats-<rendu>-pal.tsv.
#
# Le banc réussit si les résultats sont ceux de la référence enregistrée
# (reference/resultats-<rendu>.tsv) : les écarts connus de Kronos avec la doc y figurent, on
# vérifie que rien n'a bougé. --enregistrer : après une correction voulue.
# Le rapport complet (avec les zones du tampon d'image en écart) est dans
# banc-materiel-build/<copie>/rapport-<rendu>.txt.
# Code de retour : 0 conforme à la référence, 1 différent, 2 construction, 3 le programme n'a pas fini.
set -uo pipefail
ici="$(cd "$(dirname "$0")" && pwd)"
depot="$(cd "$ici/../.." && pwd)"
enregistrer=0; rendu=opengl; opt=""; pal=""; disque=banc.iso
while [ "${1:-}" = "--enregistrer" ] || [ "${1:-}" = "--vulkan" ] || [ "${1:-}" = "--pal" ]; do
  [ "$1" = "--enregistrer" ] && enregistrer=1
  [ "$1" = "--vulkan" ] && { rendu=vulkan; opt="--vulkan"; }
  [ "$1" = "--pal" ] && { pal="-pal"; disque=banc-pal.iso; }
  shift
done
rendu="$rendu$pal"
racine="$(cd "${1:-$depot}" && pwd)"
sortie="$depot/banc-materiel-build/$(basename "$racine")"
BIOS="${BIOS:-/run/media/francois/Archives/Saturn/Sega Saturn BIOS v1.01 (multinorm).bin}"
"$ici/construire.sh" "$sortie" || exit 2
# Un seul kronos-run lourd à la fois sur la machine (verrou commun aux campagnes).
rm -f "$sortie/$rendu".scene-*
flock "$HOME/.cache/kronos-campagne.lock" "$racine/build/frontend/kronos-run" --quiet $opt \
  --core "$racine/build/yabause/src/libretro/kronos_libretro.so" --bios "$BIOS" \
  --disc "$sortie/$disque" --frames 60000 --banc "$sortie/$rendu" 2>&1 | grep -v "stvbios\|^[0-9]* images"
python3 "$ici/outils/rapport.py" "$sortie/$rendu.bin" --releves --scenes "$sortie/$rendu" --modele "$sortie/vdp2ref" --tsv "$sortie/$rendu.tsv" > "$sortie/rapport-$rendu.txt"
code=$?
grep -E "ECART|relevé " "$sortie/rapport-$rendu.txt" | grep -v "^[A-Z0-9 ]* : zone"
tail -n 1 "$sortie/rapport-$rendu.txt"
echo "Rapport complet : $sortie/rapport-$rendu.txt"
[ $code -ne 0 ] && exit 3
ref="$ici/reference/resultats-$rendu.tsv"
if [ $enregistrer -eq 1 ]; then
  cp "$sortie/$rendu.tsv" "$ref"; echo "Référence enregistrée : $ref"
elif cmp -s "$sortie/$rendu.tsv" "$ref"; then
  echo "Résultats identiques à la référence enregistrée."
else
  echo "RÉSULTATS DIFFÉRENTS de la référence (< référence, > obtenu) :"
  diff "$ref" "$sortie/$rendu.tsv" | grep '^[<>]' | head -n 60
  exit 1
fi
