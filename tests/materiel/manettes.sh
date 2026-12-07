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
for b in pad,pad 3d,souris volant,aucune souris,3d aucune,volant "pad,pad multitap" "3d,3d,3d,3d,3d,3d,3d,3d,3d,3d,3d,3d multitap2"; do
  m="${b%% *}"; mt=""; [ "$b" != "$m" ] && mt=1; [ "${b##* }" = multitap2 ] && mt=2
  echo "=== $m${mt:+ (adaptateur 6 joueurs : $mt)}"
  MANETTES="$m" MULTITAP="$mt" BANC_TRANCHES=64 "$ici/lancer.sh" "$@" > /dev/null 2>&1
  r="$sortie/rapport-vulkan.txt"
  grep -E "MANETTE |MULTI P|INTBACK (255|15 |ARRET|APRES)" "$r" | grep -E "ECART|relevé" || true
  grep -E "MANETTE |MULTI P|INTBACK (255|15 |ARRET|APRES)" "$r" | grep -q ECART && code=1
  echo "$(grep -cE "conforme  (MANETTE |MULTI P|INTBACK (255|15 |ARRET|APRES))" "$r") conformes, $(grep -cE "ECART     (MANETTE |MULTI P|INTBACK (255|15 |ARRET|APRES))" "$r") écarts"
done
exit $code
