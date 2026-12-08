#!/usr/bin/env bash
# Nettoyage d'un worktree à la fin d'un fil de travail.
#
#   outils/nettoyer-worktree.sh --liste             état de tous les worktrees (taille, fusion, modifications)
#   outils/nettoyer-worktree.sh <worktree>          supprime le worktree et sa branche, si tout est dans modernisation
#   outils/nettoyer-worktree.sh --build <worktree>  ne supprime que ses dossiers de compilation (*build*)
#
# Refuse de supprimer un worktree :
#   - dont un commit n'a pas d'équivalent dans modernisation (git cherry) ;
#   - qui a des modifications de fichiers suivis non commitées ;
#   - où tourne encore un processus.
# Les fichiers non suivis (captures, __pycache__...) sont supprimés avec le worktree.
set -u
cible=modernisation
depot=$(git -C "$(dirname "$0")" rev-parse --path-format=absolute --git-common-dir) || exit 2
depot=$(dirname "$depot")

etat() {  # <chemin> -> "commits_absents modifs"
  local h; h=$(git -C "$1" rev-parse HEAD) || return 1
  echo "$(git -C "$depot" cherry "$cible" "$h" | grep -c '^+') $(git -C "$1" status --porcelain --untracked-files=no | wc -l)"
}

occupe() {  # processus dont le dossier courant est dans <chemin>
  local a; a=$(realpath "$1")
  for p in /proc/[0-9]*; do
    [[ "$(readlink "$p/cwd" 2>/dev/null)" == "$a"* ]] && { echo "${p#/proc/} $(cat "$p/comm" 2>/dev/null)"; }
  done
}

case "${1:-}" in
--liste)
  printf '%-8s %-8s %-9s %-7s %-28s %s\n' Mo build absents modifs branche chemin
  git -C "$depot" worktree list --porcelain | awk '/^worktree /{p=$2} /^branch /{b=$2} /^detached/{b="(détaché)"} /^$/{print p"\t"b; b=""}' |
  tail -n +2 | while IFS=$'\t' read -r p b; do
    read -r abs mod < <(etat "$p")
    tot=$(du -sm "$p" 2>/dev/null | cut -f1)
    bld=$(find "$p" -maxdepth 1 -type d -name '*build*' -exec du -sm {} + 2>/dev/null | awk '{s+=$1}END{print s+0}')
    printf '%-8s %-8s %-9s %-7s %-28s %s\n' "$tot" "$bld" "$abs" "$mod" "${b#refs/heads/}" "$p"
  done
  echo "absents : commits sans équivalent dans $cible ; modifs : fichiers suivis modifiés"
  ;;
--build)
  [ -d "${2:-}" ] || { echo "usage : $0 --build <worktree>" >&2; exit 2; }
  [ "$(realpath "$2")" = "$depot" ] && { echo "refus : c'est le dépôt principal" >&2; exit 1; }
  find "$2" -maxdepth 1 -type d -name '*build*' -print -exec rm -rf {} +
  ;;
''|-h|--help)
  sed -n '2,13p' "$0"; exit 2 ;;
*)
  p=$1
  [ -d "$p" ] || { echo "pas de dossier $p" >&2; exit 2; }
  [ "$(realpath "$p")" = "$depot" ] && { echo "refus : c'est le dépôt principal" >&2; exit 1; }
  read -r abs mod < <(etat "$p") || exit 2
  b=$(git -C "$p" symbolic-ref --quiet --short HEAD)
  if [ "$abs" != 0 ]; then echo "refus : $abs commit(s) absents de $cible :"; git -C "$depot" cherry -v "$cible" "$(git -C "$p" rev-parse HEAD)" | grep '^+'; exit 1; fi
  if [ "$mod" != 0 ]; then echo "refus : modifications non commitées :"; git -C "$p" status --short --untracked-files=no; exit 1; fi
  o=$(occupe "$p"); if [ -n "$o" ]; then echo "refus : processus en cours dans $p :"; echo "$o"; exit 1; fi
  git -C "$depot" worktree remove --force "$p" || exit 1
  echo "worktree supprimé : $p"
  # branche : -D car un contenu repris par cherry-pick ou squash n'est pas « fusionné » pour git branch -d
  if [ -n "$b" ] && [ "$b" != "$cible" ]; then git -C "$depot" branch -D "$b" && echo "branche supprimée : $b"; fi
  ;;
esac
