# Mimas pour Android : application autonome

`outils/android/construire-apk.sh` fabrique `~/.cache/mimas-apk/arm64-v8a/mimas.apk` (Android 10 et plus,
arm64, Vulkan 1.1). Sans Gradle : NDK, puis aapt2, javac, d8 et apksigner. `--abi x86_64 --debug` pour
l'émulateur Android.

**Signature** : `~/.android/mimas-apk.jks`, créée au premier passage, hors du dépôt. Sans elle, une nouvelle
version ne s'installe plus par-dessus l'ancienne (il faut désinstaller, ce qui efface les sauvegardes).

## Emploi

1. Installer l'APK (Android demande d'autoriser les sources inconnues).
2. « Choisir le BIOS » : fichier de 512 Ko, zip accepté. Il est copié dans l'application.
3. « Choisir un jeu » : zip, chd, iso, ou le `.cue` avec tous ses `.bin` (appui long pour en prendre plusieurs).
   Le jeu se lance ; l'accueil garde les 4 derniers. Appui long sur un jeu pour le retirer de la liste.

Manette à l'écran : croix, A B C, X Y Z, L, R, START. ☰ ouvre la pause (sauvegarder et recharger la partie,
redémarrer, rapport, quitter), comme le geste « retour ». Une manette Bluetooth ou USB marche aussi (Select : pause).

## Options

Bouton « Options » de l'accueil, ou « Options graphiques » dans la pause (effet immédiat) :

| Option | Effet |
|---|---|
| Taille de l'image | 4:3, lignes entières (repli sur 4:3 si l'image agrandie dépasse l'écran), étirée |
| Lissage à l'écran | mise à l'échelle bilinéaire ou au plus proche |
| Agrandissement | `mimas_upscale_filter` : hq4x, 4xBRZ, 6xBRZ |
| Filtre | `mimas_video_filter_type` : bilinéaire, bicubique, désentrelacement, lignes de balayage |
| Saut d'images | `mimas_skipframe` |
| Images par seconde | compteur en haut de l'écran |
| Télévision | NTSC ou PAL, accueil seulement |
| Cartouche | `mimas_addon_cartridge`, accueil seulement : sauvegarde 512 Ko, RAM 1 ou 4 Mo (portage de Wipeout). Les jeux du commerce connus de `db.c` ont la leur d'office. |
| Carte MPEG | `mimas_mpeg_card`, accueil seulement : carte NTSC ou MK-80310 |
| ROM de la carte MPEG | 512 Ko, zip accepté ; sert au lecteur de Video CD. La choisir branche la carte NTSC. |

Video CD : brancher la carte et choisir sa ROM, puis choisir le disque comme un jeu ; A sur « lecture ».
Les options sont dans `files/options.json`, et recopiées en tête du rapport de plantage.

Après un plantage, l'accueil montre où le jeu s'est arrêté. « Envoyer le rapport » (aussi dans la pause) l'adresse à
https://rapports.caronboulme.fr, où un agent en fait un ticket (`outils/rapports/LISEZMOI.md`) ; rien ne part sans cet
appui. « Partager » le donne à une autre application et l'enregistre dans Téléchargements. Si le démarrage n'a pas abouti (moins de 300 images), il propose de réessayer avec des
réglages prudents : 1, graphismes (aucune capacité Vulkan facultative, sans fils VDP1 et VDP2, sans cache) ;
2, en plus l'interpréteur SH-2.

## Code

| Fichier | Rôle |
|---|---|
| `frontend/host` | hôte libretro commun, chargé d'un cœur `libmimas_libretro.so` ordinaire |
| `frontend/android/jni/application.cpp` | fil d'émulation, rythme, états, entrées JNI |
| `frontend/android/jni/affichage.cpp` | Vulkan : périphérique partagé avec le cœur, image copiée à l'échelle |
| `frontend/android/jni/fichiers.cpp` | fichiers choisis vus comme `saf://jeu/<nom>` par le VFS libretro |
| `frontend/android/jni/son.cpp` | AAudio ; réserve de 120 ms, relevée de 17 ms après un trou (si la vitesse tient) jusqu'à 400 ms ; trous comptés dans le journal |
| `Accueil.java`, `Jeu.java` | BIOS, choix et liste des jeux |
| `EcranJeu.java`, `Manche.java` | jeu (processus `:jeu`), menu de pause, manette tactile |
| `Options.java` | options graphiques et carte MPEG |
| `Rapport.java`, `Tombe.java` | rapport de plantage : journal du cœur, pile notée par Android, messages du pilote |
