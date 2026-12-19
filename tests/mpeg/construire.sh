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
# forme 2 avec le sous-mode vidéo (62H) ou son (64H) comme sur un Video CD : tout secteur est vidéo
# ou son, un paquet de bourrage prend le genre du prochain paquet de données. Les derniers secteurs
# vidéo et son portent fin d'enregistrement (EOR) et le dernier secteur fin de fichier (EOF) : ffmpeg
# n'écrit pas le code de fin de séquence (B9) qui, sur un vrai Video CD, termine le flux vidéo.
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
# motif : luminance = 16 + numéro de ligne (modulo 200), Cb bas à gauche / haut à droite, Cr bas en haut /
# haut en bas : pour relever comment la carte range une image décodée (A7H, partie 6 de la démo)
elif [ "$source" = motif ]; then video="color=c=black:size=$taille:rate=$cadence:duration=$duree,format=yuv420p,geq=lum='16+mod(Y\,200)':cb='if(lt(X\,W/2)\,64\,192)':cr='if(lt(Y\,H/2)\,64\,192)'"
else video="testsrc=size=$taille:rate=$cadence:duration=$duree"; fi
# Flux « à paramètres contraints » (constrained_parameters_flag = 1) comme un vrai Video CD : sans
# -me_range, ffmpeg met ce drapeau à 0 et le décodeur de la carte (HD814102) signale une erreur de
# décodage (VDERR) sur console, la vidéo restant en reprise (relevé du 19 décembre). Rapport d'aspect
# 4/3 (codes 8 en PAL, 12 en NTSC, ceux des vrais Video CD) et images B, GOP de 12 images et 0,8 s
# d'avance du multiplexage (Crocodile Dundee II : PTS de la 1re image 0,81 s), comme eux.
contraint="-aspect 4:3 -me_range 63 -bf 2 -g 12"
if [ -n "${FLUX:-}" ]; then
  # FLUX : flux système MPEG-1 déjà fait, en paquets de 2324 octets (ex. paquets d'un vrai Video CD, pour
  # un disque témoin hors dépôt) ; recopié tel quel
  cp "$FLUX" "$sortie/flux.mpg"
else
  # Flux élémentaires par ffmpeg, multiplexés par vcdmux.py : le multiplexage de ffmpeg (-target vcd) est
  # refusé par la carte sur console (relevés du 19 décembre, docs/modernisation/MPEG_LOGICIELS.md)
  if [ "$region" = pal ]; then ips=25; else ips=29.97; fi
  if [ "$source" = film ]; then
    # FILM : vidéo hors du dépôt (par défaut Big Buck Bunny, Blender Foundation, CC BY 3.0, téléchargée par
    # effets.sh dans ~/.cache/kronos-videos), FILM_DEBUT : début de l'extrait en secondes ; recadrée en 4/3
    film="${FILM:-$HOME/.cache/kronos-videos/bbb/BigBuckBunny_640x360.m4v}"
    h=${taille#*x}
    entree=(-ss "${FILM_DEBUT:-95}" -t "$duree" -i "$film")
    filtre="scale=-2:$h,crop=352:$h,fps=$cadence"
  else
    entree=(-f lavfi -i "$video" -f lavfi -i "sine=frequency=440:sample_rate=44100:duration=$duree")
    filtre="null"
  fi
  ffmpeg -loglevel error -y "${entree[@]}" -map 0:v -vf "$filtre" -c:v mpeg1video -b:v 1150k -minrate 1150k \
    -maxrate 1150k -bufsize 327680 $contraint -f mpeg1video "$sortie/video.m1v" \
    -map "$([ "$source" = film ] && echo 0:a || echo 1:a)" -c:a mp2 -b:a 224k -ar 44100 -ac 2 -f mp2 "$sortie/son.mp2"
  python3 "$ici/vcdmux.py" "$sortie/video.m1v" "$sortie/son.mp2" "$sortie/flux.mpg" $ips >/dev/null
fi
# Secteurs de la piste 2 (elle suit le prégap de 150 secteurs déclaré par ode.py : FAD 150 + 4096 + 150).
# EDC calculée par ode.py, comme sur un vrai Video CD (notre ancienne image la laissait à zéro).
nsect=$(python3 - "$ici" "$sortie/flux.mpg" "$sortie/piste2.bin" <<'PY'
import sys
sys.path.insert(0, sys.argv[1])
import ode
d = open(sys.argv[2], "rb").read()
assert len(d) % 2324 == 0, "paquets du format VCD de 2324 octets attendus"
n = len(d) // 2324
paquets = [d[i * 2324:(i + 1) * 2324] for i in range(n)]
def genre(i):
    # Un paquet de bourrage (ni vidéo ni son) prend le genre du prochain paquet de données,
    # comme sur un Video CD : un secteur sans bit vidéo ni son est jeté par le filtre du lecteur.
    for j in range(i, n):
        if b"\x00\x00\x01\xc0" in paquets[j]: return "son"
        if b"\x00\x00\x01\xe0" in paquets[j]: return "video"
    return "video"
out = bytearray()
vide = [paquets[i][:4] == b"\x00\x00\x00\x00" for i in range(n)]   # secteur vide du multiplexeur (vcdmux.py)
der_v = max(i for i in range(n) if not vide[i] and genre(i) == "video")
der_a = max(i for i in range(n) if not vide[i] and genre(i) == "son")
for i in range(n):
    p = d[i * 2324:(i + 1) * 2324]
    if vide[i]:                                             # comme le disque réel : canal 0, sous-mode 60H
        out += ode.secteur_mode2_forme2(4096 + 150 + i, bytes([1, 0, 0x60, 0]), p)
        continue
    sm, ci = (0x64, 0x7F) if genre(i) == "son" else (0x62, 0x0F)  # forme 2, temps réel, son ou vidéo
    if i in (der_v, der_a): sm |= 0x01                      # fin d'enregistrement : dernier secteur vidéo, dernier son
    if i == n - 1: sm |= 0x80                                # fin de fichier
    out += ode.secteur_mode2_forme2(4096 + 150 + i, bytes([1, 1, sm, ci]), p)
open(sys.argv[3], "wb").write(out)
print(n)
PY
)

CFLAGS="-m2 -mb -O2 -ffreestanding -fno-builtin -nostdlib -Wall -Wextra -Wno-missing-field-initializers -fno-strict-aliasing -ffunction-sections -fdata-sections -I$banc/rom -DNB_SECTEURS=$nsect"
[ "$region" = pal ] && CFLAGS="$CFLAGS -DREGION_PAL=1"
[ -n "${CFLAGS_EXTRA:-}" ] && CFLAGS="$CFLAGS $CFLAGS_EXTRA"   # ex. CFLAGS_EXTRA=-DEXSYNC_PAL=0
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
# Video CD : INFO.VCD, ENTRIES.VCD et MPEGAV/AVSEQ01.DAT, comme vcd.py. Le module de la ROM de la
# carte reconnaît le disque par INFO.VCD (FAD 300) et le lecteur ouvre le film par le système de
# fichiers ; l'entrée AVSEQ01.DAT est pointée sur la piste 2 après mkisofs.
mkdir -p "$sortie/cd/VCD" "$sortie/cd/MPEGAV"
python3 - "$sortie" "$region" <<'PY'
import sys
sortie, region = sys.argv[1], sys.argv[2]
def bcd(v): return ((v // 10) << 4) | (v % 10)
fad = 150 + 4096 + 150                           # début des données de la piste 2
info = bytearray(2048)
info[0:8] = b"VIDEO_CD"
info[8:10] = (0x0200).to_bytes(2, "big")         # version 2.0 en BCD (le lecteur l'exige)
info[10:26] = b"KRONOS".ljust(16)
info[26:28] = (1).to_bytes(2, "big")
info[28:30] = (1).to_bytes(2, "big")
info[30:32] = (0x0100 if region == "pal" else 0).to_bytes(2, "big")
ent = bytearray(2048)
ent[0:8] = b"ENTRYVCD"
ent[8] = 2
ent[10:12] = (1).to_bytes(2, "big")
ent[12:16] = bytes([bcd(2), bcd(fad // 4500), bcd((fad // 75) % 60), bcd(fad % 75)])
open(sortie + "/cd/VCD/INFO.VCD", "wb").write(info)
open(sortie + "/cd/VCD/ENTRIES.VCD", "wb").write(ent)
open(sortie + "/cd/MPEGAV/AVSEQ01.DAT", "wb").write(b"\0" * 2048)
PY
xorriso -as mkisofs -quiet -sysid "SEGA SEGASATURN" -volid "MPEG_DEMO" -volset "MPEG_DEMO" \
  -publisher "KRONOS" -preparer "KRONOS" -appid "MPEG_DEMO" \
  -abstract ABS.TXT -biblio BIB.TXT -copyright CPY.TXT \
  -G "$sortie/IP.BIN" -o "$sortie/$nom.iso" "$sortie/cd"
[ "$(stat -c %s "$sortie/$nom.iso")" -le $((4096 * 2048)) ] || { echo "piste 1 trop grande"; exit 2; }
truncate -s $((4096 * 2048)) "$sortie/$nom.iso"
# PVD : signature CD-ROM XA (tout vrai Video CD la porte, xorriso ne sait pas l'écrire) ; entrée
# AVSEQ01.DAT pointée sur les données de la piste 2 (LBA = FAD - 150) ; copies d'INFO.VCD et
# d'ENTRIES.VCD aux secteurs fixes 150 et 151 (FAD 300 et 301), le module de la carte les lit là.
python3 - "$sortie/$nom.iso" "$sortie/cd/VCD" "$nsect" <<'PY'
import sys
iso, vcd, nsect = sys.argv[1], sys.argv[2], int(sys.argv[3])
d = bytearray(open(iso, "rb").read())
d[16 * 2048 + 1024:16 * 2048 + 1032] = b"CD-XA001"
nom = b"AVSEQ01.DAT;1"
k = d.find(bytes([len(nom)]) + nom)
assert k > 33, "entrée AVSEQ01.DAT introuvable"
r = k - 32
lba, taille = 150 + 4096 + 150 - 150, nsect * 2048
d[r + 2:r + 6] = lba.to_bytes(4, "little"); d[r + 6:r + 10] = lba.to_bytes(4, "big")
d[r + 10:r + 14] = taille.to_bytes(4, "little"); d[r + 14:r + 18] = taille.to_bytes(4, "big")
d[150 * 2048:151 * 2048] = open(vcd + "/INFO.VCD", "rb").read()
d[151 * 2048:152 * 2048] = open(vcd + "/ENTRIES.VCD", "rb").read()
open(iso, "wb").write(d)
PY
cp "$sortie/piste2.bin" "$sortie/$nom-piste2.bin"
# Image brute comme un jeu (WipEout) : une piste 1 MODE1/2352 avec synchro, en-tête, EDC et ECC, un
# prégap de 2 s déclaré avant la piste 2 (sans lui, le graveur place la piste 2 150 secteurs plus
# loin que les FAD lues par le programme)
python3 "$ici/ode.py" "$sortie/$nom.iso" "$sortie/piste2.bin" "$sortie/$nom" 150
echo "Disque : $sortie/$nom.cue ($nsect secteurs MPEG, $(stat -c %s "$sortie/cd/0MPEG.BIN") octets de programme)"
