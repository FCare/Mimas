#!/bin/bash
# Mesure les temps d'accès mémoire du SH7604 du cœur Saturn de MiSTer, en simulation.
#
#   outils/temps-sh7604/lancer.sh
#
# Il faut : une copie du cœur MiSTer (variable MISTER, par défaut
# ~/workspace/saturnVulkan-refs/Saturn_MiSTer ; ses sources ne sont pas dans ce dépôt),
# Docker (Verilator vient d'une image Debian construite au premier lancement), et le
# compilateur croisé sh-elf du banc matériel (variable SH_ELF).
# Sortie : obj/m0.txt, m1.txt, m2.txt (marques datées), et le tableau de resume.py : sans
# puis avec le rafraîchissement de la SDRAM tel que le BIOS le règle sur le maître, puis en plus
# l'attente externe que DCC.sv impose aux accès en zone CS0.
# Autre programme : PROG=prog_durees.S RESUME=resume_durees.py outils/temps-sh7604/lancer.sh
# (durées du multiplieur et du diviseur ; une seule passe, sans rafraîchissement).
set -euo pipefail
ici="$(cd "$(dirname "$0")" && pwd)"
MISTER="${MISTER:-$HOME/workspace/saturnVulkan-refs/Saturn_MiSTer}"
SH_ELF="${SH_ELF:-$HOME/workspace/kronos-deps/sh-elf/install/bin/sh-elf-}"
M="$MISTER/rtl/SH"
cd "$ici"
rm -rf src obj && mkdir -p src obj
cp "$M"/core/SH_pkg.sv "$M"/core/SH_regfile.sv "$M"/core/SH_core.sv "$M"/SH7604/SH7604_pkg.sv "$M"/SH7604/CACHE.sv "$M"/SH7604/BSC.sv \
   "$M"/SH7604/DMAC.sv "$M"/SH7604/UBC.sv "$M"/SH7604/INTC.sv "$M"/SH7604/FRT.sv "$M"/SH7604/WDT.sv "$M"/SH7604/SCI.sv \
   "$M"/SH7604/DIVU.sv "$M"/SH7604/MULT.sv "$M"/SH7604/MSBY.sv "$M"/SH7604/SH7604.sv src/
# Verilator refuse un fil en tableau initialisé à sa déclaration : on sépare l'affectation.
sed -i -E "s/^(\s*)wire (CH_EN|CH_AVAIL)\[2\] = (.*);/\1wire \2[2]; assign \2 = \3;/" src/DMAC.sv
# Multiplieur (MULT.sv) : toute écriture dans le multiplieur y remet MM_DONE à 1, y compris celle du
# premier opérande d'une multiplication (premier MA) ; la seconde multiplication qui suit de près ne
# voit donc plus la première en cours et ne l'attend pas. Le manuel de programmation (7.4, figures
# 7.29, 7.39, 7.66 : « the MA is extended until the mm ends ») et Mednafen (MM_until) l'attendent :
# règle des sources, le manuel l'emporte. La ligne est retirée (LDS et CLRMAC passent déjà par
# l'attente de CBUS_BUSY, MM_DONE est alors à 1). MULT_MISTER=1 garde le cœur tel quel.
if [ -z "${MULT_MISTER:-}" ]; then
  sed -i -E "/if \(\(MAC_SEL != 2'b00\) && MAC_WE/{n;/^\s*MM_DONE <= 1;\s*$/d}" src/MULT.sv
  [ "$(grep -c "MM_DONE <= 1" src/MULT.sv)" = 2 ] || { echo "MULT.sv : correctif non appliqué (cœur changé ?)"; exit 2; }
fi
PROG="${PROG:-prog.S}"; RESUME="${RESUME:-resume.py}"
for r in 0 1; do
  "${SH_ELF}gcc" -m2 -mb -nostdlib -Wa,--defsym,RAFR=$r -c "$PROG" -o obj/prog$r.o
  "${SH_ELF}ld" -T lien.ld obj/prog$r.o -o obj/prog$r.elf
  "${SH_ELF}objcopy" -O binary obj/prog$r.elf obj/prog$r.bin
done
docker image inspect kronos-verilator >/dev/null 2>&1 || printf 'FROM debian:trixie-slim\nRUN apt-get update && apt-get install -y --no-install-recommends verilator g++ make && rm -rf /var/lib/apt/lists/*\n' | docker build -q -t kronos-verilator - >/dev/null
docker run --rm -u "$(id -u):$(id -g)" -v "$ici:/w" -w /w kronos-verilator bash -c '
  verilator --cc --exe --build -j 8 -O2 --top-module banc -Wno-fatal -Wno-WIDTH -Wno-CASEINCOMPLETE -Wno-UNOPTFLAT -Wno-MULTIDRIVEN \
    -Wno-TIMESCALEMOD -Wno-PINMISSING -Wno-IMPLICIT -Wno-LATCH -Wno-COMBDLY -Wno-BLKANDNBLK -Wno-ALWCOMBORDER -Wno-SELRANGE \
    -Wno-ENUMVALUE -Wno-CASEX -Wno-INITIALDLY --Mdir obj -o banc \
    src/SH_pkg.sv src/SH7604_pkg.sv src/SH_regfile.sv src/SH_core.sv src/CACHE.sv src/BSC.sv src/DMAC.sv src/UBC.sv src/INTC.sv \
    src/FRT.sv src/WDT.sv src/SCI.sv src/DIVU.sv src/MULT.sv src/MSBY.sv src/SH7604.sv modeles.sv banc.sv banc.cpp >obj/verilator.log 2>&1 \
  && ./obj/banc obj/prog0.bin > obj/m0.txt && { [ "'"$PROG"'" != prog.S ] || { ./obj/banc obj/prog1.bin > obj/m1.txt && DCC=1 ./obj/banc obj/prog1.bin > obj/m2.txt; }; }'
[ "$PROG" = prog.S ] || { python3 "$RESUME" < obj/m0.txt; exit 0; }
echo "== sans rafraîchissement de la SDRAM"; python3 resume.py < obj/m0.txt
echo "== avec rafraîchissement (réglages du BIOS pour le maître)"; python3 resume.py < obj/m1.txt
echo "== avec rafraîchissement et l'attente externe de DCC.sv sur CS0 (BIOS, RAM basse)"; python3 resume.py < obj/m2.txt
