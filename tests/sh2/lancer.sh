#!/bin/bash
# Construit et lance tout le banc de test SH-2.
#
#   tests/sh2/lancer.sh [--enregistrer] [racine des sources] [options du banc...]
#
# 1. Modèle de référence contre SingleStepTests/sh4 (si le jeu de tests est présent).
# 2. Décodage du modèle contre la table de Mednafen (si les sources de Mednafen sont là).
# 3. Interpréteur de Kronos contre le modèle : les 65 536 codes, puis les séquences.
#
# L'interpréteur a des écarts connus avec le modèle (voir LISEZMOI.md). Le banc ne réussit
# donc pas sur « zéro écart » mais sur « rien n'a changé » : l'empreinte de tous les
# résultats doit être celle de reference/empreinte.txt. Si elle diffère, la liste des écarts
# est comparée à reference/ecarts.tsv pour montrer ce qui a bougé.
# --enregistrer : après une correction voulue, enregistre l'empreinte et la liste nouvelles.
# Avec des options du banc (--code, --etats, --graine...), l'empreinte n'est pas comparée.
#
# Variables : SH4_TESTS (clone de https://github.com/SingleStepTests/sh4),
#             MEDNAFEN_SS (dossier src/ss de Mednafen).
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
MEDNAFEN_SS="${MEDNAFEN_SS:-$HOME/workspace/mednafen-git/src/ss}"

"$ici/construire.sh" "$racine" "$sortie" || exit 2
echec=0

echo
if [ -d "$SH4_TESTS" ]; then
  "$sortie/sst_sh4" "$SH4_TESTS" || echec=1
else
  echo "SingleStepTests/sh4 absent ($SH4_TESTS) : validation du modèle sautée."
  echo "  git clone --depth 1 https://github.com/SingleStepTests/sh4.git \"$SH4_TESTS\""
fi
if [ -f "$MEDNAFEN_SS/sh7095_idecodetab.inc" ]; then
  "$sortie/verif_decodage" "$MEDNAFEN_SS/sh7095_idecodetab.inc" || echec=1
else
  echo "Sources de Mednafen absentes ($MEDNAFEN_SS) : vérification du décodage sautée."
fi

echo
"$sortie/banc" --resume "$sortie/ecarts.tsv" "$@" > "$sortie/rapport.txt"
code=$?   # 1 : écarts sur le pas unique (connus ou non) ; 4 : séquences en écart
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
exit $echec
