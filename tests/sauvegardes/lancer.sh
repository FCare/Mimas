#!/bin/bash
# Sauvegardes des jeux de bout en bout (tests/sauvegardes/LISEZMOI.md) : un jeu sauvegarde, la machine
# s'arrête brutalement, on relance et la sauvegarde est là ; gestionnaire de mémoire du BIOS (couvercle
# ouvert) qui copie la sauvegarde vers la cartouche ; changement de disque qui garde la sauvegarde du jeu ;
# chargement d'un état qui garde la sauvegarde d'avant dans <fichier>.avant-etat. Les fichiers sont lus
# par outils/bup.py, aucune image n'est comparée. Un kronos à la fois (kronos-verrou), 3 min environ.
#   tests/sauvegardes/lancer.sh [dossier des sources (défaut : ce dépôt)] [dossier de sortie]
set -u
ICI=$(cd "$(dirname "$0")" && pwd)
SRC=${1:-$(cd "$ICI/../.." && pwd)}
SORTIE=${2:-$HOME/.cache/kronos-sauvegardes/banc}
B=$SRC/build
RUN=$B/frontend/kronos-run
CORE=$B/yabause/src/libretro/kronos_libretro.so
BUP="python3 $SRC/outils/bup.py"
BIOS="/run/media/francois/Archives/Saturn/Sega Saturn BIOS v1.01 (multinorm).bin"
R="/run/media/francois/Archives/Saturn/Sega - Saturn - redump"
A="$R/Yu-No - Konoyo no Hate de Koi o Utau Shoujo (Japan) (Disc A).zip"
DB="$R/Yu-No - Konoyo no Hate de Koi o Utau Shoujo (Japan) (Disc B).zip"
NOM="Yu-No - Konoyo no Hate de Koi o Utau Shoujo (Japan) (Disc A)"
for f in "$RUN" "$CORE" "$BIOS" "$A" "$DB"; do [ -e "$f" ] || { echo "absent : $f"; exit 2; }; done
rm -rf "$SORTIE"; mkdir -p "$SORTIE"
echec=0
verdict() { if [ "$2" = 0 ]; then echo "conforme  $1"; else echo "ÉCART     $1"; echec=1; fi; }
kr() { KRONOS_MEM=2G kronos-verrou timeout 600 "$RUN" --core "$CORE" --bios "$BIOS" --quiet "$@" 2>&1 | grep -v "NOT FOUND"; }
a_fichier() { $BUP liste "$1" 2>/dev/null | grep -q "^    $2 "; }

# 1. Le jeu crée ses fichiers au premier lancement ; arrêt brutal : seule l'écriture automatique compte.
d1=$SORTIE/1-premier; mkdir -p $d1
kr --disc "$A" --frames 1500 --save-dir $d1 --sortie-brutale > $d1/sortie.txt
m=$d1/kronos/saturn/$NOM.ram
a_fichier "$m" YUNO______0 && a_fichier "$m" YUNO______9; verdict "écriture automatique avant un arrêt brutal" $?

# 2. Relancé avec la même mémoire : le jeu la relit sans la recréer (contenu identique après coup).
d2=$SORTIE/2-relance; mkdir -p $d2/kronos/saturn; cp "$m" $d2/kronos/saturn/
kr --disc "$A" --frames 1500 --save-dir $d2 > $d2/sortie.txt
[ -z "$($BUP diff "$m" "$d2/kronos/saturn/$NOM.ram")" ] && a_fichier "$d2/kronos/saturn/$NOM.ram" YUNO______9; verdict "relance : sauvegarde retrouvée, inchangée" $?

# 3. Couvercle ouvert : menu du BIOS, gestionnaire de mémoire, « Copy Item to Cartridge » du premier
#    fichier (cartouche de 512 Ko). Appuis relevés sur le BIOS v1.01 (menu du lecteur de CD).
d3=$SORTIE/3-gestionnaire; mkdir -p $d3/kronos/saturn; cp "$m" $d3/kronos/saturn/
kr --disc "$A" --frames 2600 --save-dir $d3 --option kronos_addon_cartridge=512K_backup_ram --couvercle ouvrir:1000 \
   --tap haut:1300:100000 --tap a:1400:100000 --tap a:1600:100000 --tap a:1900:100000 --tap a:2100:100000 \
   --tap a:2300:100000 --screenshot $d3/img --screenshot-every 100 > $d3/sortie.txt
c=$d3/kronos/saturn/$NOM-ext512K.ram
a_fichier "$c" YUNO______0; verdict "gestionnaire de mémoire du BIOS : copie vers la cartouche" $?
[ -z "$($BUP diff "$m" "$d3/kronos/saturn/$NOM.ram")" ]; verdict "gestionnaire de mémoire du BIOS : mémoire interne intacte" $?

# 4. Changement de disque (A puis B) : la mémoire reste celle du jeu lancé, aucun fichier pour le disque B.
d4=$SORTIE/4-disque; mkdir -p $d4/kronos/saturn; cp "$m" $d4/kronos/saturn/
kr --disc "$A" --frames 2400 --save-dir $d4 --couvercle ouvrir:1000 --changer-disque "$DB:1100" --tap start:1500:300 > $d4/sortie.txt
n=$(ls $d4/kronos/saturn | wc -l)
[ "$n" = 1 ] && [ -z "$($BUP diff "$m" "$d4/kronos/saturn/$NOM.ram")" ] && grep -q "disque changé $" $d4/sortie.txt; verdict "changement de disque : même mémoire de sauvegarde" $?

# 5. État pris avant la création des fichiers, chargé sur la mémoire qui les contient : la mémoire de
#    l'état est reprise (déterminisme) et l'ancienne gardée dans .avant-etat.
d5=$SORTIE/5-etat; mkdir -p $d5/vide $d5/kronos/saturn; cp "$m" $d5/kronos/saturn/
kr --disc "$A" --frames 60 --save-dir $d5/vide --state-save $d5/etat.kss --state-save-at 60 > /dev/null
kr --disc "$A" --frames 30 --save-dir $d5 --state-load $d5/etat.kss > $d5/sortie.txt
a_fichier "$d5/kronos/saturn/$NOM.ram.avant-etat" YUNO______9 && ! a_fichier "$d5/kronos/saturn/$NOM.ram" YUNO______9; verdict "état chargé : ancienne sauvegarde gardée dans .avant-etat" $?

[ $echec = 0 ] && echo "sauvegardes : tout est conforme" || echo "sauvegardes : ÉCARTS (détails dans $SORTIE)"
exit $echec
