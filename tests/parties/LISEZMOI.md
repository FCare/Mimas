# Campagne de non-régression par parties rejouées

Mimas est déterministe : une partie jouée une fois (appuis manette image par image, état de
départ, disque) se rejoue à l'identique sans fenêtre et sans limite de vitesse. La campagne
rejoue toutes les parties de ce dossier et compare des empreintes à des attendus versionnés.

```bash
tests/campagne.sh                      # tout : compile, rejoue, compare, rapport ; code 0 / 1 (régression) / 2 (erreur)
tests/campagne.sh nights daytona       # seulement ces parties
tests/campagne.sh --accepter [partie...]   # changement voulu : rejoue en entier et remplace attendu.txt (à committer)
tests/campagne.sh --sans-compiler      # binaires de build/ tels quels (ou MIMAS_BIN=<dossier>)
tests/campagne.sh --parallele N        # parties en même temps (défaut : mémoire libre / 4 Go, au plus 8)
tests/campagne.sh --sans-cache         # rejouer même les parties déjà jouées par ces binaires
MIMAS_BIN=$(tests/parties/binaires.py modernisation) tests/campagne.sh   # « avant » : binaires de modernisation
```

**Résultats gardés.** Une partie déjà jouée en entier par les mêmes binaires (empreinte sha256) avec
les mêmes entrées (fichiers de la partie hors attendus, disque, variables `MIMAS_*`) n'est pas
rejouée : ses empreintes sont reprises de `~/.cache/mimas-campagne/resultats` et comparées aux
attendus du moment (statut suivi de « résultat gardé » dans le rapport). Après compilation de sources
sans modification, la campagne utilise les binaires canoniques de ces sources (`binaires.py`), si
bien qu'un autre worktree au même état profite des mêmes résultats. Détail et file de fusion :
`docs/modernisation/VERIFICATION.md`. `resultats.json` dans le dossier de sortie donne les statuts.

Quinze parties (neuf de 6000 images, plus `rayman-start`, `akumajou-demarrage`, `konami-antiques-menu`, `aquazone-chargement`, `world-heroes-selection` et `yuno-intro`) : 1 min 25 s sur la machine de Francois quand elles passent,
4 à 5 min avec l'analyse de huit écarts et la reconstruction des binaires de référence.

Résultats hors dépôt : `~/.cache/mimas-campagne/<date>/rapport.html` (lien `dernier`, les 10
dernières campagnes sont gardées). Pas dans `/tmp`, qui est en RAM.

## Ce qui est comparé

`mimas-run --partie` écrit une ligne par image clé (toutes les `cle` images, 60 par défaut) :
l'enchaînement des empreintes de chaque image affichée et du son de chaque image depuis la clé
précédente, puis l'état émulé par section (`SYS`, `MEM`, `MSH2`, `SCSP`, `VDP1`...). Avec
`--attendus`, il s'arrête à la première image clé qui diffère : c'est le garde-fou d'une partie
désynchronisée (gel, boucle), compté en images et non en temps.

En cas d'écart, la campagne rejoue la fenêtre entre la dernière image clé identique et la
première différente, avec les binaires actuels et ceux qui ont produit les attendus, en relevant
image, son et état à chaque image (`mimas-run --fenetre A B`). Le rapport donne :

- la **première image en écart** (état, image ou son) et les sections qui diffèrent ;
- le premier écran différent (l'état peut diverger plus tôt sans se voir) ;
- une planche : référence en haut, actuel au milieu, différence en rouge en bas ;
- deux extraits WAV (référence, actuel) d'une demi-seconde avant à une seconde après.
- des sauvegardes d'état : `etat-<K0>-*.mss` à la dernière image clé identique (même état pour les
  deux binaires : point de départ pour déboguer, `mimas-run --state-load`), et `etat-<F>-reference.mss`
  / `etat-<F>-actuel.mss` à la première image en écart, à comparer avec `outils/mss.py diff`.

Les binaires de référence sont cherchés dans `~/.cache/mimas-campagne/binaires/<commit>` (rangés
à chaque `--accepter`), puis parmi les binaires canoniques, sinon reconstruits depuis le commit noté
dans `attendu.txt` (`binaires.py`, copie de travail `~/.cache/mimas-campagne/reference-src`, un fil
à la fois, quelques minutes la première fois). Des attendus acceptés
sur un arbre modifié ne se reconstruisent pas : seule l'image clé en écart est alors donnée.
Accepter de préférence sur un arbre commité.

## Une partie

Un dossier par partie : `partie.txt` (format décrit dans `frontend/host/partie.h`), l'état de départ
s'il y en a un (`depart.mss`), et `attendu.txt`. `depart.mss` contient la mémoire du jeu : il n'est **jamais
dans le dépôt** (`.gitignore`), mais dans `~/workspace/mimas-etats/<partie>/` (`MIMAS_ETATS=` pour un autre
dossier), que la campagne relie d'elle-même. Sans lui, la partie est en « erreur ». Le reste est dans git ; une partie sans `attendu.txt`
est signalée « nouveau » et ne fait pas échouer la campagne.

Les huit jeux de référence (`nights`, `daytona`, ...) sont pour l'instant des parties programmées
(`programmer.py` : Start pour passer le démarrage, A et C dans les menus, puis directions et
boutons ; B tenu dans les jeux de course). `nights-depart-mss` part d'un état sauvé en plein jeu.
`rayman-start` est la première vraie partie, jouée par Francois avec F9 (8 décembre 2026) : START sur
l'écran titre de Rayman (Europe), qui écrit IREG0 = 40H juste après la commande INTBACK.
`konami-antiques-menu` (F9 de Francois, 8 décembre 2026) : écran titre puis menu des jeux de Konami
Antiques MSX Collection Ultra Pack (Japon), cadre jaune descendu ligne à ligne ; NBG0 et NBG1 en bitmap
1024 x 512 qui débordent dans la banque de l'autre (cycles d'accès par banque).
`yuno-intro` (F9 de Francois, 8 décembre 2026) : film de l'intro de YU-NO (Japon), 1899 images sans
manette. Le film est un sprite VDP1 dont le SH-2 réécrit la texture pendant le tracé : déchiré (bande de
l'image suivante en haut) tant qu'un accès du processeur n'arrêtait pas le tracé (vdp1.c,
`Vdp1AccesProcesseur`). Images 1311 à 1337 : vol au-dessus des montagnes, à comparer à Mednafen.
`burning-rangers` (programmée, 9 décembre 2026, demande de Francois) : allumage, film, puis Start et A
en alternance jusqu'à l'entraînement (images 12000 et 15000 en jeu) ; le jeu boucle sa liste du VDP1 par un
saut vers l'adresse 0 (`CmdListInLoop`, vdp1.c). Attendus pris avant le retrait du plafond de 2048
commandes (4cda44a8a).
Elles seront remplacées par de vraies parties.

**Attention** : un MSS de départ dépend du format de sauvegarde. Si une section change de version
sans lecture des anciennes, la partie ne se charge plus (statut « erreur ») : il faut alors la
réenregistrer, ou faire partir la partie de l'allumage.

## Que faire d'un résultat

Ouvrir `~/.cache/mimas-campagne/dernier/rapport.html`. Une ligne par partie, avec son statut :

- **identique** : rien à faire.
- **divergence** (code 1) : lire la première image en écart et les sections qui diffèrent, regarder
  la planche et écouter les extraits.
  - Changement voulu (correction montrée à Francois, avant/après) : committer le code, puis
    `tests/campagne.sh --accepter <partie...>` et committer les `attendu.txt`. Accepter sur un arbre
    commité, sinon la référence ne pourra pas être reconstruite plus tard.
  - Régression : partir de `etat-<K0>-*.mss` (dernière image clé identique) avec
    `mimas-run --state-load`, et comparer les deux états de la première image en écart :
    `outils/mss.py diff etat-<F>-reference.mss etat-<F>-actuel.mss`.
- **nouveau** : partie sans attendus, lancer `tests/campagne.sh --accepter <partie>`.
- **erreur** (code 2) : disque ou état de départ introuvable, partie illisible ou mimas-run planté ; le journal est
  dans `<partie>/mimas-run.log` du dossier de résultats.

## Ajouter un jeu en y jouant

1. Lancer le jeu dans l'interface, depuis le dossier du dépôt :
   ```bash
   build/frontend/mimas "<chemin du disque>"
   ```
   Le disque peut être n'importe où : F9 note son chemin complet dans `partie.txt`, et la campagne
   le relit là (il doit donc y rester). Un nom sans chemin désigne une archive du dossier redump.
2. Aller jusqu'à l'endroit qui intéresse (on peut aussi partir de l'allumage), puis appuyer sur
   **F9** (ou menu Émulation, « Enregistrer une partie (test) »). L'état de départ est sauvé à cet
   instant et chaque appui est noté.
3. Jouer normalement, à la manette ou au clavier. Ne pas charger d'état (F7) ni réinitialiser
   (Ctrl+R) : l'enregistrement s'arrêterait. Ne pas changer les options du cœur en route.
4. Appuyer de nouveau sur **F9**. Le message donne le dossier :
   `~/.config/mimas/parties/<jeu>-<date>/` (`partie.txt` et `depart.mss`).
5. Le ranger dans le dépôt sous un nom court (minuscules, tirets), faire ses attendus, vérifier
   qu'il se rejoue à l'identique, et committer :
   ```bash
   cp -r ~/.config/mimas/parties/<jeu>-<date> tests/parties/<nom-court>
   tests/campagne.sh --accepter <nom-court>
   tests/campagne.sh <nom-court>          # doit dire « identique »
   # la campagne a copié depart.mss dans ~/workspace/mimas-etats/<nom-court>/ ; git l'ignore
   git add tests/parties/<nom-court> && git commit -m "Campagne : partie <nom-court>"
   ```

Une partie peut durer ce qu'on veut : la campagne rejoue sans limite de vitesse (environ 70 images
par seconde par partie quand huit tournent ensemble). Pour réenregistrer une partie, remplacer son
dossier de la même façon, et son `depart.mss` dans `~/workspace/mimas-etats`. Pour la retirer, `git rm -r tests/parties/<nom-court>`.

Pendant l'enregistrement, l'interface donne les manettes au cœur une fois par image (pas de
sondage tardif) pour que le rejeu soit exact ; la latence est donc celle d'avant le réglage du
7 décembre, d'une image au plus. Les options du cœur sont notées au début.

## Parties programmées

`programmer.py` réécrit les `partie.txt` des huit jeux de référence (appuis calculés, pas joués).
Après l'avoir changé : `tests/parties/programmer.py`, puis `tests/campagne.sh --accepter` sur les
parties touchées.
