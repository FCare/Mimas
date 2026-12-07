#!/bin/bash
# Construit le disque de test et le fait tourner dans Kronos.
#
#   tests/materiel/lancer.sh [--enregistrer] [--pal] [racine des sources]
#   (--vulkan est accepté et sans effet : le rendu Vulkan est le seul)
#   tests/materiel/lancer.sh --tout [--enregistrer] [racine]   passes NTSC et PAL en parallèle (deux emplacements)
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
  # construit une fois, puis les deux passes en même temps, chacune dans un emplacement commun
  shift
  r="$depot"; [ $# -gt 0 ] && [ -d "${@: -1}" ] && r="$(cd "${@: -1}" && pwd)"
  "$ici/construire.sh" "$depot/banc-materiel-build/$(basename "$r")" || exit 2
  BANC_CONSTRUIT=1 "$0" "$@" > "$depot/banc-materiel-build/sortie-ntsc.txt" 2>&1 & p1=$!
  BANC_CONSTRUIT=1 "$0" --pal "$@" > "$depot/banc-materiel-build/sortie-pal.txt" 2>&1 & p2=$!
  wait $p1; c1=$?; wait $p2; c2=$?
  echo "=== NTSC"; cat "$depot/banc-materiel-build/sortie-ntsc.txt"
  echo "=== PAL"; cat "$depot/banc-materiel-build/sortie-pal.txt"
  [ $c1 -ne 0 ] && exit $c1; exit $c2
fi
enregistrer=0; rendu=vulkan; opt="--vulkan"; pal=""; disque=banc.cue
# CARTOUCHE=<valeur de kronos_addon_cartridge> : autre cartouche (rom/cartouche.c s'adapte à son identifiant)
# par défaut, la cartouche de sauvegarde de 512 Ko (valeur par défaut du cœur libretro)
opt="$opt --option kronos_addon_cartridge=${CARTOUCHE:-512K_backup_ram}"
# MANETTES=<p1>,<p2> (pad, 3d, volant, souris, aucune) (liste jusqu'à 12 ports), MULTITAP=1 (adaptateur 6 joueurs sur le port 1) ou 2 (sur les deux) :
# autres branchements (rom/manettes.c lit ce qui est branché ; tests/materiel/manettes.sh les joue tous)
[ -n "${MANETTES:-}" ] && opt="$opt --manettes $MANETTES"   # ports 0 à 11 dans l'ordre
[ -n "${MULTITAP:-}" ] && opt="$opt --option kronos_multitap_port1=enabled"
[ "${MULTITAP:-}" = 2 ] && opt="$opt --option kronos_multitap_port2=enabled"   # MULTITAP=2 : un adaptateur sur chaque port
while [ "${1:-}" = "--enregistrer" ] || [ "${1:-}" = "--vulkan" ] || [ "${1:-}" = "--pal" ]; do
  [ "$1" = "--enregistrer" ] && enregistrer=1
  [ "$1" = "--pal" ] && { pal="-pal"; disque=banc-pal.cue; }
  shift
done
rendu="$rendu$pal"
racine="$(cd "${1:-$depot}" && pwd)"
sortie="$depot/banc-materiel-build/$(basename "$racine")"
BIOS="${BIOS:-/run/media/francois/Archives/Saturn/Sega Saturn BIOS v1.01 (multinorm).bin}"
[ -n "${BANC_CONSTRUIT:-}" ] || "$ici/construire.sh" "$sortie" || exit 2
# Un emplacement de campagne (outils/kronos-verrou, installé dans ~/.local/bin) pour ce kronos-run.
verrou=(kronos-verrou); { [ -n "${BANC_SANS_VERROU:-}" ] || ! command -v kronos-verrou >/dev/null; } && verrou=()
rm -f "$sortie/$rendu".scene-* "$sortie/$rendu.bin"
oracle=()
if [ -n "${ORACLE:-}" ]; then rm -rf "$sortie/oracle-$rendu"; oracle=(env KRONOS_ORACLE="$sortie/oracle-$rendu"); fi
"${verrou[@]}" "${oracle[@]}" "$racine/build/frontend/kronos-run" --quiet $opt \
  --core "$racine/build/yabause/src/libretro/kronos_libretro.so" --bios "$BIOS" \
  --disc "$sortie/$disque" --frames 60000 --option kronos_usecache=enabled --sauvegardes "$sortie/sauvegardes-$rendu" --banc "$sortie/$rendu" 2>&1 | grep -v "stvbios\|^[0-9]* images"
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
