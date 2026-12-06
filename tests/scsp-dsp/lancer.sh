#!/bin/bash
# Construit et lance le banc du DSP du SCSP : Kronos contre le DSP du cœur MiSTer (SCSP.sv
# simulé par Verilator, mister/dspsim), Mednafen en second avis.
#   tests/scsp-dsp/lancer.sh [--enregistrer] [--essais N] [racine des sources]
# Réussit s'il n'y a aucun écart avec MiSTer et si l'empreinte est celle de
# reference/empreinte.txt. Sans Docker ni copie du cœur MiSTer : Kronos contre Mednafen
# seulement (les deux divergent depuis décembre 2026 : MiSTer l'emporte, voir LISEZMOI.md).
set -uo pipefail
ici="$(cd "$(dirname "$0")" && pwd)"
depot="$(cd "$ici/../.." && pwd)"
enregistrer=0; essais=3000
while [ $# -gt 0 ]; do
  case "$1" in
    --enregistrer) enregistrer=1; shift ;;
    --essais) essais="$2"; shift 2 ;;
    *) break ;;
  esac
done
racine="$(cd "${1:-$depot}" && pwd)"
sortie="$depot/banc-scsp-dsp-build/$(basename "$racine")"
"$ici/construire.sh" "$racine" "$sortie" >/dev/null || exit 2
mister=()
if "$ici/mister/construire.sh" "$depot/banc-scsp-dsp-build/mister" >/dev/null; then
  "$sortie/banc" --essais "$essais" --ecrire-cas "$sortie/cas.bin" >/dev/null
  "$depot/banc-scsp-dsp-build/mister/dspsim" "$sortie/cas.bin" "$sortie/mister.bin" || exit 2
  mister=(--mister "$sortie/mister.bin")
else
  echo "MiSTer non simulé (Docker ou copie du cœur absents) : Kronos contre Mednafen seulement."
fi
"$sortie/banc" --essais "$essais" "${mister[@]}" > "$sortie/rapport.txt"; code=$?
grep -A6 "^DSP du SCSP" "$sortie/rapport.txt"
empreinte="$(tail -n 1 "$sortie/rapport.txt")"
if [ ${#mister[@]} -gt 0 ]; then
  # MiSTer fait foi : les écarts avec Mednafen ne font pas échouer le banc
  read -r ecarts <<< "$(grep 'Kronos contre MiSTer' "$sortie/rapport.txt" | sed 's/.*: \([0-9]*\) en ecart.*/\1/')"
  code=0; [ "$ecarts" != "0" ] && code=1
fi
if [ $enregistrer -eq 1 ]; then
  mkdir -p "$ici/reference"; echo "$empreinte" > "$ici/reference/empreinte.txt"; echo "Référence enregistrée."
elif [ "$empreinte" = "$(cat "$ici/reference/empreinte.txt" 2>/dev/null)" ]; then
  echo "Empreinte identique à la référence enregistrée."
else
  code=1; echo "EMPREINTE DIFFÉRENTE de la référence enregistrée."
fi
exit $code
