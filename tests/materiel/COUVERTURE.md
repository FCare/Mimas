# Plan de couverture du banc matériel

État au 4 décembre 2026 (soir). Méthodes : **V** valeur relue par le programme, **Z** zone du tampon
d'image du VDP1 relue et comparée à un modèle, **S** scène capturée et comparée à une image
calculée sur l'hôte, **T** mesure de temps (compteurs H/V du VDP2, FRT du SH-2).

Sources : manuels Sega dans `~/workspace/saturnVulkan-refs/sega-docs` (ST-013-R3 VDP1 et son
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
| Gouraud interpolé (quatre couleurs différentes) | Z | à faire : le manuel donne le principe, pas l'arrondi ; relevé sur console d'abord |
| Agrandissement et réduction avec texture non unie, HSS, obliques quelconques, déformés quelconques | Z | à faire, même réserve |
| Les 16 points de zoom, codes interdits | Z | à faire |
| Effacement et changement de tampon : FBCR (1 cycle, manuel effacer, changer, effacer et changer), VBE, EWDR/EWLR/EWRR | Z | à faire (tranche 2) |
| EDSR.BEF, LOPR, COPR en cours de tracé, PTMR = 2, arrêt forcé (ENDR) | V, T | à faire (tranche 2) |
| Temps de tracé, dépassement d'une image, interruption de fin de tracé | T | à faire |
| Modes TVMR : 8 bits, rotation, haute résolution, double entrelacement (DIE, DIL, EOS) | Z | à faire |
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
| Registres en lecture : TVSTAT, HCNT, VCNT, verrouillage EXLTEN | V, T | à faire |
| NBG0 à NBG3 en cellules : tailles de motif, 1 ou 2 mots, 16 à 16 M de couleurs, retournements, tailles de plan, cartes | S | à faire |
| Bitmaps (tailles, profondeurs), défilement, zoom et réduction (limites par nombre de couleurs) | S | à faire |
| Cycles d'accès VRAM (CYCxx) : plans éteints si les accès manquent, cas de SOA-6 | S | à faire |
| Défilement par ligne, par colonne, zoom par ligne, mosaïque | S | à faire |
| RBG0, RBG1 : paramètres A et B, tables de coefficients (4 modes), hors zone, fenêtre de paramètres | S | à faire |
| Fenêtres de transparence : W0, W1, fenêtre de sprites, intérieur ou extérieur, OU ou ET, les 54 combinaisons sur NBG0, sur les sprites, puis sur NBG0 à NBG3 et sprites ensemble | S | fait (162 scènes) |
| Fenêtres : bornes (un point, une ligne, une colonne, plein écran, début après fin, fin hors écran, bit 0 de X), fenêtre par ligne | S | fait (20 scènes, 2 provisoires) |
| Fenêtres sur RBG0, fenêtre de calcul de couleur, fenêtre de paramètres de rotation, W1 par ligne, modes haute résolution et entrelacés | S | à faire |
| Types de sprites 0 à 7 : bits de priorité vers les registres PRISA à PRISD | S | fait (32 scènes) |
| Priorités : égalités (sprite, NBG0, NBG1, NBG2, NBG3), priorité 0, priorité 7 ; sprites RVB et palette mêlés ; décalage CRAM des sprites | S | fait (9 scènes) |
| Types de sprites 8 à F (tampon 8 bits), fonction spéciale de priorité, ombre normale et ombre MSB, sprites sur RBG0 | S | à faire |
| Calcul de couleur des sprites par rapport (bits CC, condition SPCCCS) | S | fait (2 scènes, tolérance d'un cran : le manuel ne donne pas l'arrondi) |
| Calcul de couleur : addition, étendu, par plan, par point, autres conditions ; écran de ligne, fond, ombres | S | à faire |
| Décalage de couleur A sur les sprites, valeurs moyennes et extrêmes (+255, -256) | S | fait (2 scènes) |
| Décalage de couleur B et sur les plans, CRAM modes 1 et 2, décalages d'adresse CRAM des plans | S | à faire |
| Résolutions (320, 352, 640, 704 ; 224, 240, 256 ; entrelacé), bords | S | à faire |
| Changements de registres, de VRAM et de CRAM en cours d'image | S | à faire (c'est le terrain du rendu par bandes) |

## SCU (ST-097-R5, ST-210, bulletins 12, 16, 39)

| Sujet | Méthode | État |
|---|---|---|
| Interruptions : masque IMS, état IST, vecteurs et priorités, V-blank IN/OUT, H-blank IN | V, T | à faire (tranche 4) |
| Timers 0 et 1 (T0C, T1S, T1MD) | V, T | à faire |
| DMA niveaux 0 à 2 : direct, indirect, pas d'adresse, facteurs de départ, compte, registres après transfert | V | à faire (reprendre saturn-tests) |
| DSP : chaque instruction, drapeaux, DMA du DSP, fin et interruption | V | à faire (reprendre yabauseut et les bulletins SOA-8 à 10) |
| Bus A et B : registres de configuration, version | V | à faire |

## SH-2 embarqué (SH7604, hors jeu d'instructions)

| Sujet | Méthode | État |
|---|---|---|
| DIVU (dépassement, interruption), FRT, WDT, DMAC, INTC, cache (purge, modes) | V, T | à faire |
| Esclave : démarrage et arrêt par le SMPC, FRT d'entrée comme signal entre processeurs | V | à faire |

## SMPC (ST-169-R1)

| Sujet | Méthode | État |
|---|---|---|
| Commandes (MSHON, SSHON/OFF, SNDON/OFF, CDON/OFF, SYSRES, CKCHG, INTBACK, SETTIME, SETSMEM, NMIREQ, RESENAB/DISA) : SF, SR, OREG, durées | V, T | à faire |
| INTBACK : état, périphériques, suite et arrêt ; manette numérique, modes directs des ports | V | à faire |

## SCSP et 68000 (ST-077-R2)

| Sujet | Méthode | État |
|---|---|---|
| Registres communs, timers A, B, C, interruptions vers le 68000 et le SH-2 | V, T | à faire |
| Tranches : enveloppe, LFO, boucles, FM, relecture par CA et EG | V | à faire |
| DSP du SCSP, MIDI, DMA du SCSP | V | à faire |
| 68000 : le jeu SingleStepTests de saturnVulkan est à porter comme `tests/sh2` | hôte | à faire |

## CD-block (ST-038-R1)

| Sujet | Méthode | État |
|---|---|---|
| Commandes d'état, lecture, filtres, tampons, système de fichiers ; HIRQ ; durées | V, T | à faire (le disque de test portera des secteurs connus) |

## Ordre proposé

1. VDP1 tranche 1 et valeurs limites : fait.
2. Scènes VDP2 avec sprites (fenêtres, types de sprites, priorités, décalages) : fait.
3. Enchaînement VDP1 vers VDP2 dans le temps : FBCR, effacement, image tracée à N visible à
   N + 1, EDSR/LOPR/COPR ; ombres ; fenêtre de calcul de couleur ; RBG0.
3 bis. VDP2 : plans à contenu (cellules, bitmaps), défilement, zoom, cycles VRAM.
4. SCU : interruptions, timers, DMA, puis DSP.
5. SMPC, périphériques du SH7604, SCSP, CD-block.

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
| Bit ID et instructions en cache, indépendance des deux processeurs, coût d'un défaut | 8.2, 8.4.1 | à faire |
