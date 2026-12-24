#!/bin/bash
# Chemins saf:// (RetroArch pour Android sans accès aux fichiers), sans téléphone : mimas-run donne au cœur
# des fichiers que le système ne sait pas ouvrir, avec les façons de RetroArch (lectures courtes, seek
# qui rend 0 ; frontend/host/libretro_host.cpp). Même image et même son qu'avec de vrais chemins, et
# raison affichée quand le jeu est refusé. Environ 1 min.
#   tests/retroarch/saf.sh [dossier de compilation (défaut : build)]
set -u
cd "$(dirname "$0")/../.."
B=$(realpath "${1:-build}")
A=/run/media/francois/Archives/Saturn
BIOS="$A/Sega Saturn BIOS v1.01 (multinorm).bin"
ZIP="$A/Sega - Saturn - redump/Batman Forever - The Arcade Game (USA).zip"
T=$(mktemp -d "$HOME/.cache/mimas-saf-XXXXXX"); trap 'rm -rf "$T"' EXIT
D=$T/dossier; S='saf://content:%2F%2Fcom.android.externalstorage.documents%2Ftree%2Fprimary%3ADownload'
mkdir -p "$D"/{system,saves,seul} && unzip -q "$ZIP" -d "$D" && cp "$ZIP" "$D/jeu.zip" && cp "$ZIP" "$D/seul/jeu.zip"
cp "$BIOS" "$D/system/saturn_bios.bin"
CUE=$(basename "$(ls "$D"/*.cue)"); printf '%s\n' "$CUE" > "$D/jeu.m3u"
export MIMAS_SAF_ESSAI=$D MIMAS_RTC=915148800
echec=0
joue() { mimas-verrou "$B/frontend/mimas-run" --quiet --core "$B/yabause/src/libretro/mimas_libretro.so" --frames 1500 --tap-start 300 "$@" 2>&1; }
empreinte() { grep -a "empreinte" | tail -1; }
verdict() { if [ "$2" = 0 ]; then echo "conforme  $1"; else echo "ÉCART     $1"; echec=1; fi; }
ref=$(MIMAS_SAF_ESSAI= ; unset MIMAS_SAF_ESSAI; joue --bios "$BIOS" --disc "$ZIP" | empreinte)
[ -n "$ref" ]; verdict "référence : ${ref:-aucune image}" $?
essai() { local n=$1; shift; local r; r=$("$@" | empreinte); [ -n "$r" ] && [ "$r" = "$ref" ]; verdict "$n" $?; }
systeme() { MIMAS_SAF_SYSTEME="$S/system" joue --bios aucun "$@"; }
essai "zip, BIOS dans le dossier système saf://" systeme --disc "$S/jeu.zip"
essai "zip parcouru dans l'explorateur (jeu.zip#jeu.cue)" systeme --disc "$S/jeu.zip#$CUE"
essai "cue et ses bin" systeme --disc "$S/$CUE"
essai "m3u" systeme --disc "$S/jeu.m3u"
if command -v chdman >/dev/null; then chdman createcd -i "$D/$CUE" -o "$D/jeu.chd" >/dev/null 2>&1; essai "chd" systeme --disc "$S/jeu.chd"; else echo "sauté     chd (chdman absent)"; fi
MIMAS_SAF_SYSTEME="$S/system" joue --bios aucun --disc "$S/jeu.zip" --save-dir "$S/saves" >/dev/null
[ -n "$(find "$D/saves" -name '*.ram' -size +0)" ]; verdict "sauvegarde écrite dans un dossier saf://" $?
cp "$BIOS" "$D/saturn_bios.bin"
essai "BIOS à côté du jeu" joue --bios aucun --disc "$S/jeu.zip"
joue --bios aucun --disc "$S/seul/jeu.zip" | grep -qa "BIOS not found"; verdict "BIOS absent : raison donnée" $?
joue --bios aucun --disc "$S/absent.zip" | grep -qa "game file not readable"; verdict "jeu illisible : raison donnée" $?
exit $echec
