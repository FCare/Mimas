#!/bin/bash
# Construit le banc de simulation de la SCU : SH7604 et SCU du cœur MiSTer (Verilator), avec
# l'interprète de scripts (interp.S, interp.c) en ROM.
#   tests/scu/sim/construire.sh <dossier de sortie>
# Le câblage est le modèle partagé de outils/temps-sh7604/scu (banc_scu.sv, ram_scu.sv) :
# MODELE désigne ce dossier (par défaut celui du dépôt, sinon le worktree ordonnanceur).
set -euo pipefail
ici="$(cd "$(dirname "$0")" && pwd)"
depot="$(cd "$ici/../../.." && pwd)"
sortie="$(mkdir -p "$1" && cd "$1" && pwd)"
MISTER="${MISTER:-$HOME/workspace/saturnVulkan-refs/Saturn_MiSTer}"
SH_ELF="${SH_ELF:-$HOME/workspace/kronos-deps/sh-elf/install/bin/sh-elf-}"
MODELE="${MODELE:-$depot/outils/temps-sh7604/scu}"
[ -f "$MODELE/banc_scu.sv" ] || MODELE="$(cd "$depot/.." && pwd)/ordonnanceur/outils/temps-sh7604/scu"
[ -f "$MODELE/banc_scu.sv" ] || { echo "modèle partagé introuvable (banc_scu.sv) : donner MODELE"; exit 2; }
M="$MISTER/rtl/SH"; S="$MISTER/rtl/Saturn/SCU"
rm -rf "$sortie/src" && mkdir -p "$sortie/src" "$sortie/obj"
cp "$M"/core/SH_pkg.sv "$M"/core/SH_regfile.sv "$M"/core/SH_core.sv "$M"/SH7604/SH7604_pkg.sv "$M"/SH7604/CACHE.sv "$M"/SH7604/BSC.sv \
   "$M"/SH7604/DMAC.sv "$M"/SH7604/UBC.sv "$M"/SH7604/INTC.sv "$M"/SH7604/FRT.sv "$M"/SH7604/WDT.sv "$M"/SH7604/SCI.sv \
   "$M"/SH7604/DIVU.sv "$M"/SH7604/MULT.sv "$M"/SH7604/MSBY.sv "$M"/SH7604/SH7604.sv "$sortie/src/"
sed -i -E "s/^(\s*)wire (CH_EN|CH_AVAIL)\[2\] = (.*);/\1wire \2[2]; assign \2 = \3;/" "$sortie/src/DMAC.sv"
cp "$S"/SCU_PKG.sv "$S"/SCU.sv "$sortie/src/"
python3 "$depot/tests/scu-dsp/mister/adapte.py" "$S" "$sortie/src"
cp "$MODELE/banc_scu.sv" "$MODELE/ram_scu.sv" "$MODELE/../modeles.sv" "$ici/banc.cpp" "$sortie/src/"
# Le vecteur d'interruption vient de la SCU pendant le cycle IVECF (Saturn.sv : MSHDI = CDO) ;
# le modèle partagé ne le relayait pas encore au 5 décembre 2026 : on l'ajoute s'il manque.
grep -q "IVECF_N) ? SCU_DO" "$sortie/src/banc_scu.sv" || \
  sed -i 's/wire \[31:0\] DI = (!CS1_N || !CS2_N) ? SCU_DO : MEM_DI;/wire [31:0] DI = (!CS1_N || !CS2_N || !IVECF_N) ? SCU_DO : MEM_DI;/' "$sortie/src/banc_scu.sv"
grep -q "IVECF_N) ? SCU_DO" "$sortie/src/banc_scu.sv" || { echo "banc_scu.sv : vecteur d'interruption non relayé"; exit 2; }
"${SH_ELF}gcc" -m2 -mb -O1 -nostdlib -ffreestanding -c "$ici/interp.S" -o "$sortie/obj/interp_s.o"
"${SH_ELF}gcc" -m2 -mb -O1 -nostdlib -ffreestanding -fno-jump-tables -c "$ici/interp.c" -o "$sortie/obj/interp_c.o"
"${SH_ELF}ld" -T "$ici/lien.ld" "$sortie/obj/interp_s.o" "$sortie/obj/interp_c.o" -o "$sortie/obj/interp.elf"
"${SH_ELF}objcopy" -O binary "$sortie/obj/interp.elf" "$sortie/interp.bin"
"${SH_ELF}gcc" -m2 -mb -nostdlib -c "$ici/amorce.S" -o "$sortie/obj/amorce.o"
"${SH_ELF}ld" -Ttext 0 "$sortie/obj/amorce.o" -o "$sortie/obj/amorce.elf"
"${SH_ELF}objcopy" -O binary "$sortie/obj/amorce.elf" "$sortie/amorce.bin"
docker image inspect kronos-verilator >/dev/null 2>&1 || printf 'FROM debian:trixie-slim\nRUN apt-get update && apt-get install -y --no-install-recommends verilator g++ make && rm -rf /var/lib/apt/lists/*\n' | docker build -q -t kronos-verilator - >/dev/null
docker run --rm -u "$(id -u):$(id -g)" -v "$sortie:/w" -w /w/src kronos-verilator bash -c '
  verilator --cc --exe --build -j 8 -O2 -DSIM --top-module banc_scu -Wno-fatal -Wno-lint -Wno-style -Wno-WIDTH -Wno-CASEINCOMPLETE \
    -Wno-UNOPTFLAT -Wno-MULTIDRIVEN -Wno-TIMESCALEMOD -Wno-PINMISSING -Wno-IMPLICIT -Wno-LATCH -Wno-COMBDLY -Wno-BLKANDNBLK \
    -Wno-ALWCOMBORDER -Wno-SELRANGE -Wno-ENUMVALUE -Wno-CASEX -Wno-INITIALDLY --Mdir ../obj -o banc -CFLAGS -O2 -LDFLAGS "-static-libstdc++ -static-libgcc" \
    SH_pkg.sv SH7604_pkg.sv SH_regfile.sv SH_core.sv CACHE.sv BSC.sv DMAC.sv UBC.sv INTC.sv \
    FRT.sv WDT.sv SCI.sv DIVU.sv MULT.sv MSBY.sv SH7604.sv modeles.sv \
    SCU_PKG.sv DSP_PKG.sv DSP.sv ram_scu.sv SCU.sv banc_scu.sv banc.cpp >../obj/verilator.log 2>&1' || { tail -30 "$sortie/obj/verilator.log"; exit 1; }
cp "$sortie/obj/banc" "$sortie/banc"
echo "construit : $sortie/banc"
