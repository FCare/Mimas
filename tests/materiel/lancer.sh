#!/bin/bash
# Construit le disque de test et le fait tourner dans Kronos.
#
#   tests/materiel/lancer.sh [--enregistrer] [--pal] [racine des sources]
#   (--vulkan est accepté et sans effet : le rendu Vulkan est le seul)
#   tests/materiel/lancer.sh --tout [--enregistrer] [racine]   passes NTSC et PAL en parallèle (deux emplacements)
#
# --pal : disque en zone E (console PAL) ; référence reference/resultats-<rendu>-pal.tsv.
#
# Le banc réussit si les résultats sont ceux de la référence enregistrée
# (reference/resultats-<rendu>.tsv) : les écarts connus de Kronos avec la doc y figurent, on
# vérifie que rien n'a bougé. --enregistrer : après une correction voulue.
# Le rapport complet (avec les zones du tampon d'image en écart) est dans
# banc-materiel-build/<copie>/rapport-<rendu>.txt.
# Code de retour : 0 conforme à la référence, 1 différent, 2 construction, 3 le programme n'a pas fini.
#
# Compile d'abord <racine>/build (BANC_SANS_COMPILER=1 pour s'en passer). Sur des sources sans
# modification, ce sont les binaires canoniques de ces sources qui tournent (tests/parties/binaires.py).
# Résultat gardé dans ~/.cache/kronos-banc/<clé> : mêmes binaires (sha256), mêmes sources du banc,
# même passe (NTSC/PAL, cartouche, manettes) => pas de nouvelle passe. BANC_SANS_CACHE=1 pour rejouer ;
# jamais de cache avec ORACLE=1.
# ORACLE=1 : pendant la passe, chaque image composée est aussi rendue par l'oracle et comparée au
# point près (KRONOS_ORACLE, docs/RENDU_ORACLE.md) ; journal dans <sortie>/oracle-<rendu>/oracle.log.
set -uo pipefail
ici="$(cd "$(dirname "$0")" && pwd)"
depot="$(cd "$ici/../.." && pwd)"
if [ "${1:-}" = "--tout" ]; then
  # compile une fois, puis les deux passes en même temps, chacune dans un emplacement commun ; le
  # disque n'est construit que par la première passe absente du cache (l'autre attend dessus)
  shift
  r="$depot"; [ $# -gt 0 ] && [ -d "${@: -1}" ] && r="$(cd "${@: -1}" && pwd)"
  if [ -z "${BANC_SANS_COMPILER:-}" ]; then cmake --build "$r/build" > /dev/null || { echo "erreur : compilation de $r/build"; exit 2; }; fi
  mkdir -p "$depot/banc-materiel-build/$(basename "$r")"
  export BANC_SANS_COMPILER=1 BANC_JETON="$$-$(date +%s%N)"
  "$0" "$@" > "$depot/banc-materiel-build/sortie-ntsc.txt" 2>&1 & p1=$!
  "$0" --pal "$@" > "$depot/banc-materiel-build/sortie-pal.txt" 2>&1 & p2=$!
  wait $p1; c1=$?; wait $p2; c2=$?
  echo "=== NTSC"; cat "$depot/banc-materiel-build/sortie-ntsc.txt"
  echo "=== PAL"; cat "$depot/banc-materiel-build/sortie-pal.txt"
  [ $c1 -ne 0 ] && exit $c1; exit $c2
fi
enregistrer=0; rendu=vulkan; opt="--vulkan"; pal=""; disque=banc.cue
# CARTOUCHE=<valeur de kronos_addon_cartridge> : autre cartouche (rom/cartouche.c s'adapte à son identifiant)
# par défaut, la cartouche de sauvegarde de 512 Ko (valeur par défaut du cœur libretro)
opt="$opt --option kronos_addon_cartridge=${CARTOUCHE:-512K_backup_ram}"
# MANETTES=<p1>,<p2> (pad, 3d, volant, souris, aucune) (liste jusqu'à 12 ports), MULTITAP=1 (adaptateur 6 joueurs sur le port 1) ou 2 (sur les deux) :
# autres branchements (rom/manettes.c lit ce qui est branché ; tests/materiel/manettes.sh les joue tous)
[ -n "${MANETTES:-}" ] && opt="$opt --manettes $MANETTES"   # ports 0 à 11 dans l'ordre
[ -n "${MULTITAP:-}" ] && opt="$opt --option kronos_multitap_port1=enabled"
[ "${MULTITAP:-}" = 2 ] && opt="$opt --option kronos_multitap_port2=enabled"   # MULTITAP=2 : un adaptateur sur chaque port
while [ "${1:-}" = "--enregistrer" ] || [ "${1:-}" = "--vulkan" ] || [ "${1:-}" = "--pal" ]; do
  [ "$1" = "--enregistrer" ] && enregistrer=1
  [ "$1" = "--pal" ] && { pal="-pal"; disque=banc-pal.cue; }
  shift
done
rendu="$rendu$pal"
racine="$(cd "${1:-$depot}" && pwd)"
sortie="$depot/banc-materiel-build/$(basename "$racine")"
BIOS="${BIOS:-/run/media/francois/Archives/Saturn/Sega Saturn BIOS v1.01 (multinorm).bin}"
if [ -z "${BANC_SANS_COMPILER:-}" ]; then cmake --build "$racine/build" > /dev/null || { echo "erreur : compilation de $racine/build"; exit 2; }; fi
run="$racine/build/frontend/kronos-run"; so="$racine/build/yabause/src/libretro/kronos_libretro.so"
canon=$(python3 "$depot/tests/parties/binaires.py" --adopter "$racine")
[ -n "$canon" ] && { run="$canon/kronos-run"; so="$canon/kronos_libretro.so"; }

# Clé du résultat : binaires, sources du disque de test et de son modèle, passe, environnement.
cache=""
if [ -z "${ORACLE:-}" ] && [ -z "${BANC_SANS_CACHE:-}" ] && [ -f "$run" ] && [ -f "$so" ]; then
  cle=$( {
    if [ -n "$canon" ]; then python3 "$depot/tests/parties/binaires.py" --empreinte "$canon"; else sha256sum "$run" "$so" | cut -c1-64; fi
    (cd "$ici" && find . -type f ! -path './reference/*' ! -name '*.md' ! -path '*__pycache__*' -print0 | sort -z | xargs -0 sha256sum)
    sha256sum "$depot/tests/oracle/scene.c" "$depot"/yabause/src/core/video/oracle/* 2>/dev/null | cut -c1-64
    echo "$rendu|$opt|${BANC_TRANCHES:-}|$BIOS"
    # la mémoire de sauvegarde persiste d'une passe à l'autre (test BUP PERSISTANCE : la toute
    # première passe d'une copie diffère de la référence) : son contenu fait partie des entrées
    (cd "$sortie/sauvegardes-$rendu" 2>/dev/null && sha256sum ./* 2>/dev/null)
    env | grep -E '^(KRONOS_|V1X_)' | grep -vE '^KRONOS_(BIN|MEM|FIL|EMPLACEMENTS|COMPILE|SANS_CACHE)=' | sort
  } | sha256sum | cut -c1-16)
  cache="$HOME/.cache/kronos-banc/$cle"
fi
if [ -n "$cache" ] && [ -f "$cache/$rendu.tsv" ]; then
  echo "Résultat gardé (mêmes binaires, mêmes sources du banc) : $cache"
  touch "$cache"
  mkdir -p "$sortie"
  cp "$cache/$rendu.tsv" "$cache/rapport-$rendu.txt" "$sortie/"
  # mémoire de sauvegarde telle que la passe l'aurait laissée
  [ -d "$cache/sauvegardes" ] && { rm -rf "$sortie/sauvegardes-$rendu"; cp -r "$cache/sauvegardes" "$sortie/sauvegardes-$rendu"; }
  code=0
else
if [ -n "${BANC_JETON:-}" ]; then
  # passes de --tout : un seul construit le disque, l'autre attend puis s'en sert
  exec 7>>"$sortie/.construction.lock"; flock 7
  if [ "$(cat "$sortie/.construit" 2>/dev/null)" != "$BANC_JETON" ]; then
    "$ici/construire.sh" "$sortie" || exit 2
    echo "$BANC_JETON" > "$sortie/.construit"
  fi
  exec 7>&-
else
  "$ici/construire.sh" "$sortie" || exit 2
fi
# Un emplacement de campagne (outils/kronos-verrou, installé dans ~/.local/bin) pour ce kronos-run.
verrou=(kronos-verrou); { [ -n "${BANC_SANS_VERROU:-}" ] || ! command -v kronos-verrou >/dev/null; } && verrou=()
rm -f "$sortie/$rendu".scene-* "$sortie/$rendu.bin"
oracle=()
if [ -n "${ORACLE:-}" ]; then rm -rf "$sortie/oracle-$rendu"; oracle=(env KRONOS_ORACLE="$sortie/oracle-$rendu"); fi
"${verrou[@]}" "${oracle[@]}" "$run" --quiet $opt \
  --core "$so" --bios "$BIOS" \
  --disc "$sortie/$disque" --frames 60000 --option kronos_usecache=enabled --sauvegardes "$sortie/sauvegardes-$rendu" --banc "$sortie/$rendu" 2>&1 | grep -v "stvbios\|^[0-9]* images"
# pas de bloc de résultats : kronos-run s'est arrêté net (plantage de l'émulateur)
[ -f "$sortie/$rendu.bin" ] || { echo "kronos-run n'a pas écrit de résultats (arrêt brutal de l'émulateur ?)"; exit 3; }
# le rapport compare les scènes en parallèle (BANC_TRAVAUX, 2 par défaut) : dans un emplacement du verrou, comme un kronos
"${verrou[@]}" python3 "$ici/outils/rapport.py" "$sortie/$rendu.bin" --releves --scenes "$sortie/$rendu" --modele "$sortie/vdp2ref" --tsv "$sortie/$rendu.tsv" > "$sortie/rapport-$rendu.txt"
code=$?
if [ $code -eq 0 ] && [ -n "$cache" ]; then
  mkdir -p "$cache.$$" && cp "$sortie/rapport-$rendu.txt" "$sortie/$rendu.tsv" "$cache.$$/" &&
    cp -r "$sortie/sauvegardes-$rendu" "$cache.$$/sauvegardes" && { mv -T "$cache.$$" "$cache" 2>/dev/null || rm -rf "$cache.$$"; }
  find "$HOME/.cache/kronos-banc" -mindepth 1 -maxdepth 1 -type d -mtime +21 -exec rm -rf {} + 2>/dev/null
fi
fi
grep -E "ECART|relevé " "$sortie/rapport-$rendu.txt" | grep -v "^[A-Z0-9 ]* : zone"
tail -n 1 "$sortie/rapport-$rendu.txt"
echo "Rapport complet : $sortie/rapport-$rendu.txt"
[ -n "${ORACLE:-}" ] && { echo "Oracle : $(tail -n 1 "$sortie/oracle-$rendu/oracle.log" 2>/dev/null)"; echo "Journal de l'oracle : $sortie/oracle-$rendu/oracle.log"; }
[ $code -ne 0 ] && exit 3
ref="$ici/reference/resultats-$rendu.tsv"
if [ $enregistrer -eq 1 ]; then
  python3 "$ici/outils/reference.py" enregistrer "$sortie/$rendu.tsv" "$ref"; echo "Référence enregistrée : $ref"
elif python3 "$ici/outils/reference.py" comparer "$sortie/$rendu.tsv" "$ref" > "$sortie/differences-$rendu.txt"; then
  echo "Résultats identiques à la référence enregistrée."
else
  echo "RÉSULTATS DIFFÉRENTS de la référence (< référence, > obtenu) :"
  head -n 60 "$sortie/differences-$rendu.txt"
  exit 1
fi
