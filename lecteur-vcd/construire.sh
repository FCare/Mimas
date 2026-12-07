#!/bin/bash
# Construit la ROM du lecteur Video CD de Kronos et l'en-tête C que le cœur embarque.
#
#   lecteur-vcd/construire.sh [dossier de travail, défaut <dépôt>/lecteur-vcd-build]
#
# Résultats : <travail>/lecteur-vcd.bin (contenu de la ROM à partir de 5000H, sans les octets de Sega)
# et yabause/src/sys/memory/src/lecteur_vcd_rom.h (le même, en tableau C ; suivi dans le dépôt, pour
# que le cœur se construise sans compilateur SH).
# Le bloc de sécurité (5100H-5DFFH) et les codes de zone (5E00H-5E7FH) restent à zéro : Kronos les
# recopie du BIOS de l'utilisateur au moment de servir la ROM (mpeg_carte.c).
# Il faut : le compilateur croisé sh-elf (SH_ELF, voir tests/materiel/LISEZMOI.md) et python3.
set -euo pipefail
ici="$(cd "$(dirname "$0")" && pwd)"
depot="$(cd "$ici/.." && pwd)"
t="${1:-$depot/lecteur-vcd-build}"
SH_ELF="${SH_ELF:-$HOME/workspace/kronos-deps/sh-elf/install/bin/sh-elf-}"
[ -x "${SH_ELF}gcc" ] || { echo "compilateur ${SH_ELF}gcc introuvable"; exit 2; }
mkdir -p "$t"
CFLAGS="-m2 -mb -O2 -ffreestanding -fno-builtin -nostdlib -Wall -Wextra -fno-strict-aliasing -ffunction-sections -fdata-sections"

# lecteur : chargé en 0x06040000
"${SH_ELF}gcc" $CFLAGS -c "$ici/crt0.s" -o "$t/crt0.o"
"${SH_ELF}gcc" $CFLAGS -c "$ici/lecteur.c" -o "$t/lecteur.o"
"${SH_ELF}gcc" $CFLAGS -c "$ici/gui.c" -o "$t/gui.o"
"${SH_ELF}gcc" $CFLAGS -Wl,--gc-sections -T "$ici/lecteur.ld" -o "$t/lecteur.elf" "$t/crt0.o" "$t/lecteur.o" "$t/gui.o" -lgcc
"${SH_ELF}objcopy" -O binary "$t/lecteur.elf" "$t/lecteur.bin"
pages=$(( ($(stat -c %s "$t/lecteur.bin") + 2047) / 2048 ))

# module : pages 2 et 3, en 0x00200000
"${SH_ELF}gcc" $CFLAGS -Os -DPAGES_LECTEUR=$pages -c "$ici/module.c" -o "$t/module.o"
"${SH_ELF}gcc" $CFLAGS -Wl,--gc-sections -T "$ici/module.ld" -o "$t/module.elf" "$t/module.o" -lgcc
"${SH_ELF}objcopy" -O binary -j .text -j .data "$t/module.elf" "$t/module.bin"

python3 "$ici/rom.py" "$t/module.bin" "$t/lecteur.bin" "$t/lecteur-vcd.bin" "$depot/yabause/src/sys/memory/src/lecteur_vcd_rom.h"
