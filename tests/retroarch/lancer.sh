#!/bin/bash
# Mimas dans RetroArch, de bout en bout (tests/retroarch/LISEZMOI.md, docs/RETROARCH.md) : le vrai
# RetroArch d'Ubuntu (paquet retroarch, extrait sans root) charge mimas_libretro.so sur un écran
# virtuel Xvfb, sans toucher la session de bureau ni ~/.config/retroarch. Neuf vérifications,
# environ 6 min, un RetroArch à la fois (mimas-verrou) :
#   fiche .info lue, démarrage et capture d'écran, son, manette (clavier), sauvegardes .ram,
#   état sauvé puis rechargé, état refusé (autre cartouche) sans casser la partie, options du cœur,
#   changement de disque par .m3u.
#
#   tests/retroarch/lancer.sh [dossier des sources (défaut : ce dépôt)] [dossier de sortie]
#
# Il faut : le cœur compilé (<sources>/build/yabause/src/libretro/mimas_libretro.so), Xvfb (dans le
# PATH ou ~/.local/opt/xvfb), apt-get (pour télécharger retroarch, xdotool et libxdo3 la première
# fois, rangés dans ~/.cache/mimas-retroarch/ra), BIOS et jeux dans /run/media/francois/Archives/Saturn.
set -u
ICI=$(cd "$(dirname "$0")" && pwd)
SRC=${1:-$(cd "$ICI/../.." && pwd)}
SORTIE=${2:-$HOME/.cache/mimas-retroarch/banc}
CORE=$SRC/build/yabause/src/libretro/mimas_libretro.so
INFO=$SRC/yabause/src/libretro/mimas_libretro.info
RA=$HOME/.cache/mimas-retroarch/ra
A=/run/media/francois/Archives/Saturn
BIOS="$A/Sega Saturn BIOS v1.01 (multinorm).bin"
RAYMAN="$A/Saturn no redump/Rayman (Europe) (En,Fr,De) (6S)/Rayman (Europe) (En,Fr,De) (6S).cue"
YUNO="Yu-No - Konoyo no Hate de Koi o Utau Shoujo (Japan) (Disc A)"
YUNOB="Yu-No - Konoyo no Hate de Koi o Utau Shoujo (Japan) (Disc B)"
R="$A/Sega - Saturn - redump"
ECRAN=${MIMAS_RA_ECRAN:-:78}
for f in "$CORE" "$INFO" "$BIOS" "$RAYMAN" "$R/$YUNO.zip" "$R/$YUNOB.zip"; do [ -e "$f" ] || { echo "absent : $f"; exit 2; }; done

# --- RetroArch et xdotool d'Ubuntu, extraits une fois ------------------------------------------
if [ ! -x "$RA/usr/bin/retroarch" ] || [ ! -x "$RA/usr/bin/xdotool" ]; then
  mkdir -p "$RA/debs" && (cd "$RA/debs" && apt-get download retroarch xdotool libxdo3 >/dev/null) || { echo "apt-get download a échoué"; exit 2; }
  for d in "$RA"/debs/*.deb; do dpkg -x "$d" "$RA"; done
fi
XDO() { env DISPLAY=$ECRAN LD_LIBRARY_PATH="$RA/usr/lib/x86_64-linux-gnu" "$RA/usr/bin/xdotool" "$@"; }

# --- écran virtuel ------------------------------------------------------------------------------
XVFB=$(command -v Xvfb || echo "$HOME/.local/opt/xvfb/usr/bin/Xvfb")
xvfb_pid=
if ! env DISPLAY=$ECRAN XDO getdisplaygeometry >/dev/null 2>&1; then
  "$XVFB" $ECRAN -screen 0 1280x960x24 >/dev/null 2>&1 & xvfb_pid=$!
  sleep 2
fi
trap '[ -n "$xvfb_pid" ] && kill $xvfb_pid 2>/dev/null' EXIT

rm -rf "$SORTIE"; mkdir -p "$SORTIE"
echec=0
verdict() { if [ "$2" = 0 ]; then echo "conforme  $1"; else echo "ÉCART     $1"; echec=1; fi; }

# Un dossier par essai : configuration, système (BIOS), sauvegardes, états, captures, son.
# XDG_CONFIG_HOME isole ~/.config/retroarch ; WAYLAND_DISPLAY absent : RetroArch prend X11 (Xvfb) ;
# le son va dans un fichier par un périphérique ALSA « file » (rien sur les haut-parleurs).
prepare() {
  local d=$SORTIE/$1
  mkdir -p "$d"/{system,saves,states,shots,cores,info,xdg}
  ln -sf "$BIOS" "$d/system/saturn_bios.bin"
  cp "$CORE" "$d/cores/"; cp "$INFO" "$d/info/"
  cat > "$d/asound.conf" <<FIN
</usr/share/alsa/alsa.conf>
pcm.mimasfichier { type file; slave.pcm "null"; file "$d/son.raw"; format "raw" }
FIN
  cat > "$d/retroarch.cfg" <<FIN
system_directory = "$d/system"
savefile_directory = "$d/saves"
savestate_directory = "$d/states"
screenshot_directory = "$d/shots"
libretro_directory = "$d/cores"
libretro_info_path = "$d/info"
video_driver = "vulkan"
audio_driver = "alsa"
audio_device = "mimasfichier"
input_driver = "x"
menu_driver = "rgui"
network_cmd_enable = "true"
network_cmd_port = "55355"
pause_nonactive = "false"
config_save_on_exit = "false"
log_verbosity = "true"
savestate_auto_save = "false"
savestate_auto_load = "false"
sort_savefiles_enable = "false"
sort_savestates_enable = "false"
FIN
  echo "$d"
}
# retroarch <dossier> <images> <contenu> : joue <images> images puis capture shots/fin.png
retroarch() {
  local d=$1 n=$2 c=$3
  env XDG_CONFIG_HOME="$d/xdg" ALSA_CONFIG_PATH="$d/asound.conf" WAYLAND_DISPLAY=absent DISPLAY=$ECRAN \
    mimas-verrou timeout 200 "$RA/usr/bin/retroarch" --config "$d/retroarch.cfg" -L "$d/cores/mimas_libretro.so" "$c" \
    --max-frames=$n --max-frames-ss --max-frames-ss-path="$d/shots/fin.png" > "$d/journal.txt" 2>&1
}
# commandes <attente:COMMANDE>... : commandes réseau de RetroArch (port 55355), en arrière-plan
commandes() {
  python3 -c '
import socket,sys,time
s=socket.socket(socket.AF_INET,socket.SOCK_DGRAM)
for a in sys.argv[1:]:
    t,c=a.split(":",1); time.sleep(float(t)); s.sendto(c.encode(),("127.0.0.1",55355))' "$@" &
  aide=$!
}
# attend l'aide en arrière-plan (pas un « wait » nu : il attendrait aussi Xvfb)
attendre() { wait $aide 2>/dev/null; }
# image_variee <png> : vrai si l'image a plus de 16 couleurs (pas un écran noir ou uni)
image_variee() {
  python3 -c '
import sys,zlib,struct
d=open(sys.argv[1],"rb").read(); p=8; idat=b""; w=h=0
while p<len(d):
    n,t=struct.unpack(">I4s",d[p:p+8]); c=d[p+8:p+8+n]; p+=12+n
    if t==b"IHDR": w,h,bd,ct=struct.unpack(">IIBB",c[:10])
    if t==b"IDAT": idat+=c
raw=zlib.decompress(idat); bpp=3 if ct==2 else 4; ligne=w*bpp+1
coul=set(raw[y*ligne+1+x*bpp:y*ligne+1+x*bpp+3] for y in range(0,h,7) for x in range(0,w,7))
sys.exit(0 if len(coul)>16 else 1)' "$1" 2>/dev/null
}

# 1. Fiche .info : RetroArch la lit (nom, API Vulkan, BIOS).
d=$(prepare 1-info)
retroarch $d 60 "$RAYMAN"
python3 - "$d/info/core_info.cache" > $d/info.txt <<'FIN'
import sys,struct,zlib,json
b=open(sys.argv[1],"rb").read()
if b[:8]==b"#RZIPv\x01#":
    p=20; o=b""
    while p<len(b):
        n,=struct.unpack("<I",b[p:p+4]); o+=zlib.decompress(b[p+4:p+4+n]); p+=4+n
    b=o
for c in json.loads(b)["items"]:
    print(c.get("display_name"), c.get("required_hw_api"), " ".join(f["path"] for f in c.get("firmware",[])))
FIN
grep -q "^Sega - Saturn/ST-V (Mimas) Vulkan >= 1.1 saturn_bios.bin" $d/info.txt; verdict "fiche mimas_libretro.info lue par RetroArch" $?

# 2. Démarrage : BIOS trouvé, rendu Vulkan, logo Ubi Soft à l'image 900, capture d'écran de RetroArch
#    (elle plantait quand le cœur passait à set_image une structure sur la pile).
d=$(prepare 2-demarrage)
retroarch $d 900 "$RAYMAN"; code=$?
[ $code = 0 ] && grep -q "rendu Vulkan prêt" $d/journal.txt && image_variee $d/shots/fin.png; verdict "démarrage de Rayman et capture d'écran (code $code)" $?

# 3. Son : 30 s de sortie, le jingle du BIOS et la musique ne sont pas du silence.
python3 - "$d/son.raw" <<'FIN'; verdict "son (jingle du BIOS)" $?
import sys,array,math
a=array.array("f",open(sys.argv[1],"rb").read())
r=math.sqrt(sum(x*x for x in a)/max(1,len(a)))
print("  son : %.1f s, efficace %.4f" % (len(a)/2/48000, r)); sys.exit(0 if len(a)>48000*2*10 and r>0.01 else 1)
FIN

# 4. Manette : Entrée (START du joueur 1) répétée mène au menu ; sans appui, l'écran titre reste.
d=$(prepare 4-sans-appui); retroarch $d 2400 "$RAYMAN"; sans=$d/shots/fin.png
d=$(prepare 4-appuis)
( sleep 5; w=$(XDO search --class retroarch | head -1); XDO windowfocus $w
  for i in $(seq 30); do sleep 1.3; XDO keydown --window $w Return; sleep 0.15; XDO keyup --window $w Return; done ) &
aide=$!
retroarch $d 2400 "$RAYMAN"; attendre
image_variee $d/shots/fin.png && ! cmp -s "$sans" $d/shots/fin.png; verdict "manette : START au clavier change l'écran" $?

# 5. Sauvegardes : Yu-No écrit ses fichiers dans <sauvegardes>/mimas/saturn/<jeu>.ram.
# 6. États : sauvé à 15 s, rechargé à 20 s, la partie continue jusqu'à l'image 2000 (l'image finale
#    peut être noire : l'intro de Yu-No passe par des fondus ; mimas-run a vérifié image par image
#    qu'un état rechargé reprend la même suite).
d=$(prepare 5-yuno)
commandes 15:SAVE_STATE 5:LOAD_STATE
retroarch $d 2000 "$R/$YUNO.zip"; code=$?; attendre
python3 "$SRC/outils/bup.py" liste "$d/saves/mimas/saturn/$YUNO.ram" 2>/dev/null | grep -q "YUNO______9"; verdict "sauvegardes du jeu (.ram)" $?
[ $code = 0 ] && [ -s "$d/states/$YUNO.state" ] && grep -q "Chargement de la sauvegarde instantanée" $d/journal.txt \
  && ! grep -q "échec du chargement" $d/journal.txt && ! grep -q "invalid opcode" $d/journal.txt; verdict "état sauvé puis rechargé (code $code)" $?

# 7. État refusé : sauvé avec la cartouche de 512 Ko, rechargé sans cartouche ; le cœur remet l'état
#    d'avant et la partie continue (avant : machine à moitié chargée, opcodes invalides).
d7=$(prepare 7-refus); cp "$d/states/$YUNO.state" "$d7/states/"
mkdir -p "$d7/xdg/retroarch/config/Mimas"; echo 'mimas_addon_cartridge = "none"' > "$d7/xdg/retroarch/config/Mimas/Mimas.opt"
commandes 15:LOAD_STATE
retroarch $d7 1500 "$R/$YUNO.zip"; code=$?; attendre
[ $code = 0 ] && grep -q "état d'avant le chargement remis" $d7/journal.txt && ! grep -q "invalid opcode" $d7/journal.txt; verdict "état refusé sans casser la partie (code $code)" $?

# 8. Options du cœur (fichier Mimas.opt de RetroArch) : résolution 2X, NTSC forcé.
d=$(prepare 8-options)
mkdir -p "$d/xdg/retroarch/config/Mimas"
printf 'mimas_resolution_mode = "2X"\nmimas_videoformattype = "NTSC"\n' > "$d/xdg/retroarch/config/Mimas/Mimas.opt"
retroarch $d 600 "$RAYMAN"
grep -q "SET_GEOMETRY: 640x448" $d/journal.txt && ! grep -q "FPS: 50" $d/journal.txt; verdict "options : résolution 2X et NTSC" $?

# 9. Disques : .m3u de deux disques, plateau ouvert, disque suivant, plateau fermé.
d=$(prepare 9-disques)
printf '%s\n' "$R/$YUNO.zip" "$R/$YUNOB.zip" > "$d/yuno.m3u"
commandes 15:DISK_EJECT_TOGGLE 2:DISK_NEXT 2:DISK_EJECT_TOGGLE
retroarch $d 1500 "$d/yuno.m3u"; code=$?; attendre
[ $code = 0 ] && grep -q "2/2 - $YUNOB" $d/journal.txt; verdict "changement de disque par .m3u (code $code)" $?

echo "journaux et captures : $SORTIE"
exit $echec
