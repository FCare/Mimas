#!/bin/bash
# Construit le disque de démonstration de la carte MPEG : <sortie>/mpeg.cue
#
#   tests/mpeg/construire.sh [dossier de sortie] [durée en secondes, défaut 8]
#
# PROGRAMME=effets : rom/effets.c (démonstration des quatre effets) au lieu de rom/mpeg.c ; disque
# <sortie>/effets.cue. REGION=pal : disque de zone E (PAL), flux au format Video CD PAL (352 x 288,
# 25 images/s). SOURCE=mandelbrot ou testsrc2 : autre vidéo de ffmpeg au lieu de la mire ; SOURCE=film : extrait d'un film
# (FILM, FILM_DEBUT).
#
# Piste 1 : le programme (rom/mpeg.c, avec le socle du banc matériel : tests/materiel/rom/banc.c).
# Piste 2 : un flux MPEG-1 système libre fait par ffmpeg (mire « testsrc » avec son compteur,
# son sinusoïdal à 440 Hz), au format Video CD (paquets de 2324 octets), rangé en secteurs mode 2
# forme 2 avec le sous-mode vidéo (62H) ou son (64H) comme sur un Video CD ; derniers secteurs
# vidéo et son marqués fin d'enregistrement (EOR).
# Il faut : sh-elf (SH_ELF), xorriso, ffmpeg, et les blocs de démarrage de Sega (BLOBS), comme pour
# tests/materiel/construire.sh.
set -euo pipefail
ici="$(cd "$(dirname "$0")" && pwd)"
depot="$(cd "$ici/../.." && pwd)"
sortie="${1:-$depot/mpeg-demo-build}"
duree="${2:-8}"
programme="${PROGRAMME:-mpeg}"
region="${REGION:-ntsc}"
source="${SOURCE:-testsrc}"
nom="$programme"; [ "$region" = pal ] && nom="$programme-pal"
SH_ELF="${SH_ELF:-$HOME/workspace/kronos-deps/sh-elf/install/bin/sh-elf-}"
BLOBS="${BLOBS:-$HOME/workspace/libyaul/libyaul/ip/blobs}"
[ -x "${SH_ELF}gcc" ] || { echo "compilateur ${SH_ELF}gcc introuvable"; exit 2; }
[ -f "$BLOBS/sys_sec.bin" ] || { echo "blocs de démarrage introuvables dans $BLOBS"; exit 2; }
command -v ffmpeg >/dev/null || { echo "ffmpeg introuvable"; exit 2; }
mkdir -p "$sortie/cd"
banc="$depot/tests/materiel"

# Flux MPEG-1 au format Video CD (NTSC, 352 x 240, 29,97 images/s, MP2 224 kbit/s)
if [ "$region" = pal ]; then taille=352x288; cadence=25; cible=pal-vcd; else taille=352x240; cadence=30000/1001; cible=ntsc-vcd; fi
if [ "$source" = mandelbrot ]; then video="mandelbrot=size=$taille:rate=$cadence,trim=duration=$duree"
elif [ "$source" = testsrc2 ]; then video="testsrc2=size=$taille:rate=$cadence:duration=$duree"
else video="testsrc=size=$taille:rate=$cadence:duration=$duree"; fi
if [ "$source" = film ]; then
  # FILM : vidéo hors du dépôt (par défaut Big Buck Bunny, Blender Foundation, CC BY 3.0, téléchargée par
  # effets.sh dans ~/.cache/kronos-videos), FILM_DEBUT : début de l'extrait en secondes ; recadrée en 4/3
  film="${FILM:-$HOME/.cache/kronos-videos/bbb/BigBuckBunny_640x360.m4v}"
  h=${taille#*x}
  ffmpeg -loglevel error -y -ss "${FILM_DEBUT:-95}" -t "$duree" -i "$film" \
    -vf "scale=-2:$h,crop=352:$h,fps=$cadence" -ac 2 -ar 44100 -target $cible "$sortie/flux.mpg"
else
ffmpeg -loglevel error -y -f lavfi -i "$video" \
  -f lavfi -i "sine=frequency=440:sample_rate=44100:duration=$duree" \
  -target $cible "$sortie/flux.mpg"
fi
# Secteurs de la piste 2 (elle suit la piste 1 sans prégap : FAD 150 + 4096)
nsect=$(python3 - "$sortie/flux.mpg" "$sortie/piste2.bin" <<'PY'
import sys
d = open(sys.argv[1], "rb").read()
assert len(d) % 2324 == 0, "paquets du format VCD de 2324 octets attendus"
n = len(d) // 2324
paquets = [d[i * 2324:(i + 1) * 2324] for i in range(n)]
der_v = max(i for i in range(n) if b"\x00\x00\x01\xe0" in paquets[i])
der_a = max(i for i in range(n) if b"\x00\x00\x01\xc0" in paquets[i])
out = bytearray()
bcd = lambda v: ((v // 10) << 4) | (v % 10)
for i in range(n):
    p = d[i * 2324:(i + 1) * 2324]
    fad = 150 + 4096 + i
    m, s, f = fad // 4500, (fad // 75) % 60, fad % 75
    if b"\x00\x00\x01\xe0" in p: sm, ci = 0x62, 0x0F      # forme 2, temps réel, vidéo
    elif b"\x00\x00\x01\xc0" in p: sm, ci = 0x64, 0x7F    # forme 2, temps réel, son
    else: sm, ci = 0x60, 0x00
    if i in (der_v, der_a): sm |= 0x01                      # fin d'enregistrement : dernier secteur vidéo, dernier son
    if i == n - 1: sm |= 0x80                                # fin de fichier
    sec = bytearray(2352)
    sec[0:12] = b"\x00" + b"\xff" * 10 + b"\x00"
    sec[12:16] = bytes([bcd(m), bcd(s), bcd(f), 2])
    sh = bytes([1, 1, sm, ci])
    sec[16:20] = sh; sec[20:24] = sh
    sec[24:24 + 2324] = p
    out += sec
open(sys.argv[2], "wb").write(out)
print(n)
PY
)

CFLAGS="-m2 -mb -O2 -ffreestanding -fno-builtin -nostdlib -Wall -Wextra -Wno-missing-field-initializers -fno-strict-aliasing -ffunction-sections -fdata-sections -I$banc/rom -DNB_SECTEURS=$nsect"
# Le socle du banc (résultats, console de texte) ; son « principal » est renommé et retiré à l'édition
"${SH_ELF}gcc" $CFLAGS -Dprincipal=principal_banc -c "$banc/rom/banc.c" -o "$sortie/banc.o"
"${SH_ELF}gcc" $CFLAGS -c "$ici/rom/$programme.c" -o "$sortie/mpeg.o"
"${SH_ELF}gcc" $CFLAGS -c "$banc/rom/crt0.s" -o "$sortie/crt0.o"
"${SH_ELF}gcc" $CFLAGS -Wl,--gc-sections -T "$banc/rom/lien.ld" -o "$sortie/mpeg.elf" "$sortie/crt0.o" "$sortie/mpeg.o" "$sortie/banc.o" -lgcc
"${SH_ELF}objcopy" -O binary "$sortie/mpeg.elf" "$sortie/cd/0MPEG.BIN"

sed -e 's/KRONOS-BM /KRONOS-MP /' -e 's/BANC MATERIEL KRONOS            /DEMONSTRATION CARTE MPEG KRONOS /' "$banc/ip/ip.s" > "$sortie/ip.s"
# PAL : zone E seule (comme tests/materiel/construire.sh)
[ "$region" = pal ] && sed -i -e 's/"JTUE      "/"E         "/' -e '/sys_arej.bin\|sys_aret.bin\|sys_areu.bin/d' "$sortie/ip.s"
"${SH_ELF}as" --big -I "$BLOBS" "$sortie/ip.s" -o "$sortie/ip.o"
"${SH_ELF}ld" -EB -Ttext 0x06002000 -e 0x06002000 "$sortie/ip.o" -o "$sortie/ip.elf" 2>/dev/null
"${SH_ELF}objcopy" -O binary -j .text "$sortie/ip.elf" "$sortie/IP.BIN"
for f in ABS.TXT BIB.TXT CPY.TXT; do printf 'DEMONSTRATION CARTE MPEG KRONOS\r\n' > "$sortie/cd/$f"; done
xorriso -as mkisofs -quiet -sysid "SEGA SEGASATURN" -volid "MPEG_DEMO" -volset "MPEG_DEMO" \
  -publisher "KRONOS" -preparer "KRONOS" -appid "MPEG_DEMO" \
  -abstract ABS.TXT -biblio BIB.TXT -copyright CPY.TXT \
  -G "$sortie/IP.BIN" -o "$sortie/$nom.iso" "$sortie/cd"
[ "$(stat -c %s "$sortie/$nom.iso")" -le $((4096 * 2048)) ] || { echo "piste 1 trop grande"; exit 2; }
truncate -s $((4096 * 2048)) "$sortie/$nom.iso"
cp "$sortie/piste2.bin" "$sortie/$nom-piste2.bin"
printf 'FILE "%s.iso" BINARY\n  TRACK 01 MODE1/2048\n    INDEX 01 00:00:00\nFILE "%s-piste2.bin" BINARY\n  TRACK 02 MODE2/2352\n    INDEX 01 00:00:00\n' "$nom" "$nom" > "$sortie/$nom.cue"
echo "Disque : $sortie/$nom.cue ($nsect secteurs MPEG, $(stat -c %s "$sortie/cd/0MPEG.BIN") octets de programme)"
