#!/bin/bash
# Construit le disque de test du banc matériel : <sortie>/banc.iso
#
#   tests/materiel/construire.sh [dossier de sortie]
#
# Il faut : un compilateur croisé sh-elf (variable SH_ELF, préfixe des outils ; voir
# LISEZMOI.md pour le construire), xorriso, et les blocs de démarrage de Sega (code de
# sécurité, codes de zone) que le BIOS exige dans la zone système. Ces blocs ne sont pas
# dans le dépôt : ils sont pris dans une copie locale de libyaul (variable BLOBS).
set -euo pipefail
ici="$(cd "$(dirname "$0")" && pwd)"
depot="$(cd "$ici/../.." && pwd)"
sortie="${1:-$depot/banc-materiel-build}"
SH_ELF="${SH_ELF:-$HOME/workspace/kronos-deps/sh-elf/install/bin/sh-elf-}"
BLOBS="${BLOBS:-$HOME/workspace/libyaul/libyaul/ip/blobs}"
[ -x "${SH_ELF}gcc" ] || { echo "compilateur ${SH_ELF}gcc introuvable (voir LISEZMOI.md)"; exit 2; }
[ -f "$BLOBS/sys_sec.bin" ] || { echo "blocs de démarrage introuvables dans $BLOBS"; exit 2; }
mkdir -p "$sortie/cd"

# Attendus du SMPC : scripts de rom/smpc_scripts.h joués sur le SMPC du cœur MiSTer simulé (Docker) ;
# sans lui, la section SMPC est sautée
"$ici/modele/smpc_mister/construire.sh" "$sortie" >/dev/null || { echo "attention : simulation du SMPC non construite (Docker, copie du cœur MiSTer)"; echo "#define SMPC_SANS_ATTENDU" > "$sortie/smpc_attendus.h"; }
CFLAGS="-m2 -mb -O2 -ffreestanding -fno-builtin -nostdlib -Wall -Wextra -Wno-missing-field-initializers -fno-strict-aliasing -I$sortie"
[ -n "${BANC_TRANCHES:-}" ] && CFLAGS="$CFLAGS -DBM_TRANCHES=$BANC_TRANCHES"   # passe partielle (voir rom/banc.c)
objets=()
for s in "$ici"/rom/*.c; do
  o="$sortie/$(basename "$s" .c).o"
  "${SH_ELF}gcc" $CFLAGS -c "$s" -o "$o"
  objets+=("$o")
done
"${SH_ELF}gcc" $CFLAGS -c "$ici/rom/crt0.s" -o "$sortie/crt0.o"
"${SH_ELF}gcc" $CFLAGS -T "$ici/rom/lien.ld" -o "$sortie/banc.elf" "$sortie/crt0.o" "${objets[@]}" -lgcc
"${SH_ELF}objcopy" -O binary "$sortie/banc.elf" "$sortie/cd/0BANC.BIN"

"${SH_ELF}as" --big -I "$BLOBS" "$ici/ip/ip.s" -o "$sortie/ip.o"
"${SH_ELF}ld" -EB -Ttext 0x06002000 -e 0x06002000 "$sortie/ip.o" -o "$sortie/ip.elf" 2>/dev/null
"${SH_ELF}objcopy" -O binary -j .text "$sortie/ip.elf" "$sortie/IP.BIN"

# Modèle de référence du VDP2, pour l'hôte
gcc -O2 -Wall -Wextra -o "$sortie/vdp2ref" "$ici/modele/vdp2ref.c"
# Modèle du tracé du VDP1 : le VDP1 du cœur MiSTer simulé par Verilator (Docker) ; sans lui, les
# scènes « V1 ... » sont rapportées sans attendu
"$ici/modele/vdp1_mister/construire.sh" "$sortie" || echo "attention : modèle du VDP1 non construit (Docker, copie du cœur MiSTer)"
"$ici/modele/vdp2_mister/construire.sh" "$sortie" || echo "attention : simulation du VDP2 non construite (Docker, copie du cœur MiSTer)"

# Fichiers exigés par le format de disque Saturn (ST-040-R4)
for f in ABS.TXT BIB.TXT CPY.TXT; do printf 'BANC MATERIEL KRONOS\r\n' > "$sortie/cd/$f"; done
xorriso -as mkisofs -quiet -sysid "SEGA SEGASATURN" -volid "BANC_MATERIEL" -volset "BANC_MATERIEL" \
  -publisher "KRONOS" -preparer "KRONOS" -appid "BANC_MATERIEL" \
  -abstract ABS.TXT -biblio BIB.TXT -copyright CPY.TXT \
  -G "$sortie/IP.BIN" -o "$sortie/banc.iso" "$sortie/cd"
# 4096 secteurs exactement : fin de disque connue du programme (rom/cd.c)
[ "$(stat -c %s "$sortie/banc.iso")" -le $((4096 * 2048)) ] || { echo "disque de test trop grand pour 4096 secteurs"; exit 2; }
truncate -s $((4096 * 2048)) "$sortie/banc.iso"
# Disque PAL : même programme, zone E seule (Kronos et le BIOS choisissent la norme d'après la zone)
sed -e 's/"JTUE      "/"E         "/' -e '/sys_arej.bin\|sys_aret.bin\|sys_areu.bin/d' "$ici/ip/ip.s" > "$sortie/ip_pal.s"
"${SH_ELF}as" --big -I "$BLOBS" "$sortie/ip_pal.s" -o "$sortie/ip_pal.o"
"${SH_ELF}ld" -EB -Ttext 0x06002000 -e 0x06002000 "$sortie/ip_pal.o" -o "$sortie/ip_pal.elf" 2>/dev/null
"${SH_ELF}objcopy" -O binary -j .text "$sortie/ip_pal.elf" "$sortie/IP_PAL.BIN"
xorriso -as mkisofs -quiet -sysid "SEGA SEGASATURN" -volid "BANC_MATERIEL" -volset "BANC_MATERIEL" \
  -publisher "KRONOS" -preparer "KRONOS" -appid "BANC_MATERIEL" \
  -abstract ABS.TXT -biblio BIB.TXT -copyright CPY.TXT \
  -G "$sortie/IP_PAL.BIN" -o "$sortie/banc-pal.iso" "$sortie/cd"
truncate -s $((4096 * 2048)) "$sortie/banc-pal.iso"
echo "Disque de test : $sortie/banc.iso ($(stat -c %s "$sortie/cd/0BANC.BIN") octets de programme)"
