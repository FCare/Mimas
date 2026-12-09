# Vérification en commun : une vérification par branche, une file de fusion, des résultats gardés

Demande de Francois (8 décembre 2026) : chaque fil refaisait sa vérification complète (campagne et
banc matériel) sur sa branche, puis la refaisait après chaque rebase dès qu'un autre fil avait
fusionné. Beaucoup de kronos relancés pour rien. Le flux est désormais le suivant.

## 1. Un fil vérifie sa branche une seule fois

Dans son worktree, avant de demander la fusion : `tests/campagne.sh`, `tests/materiel/lancer.sh --tout`,
et les bancs propres à ce qu'il a touché (`tests/sh2`, `tests/scu`...). Un changement voulu est
accepté dans la branche (`tests/campagne.sh --accepter <parties>`, `tests/materiel/lancer.sh --enregistrer`)
et les attendus sont committés avec le code.

- **Pas de rebase pour revérifier.** Que `modernisation` ait bougé entre-temps n'oblige à rien : la
  file de fusion vérifie le résultat de la fusion.
- **L'« avant » d'une comparaison** se prend dans les binaires canoniques de `modernisation`, déjà
  vérifiés par la file : `KRONOS_BIN=$(tests/parties/binaires.py modernisation) tests/campagne.sh`.
  Ces binaires et leurs résultats sont dans le cache : rien n'est rejoué.

## 2. Les fusions passent par une file unique

Quand Francois a donné son accord pour fusionner (la règle ne change pas) :

```bash
outils/fusionner.sh <branche>      # en arrière-plan : peut attendre la vérification en cours
outils/fusionner.sh --etat         # dernier commit vérifié, fusions pas encore vérifiées, verdicts
outils/fusionner.sh --verifier     # vérifier la tête après une fusion faite à la main
```

1. La branche est fusionnée tout de suite dans `modernisation` (dépôt principal, `git merge --no-ff`,
   une fusion à la fois). Conflit : le script annule ; fusionner `modernisation` dans la branche,
   résoudre, committer, relancer. Pas de nouvelle vérification de la branche pour autant.
2. Puis **une seule vérification commune** : campagne complète et banc matériel NTSC et PAL sur la
   tête de `modernisation`, dans un worktree à part (`~/.cache/kronos-fusion/src`, emplacements de
   `kronos-verrou` au nom du fil `fusion`). Une seule à la fois : un fil qui fusionne pendant qu'une
   vérification tourne attend la suivante, qui prend la tête du moment et couvre donc toutes les fusions
   arrivées pendant l'attente. Les fils dont la fusion est déjà couverte reçoivent le verdict sans rien
   relancer.
3. **Écart** : les commits du lot (premier parent de `modernisation` depuis le dernier commit vérifié)
   sont départagés par dichotomie, en ne rejouant que les parties en écart et, s'il le faut, le banc.
   Le verdict nomme la première fusion fautive, les parties en écart et le rapport.

Verdict (code de retour) : 0 vérifié ; 1 écart, fusion fautive nommée ; 2 erreur ou fusion refusée.
Un fil ne nettoie son worktree (`outils/nettoyer-worktree.sh`) qu'après un verdict « vérifié ». Sur
un écart dont sa fusion est la cause, il corrige dans sa branche et repasse par la file (ou, avec
l'accord de Francois, `git revert -m 1 <fusion>`) ; sur un écart causé par une autre fusion, il le
signale et peut nettoyer.

État hors dépôt : `~/.cache/kronos-fusion/` (`verifie` : dernier commit sans écart ; `verdicts/` ;
`journal.txt` ; `campagnes/` : les 10 derniers rapports ; `banc-<commit>.txt`). Le worktree `src` y
reste d'une vérification à l'autre (compilation incrémentale), comme `~/.cache/kronos-campagne/reference-src`.

## 3. Rien n'est rejoué deux fois

**Binaires canoniques** (`tests/parties/binaires.py`). Deux compilations des mêmes sources dans deux
worktrees ne donnent pas les mêmes octets (chemins dans les infos de débogage). La « clé des sources »
est l'arbre git de `CMakeLists.txt`, `yabause/` et `frontend/` plus les réglages de compilation de
`CMakeCache.txt` (type, drapeaux, compilateurs) ; les binaires d'une clé sont rangés une fois dans
`~/.cache/kronos-campagne/binaires/src-<clé>` (40 gardés, les plus récemment utilisés). Quand
`tests/campagne.sh` ou `tests/materiel/lancer.sh` vient de compiler des sources sans modification
non commitée, c'est cette copie qui tourne. Un commit qui ne touche que `tests/`, `docs/` ou `outils/`
(attendus acceptés, documentation) garde donc les mêmes binaires.

**Résultats gardés par empreinte des binaires** (sha256 de `kronos-run` et `kronos_libretro.so`) :

- campagne : `~/.cache/kronos-campagne/resultats/<empreinte>/<partie>-<clé des entrées>/` (empreintes
  par image clé et captures d'un rejeu allé au bout). Clé des entrées : fichiers de la partie hors
  `attendu.txt`, disque, BIOS, variables `KRONOS_*` qui touchent l'émulation. La comparaison aux
  attendus est refaite à chaque fois ; seul le rejeu est évité. Un écart n'est pas gardé (son analyse
  rejoue la fenêtre de toute façon). `--accepter` reprend aussi un rejeu gardé.
- banc matériel : `~/.cache/kronos-banc/<clé>/` (`<passe>.tsv` et rapport) ; clé : binaires, sources
  du disque de test et de ses modèles (`tests/materiel` hors références et `.md`, oracle), passe
  (NTSC/PAL, cartouche, manettes), variables `KRONOS_*`, et contenu de la mémoire de sauvegarde de
  la copie (`sauvegardes-<passe>`, qui persiste d'une passe à l'autre ; un résultat repris du cache la
  remet dans l'état où la passe l'aurait laissée). La toute première passe d'une copie diffère de la
  référence (`BUP PERSISTANCE : PREMIER LANCEMENT`) : c'est normal, la deuxième est la bonne ; la
  file de fusion fait une passe d'amorçage dans sa copie. Le rapport du banc compare les scènes avec
  `BANC_TRAVAUX` processus (2 par défaut) dans un emplacement de `kronos-verrou`. Jamais avec `ORACLE=1`.
- 21 jours sans usage : effacé. `--sans-cache` / `KRONOS_SANS_CACHE=1` (campagne) et
  `BANC_SANS_CACHE=1` (banc) pour rejouer quand même (soupçon de non-déterminisme, disque changé).

Limites connues : un fichier source non suivi n'entre pas dans la clé des sources (l'ajouter à git
avant de vérifier) ; une mise à jour du compilateur sans changement de son chemin non plus ; le
disque et le BIOS sont supposés ne pas changer sous le même chemin.

## Quota par projet de `kronos-verrou`

Consigne de Francois (8 décembre 2026, soir) : tous les fils de la mise au point de Kronos se
partagent **4 emplacements** ; chaque autre projet qui lance kronos (portages Wipeout, Full
Throttle...) en a **2**. Le projet est le dépôt git d'où l'on lance (tous les worktrees de
`kronos-claude` comptent ensemble), ou `KRONOS_PROJET`. Une place libérée va au projet qui en
tient le moins, puis au fil de ce projet qui en tient le moins. Les quotas sont écrits dans
`outils/kronos-verrou` (copie installée : `install -m 755 outils/kronos-verrou ~/.local/bin/`).

