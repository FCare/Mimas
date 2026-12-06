# Mesure des lots VDP1 sur GPU (fil no-vsync)

Outils du fil no-vsync (6 décembre 2026) pour savoir où passe le temps GPU des lots VDP1 du
rendu Vulkan : chaque répartition (dispatch) d'un lot est horodatée sur le GPU, puis
`analyse_lots.py` agrège par sorte de travail. Les résultats (journaux, fichiers de mesure,
exécutables) restent hors du dépôt, dans `~/.cache/kronos-novsync/`.

## Fichiers

| Fichier | Rôle |
|---|---|
| `instrumentation-ancien.patch` | Horodatage GPU (pool de requêtes Vulkan par lot) dans l'**ancien tracé** VDP1 (`vk_vdp1.c`, `vdp1_compute.c`). Base : `modernisation`. |
| `instrumentation-exact.patch` | Même instrumentation pour le **tracé exact** (`vk_vdp1.c`, `vdp1_compute.c`, `vk_vdp1x.inc`) : passes compte, sommes, dépôt, résolution, plus les statistiques de recouvrement par lot (lignes `S`). Base : `vdp1-exact`. |
| `analyse_lots.py` | Lit le fichier écrit par l'instrumentation et résume une plage d'images : temps GPU par image et par lot, répartition par sorte, coût des petites répartitions, pires lots. |
| `mesure.sh` | Lance `kronos-run` sur Sega Rally sous `kronos-verrou` (une prise du verrou par lancement). |
| `affichage.sh` | Lance l'interface `kronos` en fenêtre sur l'écran de Francois (réglages isolés), sous `kronos-verrou`. |
| `kronos.ini.exemple` | Réglages utilisés par `affichage.sh` (à copier dans `$XDG_CONFIG_HOME/kronos/kronos.ini`). |

Les patches ne sont pas faits pour être fusionnés : ils s'appliquent sur un arbre de travail
jetable, le temps d'une compilation de mesure.

## État des patches (vérifié le 6 décembre 2026, `git apply --check`)

**Aucun des deux ne s'applique plus sur sa base actuelle.** Ils n'ont pas été réécrits.

- `instrumentation-ancien.patch` : s'applique jusqu'à `e8dd0d1ca` sur `modernisation`
  (et `17483b06d`) ; échoue depuis la fusion du tracé exact dans `modernisation`
  (`vk_vdp1.c`, vers la ligne 312). Pour mesurer : `git worktree add --detach /tmp/x e8dd0d1ca`.
- `instrumentation-exact.patch` : s'applique sur `eeebd7973` (VDP1 exact, « une écriture en VRAM
  ne clôt le lot que si… ») ; échoue depuis `fbab5ad6f` (résolution linéaire), dans
  `vk_vdp1x.inc` vers la ligne 197. Ne s'applique ni sur `vdp1-exact` ni sur `modernisation`.

## Lancer une mesure

1. Appliquer le patch sur un arbre jetable à la bonne base, compiler `kronos-run` et
   `kronos_libretro.so`, les copier dans un dossier (ex. `~/.cache/kronos-novsync/an-mod/`).
2. Lancer avec `KRONOS_AN_FILE` (fichier de sortie de l'instrumentation ; sans cette variable,
   l'instrumentation ne fait rien) et `KRONOS_TIMING=1` pour les temps par poste :

   ```bash
   QUIET= KRONOS_TIMING=1 KRONOS_AN_FILE=$HOME/.cache/kronos-novsync/an-mod.txt \
     outils/mesure-lots-vdp1/mesure.sh $HOME/.cache/kronos-novsync/an-mod --frames 3650 \
     > $HOME/.cache/kronos-novsync/an-mod.log 2>&1
   ```

   (`QUIET=` vide retire `--quiet` pour garder les journaux `[temps]`.)
3. Analyser les images 1100 à 3650 (course en cours, après les menus) :

   ```bash
   python3 outils/mesure-lots-vdp1/analyse_lots.py $HOME/.cache/kronos-novsync/an-mod.txt 1100 3650
   ```

Commande `kronos-run` effectivement lancée par `mesure.sh` (sous `kronos-verrou`, `ulimit -v 6000000`,
`KRONOS_RTC=915148800`) :

```bash
kronos-verrou /usr/bin/time -f "rss_max=%MkB" <bin>/kronos-run [--quiet] --core <bin>/kronos_libretro.so \
  --bios "/run/media/francois/Archives/Saturn/Sega Saturn BIOS v1.01 (multinorm).bin" \
  --disc "/run/media/francois/Archives/Saturn/Sega - Saturn - redump/Sega Rally Championship (USA).zip" \
  --frames 3650 [--fps-from 1100] [--readback]
```

Pour la cadence (sans instrumentation) : `mesure.sh <bin> --frames 3650 --fps-from 1100`, avec ou
sans `--readback` (coût de la relecture de chaque image).

## Format du fichier `KRONOS_AN_FILE`

Une ligne par répartition : `seq image sorte type prog dx dy lignes ns` ; `seq T ns` clôt le lot
`seq` (temps GPU total) ; `seq S …` (tracé exact) donne les statistiques de recouvrement du lot.
Les codes de `sorte` et de `type` sont dans les tables `KIND` et `TYPE` d'`analyse_lots.py`.

## Limites

Chemins en dur : disque `/run/media/francois/Archives/Saturn`, et `affichage.sh` prend ses réglages
dans `~/.cache/kronos-novsync/xdg` (où il réécrit la ligne `core=`).
