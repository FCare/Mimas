# Plan de couverture du banc matériel

État au 5 décembre 2026 (soir), Vulkan seul : 1131 vérifications en NTSC, 1140 sur le disque PAL. Méthodes : **M** scène capturée et comparée à l'image rendue par le modèle de référence de l'hôte (`modele/vdp2ref.c`) à partir de l'état livré par le programme, **V** valeur relue par le programme, **Z** zone du tampon
d'image du VDP1 relue et comparée à un modèle, **S** scène capturée et comparée à une image
calculée sur l'hôte, **T** mesure de temps (compteurs H/V du VDP2, FRT du SH-2).

Sources : VDP1 et VDP2 dans leur version corrigée (Kronos Team Fixes v1.0, dossier `corrigee`) ;
les passages dont dépendent les attendus actuels ont été comparés page par page à la
traduction d'origine : aucun ne change sur le fond, et deux corrections confirment le banc
(p. 80 du VDP1 : MSB ON ne change que le bit 15 ; p. 204 du VDP2 : les bits de priorité absents
d'un type de sprite sont lus à 0). Autres manuels Sega dans `~/workspace/saturnVulkan-refs/sega-docs` (ST-013-R3 VDP1 et son
supplément, ST-058-R2 VDP2, ST-097-R5 SCU, ST-210 précautions SCU, ST-077-R2 SCSP, ST-169-R1
SMPC, ST-038-R1 interface CD, bulletins techniques 15, 22, 25, 33, 36, 37, 39, SOA-6, SOA-7).

## Ce qui existe ailleurs, et ce qu'on en fait

| Banc | Contenu | Usage ici |
|---|---|---|
| yabauseut (Yabause, Theo Berkau, GPL) | SCU DSP, SCU, SMPC, SCSP, CD-block, quelques scènes VDP2 ; VDP1 presque vide ; surtout visuel, attendus tirés de mesures sur console | idées de tests et valeurs mesurées pour SCU DSP, SMPC, CD-block ; à porter tranche par tranche, pas tel quel (dépend de la bibliothèque iapetus) |
| saturn-tests (StrikerX3, auteur de Ymir) | SCU DMA | à reprendre dans la tranche SCU |
| ROMs de test de celeriyacon (auteur de Mednafen) | SH-2, SCSP, SMPC, CD-block, avec résultats relevés sur console | pas de dépôt public trouvé (distribuées dans les tickets de Ymir et de Saturn_MiSTer) ; à demander ou à récupérer là |
| exemples libyaul (`~/workspace/libyaul-examples`) | démonstrations visuelles VDP1, VDP2, SCU, SMPC | pas de verdict automatique ; utiles comme modèles de mise en place |
| 240p Test Suite | mires | hors sujet (vidéo analogique) |

Copies locales : `~/workspace/saturnVulkan-refs/bancs`.

## VDP1 (ST-013-R3)

| Sujet | Méthode | État |
|---|---|---|
| MODR (version, PTM1, FCM, TVM), EDSR.CEF, COPR en fin de liste | V | fait |
| Polygone, polyligne, ligne sur les axes et à 45°, coordonnées locales et négatives | Z | fait |
| Découpe système, découpe utilisateur intérieure, extérieure, non demandée | Z | fait |
| Maillage (polygone, ligne, sprite, origine impaire), MSB ON | Z | fait |
| Calculs de couleur : demi-luminance, ombre, demi-transparence, Gouraud uni et ses combinaisons | Z | fait |
| Sprite normal : modes de couleur 0 à 5, points transparents (SPD), codes de fin (ECD), retournements | Z | fait |
| Sprite agrandi (deux points, points de zoom de la figure 6.2), sprite déformé rectangulaire | Z | fait (2 attendus provisoires) |
| Enchaînement : fin, saut, appel, retour, commandes ignorées | Z | fait |
| Gouraud interpolé (quatre couleurs différentes) | Z | fait (scènes `V1 ... GOURAUD` tirées au hasard, attendu du VDP1 de MiSTer simulé) |
| Agrandissement et réduction avec texture non unie, HSS, obliques quelconques, déformés quelconques | Z | fait (35 scènes `V1 ...` tirées au hasard, attendu de MiSTer) |
| Les 16 points de zoom, codes interdits | Z | points de zoom permis faits (`V1 AGRANDIS ZOOM`) ; codes interdits non testés (le manuel les interdit) |
| Zone d'effacement en mode 1 cycle : dans la zone, hors zone, zone partielle, EWLR = EWRR = 0 (tickets 1327, 1351, 1363) ; demi-transparence cumulée (ticket 691) | Z | fait |
| Changement de tampon : modes manuels (effacer, changer, effacer et changer), VBE, image tracée à N visible à N + 1 | V | fait par relecture, sauf la visibilité à N + 1 |
| EDSR en tracé automatique (PTMR = 2) sur trois images (ticket 1466) ; origine locale conservée entre listes (1036) ; calculs de couleur sur palette (474, 557) ; MSB ON avec maillage (957) | V, Z | fait |
| LOPR, COPR en cours de tracé, arrêt forcé (ENDR) | V, T | fait |
| Temps de tracé, dépassement d'une image, interruption de fin de tracé | T | fait en partie : 9 scènes de durée (provisoires, attendu du VDP1 de MiSTer simulé), interruption de fin (IST) ; lecture du tampon pendant un tracé (2) |
| Modes TVMR : 8 bits, rotation, haute résolution, double entrelacement (DIE, DIL, EOS) | Z | 8 bits en haute résolution, double entrelacement (5 scènes), rotation 512 x 512 et 8 bits (4 scènes), rotation 16 bits et HDTV (4 scènes), attendu de MiSTer |
| Bit 15 des points écrits en demi-luminance, Gouraud, demi-transparence | Z | non tranché par le manuel : à relever sur console |
| Valeurs limites : coordonnées -1024 et 1023, origine locale à ±1000, sprites 8 × 1, 8 × 255, 504 × 1, découpes d'un point, coin (511, 255) du tampon | Z | fait |
| Pré-découpe (Pclp), tailles interdites (0), coordonnées hors de -1024..1023 | Z | à faire (le manuel les interdit : relevés sans verdict) |

## VDP2 (ST-058-R2)

Sortie non relisible : scènes capturées (`rom/scenes.c`). Le programme calcule lui-même
l'image attendue, point par point, et la donne à l'hôte avec la capture. Les scènes actuelles
n'utilisent que des plans unis : pour vérifier le rendu des motifs il faudra des plans à
contenu, avec le même procédé.

| Sujet | Méthode | État |
|---|---|---|
| Registres en lecture : TVSTAT, HCNT, VCNT, verrouillage EXLTEN | V, T | fait (`rom/registres.c`, NTSC et PAL) |
| NBG0 à NBG3 en cellules : motifs 1×1 et 2×2, nom de motif sur 1 mot (avec ou sans retournement) ou 2 mots, 16 et 256 couleurs, tailles de plan 1×1, 2×1, 2×2, cartes, défilement entier et à ses bornes, point 0 transparent ou non | M | fait (144 scènes à contenu aléatoire) |
| NBG0 et NBG1 en cellules en 2048 et 32 768 couleurs (72 scènes) | M | fait |
| Bitmaps de NBG0 et NBG1 : quatre tailles, de 16 à 16 M de couleurs, palette, bloc de VRAM, défilement (36 scènes) ; CRAM modes 1 et 2 | M | fait |
| Cellules en 16 M de couleurs (huit accès par cycle, plus que la table 3.4 n'en laisse après un nom de motif) | M | fait (6 scènes, attendu du VDP2 de MiSTer simulé : nom de motif en B0, huit accès aux motifs en A1) |
| Agrandissement et réduction de NBG0 et NBG1 (incréments de 0,25 à 4, ZMCTL), défilement fractionnaire | M | fait (56 scènes) |
| Mosaïque sur les quatre NBG, pavés de 1 à 16 points | M | fait (20 scènes) |
| Cycles d'accès VRAM (CYCxx) : plans éteints si les accès manquent, cas de SOA-6 | M | fait (scènes `CY` et `P`, attendu du VDP2 de MiSTer simulé) |
| Défilement par ligne en X et en Y aux quatre intervalles, zoom par ligne, défilement vertical par colonne sur un et deux plans | M | fait (33 scènes, dont 12 provisoires sur le Y par ligne) |
| RBG0 en cellules : paramètres A et B, translations, échelles, quarts de tour, cisaillement, centre et point de vue, dépassements 0, 2 et 3, plans 1×1 à 2×2, 16 plans | M | fait (27 scènes) |
| RBG0 : tables de coefficients en VRAM (par ligne, par point, un ou deux mots, quatre modes, transparence), modes de paramètres 2 et 3 | M | fait (15 scènes) |
| RBG0 : coefficients en CRAM, couleur de ligne tirée des coefficients, motif de dépassement, bitmap ; RBG1 ; rotations d'angle quelconque (précision selon MiSTer) | M | bitmap (18 scènes), RBG1 (24 scènes), motif de dépassement (3 scènes) et angles quelconques (5 scènes, attendu de MiSTer) faits ; coefficients en CRAM (3 scènes) et couleur de ligne tirée des coefficients (1 scène), attendu de MiSTer |
| Fenêtres de transparence : W0, W1, fenêtre de sprites, intérieur ou extérieur, OU ou ET, les 54 combinaisons sur NBG0, sur les sprites, puis sur NBG0 à NBG3 et sprites ensemble | S | fait (162 scènes) |
| Fenêtres : bornes (un point, une ligne, une colonne, plein écran, début après fin, fin hors écran, bit 0 de X), fenêtre par ligne | S | fait (20 scènes, 2 provisoires) |
| Fenêtre de calcul de couleur sur NBG0 et sur les sprites (tickets 568, 1002) | S | fait (4 scènes) |
| Fenêtres sur RBG0, fenêtre de paramètres de rotation, modes haute résolution et entrelacés | S | fait (RBG0 : 5 scènes de fenêtres, fenêtre de paramètres par les scènes `K MODE 3`) |
| Types de sprites 0 à 7 : bits de priorité vers les registres PRISA à PRISD | S | fait (32 scènes) |
| Priorités : égalités (sprite, NBG0, NBG1, NBG2, NBG3), priorité 0, priorité 7 ; sprites RVB et palette mêlés ; décalage CRAM des sprites | S | fait (9 scènes) |
| Ombre normale, ombre MSB transparente et sur sprite, ombre sur le fond (tickets 902, 614, 701) | S | fait (7 scènes) |
| Réglages de fenêtres relevés dans les sauvegardes d'état des tickets de Kronos (91 jeux et situations) | S | fait |
| Types de sprites 8 à F (tampon 8 bits), fonction spéciale de priorité, sprites sur RBG0 | M | fait (sprites sur RBG0 : 6 scènes, priorités, fenêtre, calcul de couleur) |
| Calcul de couleur des sprites par rapport (bits CC, condition SPCCCS) | S | fait (2 scènes, tolérance d'un cran : le manuel ne donne pas l'arrondi) |
| Calcul de couleur étendu en CRAM mode 0 sans écran de ligne (tickets 771, 812) | S | fait (4 scènes) |
| Calcul de couleur : addition, par plan, par point, autres conditions ; écran de ligne ; étendu avec écran de ligne et en CRAM modes 1 et 2 | M | fait (écran de ligne, étendu avec écran de ligne, gradation ; étendu en CRAM modes 1 et 2 : 8 scènes, attendu du VDP2 de MiSTer simulé, identique au modèle) |
| Décalage de couleur A sur les sprites, valeurs moyennes et extrêmes (+255, -256) | S | fait (2 scènes) |
| Décalage de couleur appliqué après le calcul de couleur, A et B selon l'écran du dessus (ticket 690) | S | fait |
| Décalage de couleur CRAM modes 1 et 2, décalages d'adresse CRAM des plans | M | décalages d'adresse CRAM des NBG (12 scènes) et de RBG0 (6 scènes) faits, modes 0 à 2, modèle identique à MiSTer ; décalage de couleur en modes 1 et 2 (3 scènes, attendu de MiSTer) |
| Résolutions (320, 352, 640, 704 ; 224, 240, 256 ; entrelacé), bords | M | fait (256 lignes sur le disque PAL) ; sprites en entrelacé (3 scènes) ; BDCLMD (écran éteint, 2 scènes) ; reste le moniteur exclusif |
| Changements de registres, de VRAM et de CRAM en cours d'image | M | fait au début des lignes (scènes `T` : 8 à un changement, 4 à plusieurs changements par image) ; milieu de ligne commencé (1 scène, point relevé par HCNT, nul dans Kronos) |

## SCU (ST-097-R5, ST-210, bulletins 12, 16, 39)

| Sujet | Méthode | État |
|---|---|---|
| Interruptions : masque IMS, état IST, vecteurs et priorités, V-blank IN/OUT, H-blank IN | V, T | fait dans le banc à part `tests/scu` (avec timers et DMA) ; vu du disque : drapeaux V-blank IN/OUT et H-blank IN sur l'affichage (`rom/scu.c`, 4) |
| Timers 0 et 1 (T0C, T1S, T1MD) | V, T | fait dans la machine (`rom/scu.c`, 5 : minuterie 0 aux lignes 40, 100, 200, minuterie 1 à chaque ligne ou seulement sur la ligne de T0C) ; le détail des registres est dans le banc à part `tests/scu` |
| DMA niveaux 0 à 2 : direct, indirect, pas d'adresse, facteurs de départ, compte, registres après transfert | V | registres dans le banc à part `tests/scu` ; dans la machine (`rom/scu.c`, 6) : niveaux 0 à 2 vers la VRAM et la mémoire du son, mode indirect |
| DSP : chaque instruction, drapeaux, DMA du DSP, fin et interruption | hôte | fait dans le banc à part `tests/scu-dsp` |
| Bus A et B : registres de configuration, version | V | fait (`rom/scu.c`, 6 : ASR0, ASR1, AREF relus 0, RSEL sur son bit 0, version 4 ; attendus de MiSTer et Mednafen, le manuel ne donnant pas les valeurs relues) ; l'effet des attentes du bus A n'est pas mesuré (écrire ASR1 dérangerait le CD, sur CS2) |

## SH-2 embarqué (SH7604, hors jeu d'instructions)

| Sujet | Méthode | État |
|---|---|---|
| DIVU (dépassement, interruption), FRT, WDT, DMAC, INTC, cache (purge, modes) | V, T | cache (`rom/cache.c`, 38), DIVU 32/32 et 64/32 avec dépassements (95, attendus de Mednafen), DMAC mémoire à mémoire (5), comparaison du FRT (4), WDT en minuterie d'intervalle (3), INTC (5 : masque, vecteurs, priorités entre diviseur et FRT, interruption du diviseur) faits (`rom/sh2.c`) ; DMAC sur demande de la SCI (4), NMI par le SMPC ; restent les interruptions externes (IRL, venues de la SCU : vues dans la tranche SCU) |
| Esclave : démarrage et arrêt par le SMPC, FRT d'entrée comme signal entre processeurs | V | fait (`rom/esclave.c`, 13 : SSHON, SSHOFF, nouveau départ, entrée par SYS_SETSINT, bit MASTER de BCR1, diviseurs séparés, MINIT vers l'esclave et SINIT vers le maître ; tous conformes) |

## SMPC (ST-169-R1)

| Sujet | Méthode | État |
|---|---|---|
| Commandes (MSHON, SSHON/OFF, SNDON/OFF, CDON/OFF, SYSRES, CKCHG, INTBACK, SETTIME, SETSMEM, NMIREQ, RESENAB/DISA) : SF, SR, OREG, durées | V, T | commencé (`rom/smpc.c`, 33 vérifications : SETSMEM, SETTIME, INTBACK état, RESENAB/DISA, SSHOFF, SNDON/OFF, durées), attendus du SMPC de MiSTer simulé (HMCS400 et son programme) ; SSHON, CDOFF, CDON, NMIREQ, CKCHG352 et CKCHG320 (en fin de banc) faits ; SYSRES hors banc (il relance toute la machine) |
| INTBACK : état, périphériques, suite et arrêt ; manette numérique, modes directs des ports | V | fait d'après le manuel (manettes au repos par INTBACK en 15 octets et en 0 octet, SR, mode direct du SH-2) |

## SCSP et 68000 (ST-077-R2)

| Sujet | Méthode | État |
|---|---|---|
| Registres communs, timers A, B, C, interruptions vers le 68000 et le SH-2 | V, T | commencé (`rom/scsp.c`, 13 vérifications : mémoire du son en 8, 16 et 32 bits, minuteries A et B, MCIRE, demande d'interruption vers le SCU, intervalle d'un échantillon, tranche suivie par MSLC (4) ; attendus du manuel) ; timer C, registres d'interruption du 68000 (SCIPD, SCIRE, SCIEB) ; DMA (6) ; interruption reçue par le 68000 (3) ; enveloppes, LFO et FM en détail dans `rom/scsp_tranche.c` |
| Tranches : enveloppe, LFO, boucles, FM, relecture par CA et EG | V | fait (`rom/scsp_tranche.c`, 34 : sortie relue par le DSP dans EFREG ; TL, SDIR, IMXL, MIXS, PCM 8 bits, SBCTL, SSCTL, attaque, EGHOLD, KRS, décroissance, DL, relâchement, hauteur, quatre boucles, ALFO, PLFO, FM) ; les sorties vers le DAC (DISDL, DIPAN, EFSDL, EFPAN, MVOL) ne se voient pas du SH-2 |
| DSP du SCSP, MIDI, DMA du SCSP | V | DSP fait dans le banc à part `tests/scsp-dsp` ; DMA (`rom/scsp.c`, 5) ; MIDI sans appareil : drapeaux au repos et sortie vidée (2) |
| 68000 : le jeu SingleStepTests de saturnVulkan est à porter comme `tests/sh2` | hôte | fait dans le banc à part `tests/m68k` (FX68K de MiSTer simulé) |

## CD-block (ST-038-R1)

| Sujet | Méthode | État |
|---|---|---|
| Commandes d'état, lecture, filtres, tampons, système de fichiers ; HIRQ ; durées | V, T | commencé (`rom/cd.c`, 23 vérifications : informations matérielles, sessions, table des matières en 16 et 32 bits, lecture de secteurs connus ; tampons, filtres, répertoire, informations de fichier, Read File : 41 au total ; attendus du manuel et de Mednafen) ; filtrage effectif sur les sous-en-têtes (piste 2 en mode 2), copie et déplacement de secteurs, débit de lecture, temps de recherche (Mednafen, borne de Sega) |

## Feuille de route vers 100 %

Objectif fixé par Francois le 4 décembre 2026 : couvrir toutes les fonctions documentées du
VDP1 et du VDP2. Estimation de départ : la moitié du VDP1, moins d'un cinquième du VDP2.

Le moyen : le modèle de référence de l'hôte. Chaque tranche l'étend à une fonction du manuel,
puis des scènes à contenu aléatoire balaient les réglages de cette fonction. Tant qu'une
fonction n'est pas dans le modèle, il refuse la scène en la nommant (code 2) : la liste de ses
refus est la liste de ce qui reste.

| Tranche | Contenu | État |
|---|---|---|
| V2-1 | NBG en cellules, 16 et 256 couleurs, tous formats de nom de motif, tailles de plan, cartes, défilement entier | fait |
| V2-2 | NBG en 2048 et 32 768 couleurs ; bitmaps (tailles, profondeurs jusqu'à 16 M) ; CRAM modes 1 et 2 | fait (cellules en 16 M et décalages d'adresse CRAM compris) |
| V2-3 | Défilement fractionnaire, zoom et réduction (ZMCTL et ses limites), mosaïque | fait (76 scènes) ; 60 écarts, tous expliqués dans ECARTS.md |
| V2-4 | Défilement par ligne, zoom par ligne, défilement par colonne | fait (33 scènes, 15 écarts expliqués) |
| V2-5 | Calcul de couleur dans le modèle (rapport, addition, par le dessus ou le dessous, étendu, fenêtre de calcul), décalage de couleur, ombres, croisés avec trois plans à contenu et des sprites | fait (26 scènes, 4 écarts) ; gradation, écran de ligne et fond par ligne faits le 5 décembre (17 scènes) |
| V2-6 | Fonctions spéciales : priorité et calcul de couleur par motif et par point, code de fonction spéciale, calcul par le bit de CRAM | fait en cellules (11 scènes, 7 écarts de quelques cellules) et en bitmap (7 scènes, bits BMPR et BMCC de BMPNA, conformes) |
| V2-7 | Sprites : types 8 à F, RVB et palette mêlés dans le modèle, conditions de calcul de couleur | fait côté VDP2 (15 scènes) ; tampon 8 bits du VDP1 affiché : voir V1-3 |
| V2-8 | RBG0 et RBG1 : paramètres A et B, tables de coefficients (4 modes), hors zone, fenêtre de paramètres, 16 plans | première partie faite : RBG0 en cellules, paramètres A et B, transformations exactes, dépassements, tailles de plan (27 scènes). Deuxième partie faite : tables de coefficients, modes 2 et 3 (15 scènes). RBG1 (24 scènes) et RBG0 en bitmap (18 scènes) faits. Faits ensuite : coefficients en CRAM (`K CRAM`), couleur de ligne tirée des coefficients (KLCE), motif de dépassement, angles quelconques et perspective (`R ANGLE`, `R PERSPECTIVE`) |
| V2-9 | Modes d'écran : 352, 640, 704 points ; 240 et 256 lignes ; entrelacements ; bordure (BDCLMD) | fait en partie (16 scènes : 352, 640, 704 points, 240 lignes, entrelacés simple et double densité, fenêtres ; kronos-run capturait déjà ces tailles) ; 256 lignes faites sur le disque PAL (`lancer.sh --pal`) ; sprites en double densité faits (3 scènes) ; BDCLMD fait (écran éteint) ; reste le moniteur exclusif |
| V2-10 | Cycles d'accès VRAM : plans éteints ou dégradés quand les accès manquent | commencé : 9 scènes `CY ...` avec pour attendu le VDP2 du cœur MiSTer simulé (`modele/vdp2_mister`) ; contrôle croisé de la simulation et du modèle sur toutes les scènes (463 sur 552 identiques, écarts listés dans ECARTS.md) |
| V2-11 | Registres lus : TVSTAT, HCNT, VCNT, verrouillage externe | fait (section 11, `rom/registres.c`) sauf le verrouillage par signal externe (pistolet) |
| V2-12 | Temps : registres, VRAM et CRAM changés en cours d'image (interruptions de ligne) | fait au début des lignes (12 scènes, jusqu'à huit changements par image, lignes repérées par HBLANK) ; milieu de ligne commencé (1 scène, point relevé par HCNT), changements par interruption de la SCU (2 scènes) |
| V1-1 | VDP1 en mode normal 16 bits, figures sur les axes | fait |
| V1-2 | Modèle de tracé du VDP1 sur l'hôte : obliques, polygones et sprites déformés quelconques, agrandissement et réduction, HSS, Gouraud interpolé, pré-découpe | fait (35 scènes au hasard, `rom/trace.c`) : l'attendu est le VDP1 du cœur MiSTer simulé par Verilator (`modele/vdp1_mister`, Docker), adapté au manuel sur le code transparent RVB ; provisoire jusqu'à des mesures sur console |
| V1-3 | Tampon 8 bits, rotation, haute résolution, double entrelacement | fait en partie : 8 bits en haute résolution (3 relectures, 10 scènes d'affichage), double entrelacement (5 scènes), rotation 512 x 512 et 8 bits (4 scènes), rotation 16 bits et HDTV (4 scènes) |
| V1-4 | Modes manuels d'effacement et de changement, VBE, arrêt forcé, LOPR, COPR en cours de tracé | fait (14 vérifications, toutes conformes) ; reste « image tracée à N visible à N + 1 » (capture) |
| V1-5 | Durées de tracé, interruption de fin, accès du processeur pendant le tracé | commencé : 9 scènes de durée (provisoires, attendu du VDP1 de MiSTer simulé), rythme du FRT ; interruption de fin (IST) faite ; écriture en VRAM pendant le tracé faite ; lecture du tampon pendant le tracé faite (2 vérifications) |

Les tranches V2-1 à V2-8 et V1-2 à V1-4 ne dépendent que du manuel et du banc. V2-9 demande
une évolution de la capture, V2-12 et V1-5 une tranche « temps » (interruptions, compteurs).
Les SCU, SMPC, SCSP et CD-block restent listés plus haut et viennent après.

Chaque attendu « provisoire » et chaque point « non tranché » est à passer sur MiSTer ou sur
console : le disque de test y démarre tel quel et affiche les écarts.

## Cache du SH-2 (SH7604 Hardware Manual, section 8)

`rom/cache.c`, 38 vérifications de valeur. Le cache n'est allumé que le temps d'un accès,
dans trois routines en assembleur alignées sur l'entrée 0 ; tout le reste se fait cache
éteint. Le banc est lancé avec `kronos_usecache=enabled`.

| Capacité | Section | État |
|---|---|---|
| Purge totale : bits V et LRU à zéro | 8.4.6 | fait |
| Ordre de remplacement (voies 3, 2, 1, 0), valeurs du LRU après défaut et après succès | 8.4.5, tables 8.3 et 8.4 | fait |
| Le cache garde sa copie ; zone sans cache | 8.4.3, 8.5.3 | fait |
| Tableau de données = contenu des voies | 8.4.8 | fait |
| Écriture au travers, avec et sans succès | 8.4.2 | fait |
| Purge associative : ligne présente, absente, voisine et LRU intacts | 8.4.7 | fait |
| Bit OD ; éteindre le cache ne le vide pas | 8.2 | fait |
| TAS | 8.4.4 | fait |
| Mode deux voies | 8.5.4 | fait |
| Bit ID et instructions en cache, indépendance des deux processeurs, coût d'un défaut | 8.2, 8.4.1, 8.5.3 | bit ID fait (4) ; deux caches indépendants faits avec l'esclave (`rom/esclave.c`, 3) ; coût d'un défaut sans attendu (il dépend de la mémoire de la Saturn, que le manuel du SH7604 ne donne pas) |

## Tickets de FCare/Kronos

`TICKETS.md` classe les 338 tickets à pièces jointes. Les 29 de la classe B donnent la suite
immédiate ; les classes C et D disent quelles capacités manquent au banc : une tranche
« temps » (interruptions de ligne, changements de registres en cours d'image, durées) et des
plans à contenu (motifs, bitmaps, RBG0).
