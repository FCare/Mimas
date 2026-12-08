# Campagne de non-régression par parties rejouées

Kronos est déterministe : une partie jouée une fois (appuis manette image par image, état de
départ, disque) se rejoue à l'identique sans fenêtre et sans limite de vitesse. La campagne
rejoue toutes les parties de ce dossier et compare des empreintes à des attendus versionnés.

```bash
tests/campagne.sh                      # tout : compile, rejoue, compare, rapport ; code 0 / 1 (régression) / 2 (erreur)
tests/campagne.sh nights daytona       # seulement ces parties
tests/campagne.sh --accepter [partie...]   # changement voulu : rejoue en entier et remplace attendu.txt (à committer)
tests/campagne.sh --sans-compiler      # binaires de build/ tels quels (ou KRONOS_BIN=<dossier>)
tests/campagne.sh --parallele N        # parties en même temps (défaut : mémoire libre / 4 Go, au plus 8)
```

Neuf parties, 6000 images chacune : 1 min 25 s sur la machine de Francois quand elles passent,
4 à 5 min avec l'analyse de huit écarts et la reconstruction des binaires de référence.

Résultats hors dépôt : `~/.cache/kronos-campagne/<date>/rapport.html` (lien `dernier`, les 10
dernières campagnes sont gardées). Pas dans `/tmp`, qui est en RAM.

## Ce qui est comparé

`kronos-run --partie` écrit une ligne par image clé (toutes les `cle` images, 60 par défaut) :
l'enchaînement des empreintes de chaque image affichée et du son de chaque image depuis la clé
précédente, puis l'état émulé par section (`SYS`, `MEM`, `MSH2`, `SCSP`, `VDP1`...). Avec
`--attendus`, il s'arrête à la première image clé qui diffère : c'est le garde-fou d'une partie
désynchronisée (gel, boucle), compté en images et non en temps.

En cas d'écart, la campagne rejoue la fenêtre entre la dernière image clé identique et la
première différente, avec les binaires actuels et ceux qui ont produit les attendus, en relevant
image, son et état à chaque image (`kronos-run --fenetre A B`). Le rapport donne :

- la **première image en écart** (état, image ou son) et les sections qui diffèrent ;
- le premier écran différent (l'état peut diverger plus tôt sans se voir) ;
- une planche : référence en haut, actuel au milieu, différence en rouge en bas ;
- deux extraits WAV (référence, actuel) d'une demi-seconde avant à une seconde après.
- des sauvegardes d'état : `etat-<K0>-*.kss` à la dernière image clé identique (même état pour les
  deux binaires : point de départ pour déboguer, `kronos-run --state-load`), et `etat-<F>-reference.kss`
  / `etat-<F>-actuel.kss` à la première image en écart, à comparer avec `outils/kss.py diff`.

Les binaires de référence sont cherchés dans `~/.cache/kronos-campagne/binaires/<commit>` (rangés
à chaque `--accepter`), sinon reconstruits depuis le commit noté dans `attendu.txt` (copie de travail
`~/.cache/kronos-campagne/reference-src`, quelques minutes la première fois). Des attendus acceptés
sur un arbre modifié ne se reconstruisent pas : seule l'image clé en écart est alors donnée.
Accepter de préférence sur un arbre commité.

## Une partie

Un dossier par partie : `partie.txt` (format décrit dans `frontend/host/partie.h`), l'état de départ
s'il y en a un (`depart.kss`), et `attendu.txt`. Tout est dans git ; une partie sans `attendu.txt`
est signalée « nouveau » et ne fait pas échouer la campagne.

Les huit jeux de référence (`nights`, `daytona`, ...) sont pour l'instant des parties programmées
(`programmer.py` : Start pour passer le démarrage, A et C dans les menus, puis directions et
boutons ; B tenu dans les jeux de course). `nights-depart-kss` part d'un état sauvé en plein jeu.
Elles seront remplacées par de vraies parties.

**Attention** : un KSS de départ dépend du format de sauvegarde. Si une section change de version
sans lecture des anciennes, la partie ne se charge plus (statut « erreur ») : il faut alors la
réenregistrer, ou faire partir la partie de l'allumage.

## Enregistrer une partie (Francois)

1. Lancer l'interface : `build/frontend/kronos <disque>` et aller jusqu'à l'endroit voulu.
2. Appuyer sur **F9** (ou menu Émulation, « Enregistrer une partie (test) ») : l'état de départ est sauvé
   et chaque appui est noté. Jouer normalement, à la manette ou au clavier.
3. Appuyer de nouveau sur **F9** pour arrêter. Le message donne le dossier :
   `~/.config/kronos/parties/<jeu>-<date>/` (`partie.txt` et `depart.kss`).
4. Copier ce dossier dans `tests/parties/<nom-court>/`, puis
   `tests/campagne.sh --accepter <nom-court>` et committer le dossier.

Pendant l'enregistrement, l'interface donne les manettes au cœur une fois par image (pas de
sondage tardif) pour que le rejeu soit exact ; la latence est donc celle d'avant le réglage du
7 décembre, d'une image au plus. Charger un état (F7) ou réinitialiser arrête l'enregistrement.
Les options du cœur sont notées au début ; en changer pendant l'enregistrement n'est pas noté.
