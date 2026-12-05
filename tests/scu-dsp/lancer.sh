#!/bin/bash
# Construit et lance le banc du DSP de la SCU.
#
#   tests/scu-dsp/lancer.sh [--enregistrer] [--mister] [racine des sources]
#
# 1. Avec --mister : le modèle de référence (dspref.c) contre le DSP du cœur MiSTer simulé par
#    Verilator, sur les mêmes essais, état par état à chaque cycle (une dizaine de minutes,
#    demande Docker et la copie locale du cœur MiSTer). À refaire quand le modèle change.
# 2. Le DSP de Kronos, et celui de Mednafen si sa copie locale est là, contre le modèle :
#    22,9 millions d'essais, huit catégories lancées en parallèle (environ deux minutes).
#
# Réussit si Kronos n'a aucun écart avec le modèle et si l'empreinte de ses résultats est
# celle de reference/empreinte.txt. --enregistrer : enregistre l'empreinte après un
# changement voulu.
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
sortie="$depot/banc-scu-dsp-build/$(basename "$racine")"
echec=0

if [ $mister -eq 1 ]; then
  "$ici/mister/construire.sh" "$sortie/mister" || exit 2
  for c in 0 1 2 3 4 5 6 7; do "$sortie/mister/valide" --cat $c > "$sortie/mister/cat$c.txt" 2>&1 & done
  wait
  echo "Modèle de référence contre le DSP du cœur MiSTer (Verilator) :"
  for c in 0 1 2 3 4 5 6 7; do
    head -n 1 "$sortie/mister/cat$c.txt"
    grep -q "^TOTAL : [0-9]* essais, 0 ecarts" "$sortie/mister/cat$c.txt" || { echec=1; grep ECART "$sortie/mister/cat$c.txt" | head -n 5; }
  done
  [ $echec -eq 0 ] && echo "Le modèle et le DSP de MiSTer passent par les mêmes états à chaque cycle." || echo "LE MODÈLE DIFFÈRE DU DSP DE MISTER."
  echo
fi

"$ici/construire.sh" "$racine" "$sortie" || exit 2
med=""; [ -f "$sortie/mednafen_dsp.o" ] || med="--sans-mednafen"
for c in 0 1 2 3 4 5 6 7; do "$sortie/banc" --cat $c --detail 40 $med > "$sortie/cat$c.txt" 2>&1 & done
wait
{
  sed -n 1,3p "$sortie/cat0.txt"
  for c in 0 1 2 3 4 5 6 7; do sed -n 4p "$sortie/cat$c.txt"; done
  echo
  sed -n 7,8p "$sortie/cat0.txt"
  echo
  for c in 0 1 2 3 4 5 6 7; do sed -n '/^=== Sortes d.ecart de Kronos/,/^$/p' "$sortie/cat$c.txt" | sed -n '2,$p'; done | grep -v '^$' > "$sortie/ecarts-kronos.txt"
  for c in 0 1 2 3 4 5 6 7; do sed -n '/^=== Sortes d.ecart de Mednafen/,/^$/p' "$sortie/cat$c.txt" | sed -n '2,$p'; done | grep -v '^$' > "$sortie/ecarts-mednafen.txt"
  echo "=== Écarts de Kronos avec le modèle (valeurs : modèle/Kronos) ==="
  cat "$sortie/ecarts-kronos.txt"; [ -s "$sortie/ecarts-kronos.txt" ] || echo "aucun"
  echo
  echo "=== Écarts de Mednafen avec le modèle, donc avec MiSTer (valeurs : modèle/Mednafen) ==="
  cat "$sortie/ecarts-mednafen.txt"; [ -s "$sortie/ecarts-mednafen.txt" ] || echo "aucun (ou Mednafen absent)"
} > "$sortie/rapport.txt"
sed -n 1,13p "$sortie/rapport.txt"
echo "Rapport complet : $sortie/rapport.txt"
empreinte="$(for c in 0 1 2 3 4 5 6 7; do tail -n 1 "$sortie/cat$c.txt"; done | sha256sum | cut -c1-16)"
echo "Empreinte des résultats de Kronos : $empreinte"
if [ -s "$sortie/ecarts-kronos.txt" ]; then
  echec=1
  echo "KRONOS A DES ÉCARTS AVEC LE MODÈLE :"
  head -n 12 "$sortie/ecarts-kronos.txt" | cut -c1-220
fi
if [ $enregistrer -eq 1 ]; then
  mkdir -p "$ici/reference"
  echo "$empreinte" > "$ici/reference/empreinte.txt"
  echo "Référence enregistrée dans tests/scu-dsp/reference."
elif [ "$empreinte" = "$(cat "$ici/reference/empreinte.txt" 2>/dev/null)" ]; then
  echo "Empreinte identique à la référence enregistrée : comportement inchangé."
else
  echec=1
  echo "EMPREINTE DIFFÉRENTE de la référence enregistrée : le comportement a changé."
fi
exit $echec
