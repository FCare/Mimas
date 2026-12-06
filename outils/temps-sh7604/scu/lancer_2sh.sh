#!/bin/bash
# Banc à deux SH-2 (banc_2sh.sv) : partage du bus entre maître, esclave et SCU. Dérivé de
# lancer_scu.sh ; mesure les temps d'accès du SH-2 aux zones du SCU (registres, bus A, bus B) sur le SH7604 et
# le SCU du cœur MiSTer, en simulation (Verilator dans l'image Docker kronos-verilator).
#
#   outils/temps-sh7604/scu/lancer_scu.sh
#   PROG=prog_dma.S RESUME=resume_dma.py outils/temps-sh7604/scu/lancer_scu.sh   (durées des DMA du SCU)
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
rm -rf src obj2 && mkdir -p src obj obj2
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
PROG="${PROG:-prog_2sh.S}"; RESUME="${RESUME:-resume_2sh.py}"
"${SH_ELF}gcc" -m2 -mb -nostdlib -c "$PROG" -o obj2/prog.o
"${SH_ELF}ld" -T ../lien.ld obj2/prog.o -o obj2/prog.elf
"${SH_ELF}objcopy" -O binary obj2/prog.elf obj2/prog.bin
docker image inspect kronos-verilator >/dev/null 2>&1 || printf 'FROM debian:trixie-slim\nRUN apt-get update && apt-get install -y --no-install-recommends verilator g++ make && rm -rf /var/lib/apt/lists/*\n' | docker build -q -t kronos-verilator - >/dev/null
docker run --rm -u "$(id -u):$(id -g)" -v "$ici/..:/w" -w /w/scu kronos-verilator bash -c '
  verilator --cc --exe --build -j 8 -O2 -DSIM --top-module banc_2sh -Wno-fatal -Wno-lint -Wno-style -Wno-WIDTH -Wno-CASEINCOMPLETE \
    -Wno-UNOPTFLAT -Wno-MULTIDRIVEN -Wno-TIMESCALEMOD -Wno-PINMISSING -Wno-IMPLICIT -Wno-LATCH -Wno-COMBDLY -Wno-BLKANDNBLK \
    -Wno-ALWCOMBORDER -Wno-SELRANGE -Wno-ENUMVALUE -Wno-CASEX -Wno-INITIALDLY --Mdir obj2 -o banc_2sh \
    src/SH_pkg.sv src/SH7604_pkg.sv src/SH_regfile.sv src/SH_core.sv src/CACHE.sv src/BSC.sv src/DMAC.sv src/UBC.sv src/INTC.sv \
    src/FRT.sv src/WDT.sv src/SCI.sv src/DIVU.sv src/MULT.sv src/MSBY.sv src/SH7604.sv ../modeles.sv \
    src/SCU_PKG.sv src/DSP_PKG.sv src/DSP.sv ram_scu.sv src/SCU.sv banc_2sh.sv banc_2sh.cpp >obj2/verilator.log 2>&1 \
  && ./obj2/banc_2sh obj2/prog.bin > obj2/m.txt' || { tail -30 obj2/verilator.log; exit 1; }
python3 "$RESUME" < obj2/m.txt
