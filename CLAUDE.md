# Mimas : modernisation

Mimas est un émulateur Sega Saturn (et ST-V) dérivé de Yabause, écrit par Francois (FCare).
Ce dépôt est sa modernisation. Travailler et commenter en français ; le code existant reste
en anglais et on suit son style.

## Pour reprendre le fil

1. Lire `docs/modernisation/PLAN.md` (objectifs, décisions, étapes) puis
   `docs/modernisation/ETAT.md` (où on en est, ce qui est provisoire).
2. Compiler et lancer le test de non-régression (voir « Commandes ») avant de toucher au code.
3. Le skill `.claude/skills/reprendre-mimas` décrit ces gestes ; `.claude/skills/vitesse-sh2`
   ceux du travail sur les SH-2 (mesurer, vérifier), avec `docs/modernisation/SH2_INTERPRETEUR.md` ;
   `.claude/skills/dynarec-sh2` ceux du recompilateur dynamique SH-2 (`docs/modernisation/SH2_DYNAREC.md`).
   Pour la SCU, son DSP et le 68000 : `tests/scu/LISEZMOI.md`, `tests/scu-dsp/LISEZMOI.md`, `tests/m68k/LISEZMOI.md` (références :
   cœur MiSTer simulé par Verilator, puis Mednafen, puis la documentation).

## Règles

- **Git** : branche de travail `master`. Remotes : `caronboulme` (Forgejo de Francois), dépôt
  principal, poussé seulement quand Francois le demande ; `github` (FCare/Kronos) en lecture
  seule, push désactivé exprès. Mimas est aussi publié sur https://github.com/FCare/Mimas (décision
  de Francois, 30 décembre 2026) : seulement `master`, seulement quand Francois le demande, et
  **seulement par `outils/publier-github.sh`**, qui retire les sauvegardes d'état de l'historique
  (les commits y ont donc d'autres numéros). Jamais de `git push` direct vers GitHub.
- **Sauvegardes d'état** (`.mss`, `.kss`, `.jss`) : mémoire des jeux, jamais dans le dépôt ; états de
  départ de la campagne dans `~/workspace/mimas-etats` (`tests/parties/LISEZMOI.md`).
- **BIOS et jeux** : `/run/media/francois/Archives/Saturn`, lecture seule, jamais dans le dépôt.
- **Sources de référence** : téléchargement libre (GitHub, fork fafling/mimas pour la doc
  corrigée, doc japonaise sur techdocs.exodusemulator.com, cœur MiSTer Saturn). Le prototype
  arrêté `/home/francois/workspace/saturnVulkan` contient un ordonnanceur à horizons, un banc de
  test 68000 (SingleStepTests) et des outils de débogage réutilisables.
- **Une seule interface d'émulation : libretro.** Toute interface utilisateur passe par le cœur
  libretro, y compris l'interface autonome.
- **Non-régression** : chaque étape garde les jeux de référence au même niveau ou mieux
  (`docs/modernisation/ETAT.md`, tableau des jeux). Une régression connue est notée, jamais cachée.
- **Provisoire** : un comportement non confirmé sur le matériel porte `PROVISOIRE` ou `À FAIRE`
  en commentaire et une ligne dans `ETAT.md`.
- **Documents** : à chaque étape, mettre à jour `ETAT.md`, et `PLAN.md` si une décision change.
- **Vérification et fusion** (`docs/modernisation/VERIFICATION.md`) : un fil vérifie sa branche
  **une seule fois** (campagne, banc matériel, bancs de ce qu'il a touché), sans rebaser pour
  revérifier. Pour un « avant », `MIMAS_BIN=$(tests/parties/binaires.py master)` : déjà
  vérifié par la file, repris du cache. Avec l'accord de Francois, il fusionne par
  `outils/fusionner.sh <branche>` (en arrière-plan), jamais par `git merge` à la main : fusion
  tout de suite, puis une vérification commune de la tête de `master` qui couvre toutes les
  fusions arrivées pendant l'attente ; en cas d'écart, la fusion fautive est désignée. Ne pas relancer
  soi-même la campagne sur `master` (`outils/fusionner.sh --verifier`). Les résultats sont
  gardés par empreinte des binaires : rien n'est rejoué deux fois pour les mêmes sources.
- **Worktrees** : un fil qui travaille dans un worktree (`.worktrees/<nom>`) le nettoie quand il
  a fini : dès que sa branche est fusionnée dans `master` et que `outils/fusionner.sh` a
  rendu « vérifié » (ou abandonnée avec l'accord de Francois), `outils/nettoyer-worktree.sh .worktrees/<nom>` supprime le worktree, ses dossiers de
  compilation et sa branche. Le script refuse si un commit manque à `master` ou s'il reste
  des modifications : les régler d'abord. Un fil qui attend une décision garde son worktree mais
  vide ses compilations (`--build`). Même règle pour les copies dans `~/.cache/mimas-*` créées
  par le fil, et pour son dossier temporaire de session (`/tmp/claude-1000/<projet>/<session>/`,
  scratchpad et sorties de tâches) : y mettre les gros fichiers (traces, journaux, images de disque)
  est interdit, ils vont dans `~/.cache/mimas-<fil>` ; le peu qui y reste est effacé en fin de fil
  (le 9 décembre 2026, 22 Go laissés par des sessions finies avaient rempli le quota de `/tmp`). `outils/nettoyer-worktree.sh --liste` montre l'état de tous les worktrees.
- **Rendu** : Vulkan seul (OpenGL retiré le 5 décembre 2026). Après chaque changement du
  rendu, les images doivent rester identiques au point près (`frontend/test/reference.sh`,
  `frontend/test/jeux.sh`), sauf correction voulue, montrée à Francois avant/après.

## Commandes

```bash
cmake -S . -B build -G Ninja && cmake --build build   # cœur libretro + frontaux
# résultats : build/yabause/src/libretro/mimas_libretro.so, build/frontend/mimas, build/frontend/mimas-run

build/frontend/mimas [--bios <bios>] [<disque>]       # interface autonome
build/frontend/mimas --no-vsync <disque>              # sans synchro : émulation non bornée, im/s réelles dans le titre (aussi menu Affichage)
build/frontend/mimas-run --core build/yabause/src/libretro/mimas_libretro.so --bios <bios> --disc <image> \
  --frames 2700 --tap-start 300 --screenshot /tmp/jeu --screenshot-every 900   # test sans fenêtre
                                                       # (--fps-from N : im/s mesurées ; --readback : relit chaque image)
build/frontend/test-manettes                           # manettes de l'interface (branchement à chaud, correspondance, saisie) sur des manettes virtuelles, sans fenêtre
frontend/test/reference.sh /tmp/reference 6000         # non-régression : huit jeux, planche et empreintes
tests/campagne.sh [--accepter] [partie...]            # non-régression par parties rejouées (tests/parties/LISEZMOI.md) : 1 min 30, rapport HTML, code 1 si régression ; F9 dans l'interface pour enregistrer une partie ; parties déjà jouées par les mêmes binaires reprises du cache
tests/parties/binaires.py <commit>                    # dossier des binaires canoniques d'un commit (MIMAS_BIN=... pour un « avant »)
outils/fusionner.sh <branche> | --etat | --verifier    # file de fusion : fusionne, puis vérification commune de master (docs/modernisation/VERIFICATION.md)
tests/issues/verifier.py [numéro...]                 # issues GitHub ouvertes : jeu lancé sans fenêtre dans Mimas et Mednafen, planches et verdicts (tests/issues/LISEZMOI.md, RAPPORT.md)
MIMAS_WAV=son.wav build/frontend/mimas <disque>     # enregistre la sortie son dans un WAV (aussi avec mimas-run)
frontend/test/son-wav.sh <sortie hors dépôt> [images] [jeu...]   # WAV du SCSP exact (défaut) et de l'ancien mode horizons sur six jeux, comparaison.txt
frontend/test/perf.sh <sortie> avant=<binaires> apres=<binaires>   # performance machine calme (prend les 8 emplacements jeu par jeu) ; synthèse : frontend/test/perf_analyse.py <sortie> avant,apres
tests/sh2/lancer.sh [copie des sources]               # banc du jeu d'instructions SH-2 (1 min 30) : interpréteur et dynarec, à relancer après tout changement de l'un ou de l'autre
frontend/test/sh2-dynarec.sh "<jeu>" [images]        # dynarec SH-2 (cœur par défaut) contre l'interpréteur (MIMAS_SH2=interp) : traces par image et temps
tests/sh2/arm64.sh                                    # le banc sur ARM64, sous qemu dans Docker
tests/scu-dsp/lancer.sh [--mister] [copie]           # banc du DSP de la SCU (3 min) : Mimas contre un modèle validé sur le DSP de MiSTer simulé ; à relancer après tout changement de scudsp.c
tests/scu/lancer.sh [--mister] [copie]               # banc de la SCU (2 s) : registres, interruptions, minuteries, DMA contre la SCU de MiSTer simulée ; à relancer après tout changement de scu.c
tests/scsp-dsp/lancer.sh [--essais N] [copie]        # banc du DSP du SCSP (2 min 30) : Mimas contre SCSP.sv de MiSTer simulé (Verilator), Mednafen en second avis
tests/m68k/lancer.sh [--mister] [copie]              # banc du 68000 (1 min, 8 min la première fois) : Moira contre FX68K de MiSTer simulé, chaque cycle de bus, avec et sans états d'attente, erreurs d'adresse, interruptions et STOP ; à relancer après tout changement de Moira ou de m68kbus.cpp
tests/scsp-bus/lancer.sh [copie]                      # banc du bus du son (15 s) : arbitre de la mémoire du SCSP (scspbus.c) contre SCSP.sv et FX68K simulés ensemble (voix, DSP, DMA, SCU, 68000) ; à relancer après tout changement de scspbus.c
tests/vdp1/lancer.sh [n] [graine] [famille]          # tracé exact du VDP1 (1 min pour 1000 états) : port C de l'automate contre le VDP1 de MiSTer simulé, écriture par écriture ; à relancer après tout changement de vdp1_exact.c (pour le shader vdp1x_glsl.h : banc matériel et jeux)
tests/console.sh [copie]                              # toute la console en un appel : bancs SH-2, SCU, DSP de la SCU, DSP du SCSP, 68000, bus du son et banc matériel, avec un résumé
tests/sauvegardes/lancer.sh [copie]                  # sauvegardes des jeux de bout en bout (2 min) : écriture automatique, relance, gestionnaire de mémoire du BIOS et cartouche, changement de disque, état chargé ; outils/bup.py liste une mémoire de sauvegarde
tests/retroarch/lancer.sh [copie]                    # le cœur dans le vrai RetroArch d'Ubuntu (6 min, Xvfb, sans toucher ~/.config) : .info, démarrage, capture, son, manette, sauvegardes, états, options, .m3u ; guide utilisateur docs/RETROARCH.md
tests/retroarch/saf.sh [compilation]                   # chemins saf:// de RetroArch pour Android, simulés sous Linux (1 min) : zip, cue, m3u, BIOS, sauvegardes, raison des refus
tests/materiel/lancer.sh [--pal] [copie]              # banc matériel (5 min, --tout pour NTSC et PAL) : disque de test qui vérifie toute la console vue du SH-2 contre la doc Sega ; à relancer après tout changement du matériel émulé
ORACLE=1 tests/materiel/lancer.sh                    # idem, chaque image aussi rendue par l'oracle logiciel et comparée au point près à Vulkan (docs/RENDU_ORACLE.md)
tests/oracle/jeux.sh <sortie> [images] [pas] -- "<jeu>"...  # oracle contre Vulkan sur des jeux ; tests/oracle/lancer.sh : oracle contre MiSTer simulé sur les scènes du banc
outils/code-mort/analyse.sh <sortie hors dépôt>          # code mort : -Wunused*, gc-sections, sources jamais compilées, cppcheck, clang-tidy (docs/modernisation/CODE_MORT.md)
outils/paquet/deb.sh [--sortie <dossier>]              # paquet .deb Ubuntu (interface, cœur, mimas-run, menu, icône ; sans BIOS ni jeux), version tirée de git ; dans ~/.cache/mimas-paquet ; outils/paquet/conteneur.sh : idem dans Docker pour Ubuntu 22.04 et 24.04 (outils/paquet/LISEZMOI.md)

outils/windows/construire.sh                          # cœur pour Windows 10/11 (mimas_libretro.dll et mimas-run.exe, MinGW-w64 dans Docker, interpréteur SH-2 seul) dans ~/.cache/mimas-windows ; voir docs/RETROARCH.md
outils/android/construire.sh                          # cœur pour Android arm64 (mimas_libretro_android.so, NDK r27c, RetroArch pour Android) dans ~/.cache/mimas-android ; voir docs/RETROARCH.md
outils/android/construire-apk.sh                      # application Android autonome (mimas.apk : manette tactile, choix du BIOS et du jeu, rapport de plantage) dans ~/.cache/mimas-apk ; voir docs/ANDROID.md
outils/rapports/                                       # rapports d'erreur de l'application Android : réception et agent qui ouvre les tickets, sur minidingue ; voir LISEZMOI.md

# Le Makefile de yabause/src/libretro ne fait qu'appeler CMake (pour les chaînes qui lancent make)
make -C yabause/src/libretro
```

## Plan du code

| Dossier | Contenu |
|---|---|
| `release` | binaires publiés (Git LFS) : paquet Ubuntu de la version autonome, APK Android, cœurs RetroArch ; voir `release/LISEZMOI.md` |
| `yabause/src/sys` | matériel émulé : SH-2, SCU, SCSP, SMPC, VDP1, VDP2, mémoire, BIOS |
| `yabause/src/core` | cœurs interchangeables (SH-2 Mimas, 68000 Moira exact au cycle de bus (`core/m68k`, `MOIRA.txt`), rendu Vulkan, CD libretro) |
| `yabause/src/ctrl` | boucle de la machine (`yabause.c`), ST-V, fils d'exécution |
| `yabause/src/core/video/vulkan` | tout le rendu : plans NBG et RBG calculés par le GPU ligne par ligne (`vk_nbg.c`), relevés par ligne et aiguillage du VDP1 (`vidcs.c`, `vdp1_compute.c`, `ygl_state.c`), socle Vulkan (`vk_backend.c`, `vk_vdp1.c`), fils VDP1 et VDP2 (`vk_vdp1_fil.c`, `vk_vdp2_snap.c`), texte GLSL (`*_glsl.c`, `*_shader.h`) ; voir `docs/modernisation/VULKAN.md` |
| `yabause/src/libretro` | interface libretro (`libretro.c`), build CMake et Makefile |
| `frontend/host` | hôte libretro commun |
| `frontend/app` | interface autonome (SDL3 + Dear ImGui) |
| `frontend/android` | application Android autonome (Java et JNI), voir `docs/ANDROID.md` |
| `frontend/test` | `mimas-run` et le script de non-régression |
| `tests/issues` | issues GitHub ouvertes (lecture seule) : `catalogue.tsv` (273 issues classées), `scenarios.tsv`, `verifier.py`, `RAPPORT.md` |
| `tests/parties` | parties rejouées de la campagne de non-régression (`tests/campagne.sh`) : `partie.txt`, état de départ, attendus ; voir `LISEZMOI.md` |
| `tests/materiel` | banc de test matériel : programme Saturn autonome qui vérifie chaque capacité documentée (VDP1, fenêtres et sprites dans le VDP2 pour l'instant) et rend ses verdicts à `mimas-run --banc` ; voir `LISEZMOI.md`, `COUVERTURE.md` (plan) et `ECARTS.md` (écarts de Mimas) |
| `tests/scu-dsp` | banc du DSP de la SCU (modèle de référence au cycle près, validé contre `DSP.sv` de MiSTer sous Verilator ; Mednafen en second avis), voir son `LISEZMOI.md` |
| `tests/scu` | banc de la SCU hors DSP : scripts joués sur le SH7604 et la SCU de MiSTer simulés et sur Mimas ; moteur de DMA de Mednafen en second avis, voir son `LISEZMOI.md` |
| `tests/scsp-dsp` | banc du DSP du SCSP contre `SCSP.sv` de MiSTer simulé par Verilator (Mednafen en second avis), voir son `LISEZMOI.md` |
| `tests/m68k` | banc du 68000 : Moira contre FX68K de MiSTer simulé, cycle de bus par cycle de bus, sur SingleStepTests/680x0, voir son `LISEZMOI.md` |
| `tests/scsp-bus` | banc du bus du son : arbitre de la mémoire du SCSP contre SCSP.sv et FX68K simulés ensemble, voir son `LISEZMOI.md` |
| `tests/vdp1` | banc du tracé exact du VDP1 (port C de l'automate de MiSTer contre MiSTer simulé), voir son `LISEZMOI.md` et `docs/modernisation/VDP1_EXACT.md` |
| `tests/sh2` | banc de test du jeu d'instructions SH-2 (modèle de référence, programme à part, voir son `LISEZMOI.md`) |
