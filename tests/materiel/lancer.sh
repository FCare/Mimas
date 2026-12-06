#!/bin/bash
# Construit le disque de test et le fait tourner dans Kronos.
#
#   tests/materiel/lancer.sh [--enregistrer] [--pal] [racine des sources]
#   (--vulkan est accepté et sans effet : le rendu Vulkan est le seul)
#   tests/materiel/lancer.sh --tout [--enregistrer] [racine]   passes NTSC et PAL en parallèle
#
# --pal : disque en zone E (console PAL) ; référence reference/resultats-<rendu>-pal.tsv.
#
# Le banc réussit si les résultats sont ceux de la référence enregistrée
# (reference/resultats-<rendu>.tsv) : les écarts connus de Kronos avec la doc y figurent, on
# vérifie que rien n'a bougé. --enregistrer : après une correction voulue.
# Le rapport complet (avec les zones du tampon d'image en écart) est dans
# banc-materiel-build/<copie>/rapport-<rendu>.txt.
# Code de retour : 0 conforme à la référence, 1 différent, 2 construction, 3 le programme n'a pas fini.
# ORACLE=1 : pendant la passe, chaque image composée est aussi rendue par l'oracle et comparée au
# point près (KRONOS_ORACLE, docs/RENDU_ORACLE.md) ; journal dans <sortie>/oracle-<rendu>/oracle.log.
set -uo pipefail
ici="$(cd "$(dirname "$0")" && pwd)"
depot="$(cd "$ici/../.." && pwd)"
if [ "${1:-}" = "--tout" ]; then
  # construit une fois, puis les deux passes en même temps (hors du verrou commun, accord de Francois)
  shift
  r="$depot"; [ $# -gt 0 ] && [ -d "${@: -1}" ] && r="$(cd "${@: -1}" && pwd)"
  "$ici/construire.sh" "$depot/banc-materiel-build/$(basename "$r")" || exit 2
  BANC_CONSTRUIT=1 BANC_SANS_VERROU=1 "$0" "$@" > "$depot/banc-materiel-build/sortie-ntsc.txt" 2>&1 & p1=$!
  BANC_CONSTRUIT=1 BANC_SANS_VERROU=1 "$0" --pal "$@" > "$depot/banc-materiel-build/sortie-pal.txt" 2>&1 & p2=$!
  wait $p1; c1=$?; wait $p2; c2=$?
  echo "=== NTSC"; cat "$depot/banc-materiel-build/sortie-ntsc.txt"
  echo "=== PAL"; cat "$depot/banc-materiel-build/sortie-pal.txt"
  [ $c1 -ne 0 ] && exit $c1; exit $c2
fi
enregistrer=0; rendu=vulkan; opt="--vulkan"; pal=""; disque=banc.iso
while [ "${1:-}" = "--enregistrer" ] || [ "${1:-}" = "--vulkan" ] || [ "${1:-}" = "--pal" ]; do
  [ "$1" = "--enregistrer" ] && enregistrer=1
  [ "$1" = "--pal" ] && { pal="-pal"; disque=banc-pal.iso; }
  shift
done
rendu="$rendu$pal"
racine="$(cd "${1:-$depot}" && pwd)"
sortie="$depot/banc-materiel-build/$(basename "$racine")"
BIOS="${BIOS:-/run/media/francois/Archives/Saturn/Sega Saturn BIOS v1.01 (multinorm).bin}"
[ -n "${BANC_CONSTRUIT:-}" ] || "$ici/construire.sh" "$sortie" || exit 2
if command -v kronos-verrou >/dev/null; then verrou=(kronos-verrou); else verrou=(flock "$HOME/.cache/kronos-campagne.lock"); fi
[ -n "${BANC_SANS_VERROU:-}" ] && verrou=()
# Un seul kronos-run lourd à la fois sur la machine (verrou commun aux campagnes).
rm -f "$sortie/$rendu".scene-* "$sortie/$rendu.bin"
oracle=()
if [ -n "${ORACLE:-}" ]; then rm -rf "$sortie/oracle-$rendu"; oracle=(env KRONOS_ORACLE="$sortie/oracle-$rendu"); fi
"${verrou[@]}" "${oracle[@]}" "$racine/build/frontend/kronos-run" --quiet $opt \
  --core "$racine/build/yabause/src/libretro/kronos_libretro.so" --bios "$BIOS" \
  --disc "$sortie/$disque" --frames 60000 --option kronos_usecache=enabled --banc "$sortie/$rendu" 2>&1 | grep -v "stvbios\|^[0-9]* images"
# pas de bloc de résultats : kronos-run s'est arrêté net (plantage de l'émulateur)
[ -f "$sortie/$rendu.bin" ] || { echo "kronos-run n'a pas écrit de résultats (arrêt brutal de l'émulateur ?)"; exit 3; }
python3 "$ici/outils/rapport.py" "$sortie/$rendu.bin" --releves --scenes "$sortie/$rendu" --modele "$sortie/vdp2ref" --tsv "$sortie/$rendu.tsv" > "$sortie/rapport-$rendu.txt"
code=$?
grep -E "ECART|relevé " "$sortie/rapport-$rendu.txt" | grep -v "^[A-Z0-9 ]* : zone"
tail -n 1 "$sortie/rapport-$rendu.txt"
echo "Rapport complet : $sortie/rapport-$rendu.txt"
[ -n "${ORACLE:-}" ] && { echo "Oracle : $(tail -n 1 "$sortie/oracle-$rendu/oracle.log" 2>/dev/null)"; echo "Journal de l'oracle : $sortie/oracle-$rendu/oracle.log"; }
[ $code -ne 0 ] && exit 3
ref="$ici/reference/resultats-$rendu.tsv"
if [ $enregistrer -eq 1 ]; then
  python3 "$ici/outils/reference.py" enregistrer "$sortie/$rendu.tsv" "$ref"; echo "Référence enregistrée : $ref"
elif python3 "$ici/outils/reference.py" comparer "$sortie/$rendu.tsv" "$ref" > "$sortie/differences-$rendu.txt"; then
  echo "Résultats identiques à la référence enregistrée."
else
  echo "RÉSULTATS DIFFÉRENTS de la référence (< référence, > obtenu) :"
  head -n 60 "$sortie/differences-$rendu.txt"
  exit 1
fi
