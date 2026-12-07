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
| 2.5.2, 14 Veille (SLEEP, mode veille, arrêt de modules SBYCR) | fait (`rom/sh7604.c` : SLEEP réveillé par le FRT, MSTP1, MSTP4, veille profonde réveillée par la NMI) | MSTP du multiplieur et du diviseur (« à poser module arrêté », effet non défini) |
| 3.4 Maître et esclave | fait (`rom/esclave.c`) | |
| 4 Exceptions : remises à zéro, erreurs d'adresse, interruptions, TRAPA, instructions illégales et en créneau | fait (`rom/sh7604.c` : vecteurs 4, 6, 9, 10, TRAPA, PC et SR empilés) | remises à zéro : relanceraient la console |
| 5 INTC : IPRA, IPRB, VCRA à VCRD, VCRWDT, ICR, NMI | fait (diviseur, FRT, WDT par VCRWDT, fin de DMA par VCRDMA0 et 1, ICR, NMI par le SMPC) | SCI (hors du banc) |
| 6 UBC (points d'arrêt) | hors du banc (décision de Francois) | |
| 7 BSC (contrôleur de bus) | fait (BCR1 MASTER, valeurs du BIOS relevées, clé A55AH, compteur de rafraîchissement RTCNT, CMF et interruption CMIE) | |
| 8 Cache | fait (`rom/cache.c`) | coût d'un défaut (sans attendu) |
| 9 DMAC | fait (toutes les tailles, adresses croissantes, décroissantes et fixes, deux voies en priorité fixe, interruptions de fin, erreur d'adresse) | DREQ externe (aucune source connue dans la Saturn, non joué) |
| 10 Diviseur | fait | |
| 11 FRT | fait (comparaisons A et B, CCLRA, débordement, capture) | |
| 12 WDT | fait (intervalle, chien de garde : WOVF, interruption par VCRWDT) | remise à zéro par RSTE : relancerait la console |
| 13 SCI | hors du banc (décision de Francois) | |

## SMPC (ST-169)

| Chapitre | État | Reste |
|---|---|---|
| 2 Commandes système (MSHON, SSHON/OFF, SNDON/OFF, CDON/OFF, SYSRES, CKCHG, NMIREQ, RESENAB/DISA) | fait (attendus du SMPC de MiSTer avec son programme) | MSHON, SYSRES (sans intérêt d'après Francois) |
| 2.5 Horloge, SETTIME, SETSMEM | fait | |
| 3 Périphériques, mode SMPC et mode direct | fait pour tout ce que le cœur offre (`rom/manettes.c`, `manettes.sh` : manette, 3D, volant, souris, rien, adaptateur 6 joueurs) | clavier, pistolet : non offerts par le cœur libretro. Retour en plusieurs paquets fait (deux adaptateurs de six manettes 3D : 86 octets, 3 paquets, suite et arrêt) |

## SCU (ST-097)

| Chapitre | État | Reste |
|---|---|---|
| 2.1, 3.2 DMA | fait (banc à part `tests/scu` et `rom/scu.c`) | |
| 2.2, 3.5 Interruptions | fait (`tests/scu`, `rom/scu.c`) | interruptions externes du bus A : aucune cartouche offerte par le cœur n'en émet (invisible) |
| 2.3, 4 DSP | fait (banc à part `tests/scu-dsp`) | |
| 3.4 Minuteries | fait | |
| 3.6, 3.7 Bus A, RSEL, version | fait (relecture ; attentes de CS1 : 15 attentes allongent une lecture de 30 cycles) | attentes de CS2 (le CD en dépend, laissées au BIOS) |

## Bus A : cartouches et mémoire sauvegardée

| Fonction | État | Reste |
|---|---|---|
| Mémoire sauvegardée interne (32 Ko, octets impairs en 180000H) | fait (`rom/sauvegarde.c`, accès directs et bibliothèque du BIOS, persistance) | |
| Cartouches (sauvegarde, extension de RAM 1 ou 4 Mo, identifiant en 24FFFFFFH) | fait (`rom/cartouche.c`, `CARTOUCHE=` pour lancer.sh) | |

## Bloc CD (ST-038)

| Commandes | État |
|---|---|
| 00-03, 06, 10, 11, 30, 40-48, 50, 51, 61, 63, 65, 66, 70, 73-75 | fait (`rom/cd.c`) |
| 04 Initialize, 05 Open Tray, 12 Scan, 20 Get Subcode Q/RW, 31 et 32 (connexion, dernière destination), 52 à 56 (taille, informations de secteur, recherche de FAD), 60 Set Sector Length, 62 Delete Sector Data, 64 Put Sector Data, 67 Get Copy Error, 71 Read Directory, 72 Get File System Scope, E0 à E2 (authentification) | manque |
| 90H-A6H carte MPEG | fait (`tests/mpeg`, dans `tests/console.sh` : mise en route, connexions et flux relus, lecture d'une vidéo, drapeaux, états, taille, fin) ; A7H-AAH (copies d'images et de secteurs) : non émulées par Kronos, formats à reprendre de la rétro-ingénierie de la carte |
| Lecture de pistes audio vers le SCSP | fait (piste 3 audio, entrée EXTS) |

## SCSP (ST-077)

| Fonction | État | Reste |
|---|---|---|
| Mémoire du son, minuteries, interruptions, DMA, MIDI sans appareil | fait | |
| Tranches : enveloppe, TL, LFO, FM, boucles, sources | fait (`rom/scsp_tranche.c`) | fait aussi : les 124 vitesses d'enveloppe (AR, D1R, D2R, RR de 1 à 1FH) et le bruit (SSCTL 1) |
| DSP | fait (banc à part `tests/scsp-dsp`) | |
| Sorties DISDL, DIPAN, EFSDL, EFPAN, MVOL, DAC 18 bits, entrées EXTS | invisible depuis le SH-2 (sauf EXTS par le DSP : manque) |
| 68000 | fait (banc à part `tests/m68k`, interruption dans la machine) | |

## VDP1 (ST-013) et VDP2 (ST-058)

Couverts en détail (`COUVERTURE.md`, plusieurs centaines de scènes). Restent : les cas que le manuel interdit
(VDP1 : tailles nulles, coordonnées hors limites, sans attendu), le moniteur exclusif (laissé de côté par
Francois), le verrou externe des compteurs (pistolet). Les durées de tracé du VDP1 sont couvertes par 24 scènes (`rom/trace.c` : polygones, lignes, polylignes, sprites de tous modes de couleur, calculs de couleur, maillage, HSS, MSB, agrandis, déformés, découpes et pré-découpe) contre le VDP1 de MiSTer simulé, avec l'avancée de COPR.
