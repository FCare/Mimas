#!/usr/bin/env bash
# usage : affichage.sh <exécutable kronos> <cœur> [options de l'interface...] ; fenêtre sur l'écran de Francois,
# réglages isolés (XDG_CONFIG_HOME temporaire), sous le verrou de campagne.
EXE="$1"; CORE="$2"; shift 2
R=/run/media/francois/Archives/Saturn
export KRONOS_RTC=915148800 XDG_CONFIG_HOME=$HOME/.cache/kronos-novsync/xdg DISPLAY=:0 WAYLAND_DISPLAY=wayland-0
sed -i "s|^core=.*|core=$CORE|" $XDG_CONFIG_HOME/kronos/kronos.ini
ulimit -v 8000000
exec kronos-verrou /usr/bin/time -f "rss_max=%MkB" "$EXE" "$@" "$R/Sega - Saturn - redump/Sega Rally Championship (USA).zip"
