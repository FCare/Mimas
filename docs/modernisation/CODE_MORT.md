# Code mort (branche `nettoyage-code-mort`, 7 décembre 2026)

Demande de Francois : « est-ce qu'il reste du code mort dans Kronos ? Utilise des outils libres
d'analyse statique pour nettoyer au mieux le code. »

## Outils

`outils/code-mort/` (voir son `LISEZMOI.md`) :

- `analyse.sh <sortie>` : compilation du cœur et des frontaux avec `-Wunused*`,
  `-ffunction-sections -fdata-sections` et `--gc-sections --print-gc-sections` ; sources suivies
  par git qu'aucun build ne compile ni n'inclut (dépendances de ninja) ; cppcheck 2.22
  (`unusedFunction`, style) ; clang-tidy 23 (`misc-unused-*`, `misc-include-cleaner`,
  déclarations redondantes). Outils installés par pip, versions figées, dans `~/.cache/kronos-code-mort`.
- `retirer.py`, `si0.py`, `locales.py` : retraits mécaniques (définitions et prototypes, blocs
  `#if 0`, variables locales sans effet). Chaque lot a été relu et recompilé.

Méthode : un candidat n'est retiré que si son nom n'apparaît nulle part ailleurs dans le dépôt
(bancs, outils, frontaux, lecteur VCD, scripts) et si tout compile et se lie sans lui. Les
sections retirées par l'éditeur de liens ne suffisent pas : à -O3 une fonction passée en pointeur
peut y figurer quand le compilateur a prouvé la branche morte (`infoFile` de cd-libretro.c).

## État initial (modernisation c1fd83c8c)

| Outil | Constat |
|---|---|
| Compilateur | 38 fonctions statiques inutilisées, 117 variables inutilisées, 25 écrites jamais lues, 49 macros inutilisées (hors dépendances) |
| Éditeur de liens | 805 sections retirées dans le cœur, dont 345 dans les sources de Kronos (le reste : bibliothèques tierces, pl_mpeg, Musashi) |
| Fichiers | 1063 sources suivies jamais compilées ni incluses : 735 dans les dépendances de libchdr, 261 dans libretro-common, 28 sources de Kronos, le reste dans mini18n, nanovg, GLEW et Musashi |
| cppcheck | 536 `unusedFunction`, dont 334 hors bibliothèques tierces (sh2_opcodes.c exclu : trop long pour cppcheck) |
| clang-tidy | 42 fonctions inutilisées, 16 globales écrites jamais lues, 2454 includes superflus, 587 déclarations redondantes, 18 includes en double |

## Après nettoyage (même analyse)

| Outil | Avant | Après |
|---|---|---|
| Sources jamais compilées ni incluses | 1063 | 5 (gardées : `m68k_in.c`, `m68kdasm.c`, `sh2dyn_a64.h`, `cdbase.c`, `debug.c`) |
| Sections retirées par l'éditeur de liens (sources de Kronos) | 345 | 92 (gardées, voir plus bas) |
| `-Wunused-function` / `-Wunused-variable` / `-Wunused-macros` | 38 / 117 / 49 | 20 / 27 / 35 |
| cppcheck `unusedFunction` (hors tiers) | 334 | 184 |
| clang-tidy déclarations redondantes | 587 | 238 |

## Lots (un commit chacun)

1. Sources jamais compilées ou jamais appelées : désassembleurs SH-2 et 68000, assembleur SH-2,
   débogueur VDP2, profileur, gameinfo.c.
2. Plateformes jamais construites : lecteurs CD physiques, sockets, fils dummy/macOS/rthreads/Windows.
3. Parties jamais compilées des bibliothèques tierces (mini18n, nanovg, GLEW entiers ; programmes,
   tests, exemples et portages de flac, lzma, zlib ; modules non compilés de libretro-common),
   licences gardées ; un fichier de cache de Visual Studio.
4. Fonctions et globales jamais atteintes : restes des anciennes interfaces (débogueurs, OSD,
   gestionnaire de sauvegardes, films, ST-V, ancienne sauvegarde d'état par fichier, triches...).
5. Blocs `#if 0`.
6. Fonctions statiques jamais appelées, globales écrites jamais lues.
7. Variables locales inutilisées.
8. Prototypes sans définition, macros inutilisées.
9. Includes en double.

## Gardé volontairement

- Tout ce que nomment les bancs ou `kronos-run` : `KssDescribe` (savestate_info.c),
  `ScuSendPadInterrupt`, `v1x_liste` ; `get_vdp1_tex` (patches de `outils/mesure-lots-vdp1`).
- `sh2dyn_a64.h` (dynarec ARM64, non compilé sur x86-64), les émetteurs x64 inutilisés
  (`be_ori`, `be_xori`, `be_dyn_inc`) et les décalages `DYN_*` du dynarec.
- `m68k_in.c` (entrée de m68kmake), `generate_func.sh` (produit `sh2_functions.inc`), Musashi entier
  (bibliothèque reprise, `m68kdasm.c` compris).
- `debug.c` et les macros `LOG`/`CDLOG`... (option `DEBUG`), les interrupteurs de traces `LOG_*`,
  les aides d'affichage de débogage (`showCPUState`, `trace_prog`, `printCommand`).
- `ScuSendExternalInterrupt01..15` (famille d'interruptions externes, 00 et 12 servent).
- Périphériques non branchés à libretro (pistolet, manches, souris).
- netlink.c, japmodem.c et sock.h : cartouches modem, jamais initialisées depuis que leur appel
  dans cs2.c est en `#if 0` (retiré au lot 5). **À décider par Francois** : les retirer en entier.
- L'ancien moteur de voix du SCSP (`scsp_slot_update_*`, tables et enveloppes, `scsp_update`,
  `scsp_slot_[sg]et_*`) : jamais atteint, mais imbriqué dans scsp.c ; **à retirer avec l'accord
  de Francois** (ou par le fil du son).
- Constantes qui décrivent le matériel (états du bloc CD, bits de la carte MPEG), table des
  paramètres de fréquence du SCSP, `MIN_STEP_RUN` (cité par les commentaires).
- Variables locales écrites jamais lues et celles initialisées par un appel (`cylesPerLine`).
- Les includes jugés superflus par `misc-include-cleaner` (environ 2450) : appliquer toucherait
  presque tous les fichiers et entrerait en conflit avec les autres fils ; à décider.
- Deux blocs `#if 0` qui documentent une disposition (champ `shift` du DSP du SCSP, bouton
  multicartouche ST-V).

## À signaler

- `utils/src/cdbase.c` n'est compilé par aucun build, mais le commit 91611a4a2 (lecteur VCD, .cue à
  un seul fichier) l'a modifié en croyant qu'il servait : la correction utile est celle de
  cd-libretro.c. Fichier laissé en place (cdbase.h, lui, sert), à retirer si Francois le confirme.
- `SH2DumpHistory` (option `DMPHISTORY`) appelle `SH2Disasm`, dont la source n'était déjà plus
  compilée avant ce nettoyage : l'option ne se lie pas, ni avant ni après.
- `debug.c` n'est pas dans CMakeLists.txt : définir `DEBUG` casse l'édition de liens (déjà avant).

## Non-régression (7 décembre 2026)

Binaires du build CMake officiel ; base de comparaison : modernisation c1fd83c8c (plus les outils
d'analyse), compilée de la même façon.

- 8 jeux de référence, 6000 images (`frontend/test/reference.sh`) : empreintes identiques à la base
  et à `empreintes-reference.txt`, 48 captures identiques octet pour octet.
- Bancs : SH-2 (interpréteur et dynarec), SH-2 sur ARM64 (qemu), SCU, DSP de la SCU, DSP du SCSP,
  68000, VDP1 (1000 états sur 1000), carte MPEG (19 sur 19) : tous identiques à leur référence.
- Banc matériel `--tout` : identique à la référence en NTSC (1860 vérifications, 1849 conformes)
  et en PAL (1869, 1858). Au premier lancement dans un dossier neuf, trois lignes diffèrent
  (persistance de la mémoire de sauvegarde, SSHON DUREE, SLEEP FRC) exactement comme sur la base :
  effet du dossier de sauvegardes vide, pas du nettoyage.
- Sauvegardes d'état (`frontend/test/savestate.sh`, VF2, Guardian Heroes, Daytona, dynarec et
  interpréteur) : identiques, aller-retour identique.
- Builds : CMake officiel (cœur, kronos, kronos-run, test-manettes), `make -C yabause/src/libretro`,
  lecteur VCD (en-tête de ROM inchangé), constructions des bancs.
