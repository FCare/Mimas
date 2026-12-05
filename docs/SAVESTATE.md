# Sauvegardes d'état

But : reproduire un bug. Un fichier doit dire quel programme l'a écrit (commit, arbre sale
ou non), se recharger de façon déterministe (la suite est bit à bit celle de l'exécution
qui a continué) et rester petit.

**État au 6 décembre 2026 : travail interrompu en cours de route.** Le conteneur, l'en-tête,
l'identité git, les outils et le test existent et compilent ; le chargement n'est PAS encore
déterministe (voir « Reste à faire »).

## Faiblesses de l'ancien format (YSS, hérité de Yabause)

- Aucune identification du build : ni commit, ni arbre sale, ni jeu, ni BIOS, ni réglages.
- Structures écrites brutes (`Scu`, `scudspregs_struct`, `Vdp2`, `Vdp2Internal_struct`,
  `Vdp1`, `Vdp1External_struct`, `SmpcInternal`, `Onchip_struct`, `sh2regs_struct`,
  `block_struct`, `filter_struct`, `dirrec_struct`...) : dépend du remplissage, de la taille
  de `int` et des pointeurs, du boutisme ; les versions de section se rattrapent par des
  calculs de `sizeof`.
- Aucune somme de contrôle, aucune compression ; une capture d'écran OpenGL et le film
  (`movie.c`) dans le fichier ; `glReadPixels` dans le code de sauvegarde.
- Chargement non transactionnel : un fichier abîmé laisse la machine à moitié chargée.
- État manquant :
  - SH-2 : cache du SH7604 (seul le tableau de données était écrit ; étiquettes, validité,
    LRU, lignes gardées perdues, et `InvalidateCache` au chargement), `wdt`, `intc`,
    `intVector`, `intPriority`, `isSleeping`, `branchDepth`, `doNotInterrupt`, `cycleFrac`,
    `cycleLost`, `cdiff`, `interruptReturnAddress`, `itTriggerCycles`, `frtcycles`,
    `wdtcycles`, `timersEnd`, `frtWake`, `wdtStale`, `blockingMask`, `isBlocked`,
    `isAccessingCPUBUS`, `isAccessingVram`, `isDelayed`, `divcycles`, temps de bus (`busQ`,
    `busUntil`, `scuUntil`, `fetchNext`), `BUPTableAddr` ;
  - les crochets posés dans la table de code décodé (retour d'interruption `outOfInt`,
    interruption notifiée `decodeInt`, fonctions de sauvegarde du BIOS) : c'est de l'état,
    pas du cache ;
  - ligne de temps : `frame_count` (l'horloge de la console en dépend), `DecilineUsec`,
    `UsecFrac`, `vdp1cycles`, fenêtre de dialogue maître/esclave (`signal_left`,
    `g_sh2_signal`) ;
  - mémoire de sauvegarde interne ; tampon d'image VDP1 affiché (seul l'autre est écrit) ;
  - SMPC : `intback_wait_for_vblankout`, `m_pmode`, `m_pdr1_readback`, `m_pdr2_readback` ;
  - SCU : `ScuInterrupt` (file des interruptions), `needEvaluate`, `accessCPUBus`,
    `accessVdp1Ram` ;
  - VDP1 : `vdp1_clock`, `CmdListInLoop`, `nbCmdToProcess`, `needVdp1draw`, `returnAddr`,
    `rasterValue`, `FBCRChangeUpdated`... ; VDP2 : `vdp2_is_odd_frame`, `isSkipped`,
    `Vdp2External`, tables par ligne ;
  - CD : `blckNb`, états statiques de lecture, état du cœur CD (`cd-libretro.c`) ;
  - cartouche : seules les RAM 8 et 32 Mbit ; rien pour les autres types ni pour la ST-V
    (`stv.c`, EEPROM) ; périphériques (`PORTDATA1/2`) ;
  - SCSP : `m68kcycle`, `scsp_sample_count`, budget du fil synchrone (`sync_budget`,
    `sync_frame`...), `scsp.ca/sgc/eg`, pointeurs de `slot_t` reconstruits en rejouant les
    écritures de registres.
- Chargement non déterministe constaté par le test : `savedcycles` remis à zéro par
  `M68KStart` après sa lecture ; les écritures de registres rejouées par `SoundLoadState`
  partent dans le journal du fil son par horizons et sont appliquées plus tard, par-dessus
  l'état chargé (deux octets de `scsp_reg` diffèrent après un aller-retour).

## Format KSS, version 1

Tout est petit-boutiste, champ par champ, largeur fixe. Code : `yabause/src/sys/state`.

### En-tête (160 octets)

| Décalage | Taille | Champ |
|---|---|---|
| 0 | 8 | magie `KRONOSST` |
| 8 | 4 | version du format (incrémentée à toute rupture) |
| 12 | 4 | taille de l'en-tête |
| 16 | 20 | hash git complet du commit |
| 36 | 1 | arbre sale |
| 37 | 1 | cœur SH-2 (0 interpréteur, 1 recompilateur, 2 débogage) |
| 38 | 1 | PAL |
| 39 | 1 | ABI de l'hôte (bit 0 gros-boutiste, bits 1-2 taille des pointeurs / 4) |
| 40 | 8 | empreinte des modifications non commitées (0 si propre) |
| 48 | 4 | date du commit |
| 52 | 12 | numéro de produit du disque |
| 64 | 8 | version du disque |
| 72 | 4 | CRC32 du premier secteur du disque |
| 76 | 4 | CRC32 du BIOS |
| 80 | 4 | numéro d'image |
| 84 | 4 | nombre de sections |
| 88 | 8 | cycles maître depuis le démarrage |
| 96 | 4 | cache émulé, type de cartouche, mode du fil son, ST-V |
| 100 | 4 | quantum des SH-2 (16 bits), fenêtre de dialogue, zone |
| 104 | 4 | date de départ de l'horloge de la console |
| 108 | 4 | taille du fichier |
| 112 | 4 | empreinte de l'état (CRC32 des couples étiquette, CRC de section) |
| 116 | 32 | branche git |
| 148 | 8 | réservé |
| 156 | 4 | CRC32 de l'en-tête |

Le hash et l'état sale viennent de `outils/git-info.sh`, lancé par la cible CMake
`kronos_git_info` **à chaque compilation**. « Sale » ne regarde que `yabause/`, `frontend/`
et `CMakeLists.txt` (ce qui entre dans le binaire) ; l'empreinte couvre le diff suivi et le
contenu des fichiers non suivis de ces dossiers.

### Sections

En-tête de 20 octets : étiquette (4), version (2), drapeaux (1 : bit 0 deflate, bit 1
héritée), réservé (1), taille stockée (4), taille décompressée (4), CRC32 de la charge
décompressée (4). Compression zlib par section (zlib est déjà dans le dépôt avec libchdr ;
ni zstd ni LZ4 n'y sont). Fin de fichier : `KSSE` + CRC32 de tout ce qui précède.

Ordre : `SYS ` (ligne de temps), `MEM ` (RAM haute, basse, mémoire de sauvegarde), `CART`,
`CS2 `, `MSH2`, `SSH2`, `SCSP`, `SCU `, `SMPC`, `VDP1`, `VDP2`.

Chaque unité a une fonction `XxxStateSync(StateIO *)` qui sert à l'écriture et à la lecture
(macros `ST8/16/32/64`, `STS*`, `STBYTES`, `STA16/32`, `STPTR` : la largeur écrite est dans
le nom). Une unité pas encore migrée passe par `StateSyncLegacy` : son ancien bloc brut est
rangé dans la section, marquée « héritée », et refusée sur une autre ABI.

### Règles

- Point de sauvegarde : entre deux images (ligne 0, fil son au repos par
  `ScspHorizonIdle`).
- État dérivé non écrit : code décodé des SH-2, blocs du recompilateur, textures, Vulkan.
  Au chargement la table de code décodé est vidée puis les crochets sont reposés.
- Chargement : version de format inconnue = refus ; section de version plus récente =
  refus ; autre jeu = refus ; autre commit, arbre sale différent, autre BIOS, autres
  réglages = avertissement. Tout est vérifié et décompressé avant de toucher à la machine.
- La mémoire de sauvegarde interne est restaurée (le jeu la lit). **À décider par
  Francois** : cela écrase les sauvegardes de jeu faites après l'état.
- RAM et lignes de cache écrites dans la disposition mémoire d'un hôte petit-boutiste :
  un hôte gros-boutiste demanderait une conversion (non faite).

## Outils

```bash
build/frontend/kronos-run --state-info <fichier>     # en-tête et sections, sans le cœur
outils/kss.py info|extraire|diff ...                 # commit à extraire, sections, écarts octet par octet
build/frontend/kronos-run ... --state-save f.kss --state-save-at N
build/frontend/kronos-run ... --state-load f.kss --frame-base N [--state-resave g.kss]
build/frontend/kronos-run ... --state-trace t.txt    # empreinte par section, image et son, à chaque image
frontend/test/savestate.sh <dossier> [N] [K] [jeu...]   # déterminisme + aller-retour, deux cœurs SH-2
```

## Résultats (6 décembre 2026)

Un seul essai : Virtua Fighter 2 (USA), sauvegarde à l'image 600, 120 images rejouées,
recompilateur et interpréteur. **Échec dans les deux cas** : la section SCSP diffère dès
l'image 601 et l'aller-retour n'est pas identique (6 octets de SCSP). Toutes les autres
sections, l'image et le son des deux premières images sont identiques ; la suite n'a pas
été dépouillée. Taille : 5,4 Mo décompressés, 800 Ko sur disque (l'ancien format écrivait
tout brut, plus la capture d'écran).

## Reste à faire

1. SCSP : lire `savedcycles` après `M68KStart/Stop` ; ne plus rejouer les écritures de
   registres au chargement (ou les appliquer avec `tls_applying`), puis migrer en champs
   explicites et ajouter les champs manquants listés plus haut.
2. Relancer `frontend/test/savestate.sh`, traiter chaque section qui diverge
   (`outils/kss.py diff`), sur le BIOS et au moins deux jeux, les deux cœurs.
3. Migrer SCU, SMPC, VDP1, VDP2, CART, CS2 (encore « héritées ») et leurs champs manquants ;
   tampons d'image VDP1 ; ST-V, périphériques.
4. Champ « cache émulé » de l'en-tête : `yabsys.usecache` n'a plus de sens (cache toujours
   émulé), à remplacer.
5. Le test « BIOS seul » annoncé dans l'en-tête de `savestate.sh` n'existe pas.
6. Niveau de compression (6 par défaut) à mesurer pour le retour arrière des frontaux.
7. `MemState*` et les `*SaveState/*LoadState` hérités à retirer une fois la migration finie.
