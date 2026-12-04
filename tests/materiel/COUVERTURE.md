# Plan de couverture du banc matériel

État au 4 décembre 2026. Méthodes : **V** valeur relue par le programme, **Z** zone du tampon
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
| Pré-découpe (Pclp), commandes hors zone, coordonnées extrêmes | Z | à faire |

## VDP2 (ST-058-R2)

Sortie non relisible : scènes capturées. Il faut d'abord le modèle sur l'hôte (tranche 3).

| Sujet | Méthode | État |
|---|---|---|
| Registres en lecture : TVSTAT, HCNT, VCNT, verrouillage EXLTEN | V, T | à faire |
| NBG0 à NBG3 en cellules : tailles de motif, 1 ou 2 mots, 16 à 16 M de couleurs, retournements, tailles de plan, cartes | S | à faire |
| Bitmaps (tailles, profondeurs), défilement, zoom et réduction (limites par nombre de couleurs) | S | à faire |
| Cycles d'accès VRAM (CYCxx) : plans éteints si les accès manquent, cas de SOA-6 | S | à faire |
| Défilement par ligne, par colonne, zoom par ligne, mosaïque | S | à faire |
| RBG0, RBG1 : paramètres A et B, tables de coefficients (4 modes), hors zone, fenêtre de paramètres | S | à faire |
| Fenêtres W0, W1 (rectangle, par ligne), fenêtre de sprites, logique ET/OU par plan | S | à faire |
| Priorités, fonction spéciale de priorité, les 16 types de sprites, sprites RVB et palette | S | à faire |
| Calcul de couleur : rapports, addition, étendu, par plan, par point ; écran de ligne, fond, ombres | S | à faire |
| Décalages de couleur A et B, CRAM modes 0, 1, 2, décalages d'adresse CRAM | S | à faire |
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

1. VDP1 tranche 1 : fait.
2. VDP1 tranche 2 : tampons (FBCR, effacement), EDSR/LOPR/COPR dans le temps, modes TVMR.
3. VDP2 : modèle sur l'hôte et premières scènes (plans en cellules, priorités, fenêtres).
4. SCU : interruptions, timers, DMA, puis DSP.
5. SMPC, périphériques du SH7604, SCSP, CD-block.

Chaque attendu « provisoire » et chaque point « non tranché » est à passer sur MiSTer ou sur
console : le disque de test y démarre tel quel et affiche les écarts.
