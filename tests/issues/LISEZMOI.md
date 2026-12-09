# Issues GitHub ouvertes : vérification automatique

But : savoir, pour chaque issue ouverte de FCare/Kronos, si le problème existe encore dans la
modernisation. Lecture seule sur GitHub : on ne commente, ne ferme et ne pousse rien.

## Fichiers

| Fichier | Rôle |
|---|---|
| `catalogue.tsv` | toutes les issues ouvertes, classées à la main : type, vérification, jeu, note, titre |
| `scenarios.tsv` | une ligne par vérification lancée sans fenêtre : critère, disque, nombre d'images, appuis, options |
| `verifier.py` | lance les scénarios (Kronos et Mednafen), fait les planches et un verdict automatique |
| `lister.py` | relève les issues ouvertes (`gh`, lecture seule) et signale celles à classer ou fermées |
| `RAPPORT.md` | constats jugés sur les planches, à une date et un commit donnés |

Types (`catalogue.tsv`) : `demarrage`, `blocage` (plus loin que le démarrage), `menu`, `graphisme`,
`video`, `son`, `controles`, `vitesse`, `interface` (ancienne interface Qt ou frontal), `libretro`,
`stv`, `fonction` (demande), `etat` (sauvegardes d'état), `autre`.

Vérification : `auto` (scénario `demarrage` ou `blocage`, verdict calculé), `visuel` (scénario
`ecran`, jugé à l'œil sur la planche), `absent` (jeu hors archive), `stv` (kronos-run ne lance pas
encore le ST-V), `non:<raison>` (scène profonde, sauvegarde d'état de l'ancien format, interface Qt,
problème propre à Windows, son à juger à l'oreille...).

## Lancer

```bash
tests/issues/lister.py                                    # issues ouvertes contre le catalogue
tests/issues/verifier.py [--parallele 4] [numéro...]      # toutes les vérifications ou quelques-unes
tests/issues/verifier.py --sortie <dossier> --reanalyser  # refait planches et verdicts sans relancer (garde bin/ et les captures)
KRONOS_BUILD=<build> tests/issues/verifier.py ...         # binaires d'un autre build (défaut build/ du dépôt)
```

Sortie : `~/.cache/kronos-issues/<date>` (lien `dernier`) : `rapport.html`, `resultats.tsv` et, par
scénario, `planche.png` (captures Kronos en haut, Mednafen en bas), `kronos/k.<image>.png`,
`mednafen/m.<image>.png`, journaux. Les binaires sont figés dans `bin/` (commit dans `commit.txt`).

Chaque émulateur passe par `kronos-verrou` (un emplacement de campagne, mémoire plafonnée par
`KRONOS_MEM`, 4G par défaut ici). Mednafen est celui de `outils/mednafen-ak` (construire avec
`outils/mednafen-ak/construire.sh`) ; il lit le `.cue` extrait du zip dans un dossier de travail
effacé après le lancement, avec son propre `MEDNAFEN_HOME` par scénario.

## Verdicts automatiques

36 captures par scénario. Une capture est « noire » si sa moyenne est sous 6/255 ; deux captures
sont « distinctes » si leurs réductions 32 × 24 en gris diffèrent de plus de 4/255 en moyenne.

- `demarrage` : `démarre` si Kronos montre au moins 3 images distinctes non noires après l'image
  900 (fin du BIOS) et au moins 40 % de ce que montre Mednafen ; sinon `bloqué`.
- `blocage` : `avance` si les 8 dernières captures de Kronos contiennent au moins 2 images
  distinctes (ou si Mednafen est lui aussi immobile sans que Kronos soit noir) ; sinon `figé`.
- `ecran` : `à juger` ; on compare la planche à Mednafen et à la capture de l'issue.
- `plantage` : kronos-run s'est arrêté avant la dernière image. Un plantage à la fermeture (après
  la dernière image) est signalé à côté du verdict.

Le verdict automatique dégrossit ; le statut final (`RAPPORT.md`) est donné après avoir regardé la
planche. Les numéros d'image de Mednafen ne correspondent pas exactement à ceux de Kronos (BIOS
plus court d'environ 100 images).
