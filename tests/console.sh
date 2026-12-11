#!/bin/bash
# Toute la console en un appel : enchaîne les bancs de test et résume leurs verdicts.
#
#   tests/console.sh [racine des sources]
#
# Bancs, dans l'ordre : jeu d'instructions SH-2 (tests/sh2), SCU (tests/scu), DSP de la SCU
# (tests/scu-dsp), DSP du SCSP (tests/scsp-dsp), 68000 (tests/m68k), bus du son (tests/scsp-bus), puis le banc matériel
# (tests/materiel, passes NTSC et PAL) qui fait tourner le disque de test dans Kronos, les manettes et la
# carte MPEG (tests/mpeg, carte branchée).
# Chaque banc compare à ses propres références ; voir le LISEZMOI.md de chacun. Les journaux
# complets vont dans banc-console-build/<banc>.txt. Code de retour : 0 si tous les bancs passent.
set -uo pipefail
ici="$(cd "$(dirname "$0")" && pwd)"
depot="$(cd "$ici/.." && pwd)"
racine="${1:-$depot}"
journaux="$depot/banc-console-build"
mkdir -p "$journaux"
bancs=("sh2:jeu d'instructions SH-2" "scu:SCU" "scu-dsp:DSP de la SCU" "scsp-dsp:DSP du SCSP" "m68k:68000 (FX68K)" "scsp-bus:bus du son (SCSP.sv et FX68K)" "materiel:banc matériel (VDP1, VDP2, SMPC, CD, SCSP, SH7604, SCU)" "manettes:manettes (tous les branchements)" "mpeg:carte MPEG (Video CD)")
echoues=0
resume=()
for b in "${bancs[@]}"; do
  nom="${b%%:*}"; titre="${b#*:}"
  debut=$(date +%s)
  if [ "$nom" = materiel ]; then
    "$ici/materiel/lancer.sh" --tout "$racine" > "$journaux/$nom.txt" 2>&1; code=$?
  elif [ "$nom" = mpeg ]; then
    "$ici/mpeg/lancer.sh" "$journaux/mpeg-build" > "$journaux/$nom.txt" 2>&1; code=$?
  elif [ "$nom" = manettes ]; then
    "$ici/materiel/manettes.sh" "$racine" > "$journaux/$nom.txt" 2>&1; code=$?
  else
    "$ici/$nom/lancer.sh" "$racine" > "$journaux/$nom.txt" 2>&1; code=$?
  fi
  duree=$(( $(date +%s) - debut ))
  if [ $code -eq 0 ]; then verdict="identique à la référence"; else verdict="DIFFÉRENT (code $code)"; echoues=$((echoues + 1)); fi
  resume+=("$(printf '%-60s %-30s %4d s' "$titre" "$verdict" "$duree")")
  echo "${resume[-1]}"
done
echo
echo "Bancs : ${#bancs[@]}, différents de leur référence : $echoues (journaux : $journaux)"
[ $echoues -eq 0 ]
