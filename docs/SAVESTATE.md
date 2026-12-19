# Sauvegardes d'état

But : reproduire un bug. Un fichier dit quel programme l'a écrit (commit, arbre sale ou
non), se recharge de façon déterministe (la suite est bit à bit celle de l'exécution qui a
continué) et reste petit.

Extension des fichiers : `.jss`. L'ancienne extension `.yss` et l'ancien format de Yabause
ne sont plus ni écrits ni lus par l'émulateur ; `outils/yss2jss.py` en convertit une partie
(voir plus bas).

## Usage

```bash
# Savoir d'où vient un fichier (commit à extraire, arbre sale, jeu, instant) : sans le cœur
build/frontend/janus-run --state-info bug.jss
outils/jss.py info bug.jss

# Sauver après l'image N ; recharger et continuer (images numérotées à partir de N + 1)
build/frontend/janus-run --core ... --bios ... --disc ... --frames N --state-save bug.jss --state-save-at N
build/frontend/janus-run --core ... --bios ... --disc ... --state-load bug.jss --frame-base N --frames 600

# Diagnostic : sections qui diffèrent entre deux états, octet par octet ; charges utiles brutes
outils/jss.py diff a.jss b.jss
outils/jss.py extraire a.jss dossier/

# Test : déterminisme du chargement et aller-retour, recompilateur et interpréteur
# (au plus PARALLELE=2 essais en même temps, 1,3 Go chacun ; dossier dans ~/.cache, pas /tmp)
frontend/test/savestate.sh <dossier> [N, défaut 900] [K, défaut 300] [jeu...]

# Ancienne sauvegarde .yss : conversion par-dessus une vraie sauvegarde .jss du même jeu
outils/yss2jss.py ancien.yss modele.jss sortie.jss
```

Le test échoue sur tout écart, y compris la première image après le chargement : chaque
ligne compare l'empreinte de chaque section, de l'image affichée et du son.

Les frontaux libretro passent par `retro_serialize` / `retro_unserialize`. `janus-run
--state-trace <fichier>` écrit à chaque image l'empreinte de l'état par section, de l'image
et du son (symbole `janus_state_fingerprint` du cœur, hors API libretro).

## Format JSS, version 1

Tout est petit-boutiste, champ par champ, largeur fixe. Code : `yabause/src/sys/state`
(`savestate.c` conteneur, `savestate_io.c` primitives, `savestate_info.c` lecture de
l'en-tête sans l'émulateur).

### En-tête (160 octets)

| Décalage | Taille | Champ |
|---|---|---|
| 0 | 8 | magie `JANUS_ST` (`KRONOSST` et fin `KSSE` avant le renommage : `outils/kss2jss.py` convertit) |
| 8 | 4 | version du format (incrémentée à toute rupture de l'en-tête ou du conteneur) |
| 12 | 4 | taille de l'en-tête |
| 16 | 20 | hash git complet du commit |
| 36 | 1 | arbre sale |
| 37 | 1 | cœur SH-2 (0 interpréteur, 1 recompilateur, 2 interpréteur de débogage) |
| 38 | 1 | PAL |
| 39 | 1 | hôte : bit 0 gros-boutiste, bits 1-2 taille des pointeurs / 4 |
| 40 | 8 | empreinte des modifications non commitées (0 si arbre propre) |
| 48 | 4 | date du commit (secondes Unix) |
| 52 | 12 | numéro de produit du disque |
| 64 | 8 | version du disque |
| 72 | 4 | CRC32 du premier secteur du disque |
| 76 | 4 | CRC32 du BIOS |
| 80 | 4 | numéro d'image |
| 84 | 4 | nombre de sections |
| 88 | 8 | cycles maître demandés depuis le démarrage du cœur |
| 96 | 4 | cache du SH-2 émulé (toujours 1), type de cartouche, mode du fil son (0 fil libre, 1 ligne, 2 horizons, 3 exact), ST-V |
| 100 | 4 | quantum des SH-2 (16 bits), fenêtre de dialogue maître/esclave, zone |
| 104 | 4 | date de départ de l'horloge de la console |
| 108 | 4 | taille du fichier |
| 112 | 4 | empreinte de l'état : CRC32 des couples (étiquette, CRC de section) |
| 116 | 32 | branche git |
| 148 | 8 | réservé (« YSS » : fichier converti par `outils/yss2jss.py`) |
| 156 | 4 | CRC32 des 156 octets précédents |

Identité git : `outils/git-info.sh`, lancé par la cible CMake `janus_git_info` **à chaque
compilation** (le fichier généré n'est réécrit que s'il change). « Sale » ne regarde que
`yabause/`, `frontend/` et `CMakeLists.txt`, c'est-à-dire ce qui entre dans le binaire ;
l'empreinte couvre le diff des fichiers suivis et le contenu des fichiers non suivis de ces
dossiers : deux arbres sales différents donnent deux empreintes.

### Sections

En-tête de 20 octets : étiquette (4), version (2), drapeaux (1 ; bit 0 : charge compressée),
réservé (1), taille stockée (4), taille décompressée (4), CRC32 de la charge décompressée
(4). Compression zlib (deflate) par section : zlib est déjà dans le dépôt avec libchdr ; ni
zstd ni LZ4 n'y sont. Fin de fichier : `JSSE` + CRC32 de tout ce qui précède.

| Section | Contenu |
|---|---|
| `SYS ` | ligne de temps : image, cycles, ligne, norme, esclave en marche, fenêtre de dialogue |
| `MEM ` | RAM haute, RAM basse, mémoire de sauvegarde interne |
| `CART` | type de cartouche, RAM d'extension, RAM de sauvegarde, flash de l'Action Replay |
| `CS2 ` | bloc CD entier : registres, minuteries, filtres, partitions, 200 secteurs, répertoire, MPEG |
| `MSH2`, `SSH2` | registres, modules internes, cache du SH7604 (données, étiquettes, validité, LRU, lignes gardées), compteurs, temps de bus, crochets de la table de code décodé ; version 2 : registre TEMP du FRT ; version 3 : erreur d'adresse en attente (`aeVec`, vecteur 9 ou 10) |
| `SCSP` | version 3 (décembre 2026, branche `m68k-bus`) : 68000 Moira (état complet du cœur sérialisé par Moira, avec niveaux IPL en route et origine de l'horloge E), horloge du son (prochain échantillon, fin du DMA en cours, origine de l'image), arbitre du bus du son (`scspbus.h`, champ par champ) ; une sauvegarde v1 ou v2 (Musashi) se charge : registres convertis, file de préchargement relue dans la mémoire son, horloge reprise au temps du son dans l'image. Avant : 68000 (état du cœur Musashi), voix, registres, DSP, RAM son, son du CD en attente, avancement dans l'image ; version 2 (son exact, décembre 2026) : horloge du 68000 et prise des interruptions au cycle près (date d'apparition du niveau, attente, NMI, fin du dernier STOP, dernière instruction), lignes d'interruption du SCSP (niveau vers le 68000, ligne vers la SCU), temps du son dans l'image (mode exact), DSP : mot lu brut, NOFL des deux pas précédents, accès en cours, instructions armées (DSP_MPRO_SET). Une sauvegarde v1 se charge : niveaux recalculés depuis les registres, toutes les instructions du DSP armées |
| `SCU ` | registres, minuteries, interruptions, moteur de DMA, DSP |
| `SMPC` | registres, INTBACK en cours, ports, horloge |
| `VDP1` | registres, VRAM, avancement du tracé, les deux tampons d'image (16 bits, 512 x 256) et leurs drapeaux ; version 2 : les textures du rendu telles quelles (tampons et maillages) ; version 3 : EDSR déjà décalé par une demande de tracé tombée dans les deux dernières lignes ; version 4 : DIE et DIL pris au départ du tracé (double entrelacement) ; version 5 : registres de l’automate du tracé exact gardés d’une commande à l’autre (`g_v1x_etat` : découpes et coordonnée locale vues par MiSTer, tables, mémoire de la file de motifs, HSS_EN, CLIP_H) ; version 6 : instant du dernier accès du processeur pendant le tracé (arrêt du tracé, `Vdp1AccesProcesseur`) |
| `VDP2` | les 131 registres, VRAM, CRAM, cycles d'accès, parité de trame |
| `AFFI` | image affichée (RGBA), seulement en entrelacé double densité ; hors de l'empreinte de l'état |

Chaque unité a une fonction `XxxStateSync(StateIO *)` qui sert à l'écriture **et** à la
lecture. Macros : `ST8/16/32/64`, `STS8/16/32/64` (signés), `STBYTES`, `STA16/32`
(tableaux), `STF32`, `STPTR` (pointeur dans un tableau, écrit comme un indice). La largeur
écrite est dans le nom : elle ne dépend ni du type C (`int`, énumération, champ de bits) ni
du remplissage des structures.

### Faire évoluer une unité

Ajouter un champ : l'écrire à la fin de la fonction de l'unité sous `if (io->version >= n)`,
et passer la version de la section à `n` dans la table `units` de `savestate.c`. Les anciens
fichiers se chargent encore ; un fichier dont une section est plus récente que le programme
est refusé. La version du **format** ne change que si l'en-tête ou le conteneur changent.

## Règles

- **Point de sauvegarde** : entre deux images (ligne 0), fil son au repos au rendez-vous
  (`ScspHorizonIdle`), tracé du VDP1 terminé (`vk_vdp1_sync`).
- **Écrire un état ne change rien à la machine** : `janus-run --state-trace` le fait à
  chaque image dans le test.
- **Première image exacte** : la première image après un chargement est celle de
  l'exécution qui a continué. Trois choses du rendu y contribuent :
  - au chargement, la préparation des plans par lignes est mise en route et la résolution
    est mise en place avant la première ligne (avant, elles ne l'étaient qu'à la fin de la
    première image, tracée alors d'après l'état de fin d'image) ; la VRAM des plans NBG du
    GPU est remplie par le relevé de la ligne 0 au lieu de la VRAM de fin d'image ;
  - les textures du VDP1 sont écrites telles quelles (section VDP1 version 2) ; les canaux
    bleu et alpha gardent la précision étendue du Gouraud. Avant la branche
    `sprites-double-densite`, le double entrelacement du VDP1 (DIE) traçait toutes les
    lignes dans des textures de double hauteur (1024 x 512 en haute résolution), que le
    tampon de 16 bits de 512 x 256 ne pouvait pas porter ; il trace maintenant aux
    dispositions du matériel (ligne y du tracé à la ligne y/2 du tampon), sauf en
    résolution interne agrandie. Un fichier écrit avant, relu après, ne garde pour un jeu en
    double entrelacement que le tampon de 16 bits (textures d'une autre taille ignorées) ;
  - en entrelacé double densité chaque image ne compose qu'une trame, l'autre est celle de
    l'image précédente : la sortie affichée est gardée dans la section `AFFI`. Ce n'est pas
    un état de la machine (comme la trame que garde l'écran) : elle n'entre pas dans
    l'empreinte de l'état et n'est pas relue par `--state-trace`.
- **État dérivé non écrit** : code décodé des SH-2, blocs du recompilateur, décodage du
  programme du DSP de la SCU, textures, état Vulkan, copies des registres du VDP2 par ligne.
  Au chargement la table de code décodé est vidée, puis ses crochets (retour
  d'interruption, interruption notifiée, fonctions de sauvegarde du BIOS détournées), qui
  sont de l'état, sont reposés.
- **Chargement** : tout le fichier est vérifié et décompressé avant de toucher à la machine.
  Refus : version de format inconnue, section de version plus récente, autre jeu, autre
  boutisme, cartouche différente, somme de contrôle fausse. Avertissement sans refus : autre
  commit, arbre sale différent, autre BIOS, autres réglages (quantum, mode du fil son),
  autre cœur SH-2. Le commit, l'état sale et l'image sont affichés.
- La **mémoire de sauvegarde interne** est restaurée : le jeu la lit, la suite en dépend.
  Décision de Francois (déterminisme d'abord) : cela écrase les sauvegardes de partie faites
  après l'état, c'est voulu.
- RAM, CRAM, registres du SCSP et lignes de cache sont écrits dans la disposition mémoire
  d'un hôte petit-boutiste (x86-64, ARM64) ; un fichier d'un hôte gros-boutiste est refusé.

## Convertir une ancienne sauvegarde .yss

`outils/yss2jss.py ancien.yss modele.jss sortie.jss`, hors de l'émulateur. Le `.yss` écrivait
des structures C brutes dont la disposition a changé d'une version à l'autre, et ne dit pas
de quel jeu il vient : on part d'une vraie sauvegarde `.jss` du même jeu (le modèle, qui
donne l'en-tête et tout ce qui n'est pas converti) et on y recopie ce qui se lit sans
ambiguïté : RAM haute et basse, VDP2 (registres, VRAM, CRAM, mode de couleur), VDP1
(registres, VRAM ; tampons d'image remis à zéro), registres des processeurs des deux SH-2.
Le reste (modules internes des SH-2, SCU, SMPC, son, CD, cartouche, ligne de temps) vient du
modèle : le fichier sert à examiner un affichage, la suite de l'émulation n'est pas garantie.
L'en-tête porte « YSS » dans son champ réservé (décalage 148). `--essai <dossier des
archives> <dossier de modèles>` passe tous les `.yss` des tickets.

## Ce que l'ancien format (YSS, hérité de Yabause) avait de faible

- Aucune identification du build : ni commit, ni arbre sale, ni jeu, ni BIOS, ni réglages.
- Structures écrites brutes (`Scu`, `scudspregs_struct`, `Vdp2`, `Vdp1`,
  `Vdp1External_struct`, `SmpcInternal`, `Onchip_struct`, `sh2regs_struct`, `block_struct`,
  `filter_struct`, `dirrec_struct`...) : dépendance au remplissage, à la taille de `int`, au
  boutisme ; versions de section rattrapées par des calculs de `sizeof`.
- Ni somme de contrôle ni compression ; une capture d'écran OpenGL (`glReadPixels`) et le
  film de `movie.c` dans le fichier.
- Chargement non transactionnel : un fichier abîmé laissait la machine à moitié chargée.
- **Sauver changeait la machine** : le tampon du VDP1 était relu par
  `Vdp1FrameBuffer16bReadByte`, qui décompte le temps du VDP1 à chaque octet.
- **Charger changeait la machine** :
  - `savedcycles` du 68000 remis à zéro par `M68KStart` après sa lecture ;
  - les registres des voix du SCSP rejoués pour reconstruire un ancien moteur de voix qui ne
    produit plus de son ; avec le fil son par horizons ces écritures partaient dans son
    journal et s'appliquaient plus tard, par-dessus l'état chargé ;
  - minuterie périodique du bloc CD écrite divisée par 3 puis arrondie à la dizaine ;
  - `Cs2Reset` et `SH2Reset` avant la lecture, `InvalidateCache` après ;
  - `VIDCore->Resize` après le chargement : les tampons du VDP1 étaient recréés et leur
    contenu perdu (la recréation renvoyait les pixels dans la texture d'accès sans la passe
    de copie ; corrigé aussi pour les changements de résolution en jeu).
- État manquant :
  - SH-2 : cache du SH7604 (seules les données ; étiquettes, validité, LRU, lignes gardées
    perdues), `wdt`, `intc`, `intVector`, `intPriority`, `isSleeping`, `branchDepth`,
    `doNotInterrupt`, `cycleFrac`, `cycleLost`, `cdiff`, `interruptReturnAddress`,
    `itTriggerCycles`, `frtcycles`, `wdtcycles`, `timersEnd`, `frtWake`, `wdtStale`,
    `blockingMask`, `isBlocked`, `isAccessingCPUBUS`, `isAccessingVram`, `isDelayed`,
    `divcycles`, temps de bus (`busQ`, `busUntil`, `scuUntil`, `fetchNext`), `BUPTableAddr`,
    et les crochets de la table de code décodé ;
  - ligne de temps : `frame_count` (dont dépend l'horloge de la console), `DecilineUsec`,
    `UsecFrac`, `vdp1cycles`, fenêtre de dialogue (`signal_left`, `g_sh2_signal`) ;
  - mémoire de sauvegarde interne ; tampon d'image VDP1 affiché (seul l'autre était écrit) ;
  - VDP1 : `vdp1_clock`, `CmdListInLoop`, `nbCmdToProcess`, `needVdp1draw`,
    `oldNeedVdp1draw`, `returnAddr`, `rasterValue`, `FBCRChangeUpdated`, `FBCREraseUpdated`,
    `lastVRamBankCol` (qui compte dans les cycles du SH-2), tampon en cours, effacements en
    attente ; `systemclipX1/Y1` jamais initialisés (mémoire de `malloc`) ;
  - VDP2 : `vdp2_is_odd_frame`, `isSkipped`, cycles d'accès à la VRAM (`Vdp2External`) ;
  - SMPC : `intback_wait_for_vblankout`, `m_pmode`, `m_pdr1_readback`, `m_pdr2_readback` ;
  - SCU : `needEvaluate`, `accessCPUBus`, `accessVdp1Ram` ;
  - bloc CD : `_statuscycles`, `_statustiming`, `_periodiccycles`, `curdirsize`,
    `curdirfidoffset`, `numfiles`, secteur de travail, `mpegmode`, `nextStatus`,
    partition du transfert en cours, lecture du sous-code par groupes ;
  - SCSP : `m68kcycle`, tables de bruit des LFO (tirées par `rand()` ; la table en dents de
    scie était écrite deux fois à leur place), `scsp.ca/sgc/eg`, budget du fil synchrone,
    plusieurs champs du DSP (`need_nofl`, `product`), état interne du 68000 (`ir`, modes) ;
  - cartouche : seules les RAM 8 et 32 Mbit ; ni RAM de sauvegarde, ni 128 Mbit, ni flash.

## Limites connues

- Résolution interne supérieure à 1x : les textures du VDP1 sont écrites à leur taille ; un
  fichier relu avec une autre résolution interne ne garde que le tampon de 16 bits (message
  au chargement). La sortie `AFFI` est ignorée si sa taille n'est pas celle de la sortie.
  Non essayé au-delà de la résolution d'origine.
- Changement de résolution en cours de jeu (hors sauvegarde) : la recréation des textures
  du VDP1 passe par le tampon de 16 bits de 512 x 256, qui ne porte pas les deux trames du
  double entrelacement en résolution interne agrandie (à la résolution d'origine, le tampon
  a la disposition du matériel et tout est gardé). Défaut du rendu, sans rapport avec les
  sauvegardes.
- ST-V (`stv.c` : ports, EEPROM, protection), modem, périphériques autres que les ports du
  SMPC : pas dans le fichier. État du plateau du lecteur (ouvert ou fermé) : pas écrit.
- Code décodé « hors mémoire » (zone 8 de la table) : remis à neuf au chargement ; ne compte
  que pour un programme qui exécuterait du code hors de toute mémoire.
- Le film (`movie.c`) n'est plus dans l'état.
- Niveau zlib 6 fixe (`YabStateSetCompression`) : le temps d'une sauvegarde n'a pas été
  mesuré pour le retour arrière des frontaux libretro.
- Hôte gros-boutiste : RAM à convertir, non fait (aucun hôte visé ne l'est).

## Résultats (6 décembre 2026, commits 578edc262 et 81233a39f ; revérifié après fusion dans `modernisation`, be8820200)

`frontend/test/savestate.sh`, recompilateur et interpréteur : sauvegarde à l'image N, puis
K images comparées une à une (empreinte de chaque section, de l'image affichée et du son),
première image comprise, et aller-retour sauver → charger → sauver.

| Essai | Jeux | Résultat |
|---|---|---|
| N = 200, K = 100 (animation du BIOS) | Sonic R | identique, aller-retour identique |
| N = 3000, K = 100 | NiGHTS, Daytona USA, Guardian Heroes, Virtua Fighter 2 (704 x 448 entrelacé), Sega Rally, Virtual Hydlide, Alone in the Dark, 3D Baseball, Panzer Dragoon II Zwei, Quake, Grandia (1M), X-Men vs. Street Fighter (1M), Sonic R, Burning Rangers (704 x 448 entrelacé), Mass Destruction, Radiant Silvergun, Doom | les 34 essais identiques dès la première image, aller-retour identique |

Écrire l'empreinte de l'état à chaque image ne change ni l'image finale ni le son.

Taille : 0,7 à 3,6 Mo, typiquement 1,7 à 2,3 Mo en jeu (1 Mo pendant l'animation du BIOS) ;
les plus grosses sections compressées sont le SCSP (RAM son), la RAM, le VDP1 (textures) et
le VDP2. Mémoire d'un janus-run : 1,3 Go au plus, que l'on sauve, charge ou trace (comme
`modernisation` b6fd2a833 sans sauvegarde).

Non-régression : les 8 jeux du tableau de référence (6000 images) ont l'empreinte de
`modernisation` b6fd2a833 ; bancs SH-2, SCU, DSP de la SCU, 68000, DSP du SCSP et banc
matériel identiques à leurs références.

Convertisseur : les 432 `.yss` des tickets se lisent (`--essai`). Cinq d'entre eux, dont le
jeu est dans la campagne (Burning Rangers, tickets 1158 et 1297 ; Grandia, tickets 1350, 1432
et 903), ont été convertis sur un modèle et chargés : la première image montre bien les plans
du `.yss` (Burning Rangers), mais la suite repart de l'état du modèle pour ce qui n'est pas
converti, et le ticket 1432 donne une image incohérente. C'est un outil d'examen, pas une
reprise de partie.
