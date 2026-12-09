#!/bin/bash
# Reprise d'un passage de jeu sur le banc à deux SH7604 de MiSTer (banc_jeu.sv, banc_jeu.cpp) : la RAM
# et les registres relevés par Kronos (KRONOS_SH2=interp KRONOS_ITRACE=/dev/null KRONOS_DUMP_PC=<pc>
# KRONOS_DUMP_FICHIER=<dump.bin>), programme de reprise produit par prepare_jeu.py.
#
#   outils/temps-sh7604/scu/lancer_jeu.sh <dump.bin> <début zone> <fin zone> <cycles>
#   (journal : écritures dans la zone suivie de la RAM haute et MINIT/SINIT, datés en cycles du bus)
#
# Mêmes prérequis que ../lancer.sh (copie du cœur MiSTer, Docker, compilateur sh-elf).
# Sortie : obj2/m.txt (marques datées) et le tableau de resume_scu.py.
# Le module banc_scu.sv (SH7604 + SCU, bus A, B et C sortis, entrées d'interruption) sert aussi
# de modèle partagé pour l'étude des DMA et des interruptions du SCU.
set -euo pipefail
ici="$(cd "$(dirname "$0")" && pwd)"
MISTER="${MISTER:-$HOME/workspace/saturnVulkan-refs/Saturn_MiSTer}"
SH_ELF="${SH_ELF:-$HOME/workspace/kronos-deps/sh-elf/install/bin/sh-elf-}"
M="$MISTER/rtl/SH"; S="$MISTER/rtl/Saturn/SCU"
cd "$ici"
DUMP="$(realpath "$1")"; Z0="$2"; Z1="$3"; NC="$4"
rm -rf src obj3 && mkdir -p src obj3
cp "$M"/core/SH_pkg.sv "$M"/core/SH_regfile.sv "$M"/core/SH_core.sv "$M"/SH7604/SH7604_pkg.sv "$M"/SH7604/CACHE.sv "$M"/SH7604/BSC.sv \
   "$M"/SH7604/DMAC.sv "$M"/SH7604/UBC.sv "$M"/SH7604/INTC.sv "$M"/SH7604/FRT.sv "$M"/SH7604/WDT.sv "$M"/SH7604/SCI.sv \
   "$M"/SH7604/DIVU.sv "$M"/SH7604/MULT.sv "$M"/SH7604/MSBY.sv "$M"/SH7604/SH7604.sv src/
sed -i -E "s/^(\s*)wire (CH_EN|CH_AVAIL)\[2\] = (.*);/\1wire \2[2]; assign \2 = \3;/" src/DMAC.sv
cp "$S"/SCU_PKG.sv "$S"/SCU.sv src/
# DSP.sv : retouches de forme pour Verilator (voir tests/scu-dsp/mister/adapte.py, branche processeurs-annexes)
python3 - "$S" src <<'PY'
import sys, pathlib
src, dst = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
t = (src / "DSP.sv").read_text()
def remplace(t, a, b):
    if t.count(a) != 1: sys.exit("DSP.sv : texte attendu introuvable : " + a[:60])
    return t.replace(a, b)
t = remplace(t, "wire DATA_TRANS_CS[4] = '{", "wire DATA_TRANS_CS[4];\n\tassign DATA_TRANS_CS = '{")
t = remplace(t, "\t\tbit       DMA_END_PEND;\n", "")
t = remplace(t, "\tbit        LPS_EXE;\n", "\tbit        LPS_EXE;\n\tbit        DMA_END_PEND;\n")
t = remplace(t, "module SCU_DSP (", "module SCU_DSP import SCUDSP_PKG::*; (")
(dst / "DSP.sv").write_text(t)
(dst / "DSP_PKG.sv").write_text((src / "DSP_PKG.sv").read_text())
PY
python3 prepare_jeu.py "$DUMP" obj3/reprise.S
"${SH_ELF}gcc" -m2 -mb -nostdlib -c obj3/reprise.S -o obj3/prog.o
"${SH_ELF}ld" -T ../lien.ld obj3/prog.o -o obj3/prog.elf
"${SH_ELF}objcopy" -O binary obj3/prog.elf obj3/prog.bin
cp "$DUMP" obj3/dump.bin
docker image inspect kronos-verilator >/dev/null 2>&1 || printf 'FROM debian:trixie-slim\nRUN apt-get update && apt-get install -y --no-install-recommends verilator g++ make && rm -rf /var/lib/apt/lists/*\n' | docker build -q -t kronos-verilator - >/dev/null
docker run --rm -u "$(id -u):$(id -g)" -v "$ici/..:/w" -w /w/scu kronos-verilator bash -c "
  verilator --cc --exe --build -j 8 -O2 -DSIM --top-module banc_jeu -Wno-fatal -Wno-lint -Wno-style -Wno-WIDTH -Wno-CASEINCOMPLETE \
    -Wno-UNOPTFLAT -Wno-MULTIDRIVEN -Wno-TIMESCALEMOD -Wno-PINMISSING -Wno-IMPLICIT -Wno-LATCH -Wno-COMBDLY -Wno-BLKANDNBLK \
    -Wno-ALWCOMBORDER -Wno-SELRANGE -Wno-ENUMVALUE -Wno-CASEX -Wno-INITIALDLY --Mdir obj3 -o banc_jeu \
    src/SH_pkg.sv src/SH7604_pkg.sv src/SH_regfile.sv src/SH_core.sv src/CACHE.sv src/BSC.sv src/DMAC.sv src/UBC.sv src/INTC.sv \
    src/FRT.sv src/WDT.sv src/SCI.sv src/DIVU.sv src/MULT.sv src/MSBY.sv src/SH7604.sv ../modeles.sv \
    src/SCU_PKG.sv src/DSP_PKG.sv src/DSP.sv ram_scu.sv src/SCU.sv banc_jeu.sv banc_jeu.cpp >obj3/verilator.log 2>&1 \
  && ./obj3/banc_jeu obj3/prog.bin obj3/dump.bin $Z0 $Z1 $NC" || { tail -30 obj3/verilator.log; exit 1; }
