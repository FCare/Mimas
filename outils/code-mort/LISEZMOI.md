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
