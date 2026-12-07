# Inventaire du matériel contre le banc (7 décembre 2026)

Demande de Francois : « est-ce que le banc couvre 100 % du hardware de la Saturn dans toutes ses fonctions
possibles ? ». Réponse : non. Ce document reprend chaque manuel chapitre par chapitre et dit ce que le banc
vérifie (fait), en partie (partiel), pas encore (manque) ou ne peut pas voir depuis le SH-2 (invisible).
`COUVERTURE.md` détaille ce qui est fait ; ce fichier sert de liste de travail pour le reste.

Le banc vérifie chaque fonction sur des cas choisis, pas toutes les combinaisons de registres.

## SH7604 (manuel matériel)

| Chapitre | État | Reste |
|---|---|---|
| 2 CPU, jeu d'instructions | fait (banc à part `tests/sh2`) | |
| 2.5.2, 14 Veille (SLEEP, mode veille, arrêt de modules SBYCR) | manque | SLEEP réveillé par interruption ; MSTP des modules |
| 3.4 Maître et esclave | fait (`rom/esclave.c`) | |
| 4 Exceptions : remises à zéro, erreurs d'adresse, interruptions, TRAPA, instructions illégales et en créneau | partiel (interruptions ; le reste dans `tests/sh2` pour les instructions) | erreurs d'adresse et instructions illégales vues de la machine entière |
| 5 INTC : IPRA, IPRB, VCRA à VCRD, VCRWDT, ICR, NMI | partiel (diviseur, FRT, NMI par le SMPC) | VCRWDT, ICR (front de NMI, mode vecteur), DMAC et SCI comme sources |
| 6 UBC (points d'arrêt) | manque | BARA/BARB, masques, cycles, interruption de niveau 15 |
| 7 BSC (contrôleur de bus) | partiel (BCR1 MASTER) | relecture de BCR1/BCR2/WCR/MCR/RTCSR (valeurs du BIOS), rafraîchissement |
| 8 Cache | fait (`rom/cache.c`) | coût d'un défaut (sans attendu) |
| 9 DMAC | partiel (mémoire à mémoire, SCI) | modes d'adressage, tailles, DREQ externe, deux canaux en priorité, interruptions de fin |
| 10 Diviseur | fait | |
| 11 FRT | partiel (comparaison A, capture par MINIT et SINIT) | comparaison B, remise à zéro sur comparaison, débordement, sortie FTOA/FTOB |
| 12 WDT | partiel (minuterie d'intervalle) | mode chien de garde (remise à zéro interne), drapeau WOVF |
| 13 SCI | partiel (déclenchement du DMAC) | registres, débit, émission et réception internes, drapeaux, interruptions |

## SMPC (ST-169)

| Chapitre | État | Reste |
|---|---|---|
| 2 Commandes système (MSHON, SSHON/OFF, SNDON/OFF, CDON/OFF, SYSRES, CKCHG, NMIREQ, RESENAB/DISA) | fait (attendus du SMPC de MiSTer avec son programme) | MSHON, SYSRES (sans intérêt d'après Francois) |
| 2.5 Horloge, SETTIME, SETSMEM | fait | |
| 3 Périphériques, mode SMPC et mode direct | partiel : manette standard seule | manette analogique, souris, multitap, clavier, pistolet (verrou externe), « pas de périphérique », retour en plusieurs paquets (CONTINUE/BREAK), bit de port 6 broches |

## SCU (ST-097)

| Chapitre | État | Reste |
|---|---|---|
| 2.1, 3.2 DMA | fait (banc à part `tests/scu` et `rom/scu.c`) | |
| 2.2, 3.5 Interruptions | fait (`tests/scu`, `rom/scu.c`) | interruptions externes du bus A (cartouche) |
| 2.3, 4 DSP | fait (banc à part `tests/scu-dsp`) | |
| 3.4 Minuteries | fait | |
| 3.6, 3.7 Bus A, RSEL, version | fait (relecture) | effet des attentes du bus A (CS2 du CD) |

## Bus A : cartouches et mémoire sauvegardée

| Fonction | État | Reste |
|---|---|---|
| Mémoire sauvegardée interne (32 Ko, octets impairs en 180000H) | manque | lecture et écriture, octets pairs |
| Cartouches (sauvegarde, extension de RAM 1 ou 4 Mo, identifiant en 24FFFFFFH) | manque | dépend de la cartouche branchée par kronos-run |

## Bloc CD (ST-038)

| Commandes | État |
|---|---|
| 00-03, 06, 10, 11, 30, 40-48, 50, 51, 61, 63, 65, 66, 70, 73-75 | fait (`rom/cd.c`) |
| 04 Initialize, 05 Open Tray, 12 Scan, 20 Get Subcode Q/RW, 31 et 32 (connexion, dernière destination), 52 à 56 (taille, informations de secteur, recherche de FAD), 60 Set Sector Length, 62 Delete Sector Data, 64 Put Sector Data, 67 Get Copy Error, 71 Read Directory, 72 Get File System Scope, E0 à E2 (authentification) | manque |
| 9x carte MPEG | invisible sans la carte |
| Lecture de pistes audio vers le SCSP | manque |

## SCSP (ST-077)

| Fonction | État | Reste |
|---|---|---|
| Mémoire du son, minuteries, interruptions, DMA, MIDI sans appareil | fait | |
| Tranches : enveloppe, TL, LFO, FM, boucles, sources | fait (`rom/scsp_tranche.c`) | toutes les vitesses d'enveloppe (seulement quelques-unes), bruit (SSCTL 1) |
| DSP | fait (banc à part `tests/scsp-dsp`) | |
| Sorties DISDL, DIPAN, EFSDL, EFPAN, MVOL, DAC 18 bits, entrées EXTS | invisible depuis le SH-2 (sauf EXTS par le DSP : manque) |
| 68000 | fait (banc à part `tests/m68k`, interruption dans la machine) | |

## VDP1 (ST-013) et VDP2 (ST-058)

Couverts en détail (`COUVERTURE.md`, plusieurs centaines de scènes). Restent : les cas que le manuel interdit
(VDP1 : tailles nulles, coordonnées hors limites, sans attendu), le moniteur exclusif (laissé de côté par
Francois), le verrou externe des compteurs (pistolet), une partie des durées de tracé du VDP1.
