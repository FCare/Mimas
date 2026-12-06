#!/bin/bash
# Banc du rendu oracle sur les états de scène du banc matériel.
#
#   tests/oracle/lancer.sh <dossier d'états .etat>... [--jobs J]
#
# Construit `scene` (l'oracle sur un état) et `vdp2ref` (modèle du manuel) dans
# ~/.cache/kronos-oracle/outils, y copie `vdp2sim` (VDP2 de MiSTer simulé, référence prioritaire)
# s'il a été construit par tests/materiel (banc-materiel-build/<copie>/vdp2sim ou VDP2SIM=<chemin>),
# puis compare l'oracle aux deux modèles état par état (scenes.py).
# Les états viennent d'une passe du banc matériel (kronos-run --banc écrit <préfixe>.scene-N.etat).
# Les images sont écrites à côté des états : copier les états hors du dépôt avant.
set -euo pipefail
ici="$(cd "$(dirname "$0")" && pwd)"
depot="$(cd "$ici/../.." && pwd)"
outils="${ORACLE_OUTILS:-$HOME/.cache/kronos-oracle/outils}"
mkdir -p "$outils"
cc -O2 -Wall -o "$outils/scene" "$ici/scene.c" "$depot/yabause/src/core/video/oracle/vdp2_oracle.c" -I"$depot/yabause/src/core/video/oracle"
cc -O2 -o "$outils/vdp2ref" "$depot/tests/materiel/modele/vdp2ref.c"
sim="${VDP2SIM:-}"
[ -z "$sim" ] && sim="$(ls -t "$depot"/banc-materiel-build/*/vdp2sim "$depot"/../../banc-materiel-build/*/vdp2sim 2>/dev/null | head -n 1 || true)"
if [ -n "$sim" ] && [ -x "$sim" ]; then cp "$sim" "$outils/vdp2sim"; else echo "vdp2sim absent : comparaison au seul modèle du manuel (tests/materiel/modele/vdp2_mister/construire.sh)"; fi
exec python3 "$ici/scenes.py" "$outils" "$@"
