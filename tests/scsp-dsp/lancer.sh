#!/bin/bash
# Construit et lance le banc du DSP du SCSP : Kronos contre Mednafen.
#   tests/scsp-dsp/lancer.sh [--enregistrer] [racine des sources]
# Réussit s'il n'y a aucun écart et si l'empreinte est celle de reference/empreinte.txt.
set -uo pipefail
ici="$(cd "$(dirname "$0")" && pwd)"
depot="$(cd "$ici/../.." && pwd)"
enregistrer=0
if [ "${1:-}" = "--enregistrer" ]; then enregistrer=1; shift; fi
racine="$(cd "${1:-$depot}" && pwd)"
sortie="$depot/banc-scsp-dsp-build/$(basename "$racine")"
"$ici/construire.sh" "$racine" "$sortie" >/dev/null || exit 2
"$sortie/banc" --essais 100000 > "$sortie/rapport.txt"; code=$?
tail -n 7 "$sortie/rapport.txt" | head -n 6
empreinte="$(tail -n 1 "$sortie/rapport.txt")"
if [ $enregistrer -eq 1 ]; then
  mkdir -p "$ici/reference"; echo "$empreinte" > "$ici/reference/empreinte.txt"; echo "Référence enregistrée."
elif [ "$empreinte" = "$(cat "$ici/reference/empreinte.txt" 2>/dev/null)" ]; then
  echo "Empreinte identique à la référence enregistrée."
else
  code=1; echo "EMPREINTE DIFFÉRENTE de la référence enregistrée."
fi
exit $code
