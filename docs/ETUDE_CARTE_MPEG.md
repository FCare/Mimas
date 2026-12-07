# Étude : émuler la carte Video CD / MPEG de la Saturn

7 décembre 2026. Étude seulement, aucun code écrit. À valider par Francois avant de commencer.

## 1. En bref

- La carte se branche sur le connecteur du bloc CD. Elle ajoute deux décodeurs MPEG-1 (vidéo, audio),
  1 Mo de mémoire et une ROM de 512 Ko. Le SH-2 la pilote par les commandes 90H-AFH du bloc CD.
  L'image arrive au VDP2 par l'**écran externe (EXBG)**, qui prend la place de NBG1. Le son arrive au
  SCSP par la même liaison série que le son CD.
- Les deux usages existent : lire des Video CD (programme lecteur tiré de la ROM de la carte), et
  **jouer une vidéo dans un jeu**. Une poignée de jeux japonais le fait. Seul *Lunar Silver Star Story
  MPEG-ban* exige la carte. *Vatlva*, *Moon Cradle* et *Gungriffon* (Japon) s'en servent s'ils la trouvent
  (voir §4).
- Kronos ne l'émule pas : `Cs2GetHardwareInfo` annonce « pas de carte », les commandes 90H-AFH ne font
  que renvoyer un statut, et le VDP2 ignore EXTEN/EXBGEN. MiSTer et Mednafen (amont) ne l'émulent pas
  non plus. L'arbitrage « manuel, puis MiSTer, puis MiSTer+Mednafen » n'a donc **que le manuel** ici (§6).
- Proposition : émulation haut niveau des commandes dans `cs2.c`, avec un décodeur MPEG-1 logiciel
  repris de pl_mpeg (MIT) et rendu sérialisable. L'écran externe est composé par le GPU comme une
  couche NBG1, ligne par ligne. Le son va dans l'entrée CD du SCSP. Une section KSS `MPEG` complète
  le tout. Le décodage reste sur le processeur, pas en compute shader.
- Effort estimé : **14 à 21 jours de travail de fil**, en 7 étapes (§8). Le homebrew de démo demandé par
  Francois sert aussi de banc.

## 2. Ce que fait la carte

### Matériel (rétro-ingénierie LysergicWarp, `docs/board.md` et `docs/mpeg-cards.md`)

| Élément | Détail |
|---|---|
| Décodeurs | Sega 315-5745 (Hitachi HD814101FE, 144 broches) et Hitachi HD814102F (100 broches). Le firmware les voit comme « LSI A » à 0A100000H et « LSI B » à 0A180000H (vidéo et audio selon erings, non confirmé) |
| Mémoire | 2 × DRAM 256K×16 (1 Mo) ; une seule sur la carte 171-7184A |
| ROM | 512 Ko, vue par le SH-1 en CS6 à 0E000000H. 0 : longueur (4FF8H) du code SH-1 chiffré ; 5000H : en-tête « SEGA SEGASATURN » ; 5100H : lecteur Video CD (code SH-2) |
| Vers le bloc CD | requêtes de données TIOCA1 (vidéo) / TIOCA0 (audio), interruptions TIOCB2 / TIOCA2, DMA SH-1 canaux 2 et 3 |
| Vers le VDP2 | bus RVB numérique 3 × 8 bits (MVR/MVG/MVB) + DTCLK, HSYNC, VSYNC |
| Vers le SCSP | liaison audio série (LRCK, BCK, données), comme le son CD |

Au démarrage, le SH-1 du bloc CD copie le code de la carte en 0907B000H et l'exécute. Ce code remplace
16 des commandes 90H-AFH. La commande E2H copie le lecteur Video CD (à partir de 5000H) dans un tampon,
que le SH-2 relit ensuite.

Versions connues : Movie Card HSS-0119 (1.102), Video CD PAL MK-80310 (1.105, code SH-1 version 2),
cartes Hitachi (1.009, 1.011), Victor RG-VC1/VC2/VC20 (1.002 à 3.000). Aucune ROM de carte ni l'image
*Lunar MPEG-ban* ne sont dans `/run/media/francois/Archives/Saturn`. La ROM ne doit jamais entrer dans git.

### Côté programme (guide Sega « CD communication I/F, MPEG part » et « MPEG library »)

- **Décodeur** : MpInit, SetMode (film, image fixe sur 4 banques, image fixe haute définition, tampon
  de secteurs), sortie VDP2 ou hôte, décodage cadencé par VSYNC ou par l'hôte (DSYNC), Play
  (audio-vidéo synchronisés ou indépendants), pause / gel / ralenti, time code, PTS audio.
- **Flux** : connexion d'une partition du bloc CD au décodeur audio et vidéo, enchaînement du flux
  suivant, filtrage par numéro de flux et de canal (couche système MPEG).
- **Affichage** : fenêtre du tampon d'image (position, agrandissement), fenêtre d'affichage (position,
  taille 352×240 par défaut, décalage en points dox=150 / doy=38, PAL 150 / 45), couleur de bord,
  fondu Y/C, interpolation, mosaïque, flou, clé de luminance (transparence).
- **Sortie hôte** : MpGetImg puis lecture du registre MPEGRGB (RVB555 + bit de transparence).
  Utile pour le banc (§7).
- **Interruptions** : HIRQ MPED / MPCM / MPST et un facteur MPEG sur 24 bits (image commencée, fin de
  séquence, erreurs…). L'état est mis à jour à chaque VSYNC. Une commande envoyée avant VBLANK-IN
  prend effet au cycle suivant.
- **Son** : le guide demande de régler le SCSP « comme pour le CD-DA » (EFSDL/EFPAN des entrées
  externes). Il n'y a pas de volume propre à la carte. Elle coupe le son environ 100 ms au début.

### Côté VDP2 (manuel VDP2 corrigé, §2.5)

EXTEN (180002H) : EXBGEN (bit 0) active l'écran externe, et DASEL (bit 1) choisit la zone d'affichage.
Les données externes deviennent l'écran NBG1. NBG1 disparaît, et ses réglages (transparence, nombre
de couleurs, fenêtres, priorité, calcul de couleur) s'appliquent à l'image de la carte.

## 3. État ailleurs

| Projet | État |
|---|---|
| Kronos (ce dépôt) | Squelette HLE : registres MPEG et MPEGRGB, E2H lisant un fichier ROM (`mpegpath`), aucun décodage, carte annoncée absente, EXBG ignoré. Lunar MPEG : écran noir (forum libretro) |
| Mednafen amont | Rien (commentaire « MPEG decoding » dans `cdb.cpp`) |
| Beetle Saturn (libretro, 2026) | HLE dans `mednafen/ss/mpeg.c`, option désactivée par défaut, ROM `mpeg_card.bin`. Authentification corrigée en octobre 2026 (PR #99). Annoncé : lecteur VCD et intro de Lunar avec le son. Forums partagés sur la fiabilité |
| MiSTer (copie 964714a) | Bloc CD = vrai firmware SH-1, mais la carte est absente (entrées TIOC fixées, zone MPEG du YGR019 sans rien derrière) |
| Ymir amont | Ticket #57 ouvert, rien de fusionné |
| Fork li-clement/Ymir | HLE + pl_mpeg. Image collée sur l'image finale à chaque VBlank (pas une vraie couche VDP2), MP2 mélangé à la sortie SCSP. Jeux « jouables » : Lunar MPEG, Vatlva, Moon Cradle |
| Sega-Saturn-CDB-Emulator (LysergicWarp) | Vrai firmware SH-1 + code de la carte. Pas de décodage MPEG |
| erings, Nova | Cités comme fonctionnels (Nova est fermé, erings a une doc MPEG du firmware) |

## 4. Jeux et disques

| Titre | Usage | Dans l'archive |
|---|---|---|
| Lunar Silver Star Story **MPEG-ban** (T-27904G) | carte obligatoire, toutes les cinématiques. Très strict sur le format du flux | non |
| Vatlva (Japon, Rev A) | intro en plein écran avec la carte. Décodage cadencé par l'hôte (97H) | oui |
| Moon Cradle (Japon, 3 disques) | cinématiques MPEG, flux système maison, placement de fenêtre EXBG | oui |
| Gungriffon (Japon) | vidéos MPEG (la version USA non) | oui (*The Eurasian Conflict*) |
| Sakura Taisen Hanagumi Tsuushin, Falcom Classics (disque 2), disque Chisato Moritaka, Wangan Dead Heat + Real Arrange | cités par des listes de joueurs, non vérifiés | à voir |
| Grandia, Road Avenger, True Love Story | cités par le fork Ymir comme « pas encore corrects », non vérifiés | à voir |
| Video CD, Photo CD, karaoké | lecteur tiré de la ROM de la carte (E2H) | — |

Réponse à la question de Francois : oui, des jeux jouent une vidéo MPEG en cours de jeu, mais peu, et
presque tous seulement au Japon. Le homebrew de démo est faisable (§7), et il sert aussi de banc.

## 5. Difficultés

1. **Pas d'arbitre** : MiSTer et Mednafen sont muets. Le manuel décrit l'interface de programmation, mais
   pas les délais (combien de VSYNC entre l'arrivée des données, l'image affichée et le bit RDY) ni la
   correspondance exacte entre la fenêtre (dox/doy en points) et les points du VDP2.
2. **ROM de la carte** : sans elle, pas de lecteur VCD. Les jeux n'en ont pas besoin si les commandes
   sont émulées haut niveau, sauf l'authentification, qu'on peut simuler. La ROM se fournit en fichier
   externe, comme le BIOS.
3. **Déterminisme** : le décodage doit dépendre seulement du temps émulé (VSYNC émulés, PTS sur une
   horloge 90 kHz dérivée des cycles), jamais de l'horloge de l'hôte. S'il passe dans un autre fil, son
   résultat doit être consommé à un point fixe de l'émulation.
4. **Synchro audio/vidéo** : en mode synchronisé, la carte cale la vidéo sur le PTS audio, et le son
   passe par l'entrée CD du SCSP (exact ou horizons). Il faut un modèle de tampon (VBV, tampon audio)
   pour reproduire les manques et les pauses.
5. **Sauvegarde d'état exacte dès la 1re image** (exigence de Francois) : il faut sérialiser le
   décodeur entier (images de référence avant et arrière, position dans le flux, tampons). pl_mpeg ne le
   permet pas tel quel : il faut le reprendre.
6. **Lunar** est connu pour rejeter des flux que d'autres cartes acceptent. Le découpage du flux doit
   suivre la carte (secteurs mode 2 forme 2, sous-en-tête vidéo/audio, couche système ou vidéo seule).
7. **Effets d'écran** (mosaïque, flou, clé de luminance, fondu) : définis par le guide en paramètres,
   sans formule exacte.

## 6. Architecture proposée

```
disque ─► cs2.c (partitions, filtres) ─► connexion 9AH ─► démultiplexeur MPEG (flux/canal)
                                                            │                 │
                                                   tampon vidéo (VBV)   tampon audio
                                                            │                 │
                         VSYNC émulé ─► décodeur vidéo MPEG-1     décodeur MP2 ─► entrée CD du SCSP
                                            │ (YCbCr, 4 banques)
                         fenêtre, fondu, effets ─► image de la carte (RVB 24 bits par ligne)
                                            │
                     VDP2 : EXBGEN=1 ─► couche NBG1 du shader de composition (Vulkan, par ligne)
                                            └─► oracle logiciel : même calcul en C
```

- **Bloc CD** (`yabause/src/sys/memory/src/cs2.c` + un nouveau `mpeg.c`) : présence de la carte et
  authentification (E0H/E1H, Get Hardware Info), E2H depuis le fichier ROM, les 32 commandes 90H-AFH avec
  leurs états (REJECT/WAIT), HIRQ MPCM/MPST/MPED, facteur d'interruption, tampon de 256 secteurs
  (A9H/AAH), Put Sector Data vers le décodeur. Haut niveau, pas de SH-1 : Kronos émule déjà le bloc CD
  en haut niveau, et la voie bas niveau (firmware SH-1 + code de la carte + registres des LSI non
  documentés) serait un autre projet, bien plus gros.
- **Décodeur** : pl_mpeg (MIT, un seul en-tête) copié dans le dépôt et réécrit pour avoir un état
  explicite (lecteur de bits sur nos tampons, images de référence dans une structure) : sérialisable, sans
  allocation pendant la lecture. Décodage d'une image 352×240 : bien moins d'une milliseconde sur le
  processeur, cadencé par les VSYNC émulés. **Pas de compute shader** pour décoder : le flux de bits est
  séquentiel, et le gain serait nul à cette taille.
- **Écran externe** : registre EXTEN (DASEL, EXBGEN) relevé à chaque ligne avec les autres registres,
  comme dans le rendu par ligne. L'image de la carte (YCbCr + paramètres de fenêtre) est envoyée au GPU.
  Conversion, fenêtre, bord, fondu, mosaïque, flou et clé de luminance se font dans le shader NBG1, ce qui
  garde priorité, fenêtres et calcul de couleur du VDP2. Même calcul en C dans l'oracle (`KRONOS_ORACLE`).
- **Son** : MP2 décodé (44,1 kHz sur VCD) rangé dans le même tampon que le CD-DA. Ce que fait la carte
  pour un flux à 32 ou 48 kHz est à vérifier (question ouverte).
- **KSS** : section `MPEG` v1 (registres, connexions, fenêtres, tampons, état complet du décodeur, image
  affichée). EXTEN s'ajoute à la section VDP2. Version de section augmentée.
- **Option** : carte absente par défaut sauf si un fichier ROM est donné, ou forcée pour les jeux de la
  liste §4 (authentification simulée), à décider.

## 7. Validation et homebrew de démo

**Homebrew `tests/materiel/rom/mpeg.c` + piste de test** :
- Flux de test générés dans le dépôt par script (ffmpeg → MPEG-1 système, rangé en secteurs mode 2
  forme 2 avec le bon sous-en-tête) : mire, compteur d'images incrusté, damiers pour mosaïque et flou,
  ton sinusoïdal pour le son, un flux PAL.
- Démo : vidéo dans une fenêtre au-dessus d'un plan NBG0 et de sprites VDP1, déplacement de la fenêtre,
  fondu, pause / ralenti, changement de flux à la volée. C'est la « vidéo dans un jeu » demandée.
- Vérifications : suite des bits HIRQ et du facteur MPEG, time code et PTS lus à chaque VSYNC, délai entre
  Play et la 1re image, **somme de contrôle des points lus par MPEGRGB** (sortie hôte), et capture du
  VDP2 par kronos-run pour la sortie EXBG.

**Arbitrage** (règle du 6 décembre) :
1. Manuel : guide CD MPEG + bibliothèque MPEG + VDP2 corrigé §2.5. Je téléchargerai et convertirai en
   texte, dans `saturnVulkan-refs/sega-docs`, les pages du guide qui ne sont pas encore en local.
2. Pas de MiSTer, pas de Mednafen amont. À défaut : le comportement du code de la carte décrit par
   LysergicWarp (fiable pour les commandes et les états, puisque tiré du code lui-même), puis Beetle
   Saturn `mpeg.c` et le fork Ymir, **à titre indicatif seulement** (attendus marqués PROVISOIRE).
3. La seule vraie source pour les délais et la géométrie EXBG est une console avec une carte. Le banc
   est fait pour tourner dessus et contrôle lui-même ses sommes par MPEGRGB, sans capture vidéo.
   Francois avait repoussé les mesures sur console ; ici, il n'y a pas d'autre arbitre.
4. Jeux : Vatlva, Moon Cradle, Gungriffon (Japon) dans l'archive ; Lunar MPEG-ban à se procurer.
   Avant/après montrés à Francois.

Le pixel exact de la vidéo ne se discute pas : le décodage IDCT de MPEG-1 est normalisé (IEEE 1180).
On peut viser l'identité avec ffmpeg, en tolérant ±1 sur certains points.

## 8. Étapes et effort

| # | Étape | Fait quand… | Jours |
|---|---|---|---|
| 0 | Sources : pages du guide en local, doc des commandes LysergicWarp, lecture de Beetle `mpeg.c` ; ROM et Lunar MPEG fournis par Francois s'il les a | tableau commande par commande dans ce document | 1 |
| 1 | Homebrew + outil de piste MPEG (sans carte émulée : ne doit que détecter l'absence) | disque construit par le banc, tourne sur console si carte | 2–3 |
| 2 | Bloc CD : carte, authentification, E2H, commandes 90H-AFH, interruptions, connexions, tampon de secteurs | banc : statuts et HIRQ conformes au manuel | 3–4 |
| 3 | Décodeur sérialisable (pl_mpeg repris), démultiplexage, VBV, image fixe, sortie hôte MPEGRGB | sommes MPEGRGB = ffmpeg | 3–5 |
| 4 | VDP2 : EXTEN, couche externe à la place de NBG1 dans le shader et dans l'oracle, fenêtre et effets | captures du banc conformes, oracle = Vulkan | 2–3 |
| 5 | Son : MP2 vers l'entrée CD du SCSP, synchro A/V par PTS, coupure au début | WAV du banc conforme (`KRONOS_WAV`) | 1–2 |
| 6 | KSS `MPEG`, déterminisme, jeux (Vatlva, Moon Cradle, Gungriffon, Lunar), lecteur VCD avec ROM | `savestate.sh` exact en pleine vidéo, avant/après validés par Francois | 2–3 |

Total : 14 à 21 jours. Les étapes 1 à 3 peuvent avancer en parallèle de la 4 (fichiers séparés).

## 9. Questions pour Francois

1. As-tu une carte MPEG (et laquelle) et une console pour faire tourner le banc ? Sans elle, les délais et
   la géométrie EXBG resteront provisoires.
2. As-tu une ROM de carte et l'image *Lunar MPEG-ban* ? Elles ne sont pas dans l'archive.
3. Carte présente par défaut seulement avec une ROM fournie, ou authentification simulée pour les jeux ?

## Sources

- Guide Sega, CD communication I/F (MPEG part) : https://www.infochunk.com/saturn/segahtml_en/prgg/sysg/cdmp/index.htm
- Guide Sega, MPEG library : https://www.infochunk.com/saturn/segahtml_en/prgg/prg1/mpeg/index.htm
- Manuel VDP2 corrigé, §2.5 : `~/workspace/saturnVulkan-refs/sega-docs/corrigee/VDP2_ST-058-R2_Fixed_v1.0.txt`
- ST-038 (interface CD, registre MPEGRGB) : `~/workspace/saturnVulkan-refs/sega-docs/ST-038-R1_CD_interface.txt`
- Rétro-ingénierie du firmware et de la carte : https://github.com/LysergicWarp/Sega-Saturn-CDblock-Reverse-Engineering-Documentation
  (`docs/mpeg-cards.md`, `docs/mpeg-card/commands.md`, `docs/mpeg-card/video-and-audio.md`, `docs/board.md`)
- Émulateur du firmware : https://github.com/LysergicWarp/Sega-Saturn-CDB-Emulator
- erings, doc MPEG : https://github.com/user-none/erings/blob/main/docs/cdblock/saturn_cdblock_firmware.md
- Beetle Saturn : https://abdess.github.io/retrobios/emulators/beetle_saturn/ , https://github.com/Abdess/retrobios/issues/85
- Ymir : https://github.com/ymir-emu/Ymir/issues/57 , fork https://github.com/li-clement/Ymir , décodeur https://github.com/phoboslab/pl_mpeg
- Jeux : https://gamefaqs.gamespot.com/saturn/916393-sega-saturn/faqs/24462 , https://segaxtreme.net/threads/mpeg-card-with-saturn-games.24656/ ,
  https://forums.libretro.com/t/how-do-saturn-games-that-require-mpeg-cards-work/34948
