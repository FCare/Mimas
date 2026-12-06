# Kronos : modernisation

Kronos est un émulateur Sega Saturn (et ST-V) dérivé de Yabause, écrit par Francois (FCare).
Ce dépôt est sa modernisation. Travailler et commenter en français ; le code existant reste
en anglais et on suit son style.

## Pour reprendre le fil

1. Lire `docs/modernisation/PLAN.md` (objectifs, décisions, étapes) puis
   `docs/modernisation/ETAT.md` (où on en est, ce qui est provisoire).
2. Compiler et lancer le test de non-régression (voir « Commandes ») avant de toucher au code.
3. Le skill `.claude/skills/reprendre-kronos` décrit ces gestes ; `.claude/skills/vitesse-sh2`
   ceux du travail sur les SH-2 (mesurer, vérifier), avec `docs/modernisation/SH2_INTERPRETEUR.md` ;
   `.claude/skills/dynarec-sh2` ceux du recompilateur dynamique SH-2 (`docs/modernisation/SH2_DYNAREC.md`).
   Pour la SCU, son DSP et le 68000 : `tests/scu/LISEZMOI.md`, `tests/scu-dsp/LISEZMOI.md`, `tests/m68k/LISEZMOI.md` (références :
   cœur MiSTer simulé par Verilator, puis Mednafen, puis la documentation).

## Règles

- **Git** : branche de travail `modernisation`. Remotes : `github` (FCare/Kronos) en lecture
  seule, push désactivé exprès ; `caronboulme` (Forgejo de Francois). **Ne jamais pousser vers
  GitHub.** Pousser vers `caronboulme` seulement quand Francois le demande.
- **BIOS et jeux** : `/run/media/francois/Archives/Saturn`, lecture seule, jamais dans le dépôt.
- **Sources de référence** : téléchargement libre (GitHub, fork fafling/kronos pour la doc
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
- **Rendu Vulkan** : ne pas réécrire la logique d'OpenGL ; garder un seul source compilé deux
  fois et n'isoler que les appels au rendu (`#ifdef KRONOS_VK_BUILD`, fonctions de socle).
  Après chaque changement, vérifier l'empreinte OpenGL (VF2, 1500 images) et comparer les
  images Vulkan aux images OpenGL au point près.

## Commandes

```bash
cmake -S . -B build -G Ninja && cmake --build build   # cœur libretro + frontaux
# résultats : build/yabause/src/libretro/kronos_libretro.so, build/frontend/kronos, build/frontend/kronos-run

build/frontend/kronos [--bios <bios>] [<disque>]       # interface autonome
build/frontend/kronos-run --core build/yabause/src/libretro/kronos_libretro.so --bios <bios> --disc <image> \
  --frames 2700 --tap-start 300 --screenshot /tmp/jeu --screenshot-every 900   # test sans fenêtre
build/frontend/test-manettes                           # manettes de l'interface (branchement à chaud, correspondance, saisie) sur des manettes virtuelles, sans fenêtre
frontend/test/reference.sh /tmp/reference 6000         # non-régression : huit jeux, planche et empreintes
build/frontend/kronos-run --vulkan ...                 # même test avec le rendu Vulkan (comparer aux images OpenGL)
tests/sh2/lancer.sh [copie des sources]               # banc du jeu d'instructions SH-2 (1 min 30) : interpréteur et dynarec, à relancer après tout changement de l'un ou de l'autre
frontend/test/sh2-dynarec.sh "<jeu>" [images]        # dynarec SH-2 (cœur par défaut) contre l'interpréteur (KRONOS_SH2=interp) : traces par image et temps
tests/sh2/arm64.sh                                    # le banc sur ARM64, sous qemu dans Docker
tests/scu-dsp/lancer.sh [--mister] [copie]           # banc du DSP de la SCU (3 min) : Kronos contre un modèle validé sur le DSP de MiSTer simulé ; à relancer après tout changement de scudsp.c
tests/scu/lancer.sh [--mister] [copie]               # banc de la SCU (2 s) : registres, interruptions, minuteries, DMA contre la SCU de MiSTer simulée ; à relancer après tout changement de scu.c
tests/scsp-dsp/lancer.sh [copie]                     # banc du DSP du SCSP (20 s) : Kronos contre le DSP de Mednafen
tests/m68k/lancer.sh [--mister] [copie]              # banc du 68000 (1 s, 3 min la première fois) : Musashi contre FX68K de MiSTer simulé ; à relancer après tout changement de Musashi
tests/console.sh [copie]                              # toute la console en un appel : bancs SH-2, SCU, DSP de la SCU, DSP du SCSP, 68000 et banc matériel, avec un résumé
tests/materiel/lancer.sh [--pal] [copie]              # banc matériel (5 min) : disque de test qui vérifie VDP1, fenêtres et sprites dans le VDP2 contre la doc Sega ; à relancer après tout changement du matériel émulé

# Build libretro historique (RetroArch, buildbot), à garder synchronisé avec yabause/src/libretro/CMakeLists.txt
make -C yabause/src/libretro generate-files && make -C yabause/src/libretro -j16
```

## Plan du code

| Dossier | Contenu |
|---|---|
| `yabause/src/sys` | matériel émulé : SH-2, SCU, SCSP, SMPC, VDP1, VDP2, mémoire, BIOS |
| `yabause/src/core` | cœurs interchangeables (SH-2 Kronos, 68000 Musashi, rendu OpenGL compute, CD libretro) |
| `yabause/src/ctrl` | boucle de la machine (`yabause.c`), ST-V, fils d'exécution |
| `yabause/src/core/video/vulkan` | rendu Vulkan : `vidcs.c`, `vdp1_compute.c`, `rbg_compute.cpp` compilés une seconde fois (renommage `vk_rename.h`) au-dessus de `vk_backend.c`, `vk_vdp1.c`, `vk_rbg.c` (voir `docs/modernisation/VULKAN.md`) |
| `yabause/src/core/video/common` | partie commune OpenGL/Vulkan (quadrilatères, crochets `g_ygl_backend`) |
| `yabause/src/libretro` | interface libretro (`libretro.c`), build CMake et Makefile |
| `frontend/host` | hôte libretro commun |
| `frontend/app` | interface autonome (SDL3 + Dear ImGui) |
| `frontend/test` | `kronos-run` et le script de non-régression |
| `tests/materiel` | banc de test matériel : programme Saturn autonome qui vérifie chaque capacité documentée (VDP1, fenêtres et sprites dans le VDP2 pour l'instant) et rend ses verdicts à `kronos-run --banc` ; voir `LISEZMOI.md`, `COUVERTURE.md` (plan) et `ECARTS.md` (écarts de Kronos) |
| `tests/scu-dsp` | banc du DSP de la SCU (modèle de référence au cycle près, validé contre `DSP.sv` de MiSTer sous Verilator ; Mednafen en second avis), voir son `LISEZMOI.md` |
| `tests/scu` | banc de la SCU hors DSP : scripts joués sur le SH7604 et la SCU de MiSTer simulés et sur Kronos ; moteur de DMA de Mednafen en second avis, voir son `LISEZMOI.md` |
| `tests/scsp-dsp` | banc du DSP du SCSP contre celui de Mednafen, voir son `LISEZMOI.md` |
| `tests/m68k` | banc du 68000 : Musashi contre FX68K de MiSTer simulé, sur SingleStepTests/680x0, voir son `LISEZMOI.md` |
| `tests/sh2` | banc de test du jeu d'instructions SH-2 (modèle de référence, programme à part, voir son `LISEZMOI.md`) |
