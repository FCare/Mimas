#!/bin/sh
# Écrit l'en-tête C qui identifie le build : commit, arbre sale ou non, empreinte des
# modifications. Appelé à CHAQUE compilation (cible CMake kronos_git_info, règle du
# Makefile libretro) ; le fichier n'est réécrit que si son contenu change, pour ne pas
# recompiler pour rien.
#   usage : outils/git-info.sh <fichier de sortie>
# « Sale » ne regarde que ce qui entre dans le binaire (yabause/, frontend/, CMakeLists.txt) :
# modifier la documentation ou les tests ne change pas l'émulateur. L'empreinte couvre le
# diff des fichiers suivis et le contenu des fichiers non suivis de ces dossiers.
set -u
out="$1"
racine=$(cd "$(dirname "$0")/.." && pwd)
cd "$racine" || exit 1
champ="yabause frontend CMakeLists.txt"
hash=$(git rev-parse HEAD 2>/dev/null) || hash=""
if [ -n "$hash" ]; then
  branche=$(git rev-parse --abbrev-ref HEAD 2>/dev/null | cut -c1-31)
  date=$(git log -1 --format=%ct 2>/dev/null)
  etat=$(git status --porcelain -- $champ 2>/dev/null)
  if [ -n "$etat" ]; then
    sale=1
    # sha1 du diff suivi + des fichiers non suivis (nom et contenu) ; 16 premiers chiffres
    diff=$( { git diff HEAD -- $champ; git ls-files --others --exclude-standard -- $champ | LC_ALL=C sort | while IFS= read -r f; do
              printf '%s ' "$f"; git hash-object -- "$f"; done; } | git hash-object --stdin | cut -c1-16)
  else
    sale=0
    diff=0000000000000000
  fi
else
  # hors dépôt git (archive de sources) : inconnu
  hash=0000000000000000000000000000000000000000
  branche=""; date=0; sale=1; diff=0000000000000000
fi
octets=$(printf '%s' "$hash" | sed 's/../0x&,/g')
tmp="$out.tmp.$$"
mkdir -p "$(dirname "$out")"
cat > "$tmp" <<FIN
/* Généré par outils/git-info.sh à chaque compilation : ne pas modifier. */
#define KRONOS_GIT_HASH "$hash"
#define KRONOS_GIT_HASH_BYTES { $octets }
#define KRONOS_GIT_DIRTY $sale
#define KRONOS_GIT_DIFF_HASH 0x${diff}ull
#define KRONOS_GIT_BRANCH "$branche"
#define KRONOS_GIT_DATE ${date:-0}u
FIN
if cmp -s "$tmp" "$out"; then rm -f "$tmp"; else mv "$tmp" "$out"; fi
