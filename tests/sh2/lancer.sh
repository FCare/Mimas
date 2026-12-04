#!/bin/bash
# Construit et lance tout le banc de test SH-2.
#
#   tests/sh2/lancer.sh [--enregistrer] [racine des sources] [options du banc...]
#
# 1. Décodage du modèle contre le tableau des codes d'instruction du manuel Hitachi.
# 2. Garde-fou facultatif : le modèle rejoué contre SingleStepTests/sh4, si ce jeu de tests
#    est présent. Il ne sert qu'à détecter une faute de transcription du listing du manuel ;
#    en cas de désaccord, c'est le manuel qui fait foi.
# 3. Interpréteur de Kronos contre le modèle : les 65 536 codes, puis les séquences.
#
# L'interpréteur a des écarts connus avec le modèle (voir LISEZMOI.md). Le banc ne réussit
# donc pas sur « zéro écart » mais sur « rien n'a changé » : l'empreinte de tous les
# résultats doit être celle de reference/empreinte.txt. Si elle diffère, la liste des écarts
# est comparée à reference/ecarts.tsv pour montrer ce qui a bougé.
# --enregistrer : après une correction voulue, enregistre l'empreinte et la liste nouvelles.
# Avec des options du banc (--code, --etats, --graine...), l'empreinte n'est pas comparée.
#
# Variable : SH4_TESTS (clone de https://github.com/SingleStepTests/sh4).
# Code de retour : 0 si tout est conforme à la référence enregistrée, 1 sinon.
set -uo pipefail

ici="$(cd "$(dirname "$0")" && pwd)"
depot="$(cd "$ici/../.." && pwd)"
enregistrer=0
if [ "${1:-}" = "--enregistrer" ]; then enregistrer=1; shift; fi
racine="$(cd "${1:-$depot}" && pwd)"
[ $# -gt 0 ] && shift
sortie="$depot/banc-sh2-build/$(basename "$racine")"
SH4_TESTS="${SH4_TESTS:-$HOME/workspace/saturnVulkan-refs/sh4-tests}"

"$ici/construire.sh" "$racine" "$sortie" || exit 2
echec=0

echo
"$sortie/verif_decodage" || echec=1
if [ -d "$SH4_TESTS" ]; then
  "$sortie/sst_sh4" "$SH4_TESTS" || echec=1
else
  echo "SingleStepTests/sh4 absent ($SH4_TESTS) : garde-fou facultatif sauté."
  echo "  git clone --depth 1 https://github.com/SingleStepTests/sh4.git \"$SH4_TESTS\""
fi
echo
# Le recompilateur dynamique, s'il existe dans cette copie des sources, passe le même banc en
# même temps, dans ses deux modes : tout compiler à la première visite (chaque test passe
# par le code natif), et compiler à la deuxième visite ce que l'interpréteur a décodé (le
# régime de l'émulateur). Les deux doivent donner l'empreinte de l'interpréteur.
dyn=0
if [ $# -eq 0 ] && [ -f "$racine/yabause/src/core/sh2/sh2_kronos/src/sh2dyn.c" ]; then
  dyn=1
  BANC_SH2=dynarec "$sortie/banc" > "$sortie/rapport-dynarec.txt" 2>&1 &
  BANC_SH2=dynarec BANC_DYN_SEUIL=2 "$sortie/banc" > "$sortie/rapport-dynarec-seuil.txt" 2>&1 &
fi
"$sortie/banc" --resume "$sortie/ecarts.tsv" "$@" > "$sortie/rapport.txt"
code=$?   # 1 : écarts sur le pas unique (connus ou non) ; 4 : séquences en écart
wait
tail -n 6 "$sortie/rapport.txt"
echo "Rapport complet : $sortie/rapport.txt"
if [ $# -gt 0 ]; then exit $echec; fi

empreinte="$(tail -n 1 "$sortie/rapport.txt")"
if [ $code -ge 4 ]; then echec=1; echo "Des séquences sont en écart."; fi
if [ $enregistrer -eq 1 ]; then
  mkdir -p "$ici/reference"
  echo "$empreinte" > "$ici/reference/empreinte.txt"
  cp "$sortie/ecarts.tsv" "$ici/reference/ecarts.tsv"
  echo "Référence enregistrée dans tests/sh2/reference."
elif [ "$empreinte" = "$(cat "$ici/reference/empreinte.txt" 2>/dev/null)" ]; then
  echo "Empreinte identique à la référence enregistrée : comportement inchangé."
else
  echec=1
  echo "EMPREINTE DIFFÉRENTE de la référence enregistrée : le comportement a changé."
  echo "Écarts retirés (<) et ajoutés (>) par rapport à la référence (contexte, instruction, champs, nombre) :"
  diff "$ici/reference/ecarts.tsv" "$sortie/ecarts.tsv" | grep '^[<>]' | head -n 60
  echo "(aucune ligne : même liste d'écarts, mais des résultats différents ; comparer les rapports)"
fi
if [ $dyn -eq 1 ]; then
  for r in rapport-dynarec rapport-dynarec-seuil; do
    if [ "$(tail -n 1 "$sortie/$r.txt")" = "$empreinte" ]; then
      echo "Recompilateur dynamique ($r.txt) : même empreinte que l'interpréteur."
    else
      echec=1
      echo "RECOMPILATEUR DYNAMIQUE DIFFÉRENT DE L'INTERPRÉTEUR ($sortie/$r.txt) :"
      tail -n 4 "$sortie/$r.txt"
    fi
  done
fi
exit $echec
