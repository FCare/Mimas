# Code mort (branche `nettoyage-code-mort`, 7 décembre 2026)

Demande de Francois : « est-ce qu'il reste du code mort dans Mimas ? Utilise des outils libres
d'analyse statique pour nettoyer au mieux le code. »

## Outils

`outils/code-mort/` (voir son `LISEZMOI.md`) :

- `analyse.sh <sortie>` : compilation du cœur et des frontaux avec `-Wunused*`,
  `-ffunction-sections -fdata-sections` et `--gc-sections --print-gc-sections` ; sources suivies
  par git qu'aucun build ne compile ni n'inclut (dépendances de ninja) ; cppcheck 2.22
  (`unusedFunction`, style) ; clang-tidy 23 (`misc-unused-*`, `misc-include-cleaner`,
  déclarations redondantes). Outils installés par pip, versions figées, dans `~/.cache/mimas-code-mort`.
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
| Éditeur de liens | 805 sections retirées dans le cœur, dont 345 dans les sources de Mimas (le reste : bibliothèques tierces, pl_mpeg, Musashi) |
| Fichiers | 1063 sources suivies jamais compilées ni incluses : 735 dans les dépendances de libchdr, 261 dans libretro-common, 28 sources de Mimas, le reste dans mini18n, nanovg, GLEW et Musashi |
| cppcheck | 536 `unusedFunction`, dont 334 hors bibliothèques tierces (sh2_opcodes.c exclu : trop long pour cppcheck) |
| clang-tidy | 42 fonctions inutilisées, 16 globales écrites jamais lues, 587 déclarations redondantes, 18 includes en double ; misc-include-cleaner : 2454 remarques, dont 123 includes inutilisés (68 dans Mimas) et 2331 « aucun en-tête inclus directement ne fournit X » (à ajouter, pas à retirer) |

## Après nettoyage (même analyse)

| Outil | Avant | Après |
|---|---|---|
| Sources jamais compilées ni incluses | 1063 | 4 (gardées : `m68k_in.c`, `m68kdasm.c`, `sh2dyn_a64.h`, `debug.c`) |
| Sections retirées par l'éditeur de liens (sources de Mimas) | 345 | 44 (gardées, voir plus bas) |
| `-Wunused-function` / `-Wunused-variable` / `-Wunused-macros` | 38 / 117 / 49 | 16 / 27 / 32 |
| cppcheck `unusedFunction` (hors tiers) | 334 | 169 |
| clang-tidy déclarations redondantes | 587 | 226 |
| Includes inutilisés (Mimas) | 68 | 7 (gardés, voir plus bas) |

Chiffres « après » mesurés sur la branche rebasée sur modernisation 52abb180e.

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
10. Cartouches modem (Netlink, modem japonais) : netlink.c, japmodem.c, sock.h, leurs cas dans cs0.c,
    modemip/modemport, fils NETLINK* (décision de Francois du 7 décembre).
11. Ancien moteur de voix du SCSP : scsp_update, table scsp_slot_update_p et ses 25 fonctions,
    macros de rendu, accès aux registres de voix, déclenchement des notes, enveloppes, constantes
    (décision de Francois). La structure slot_t et le SCSP exact ne sont pas touchés.
12. Includes inutilisés (misc-include-cleaner, `outils/code-mort/includes.sh`) : 64 dans 32 fichiers,
    puis opcode_functions_define.h, plus inclus par personne (décision de Francois). Vérifié en
    remplaçant les includes par des lignes vides : objets identiques octet pour octet.

## Gardé volontairement

- Tout ce que nomment les bancs ou `mimas-run` : `MssDescribe` (savestate_info.c),
  `ScuSendPadInterrupt`, `v1x_liste` ; `get_vdp1_tex` (patches de `outils/mesure-lots-vdp1`).
- `sh2dyn_a64.h` (dynarec ARM64, non compilé sur x86-64), les émetteurs x64 inutilisés
  (`be_ori`, `be_xori`, `be_dyn_inc`) et les décalages `DYN_*` du dynarec.
- `m68k_in.c` (entrée de m68kmake), `generate_func.sh` (produit `sh2_functions.inc`), Musashi entier
  (bibliothèque reprise, `m68kdasm.c` compris).
- Les macros `LOG`/`CDLOG`... (option `DEBUG`), les interrupteurs de traces `LOG_*`,
  les aides d'affichage de débogage (`showCPUState`, `trace_prog`, `printCommand`).
- `ScuSendExternalInterrupt01..15` (famille d'interruptions externes, 00 et 12 servent).
- Périphériques non branchés à libretro (pistolet, manches, souris).
- Constantes qui décrivent le matériel (états du bloc CD, bits de la carte MPEG), table des
  paramètres de fréquence du SCSP, `MIN_STEP_RUN` (cité par les commentaires).
- Variables locales écrites jamais lues et celles initialisées par un appel (`cylesPerLine`).
- Sept includes que misc-include-cleaner juge inutiles : `vk_snap_names.h` dans vdp1_compute.c,
  vk_backend.c et vk_vdp1.c (en-tête de renommage : sans lui, un nom renommé lirait l'état vivant
  au lieu de l'instantané) ; ceux de latence.cpp et cs2.c (sans eux, ces fichiers ne compilent pas :
  l'outil ne voit pas l'usage par les macros).
- Deux blocs `#if 0` qui documentent une disposition (champ `shift` du DSP du SCSP, bouton
  multicartouche ST-V).

## À signaler

- `utils/src/cdbase.c` n'était compilé par aucun build, mais le commit 91611a4a2 (lecteur VCD, .cue à
  un seul fichier) l'avait modifié : la correction utile est celle de cd-libretro.c. Retiré au lot 13
  (accord de Francois) ; cdbase.h, lui, sert.
- `SH2DumpHistory` (option `DMPHISTORY`) appelle `SH2Disasm`, dont la source n'était déjà plus
  compilée avant ce nettoyage : l'option ne se lie pas, ni avant ni après.
- `debug.c` n'était pas dans CMakeLists.txt (définir `DEBUG` cassait l'édition de liens) : retiré le
  22 décembre 2026 avec l'affichage à l'écran de Kronos (`core/osd`, jamais affiché en libretro) et les
  films d'entrées de Yabause (`movie.c`, impossibles à lancer depuis libretro).

## Non-régression des lots 1 à 9 (7 décembre 2026)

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
- Builds : CMake officiel (cœur, mimas, mimas-run, test-manettes), `make -C yabause/src/libretro`,
  lecteur VCD (en-tête de ROM inchangé), constructions des bancs.

## Non-régression après les lots 10 à 12 et le rebase sur modernisation 52abb180e (7 décembre 2026, soir)

Base de comparaison : modernisation 52abb180e compilée de la même façon (build CMake officiel).

- 8 jeux, 6000 images : empreintes identiques à la base et à `empreintes-reference.txt`,
  48 captures identiques octet pour octet.
- Bancs : SH-2 (interpréteur et dynarec), ARM64 sous qemu (dynarec et interpréteur), SCU, DSP de la
  SCU, DSP du SCSP, 68000, VDP1 (1000 sur 1000), carte MPEG (19 sur 19) : identiques à leur référence.
- Banc matériel `--tout` : identique à la référence, NTSC 1860 vérifications, 1854 conformes ;
  PAL 1869, 1863.
- Sauvegardes d'état : 6 essais sur 6 identiques (VF2, Guardian Heroes, Daytona ; dynarec et
  interpréteur).
- Builds : CMake officiel, `make -C yabause/src/libretro`, lecteur VCD (en-tête inchangé), bancs.
