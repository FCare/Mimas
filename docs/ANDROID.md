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
   Le jeu se lance et reste dans la liste ; appui long sur un jeu pour le retirer.

Manette à l'écran : croix, A B C, X Y Z, L, R, START. ☰ ouvre la pause (sauvegarder et recharger la partie,
redémarrer, rapport, quitter), comme le geste « retour ». Une manette Bluetooth ou USB marche aussi (Select : pause).

Après un plantage, l'accueil montre où le jeu s'est arrêté et partage le rapport, aussi enregistré dans
Téléchargements. Si le démarrage n'a pas abouti (moins de 300 images), il propose de réessayer avec des
réglages prudents : 1, graphismes (aucune capacité Vulkan facultative, sans fils VDP1 et VDP2, sans cache) ;
2, en plus l'interpréteur SH-2.

## Code

| Fichier | Rôle |
|---|---|
| `frontend/host` | hôte libretro commun, chargé d'un cœur `libmimas_libretro.so` ordinaire |
| `frontend/android/jni/application.cpp` | fil d'émulation, rythme, états, entrées JNI |
| `frontend/android/jni/affichage.cpp` | Vulkan : périphérique partagé avec le cœur, image copiée à l'échelle |
| `frontend/android/jni/fichiers.cpp` | fichiers choisis vus comme `saf://jeu/<nom>` par le VFS libretro |
| `frontend/android/jni/son.cpp` | AAudio, 50 ms de réserve |
| `Accueil.java`, `Jeu.java` | BIOS, choix et liste des jeux |
| `EcranJeu.java`, `Manche.java` | jeu (processus `:jeu`), menu de pause, manette tactile |
| `Rapport.java`, `Tombe.java` | rapport de plantage : journal du cœur, pile notée par Android, messages du pilote |
