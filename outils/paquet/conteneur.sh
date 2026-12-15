#!/bin/bash
# Construit le paquet .deb de Kronos dans des conteneurs Docker d'Ubuntu plus anciennes, pour
# qu'il s'installe aussi sur elles (un .deb compilé sur une Ubuntu exige sa libc ou plus récente).
#
#   outils/paquet/conteneur.sh [--sortie <dossier>] [--propre] [version Ubuntu...]   (défaut : 22.04 24.04)
#
# Pour chaque version : image kronos-paquet:<version> (outils/paquet/conteneur/Dockerfile), puis
# outils/paquet/deb.sh dans le conteneur, sous l'utilisateur courant, sources en lecture seule.
# Compilations dans ~/.cache/kronos-paquet/build-ubuntu<version> (gardées pour les appels suivants,
# --propre les vide) ; paquets dans ~/.cache/kronos-paquet (ou --sortie), nommés
# kronos_<version>~ubuntu<version>_<arch>.deb.
set -euo pipefail
ici=$(cd "$(dirname "$0")" && pwd)
racine=$(cd "$ici/../.." && pwd)
# dossier .git commun (un worktree pointe vers lui) : monté aussi, au même chemin
commun=$(cd "$racine" && cd "$(git rev-parse --git-common-dir)" && pwd)
cache="$HOME/.cache/kronos-paquet"
sortie="$cache"
propre=()
versions=()
while [ $# -gt 0 ]; do
  case "$1" in
    --sortie) sortie=$(mkdir -p "$2" && cd "$2" && pwd); shift 2 ;;
    --propre) propre=(--propre); shift ;;
    -h|--help) sed -n '2,12p' "$0"; exit 0 ;;
    -*) echo "argument inconnu : $1" >&2; exit 2 ;;
    *) versions+=("$1"); shift ;;
  esac
done
[ ${#versions[@]} -gt 0 ] || versions=(22.04 24.04)
command -v docker >/dev/null || { echo "docker manquant" >&2; exit 1; }
mkdir -p "$cache" "$sortie"

echec=0
for v in "${versions[@]}"; do
  echo "== Ubuntu $v"
  docker build -q --build-arg UBUNTU="$v" -t "kronos-paquet:$v" "$ici/conteneur" >/dev/null
  build="$cache/build-ubuntu$v"
  mkdir -p "$build"
  if ! docker run --rm -u "$(id -u):$(id -g)" -e HOME=/tmp \
       -e GIT_CONFIG_COUNT=1 -e GIT_CONFIG_KEY_0=safe.directory -e GIT_CONFIG_VALUE_0='*' \
       -v "$racine:$racine:ro" -v "$commun:$commun:ro" -v "$build:$build" -v "$sortie:$sortie" \
       "kronos-paquet:$v" "$racine/outils/paquet/deb.sh" --build "$build" --sortie "$sortie" "${propre[@]}"; then
    echo "!! échec sur Ubuntu $v" >&2
    echec=1
  fi
done
exit $echec
