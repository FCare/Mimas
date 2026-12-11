#!/bin/bash
# Banc du 68000 de Kronos (Moira, m68kbus) contre FX68K, le 68000 du cœur MiSTer simulé.
#
#   tests/m68k/lancer.sh [--enregistrer] [--mister] [racine des sources]
#
# Références (calculées une fois dans banc-m68k-build/fx, refaites avec --mister ; Docker et copie
# locale du cœur MiSTer, quatre à huit minutes) : FX68K simulé sur le million de tests de la suite
# SingleStepTests/680x0 plus les essais ajoutés (essais_perso.py), état d'arrivée, durée et chaque
# cycle de bus (res), la même chose avec DTACK retardé au hasard (res-att, FX_ATTENTE=3), et les
# scénarios d'interruption et de STOP (irq.txt).
#
# Réussit si le cœur rend exactement tout cela (bus_banc, avec et sans attente ; irq_moira) et si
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
M68K_TESTS="${M68K_TESTS:-$HOME/workspace/saturnVulkan-refs/m68k-tests}"
python3 -I "$ici/convertir.py" "$M68K_TESTS" "$base/sst2" >/dev/null || exit 2
python3 -I "$ici/essais_perso.py" "$base/sst2" >/dev/null || exit 2
"$ici/construire.sh" "$racine" "$sortie" >/dev/null || exit 2

if [ $mister -eq 1 ] || [ ! -f "$base/fx/res/DIV0.bus" ] || [ ! -f "$base/fx/res-att/DIV0.bus" ] || [ ! -s "$base/fx/irq.txt" ]; then
  "$ici/mister/construire.sh" "$base/fx" >/dev/null || { echo "FX68K non simulé (Docker ou copie du cœur MiSTer absents)"; exit 2; }
  "$ici/mister/construire_irq.sh" "$base/fx" >/dev/null || exit 2
  rm -rf "$base/fx/res" "$base/fx/res-att"; mkdir -p "$base/fx/res" "$base/fx/res-att"
  ( cd "$base/fx" && ls ../sst2 | sed 's/\.bin$//' | xargs -d '\n' -P "${TRAVAUX:-8}" -I{} sh -c './valide ../sst2 res --fichier "{}" --detail 3 > "res/{}.txt" 2>&1' )
  ( cd "$base/fx" && ls ../sst2 | sed 's/\.bin$//' | FX_ATTENTE=3 xargs -d '\n' -P "${TRAVAUX:-8}" -I{} sh -c './valide ../sst2 res-att --fichier "{}" --detail 0 > "res-att/{}.txt" 2>&1' )
  ( cd "$base/fx" && ./irq > irq.txt )
fi

echec=0
"$sortie/bus_banc" "$base/sst2" "$base/fx/res" --detail 20 > "$sortie/rapport.txt"
"$sortie/bus_banc" "$base/sst2" "$base/fx/res-att" --attente 3 --detail 20 > "$sortie/rapport-attente.txt"
for r in rapport rapport-attente; do
  read -r _ n ok etat duree bus ae <<< "$(grep '^TOTAL' "$sortie/$r.txt")"
  echo "$r : $n tests, $ok identiques à FX68K (état $etat, durée $duree, bus $bus différents ; dont $ae erreurs d'adresse)"
  [ "$n" = "$ok" ] || echec=1
done
"$sortie/irq_moira" "$base/fx/irq.txt" --detail 5 || echec=1
empreinte="$(tail -n 1 "$sortie/rapport.txt") $(tail -n 1 "$sortie/rapport-attente.txt")"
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
[ $echec -eq 0 ] && echo "68000 : identique à FX68K." || echo "68000 : ÉCARTS (rapports dans $sortie)"
exit $echec
