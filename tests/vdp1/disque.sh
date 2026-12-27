#!/bin/bash
# Construit le disque de mesure du coût du Gouraud pour la vraie console (zone E, PAL) :
#
#   tests/vdp1/disque.sh [dossier de sortie, défaut tests/vdp1/disques]
#
# Produit vdp1-gouraud-pal.bin et .cue (une piste MODE1/2352, à graver ou à copier sur un émulateur de
# lecteur). Programme : rom/gouraud.c, avec le socle du banc matériel. Il faut sh-elf (SH_ELF), xorriso et
# les blocs de démarrage de Sega (BLOBS), comme pour tests/materiel/construire.sh.
set -euo pipefail
ici="$(cd "$(dirname "$0")" && pwd)"
depot="$(cd "$ici/../.." && pwd)"
sortie="${1:-$ici/disques}"
nom=vdp1-gouraud-pal
SH_ELF="${SH_ELF:-$HOME/workspace/mimas-deps/sh-elf/install/bin/sh-elf-}"
BLOBS="${BLOBS:-$HOME/workspace/libyaul/libyaul/ip/blobs}"
[ -x "${SH_ELF}gcc" ] || { echo "compilateur ${SH_ELF}gcc introuvable"; exit 2; }
[ -f "$BLOBS/sys_sec.bin" ] || { echo "blocs de démarrage introuvables dans $BLOBS"; exit 2; }
banc="$depot/tests/materiel"
tmp="$(mktemp -d)"; trap 'rm -rf "$tmp"' EXIT
mkdir -p "$sortie" "$tmp/cd"
CFLAGS="-m2 -mb -O2 -ffreestanding -fno-builtin -nostdlib -Wall -Wextra -Wno-missing-field-initializers -fno-strict-aliasing -ffunction-sections -fdata-sections -I$banc/rom"
"${SH_ELF}gcc" $CFLAGS -Dprincipal=principal_banc -c "$banc/rom/banc.c" -o "$tmp/banc.o"
"${SH_ELF}gcc" $CFLAGS -c "$ici/rom/gouraud.c" -o "$tmp/gouraud.o"
"${SH_ELF}gcc" $CFLAGS -c "$banc/rom/crt0.s" -o "$tmp/crt0.o"
"${SH_ELF}gcc" $CFLAGS -Wl,--gc-sections -T "$banc/rom/lien.ld" -o "$tmp/gouraud.elf" "$tmp/crt0.o" "$tmp/gouraud.o" "$tmp/banc.o" -lgcc
"${SH_ELF}objcopy" -O binary "$tmp/gouraud.elf" "$tmp/cd/0GOURAUD.BIN"
sed -e 's/MIMAS-BM /MIMAS-GO /' -e 's/BANC MATERIEL MIMAS            /MESURE GOURAUD VDP1 MIMAS      /' \
  -e 's/"JTUE      "/"E         "/' -e '/sys_arej.bin\|sys_aret.bin\|sys_areu.bin/d' "$banc/ip/ip.s" > "$tmp/ip.s"
"${SH_ELF}as" --big -I "$BLOBS" "$tmp/ip.s" -o "$tmp/ip.o"
"${SH_ELF}ld" -EB -Ttext 0x06002000 -e 0x06002000 "$tmp/ip.o" -o "$tmp/ip.elf" 2>/dev/null
"${SH_ELF}objcopy" -O binary -j .text "$tmp/ip.elf" "$tmp/IP.BIN"
for f in ABS.TXT BIB.TXT CPY.TXT; do printf 'MESURE GOURAUD VDP1 MIMAS\r\n' > "$tmp/cd/$f"; done
xorriso -as mkisofs -quiet -sysid "SEGA SEGASATURN" -volid "VDP1_GOURAUD" -volset "VDP1_GOURAUD" \
  -publisher "MIMAS" -preparer "MIMAS" -appid "VDP1_GOURAUD" \
  -abstract ABS.TXT -biblio BIB.TXT -copyright CPY.TXT -G "$tmp/IP.BIN" -o "$tmp/$nom.iso" "$tmp/cd"
python3 - "$depot/tests/mpeg" "$tmp/$nom.iso" "$sortie/$nom" <<'PY'
import os, sys
sys.dont_write_bytecode = True
sys.path.insert(0, sys.argv[1])
import ode
d = open(sys.argv[2], "rb").read()
d = d.ljust(max(len(d), 1024 * 2048), b"\0")               # au moins 13 secondes de piste
with open(sys.argv[3] + ".bin", "wb") as f:
    for i in range(len(d) // 2048):
        f.write(ode.secteur_mode1(i, d[i * 2048:(i + 1) * 2048]))
with open(sys.argv[3] + ".cue", "w") as f:
    f.write('FILE "%s.bin" BINARY\n  TRACK 01 MODE1/2352\n    INDEX 01 00:00:00\n' % os.path.basename(sys.argv[3]))
PY
echo "Disque : $sortie/$nom.cue"
