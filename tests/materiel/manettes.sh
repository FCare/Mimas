#!/usr/bin/env bash
# Manettes : la tranche SMPC du banc matériel (BANC_TRANCHES=64) jouée avec chaque branchement que le cœur
# libretro sait offrir (manette, manette 3D, volant, souris, rien, adaptateur 6 joueurs). rom/manettes.c lit
# ce qui est branché et le vérifie d'après le manuel du SMPC ; ce script résume les écarts de chaque passe.
#   tests/materiel/manettes.sh [copie]
set -uo pipefail
ici="$(cd "$(dirname "$0")" && pwd)"
depot="$(cd "$ici/../.." && pwd)"
sortie="$depot/banc-materiel-build/$(basename "$(cd "${1:-$depot}" && pwd)")"
code=0
for b in pad,pad 3d,souris volant,aucune souris,3d aucune,volant "pad,pad multitap"; do
  m="${b%% *}"; mt=""; [ "$b" != "$m" ] && mt=1
  echo "=== $m${mt:+ (adaptateur 6 joueurs sur le port 1)}"
  MANETTES="$m" MULTITAP="$mt" BANC_TRANCHES=64 "$ici/lancer.sh" "$@" > /dev/null 2>&1
  r="$sortie/rapport-vulkan.txt"
  grep -E "MANETTE P" "$r" | grep -E "ECART|relevé" || true
  grep -E "MANETTE P" "$r" | grep -q ECART && code=1
  echo "$(grep -c "conforme  MANETTE P" "$r") conformes, $(grep -c "ECART     MANETTE P" "$r") écarts"
done
exit $code
