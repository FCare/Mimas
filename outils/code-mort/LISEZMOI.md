# Recherche du code mort

`outils/code-mort/analyse.sh <sortie hors dépôt>` : compile le cœur et les frontaux avec
`-Wunused*`, `-ffunction-sections -fdata-sections` et `--gc-sections --print-gc-sections`,
puis lance cppcheck 2.22 (`unusedFunction`, style) et clang-tidy 23 (`misc-unused-*`,
`misc-include-cleaner`, déclarations redondantes). Outils installés par pip (versions figées)
dans `~/.cache/kronos-code-mort` ; `KRONOS_DEPS=<build>/_deps` évite de retélécharger les dépendances.

Rapports (dans la sortie) : `resume.txt`, `avertissements.txt`, `sections-retirees.txt`,
`fichiers-non-compiles.txt`, `cppcheck.txt`, `clang-tidy.txt`.

Un candidat n'est mort qu'après vérification : les bancs (`tests/*/construire.sh`) compilent
eux-mêmes des sources du cœur (sh2int.c, scu.c, scsp.c, vdp1_exact.c, savestate_info.c…),
`kronos-run` lie `savestate_info.c`, `sh2dyn_a64.h` ne sert que sur ARM64, `m68k_in.c` est
l'entrée du générateur Musashi. Chercher chaque symbole dans tout le dépôt avant de le retirer.

`outils/code-mort/si0.py [--liste] <fichier>...` retire les blocs `#if 0` (garde la partie `#else`).

`outils/code-mort/locales.py <journal de compilation> [--liste]` retire les variables locales que GCC signale inutilisées, seulement quand leur initialiseur n'appelle rien.

`outils/code-mort/includes.sh <build CMake> [fichier...]` retire les includes que clang-tidy (misc-include-cleaner, sans ajout) juge inutilisés dans les .c/.cpp de Kronos. Vérification faite au lot 12 : includes remplacés par des lignes vides, objets compilés identiques octet pour octet (hors identité git).

`outils/code-mort/retirer.py <fichier.c> <nom>... --entetes <fichier.h>...` retire les
définitions de premier niveau et leurs prototypes (outil d'édition mécanique : relire le diff,
recompiler ; il refuse une définition dont il ne trouve pas la fin). Les sections retirées
par l'éditeur de liens à -O3 ne suffisent pas : une fonction passée en pointeur peut y figurer
si le compilateur a prouvé la branche morte (`infoFile` de cd-libretro.c) ; seule la
compilation sans elle prouve qu'aucun source ne la nomme.
