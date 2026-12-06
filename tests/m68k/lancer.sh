#!/bin/bash
# Construit et lance le banc du 68000.
#
#   tests/m68k/lancer.sh [--enregistrer] [--mister] [racine des sources]
#
# La référence est le 68000 du cœur MiSTer (FX68K) simulé par Verilator : ses résultats sur
# le million de tests de la suite SingleStepTests/680x0, plus les essais ajoutés
# (essais_perso.py), sont calculés une fois dans banc-m68k-build/fx (deux à trois minutes,
# Docker et copie locale du cœur MiSTer) et refaits avec --mister. Sans eux et sans Docker,
# le banc se rabat sur l'état d'arrivée donné par la suite, qui a des erreurs connues.
#
# Puis Musashi, tel que Kronos le compile, et le 68000 de Mednafen s'il est là, passent les
# mêmes tests (une seconde).
#
# Réussit si Musashi n'a aucun écart (résultat ou durée), erreurs d'adresse comprises, si les
# scénarios d'interruption et de STOP donnent les mêmes dates que FX68K (irq_banc) et si
# l'empreinte de ses résultats est celle de reference/empreinte.txt.
set -uo pipefail
ici="$(cd "$(dirname "$0")" && pwd)"
depot="$(cd "$ici/../.." && pwd)"
enregistrer=0; mister=0
while [ $# -gt 0 ]; do
  case "$1" in
    --enregistrer) enregistrer=1; shift ;;
    --mister) mister=1; shift ;;
    *) break ;;
  esac
done
racine="$(cd "${1:-$depot}" && pwd)"
base="$depot/banc-m68k-build"
sortie="$base/$(basename "$racine")"
"$ici/construire.sh" "$racine" "$sortie" || exit 2
python3 -I "$ici/essais_perso.py" "$base/sst2" || exit 2

fx=()
if [ $mister -eq 1 ] || [ ! -f "$base/fx/res/DIV0.fx" ]; then
  if "$ici/mister/construire.sh" "$base/fx"; then
    mkdir -p "$base/fx/res"
    ( cd "$base/fx" && ls ../sst2 | sed 's/\.bin$//' | xargs -P 12 -I{} sh -c './valide ../sst2 res --fichier "{}" --detail 3 > "res/{}.txt" 2>&1' )
    cat "$base"/fx/res/*.txt | grep -v '^instruction\|^TOTAL\|^  ' | awk '{c+=$3; d+=$4; e+=$5; n+=$6; t+=$2} END {printf "FX68K (MiSTer) simulé sur %d tests ; par rapport à l\x27état d\x27arrivée de la suite : %d identiques, %d de durée différente, %d différents (erreurs d\x27adresse surtout).\n", t, c, d, e}'
  else
    echo "FX68K non simulé (Docker ou copie du cœur MiSTer absents) : référence = la suite."
  fi
fi
[ -f "$base/fx/res/DIV0.fx" ] && fx=(--fx "$base/fx/res")
# Interruptions et STOP : scénarios joués sur FX68K (mister/irq.cpp), une fois, refaits avec --mister.
if [ $mister -eq 1 ] || [ ! -s "$base/fx/irq.txt" ]; then
  if "$ici/mister/construire_irq.sh" "$base/fx" >/dev/null; then
    ( cd "$base/fx" && ./irq > irq.txt )
  else
    echo "FX68K non simulé pour les interruptions (Docker ou copie du cœur MiSTer absents)."
  fi
fi

"$sortie/banc" "$base/sst2" "${fx[@]}" --detail 300 --durees --resume "$sortie/ecarts.tsv" > "$sortie/rapport.txt"
grep -B3 '^instruction' "$sortie/rapport.txt" | head -n 6
grep '^TOTAL' "$sortie/rapport.txt"
echo "Rapport complet : $sortie/rapport.txt"
empreinte="$(tail -n 1 "$sortie/rapport.txt")"
echec=0
read -r _ _ _ _ duree ecart _ <<< "$(grep '^TOTAL' "$sortie/rapport.txt")"
grep '^ERREURS' "$sortie/rapport.txt"
read -r _ _ _ _ _ _ ae_duree _ _ _ ae_ecart _ <<< "$(grep '^ERREURS' "$sortie/rapport.txt")"
if [ "$duree" != "0" ] || [ "$ecart" != "0" ] || [ "${ae_duree:-0}" != "0" ] || [ "${ae_ecart:-0}" != "0" ]; then
  echec=1
  echo "MUSASHI A DES ÉCARTS :"
  sed -n '/^=== Sortes/,/^$/p' "$sortie/rapport.txt" | head -n 14 | cut -c1-220
fi
if [ -s "$base/fx/irq.txt" ]; then
  "$sortie/irq_banc" "$base/fx/irq.txt" --detail 5 || echec=1
fi
if [ $enregistrer -eq 1 ]; then
  mkdir -p "$ici/reference"
  echo "$empreinte" > "$ici/reference/empreinte.txt"
  echo "Référence enregistrée dans tests/m68k/reference."
elif [ "$empreinte" = "$(cat "$ici/reference/empreinte.txt" 2>/dev/null)" ]; then
  echo "Empreinte identique à la référence enregistrée : comportement inchangé."
else
  echec=1
  echo "EMPREINTE DIFFÉRENTE de la référence enregistrée : le comportement a changé."
fi
exit $echec
