#!/usr/bin/env bash
# Publie master sur https://github.com/FCare/Mimas, sans les sauvegardes d'état dans l'historique
# (mémoire des jeux). Seulement quand Francois le demande (CLAUDE.md).
#
#   outils/publier-github.sh             filtre, vérifie, pousse master et ses fichiers LFS
#   outils/publier-github.sh --a-blanc   filtre et vérifie sans rien pousser
#
# Le filtre redonne toujours les mêmes commits : chaque publication prolonge la précédente (jamais de
# push forcé). Les commits déjà publics dans FCare/Kronos gardent leur numéro.
set -euo pipefail
racine=$(git -C "$(dirname "$0")" rev-parse --show-toplevel)
url=https://github.com/FCare/Mimas.git
copie=${MIMAS_GITHUB:-$HOME/.cache/mimas-github}
motif='\.(mss|kss|jss|yss)$'

rm -rf "$copie"
git clone -q --bare --shared --single-branch --branch master "$racine" "$copie"
git -C "$copie" remote remove origin
mapfile -t kronos < <(git -C "$racine" for-each-ref --format='^%(objectname)' refs/remotes/github | sort -u)
[ ${#kronos[@]} -gt 0 ] || { echo "références du remote github (Kronos) absentes : git fetch github" >&2; exit 1; }
export motif FILTER_BRANCH_SQUELCH_WARNING=1
travail=$(mktemp -d); trap 'rm -rf "$travail"' EXIT
(cd "$copie" && git filter-branch -d "$travail/filtre" --index-filter \
  'git ls-files -z | { grep -zE "$motif" || true; } | xargs -0r git rm -q --cached --' -- master "${kronos[@]}" >/dev/null)
git -C "$copie" update-ref -d refs/original/refs/heads/master

# Vérifications : aucune sauvegarde dans l'historique, et le même arbre que master à part elles.
git -C "$copie" rev-list --objects master > "$travail/objets"
if grep -E "$motif" "$travail/objets"; then echo "sauvegardes encore dans l'historique : rien n'est poussé" >&2; exit 1; fi
if git -C "$copie" diff --name-only "$(git -C "$racine" rev-parse master)" master | grep -vE "$motif"; then
  echo "l'arbre filtré diffère de master : rien n'est poussé" >&2; exit 1; fi
echo "master $(git -C "$racine" rev-parse --short master) -> GitHub $(git -C "$copie" rev-parse --short master)"
[ "${1:-}" = --a-blanc ] && exit 0

# Connexion GitHub de gh, pour ces seules commandes (rien d'écrit dans la configuration de git).
export GIT_CONFIG_COUNT=1 GIT_CONFIG_KEY_0=credential.https://github.com.helper GIT_CONFIG_VALUE_0='!gh auth git-credential'
git -C "$racine" lfs fetch --all caronboulme master
git -C "$racine" lfs push --all "$url" master
git -C "$copie" -c core.hooksPath=/dev/null push "$url" master:master
