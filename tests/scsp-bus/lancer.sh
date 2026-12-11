#!/bin/bash
# Banc du bus du son : l'arbitre de la mémoire du SCSP de Kronos (yabause/src/sys/scsp/src/scspbus.c)
# contre SCSP.sv et FX68K du cœur MiSTer simulés ensemble par Verilator (mister/bussim).
#
#   tests/scsp-bus/lancer.sh [racine des sources]
#
# Pour chaque scénario (programme.py : voix qui lisent la mémoire, programme du DSP qui y lit ou
# écrit, DMA dans les deux sens, accès du 68000 aux données et aux registres) avec des accès de
# la SCU injectés au hasard (graine fixe), bussim relève chaque cycle de bus du 68000, chaque
# cycle de la mémoire et chaque accès de la SCU ; rejeu les refait avec l'arbitre de Kronos
# (sans le rafraîchissement du manuel, que MiSTer ne réserve pas) et occupation.py compare la
# place des cycles du générateur et du DSP à celle que Kronos calcule. Rend 0 si tout est
# identique. Une à deux minutes (Docker et copie locale du cœur MiSTer la première fois).
set -uo pipefail
ici="$(cd "$(dirname "$0")" && pwd)"
depot="$(cd "$ici/../.." && pwd)"
racine="$(cd "${1:-$depot}" && pwd)"
sortie="$depot/banc-scsp-bus-build"
mkdir -p "$sortie"
"$ici/mister/construire.sh" "$sortie" >/dev/null || { echo "bussim non construit (Docker ou copie du cœur MiSTer absents)"; exit 2; }
gcc -O2 -Wall -I"$racine/yabause/src/sys/scsp/include" -o "$sortie/rejeu-$(basename "$racine")" \
    "$ici/rejeu.c" "$racine/yabause/src/sys/scsp/src/scspbus.c" || exit 2
SCENARIOS=(0-0-0-mix 0-0-0-reg 0-0-0-ecr 0-0-0-lw s0-0-0-mix s31-0-0-mix s5+12+30-0-0-mix 8-0-0-ecr 16-0-0-mix 32-0-0-mix
           0-mrd4-0-mix 0-mrd64-0-mix 32-0-0-lw 0-mwt16-0-mix 0-pas127-0-lw 0-pas101-0-mix 16-mrd16-0-mix 32-mrd56-0-mix 24-mwt8-0-reg
           0-0-30-mix 0-0-200-mix 0-0-r40-mix 0-0-300-reg 12-mrd8-30-mix 24-mrd32-100-reg 32-mrd48-200-mix 8-mwt4-r60-ecr
           s1+2+3-mrd2-10-reg 28-mrd20-r20-mix)
cd "$sortie"
fait() {   # scénario -> ligne de résultat
  local sc="$1" n
  n=$(echo "$sc" | cksum | cut -d' ' -f1)
  python3 -I "$ici/programme.py" "$sc" "p-$sc.bin" || return 1
  python3 -I -c "
import random, sys
random.seed($n)
h = 15000
with open('scu-$sc.txt', 'w') as f:
    for i in range(300):
        h += random.randint(4, 120); f.write('%d %s %s\n' % (h, random.choice('rw'), random.choice('mmg')))"
  ./bussim "p-$sc.bin" 120000 "t-$sc.txt" "scu-$sc.txt" || return 1
  "./rejeu-$(basename "$racine")" "t-$sc.txt" --detail 3
  local r1=$?
  python3 -I "$ici/occupation.py" "$sc" "t-$sc.txt"
  local r2=$?
  rm -f "p-$sc.bin" "scu-$sc.txt"
  [ $r1 -eq 0 ] && [ $r2 -eq 0 ]
}
export -f fait; export ici racine
printf '%s\n' "${SCENARIOS[@]}" | xargs -P "${TRAVAUX:-8}" -I{} bash -c 'fait {} > "res-{}.txt" 2>&1; echo $? > "code-{}.txt"'
echec=0
for sc in "${SCENARIOS[@]}"; do
  cat "res-$sc.txt"
  [ "$(cat "code-$sc.txt")" = 0 ] || echec=1
  rm -f "res-$sc.txt" "code-$sc.txt"
done
# débits du 68000 (attendus du banc matériel) : MiSTer, et le 68000 et l'arbitre de Kronos seuls
"$depot/tests/m68k/construire_moira.sh" "$racine" "$sortie/moira-$(basename "$racine")" >/dev/null || exit 2
python3 -I "$ici/debit.py" "$sortie/bussim" "$sortie/moira-$(basename "$racine")/debit_kronos" "$racine/tests/materiel/rom/scsp_debit.h" --verifier || echec=1
if [ $echec -eq 0 ]; then echo "Bus du son : tous les scénarios identiques à MiSTer."; else echo "BUS DU SON : ÉCARTS (traces dans $sortie/t-*.txt)"; fi
exit $echec
