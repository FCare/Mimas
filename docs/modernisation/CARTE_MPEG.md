# Carte MPEG (Video CD / Movie Card)

Étude préalable : `docs/ETUDE_CARTE_MPEG.md`. Ce document décrit ce qui est fait (branche
`carte-mpeg`) et comment le vérifier.

## Choix de Francois (7 décembre 2026)

- Tout émuler, mais la carte n'a pas besoin d'être exacte, et pas de SH-1 : la carte est émulée
  en haut niveau, dans le bloc CD de Kronos (lui-même en haut niveau).
- Pas d'authentification simulée : la carte est présente ou non (option), comme sur la console.
- La ROM de la carte (512 Ko) ne sert qu'au lecteur Video CD intégré, que la commande E2H copie
  dans le tampon du bloc CD. Si elle est fournie, c'est le vrai lecteur Sega qui tourne ; sinon,
  notre propre lecteur (`lecteur-vcd/`, libre : Francois veut pouvoir le distribuer avec Kronos).
  Les jeux n'en ont pas besoin.

## Ce qui est fait

| Partie | Fichier | Détail |
|---|---|---|
| Commandes du bloc CD | `yabause/src/sys/memory/src/mpeg_carte.c` | 90H à A6H, AB-AFH ; E0H, E1H (sous-code 1) et E2H ; états des parties (arrêt, préparation 1 et 2, transfert, bascule, reprise), drapeaux d'interruption sur 24 bits, MPST/MPCM/MPED, connexions courantes et suivantes, flux et canaux, fenêtres, bord, fondu, effets, pause, gel, ralenti |
| Alimentation des décodeurs | idem | Lecture des secteurs des partitions connectées (couche système : paquets 0C0H-0EFH, PTS, taille STD ; couche élémentaire), mode effacement, fin de flux (bit EOR, code de fin), reprise sur partition vide |
| Décodeurs | `mpeg_dec.c`, `yabause/src/tools/pl_mpeg/pl_mpeg.h` | pl_mpeg (MIT) recopié avec un compteur d'images décodées ; découpage du flux pour les infos que la carte rapporte (type, référence temporelle, code temporel du GOP) ; quatre bancs d'images |
| Écran externe (EXBG) | `yabause/src/core/video/vulkan/vk_nbg.c`, `vk_vdp2_snap.c` | Copie de la sortie de la carte à chaque fin d'image (quatre emplacements, indice passé avec le message de fin d'image) ; plans Y, Cb, Cr à la suite de la VRAM dans le tampon de l'image ; le programme des plans calcule NBG1 depuis l'image de la carte quand EXBGEN est mis |
| Son | `scsp.c` (`ScspReceiveMpeg`) | Échantillons 44,1 kHz dans la file du son CD, comme la liaison série de la carte |
| Sauvegardes d'état | section `MPEG` version 1 | La carte, puis les décodeurs entiers (structures de pl_mpeg sans pointeurs, images de référence, tampons, bancs) |
| Option | `kronos_mpeg_card` | Désactivée par défaut ; `KRONOS_MPEG_CARTE=1` (ou `--option kronos_mpeg_card=enabled`) pour kronos-run ; ROM : `mpeg_card.bin` dans le dossier système ou `KRONOS_MPEG_ROM`. Interface autonome : Réglages, case « Carte Video CD (MPEG) » et choix de la ROM (lien `mpeg_card.bin` dans son dossier système), pris en compte au lancement d'un disque |

Outils : `KRONOS_MPEG_LOG=1` (commandes et état toutes les 60 images sur la sortie d'erreur),
`KRONOS_MPEG_DUMP=<dossier>` (une image affichée sur `KRONOS_MPEG_DUMP_PAS`, 30 par défaut, en PPM).

## Lecteur Video CD de Kronos (sans ROM de carte)

ROM libre servie par `mpeg_carte.c` quand aucune ROM n'est fournie (`lecteur-vcd/`, voir son
`LISEZMOI.md`) : en-tête, module appelé par le lecteur CD du BIOS (reconnaît le Video CD, charge le
lecteur) et lecteur (Video CD : liste des pistes, lecture, pause, pistes suivante et précédente,
arrêt ; Photo CD : photos une à une et diaporama). Le bloc
de sécurité et les codes de zone sont recopiés du BIOS de l'utilisateur : rien de Sega dans Kronos.

## Séquence du lecteur officiel (relevée sur la ROM de la carte)

Trace du lecteur de la ROM Hitachi v1.011 lancé sur le Video CD de `tests/mpeg`
(`KRONOS_CD_LOG=1` et `KRONOS_MPEG_LOG=1`, `~/.cache/kronos-mpeg/vcd/trace.log`). La carte de
Francois est une **MK-80310** (Video CD Card européenne Sega) ; la ROM de cette carte n'a pas été
extraite, la trace vient du dump « Hitachi two-dots v1.011 » (Sega Viewer V1.011, T-17801C),
de la même famille (PROVISOIRE) :

- Démarrage par le BIOS : 01H (bit MPEG de CR2), E0H sous-code 1 puis E1H (CR2 bas = 2, ce
  qu'attend SYS_CHKMPEG), lecture de l'image du lecteur par E2H (pages de 2048 octets à partir de
  0x5000 dans la ROM), exécution par SYS_EXECDMP. Le lecteur refait lui-même le contrôle par le
  service BIOS 0x06000274 (code à 0x63C6) avant d'appeler SYS_EXECDMP.
- Lancement de la lecture vidéo, relevé image par image :
  - 93H CR2 = 1 : mise en route de la carte (MPED) ;
  - 94H CR1 bas = FF, CR2 = FFFF, CR3 haut = 1 : seul le balayage non entrelacé est posé ; act mode,
    timing de décodage et sortie restent aux valeurs par défaut (film, VSYNC, VDP2) ;
  - aucune 9AH ni 9DH : les connexions et les flux restent aux valeurs par défaut, le lecteur les
    relit par 9BH et 9EH (jeux 0 puis 1, CR3 bit 8) à chaque image, avec 90H ;
  - aucune 95H (MpPlay), 92H, 96H ni A0H-A3H de tout le relevé : la lecture est lancée par le bloc
    CD, pas par une commande de la carte ;
  - bloc CD : 04H (remise à zéro), 48H (sélecteur), 42H/44H/46H (filtre du type de secteur vidéo
    vers la partition 0), 51H (FAD), 30H (secteurs vers la carte), puis 10H Play Disc
    (1080 00A6 0080 0001, FAD 166) ; le lecteur remet les filtres et relance 10H à FAD 168, puis met
    la carte en route (93H CR2 = 1, 94H) pendant la lecture.
- Décompte sur la trace : 2174 lectures de 90H, 4348 de 9BH et de 9EH, 12 commandes 93H (arrêt et
  marche), 2 de 94H, 7 de E0H, 10 de E1H, 3 de E2H ; rien d'autre côté carte.

Conséquences pour la démo : 93H, 94H, 9BH, 9EH et le couple 30H/10H sont bien ceux du lecteur
officiel. La démo pose en plus 9AH et 9DH (ce que le lecteur laisse en valeur par défaut), 95H
(absente de la ROM : inutile pour lancer la lecture), 92H et A0H-A3H (masque d'interruption,
fenêtres, bord et effets), commandes de la bibliothèque SBL plutôt que du lecteur intégré.

## Voie du BIOS vérifiée de bout en bout (17 décembre)

Le Video CD PAL (`~/.cache/kronos-mpeg/vcd-pal/vcd-pal.cue`, 300 secteurs de piste 1, prégap de
150, piste 2 de 896 secteurs) joué dans Kronos avec la carte branchée et la ROM Hitachi v1.011,
**sur les deux BIOS** — multinorm v1.01 et EU v1.01a (M6) — donne la même chaîne :

- le BIOS ne démarre pas le disque (pas de zone d'amorçage Saturn) et prend sa voie carte :
  01H, E0H sous-code 1 puis E1H, E2H pages 0-1 (en-tête), E2H pages 2-3 (module), 93H ;
- le module (table d'entrées en ROM 0x6EC8 : `0x00200014` identification, `0x0020017C` démarrage)
  reconnaît le disque et rend **5** (Video CD) ; sa fonction de démarrage charge alors 64 pages à
  partir de la page 4 par `SYS_GETMPEGROM(4, 64, 0x00204000)` (128 Ko du lecteur) ;
- le lecteur s'affiche : écran bleu « VICTOR COMPANY OF JAPAN / SEGA ENTERPRISES / Hitachi,
  Ltd. 1995 », puis l'interface (Track 01, Time, boutons). L'appui sur **C** (bouton Saturn, pas
  A ni START) sur Play lance la lecture : 94H, 96H, 95H, puis 9AH (signal de démarrage du flux
  vidéo); l'image MPEG s'affiche (mires de `flux.mpg`, décompte), « Info Play ».
- Le banc `tests/mpeg` ne peut pas emprunter cette voie au démarrage : son disque est un jeu, le
  BIOS ne charge donc pas son lecteur CD. La fonction 0 du module (ROM 0x6014) commence par appeler
  0x0602603C, routine du lecteur du BIOS chargée en 0x06002000+ ; appelée depuis un jeu elle saute
  dans une zone vide (« Master SH2 invalid opcode », PC 0x0602603C). Le banc se limite donc à
  `SYS_GETMPEGROM` (4 pages lues, en-tête « SEGA SEGASATURN » vérifié) ; la voie complète se vérifie
  avec le disque Video CD lui-même.

Les cinq ROM de cartes disponibles ont été jouées de la même façon (VCD PAL, BIOS EU v1.01a, 2200
images, appui sur C à l'image 1500) : chacune émet 94H, 96H, 95H puis une commande 9AH et affiche
la vidéo. Pour les cinq versions :

| ROM | Commandes après C | Image à 1800 |
|---|---|---|
| Hitachi one-dots v1.009 | 9AH ×1, 94H ×655, 95H ×1 | mires et décompte, interface commune |
| Hitachi two-dots v1.011 | 9AH ×1, 94H ×677, 95H ×1 | idem |
| JVC RG-VC20 v3 | 9AH ×1, 94H ×677, 95H ×1 | idem, mais interface propre à la v3 (barre de couleur, pas d'OSD « Track/Time ») |
| Victor RG-VC2 v2.000 | 9AH ×1, 94H ×677, 95H ×1 | mires et décompte, interface commune |
| Victor RG-VC2 v2.001 | 9AH ×1, 94H ×677, 95H ×1 | idem |

Les v2 (Victor) sont les plus proches de la MK-80310 de la console (firmware SH-1 version 2,
répond 2 à Get Hardware Info) : dans l'émulation elles lisent donc le VCD PAL comme la v1.011,
ce qui conforte que le problème console est en amont du lecteur (secteurs du bloc CD jamais
déposés dans la carte), pas dans le lecteur ni dans le disque.

## Relevé sur console (carte PAL Sega MK-80310, 17 décembre)

Deux disques ont été joués sur la console de Francois (Video CD Card européenne Sega **MK-80310**,
qui répond **version 2** à Get Hardware Info) : le disque NTSC (18 conformes, 34 écarts) puis le
disque PAL ci-dessous. Dans les deux cas **aucune image ne s'affiche** (le texte du programme et
l'écran des écarts, si ; la zone de l'écran externe reste au fond).

### Disque PAL (piste 2 en 352 × 288, 94H CR3 = 0200H) : 52 vérifications, 19 conformes, 33 écarts

Le relevé vient des six photos de l'écran des écarts (`bm_ecarts()`). Les numéros sont ceux de
l'écran : l'indice de l'entrée dans le bloc du banc (les conformes ne sont pas affichées).

Ce qui marche :

- la chaîne de mise en route : 04H, présence, contrôle BIOS SYS_CHKMPEG par 0x06000274, E1, version
  (relevée 2), 93H avec MPED ;
- la **carte accepte 94H en PAL** : l'état de la partie vidéo après 94H est 0x2A (audio en
  préparation 1, décodage arrêté, vidéo en préparation 1), et l'état ne montre plus le 0x80 du
  début — le correctif de balayage a donc bien pris effet ;
- la carte garde ce qu'on lui règle : relectures 9BH (connexion courante et suivante) et 9EH, 94H
  en mode image fixe et en mode tampon de secteurs, rejets attendus de A7H/A9H hors mode (A7H en
  mode film, A7H en tampon de secteurs, A9H hors tampon, A9H au delà de 256) ;
- le bloc CD accepte 30H (état 1) et 10H Play Disc (état 0, BUSY) et la lecture tourne : les bits
  de HIRQ vus pendant la boucle (0x1FD5) comprennent CSCT (fin de secteur, pour chaque secteur),
  PEND (fin de la plage jouée), ESEL, EHST, SCDQ, MPED, MPCM.

Ce qui ne marche pas, et qui empêche la vidéo :

| # | vérification ou relevé | attendu | obtenu | lecture |
|---|---|---|---|---|
| 2 | VERSION MPEG AVANT CONTROLE (relevé) | — | 00000000 | pas de contrôle avant la séquence BIOS |
| 3 | VERSION MPEG APRES CONTROLE (relevé) | — | 00000002 | **la carte répond version 2** ; l'émulation pose 1 (PROVISOIRE) |
| 7 | ETAT INITIAL | 19 | 80 | la carte n'est pas encore prête quand on lit 90H juste après 93H (80H = marqueur « pas prêt ») ; MPED est venu plus tard (vu dans HIRQ) |
| 8 | CD APRES 30H (relevé) | — | 00000001 | 30H accepté (état pause) |
| 14 | CD APRES PLAY DISK (relevé) | — | 00000000 | 10H accepté (BUSY) |
| 15-19 | VSRDY, VORDY, VOSTRT, PSTRT, GSTRT | 1, 4, 8, 100, 200 | 0 | aucun drapeau vidéo ou son |
| 20-25 | SQSTRT, VEOR, AEOR, ARRET, ASRDY, AOSTRT | 800, 2000, 8000, 1, 10000, 80000 | 0 | aucun drapeau de fin ou de départ de son |
| 26 | ETAT TRANSFERT ATTEINT | 4 | 2 | la partie vidéo ne quitte jamais la préparation 1 : elle attend des secteurs |
| 27-28 | 91H CR3/CR4 CUMULE (relevés) | — | 0 | rien dans les autres mots de 91H non plus |
| 29-30 | TAILLE H / V (9F en pleine lecture) | 160 / 120 | 0 / 0 | la carte n'a aucune image à décrire (le 120 prouve la build PAL) |
| 31-32 | TAILLE H / V (9F après la lecture) | — | 0 / 0 | idem |
| 33 | HIRQ VU PENDANT LA LECTURE (relevé) | — | 00001FD5 | CSCT : le bloc CD termine bien des secteurs ; MPED vu |
| 34-37 | SECTEURS PART 0/1 à 60 et 120 images | — | 0 / 0 / 0 / 0 | **rien n'arrive dans les partitions de la carte** |
| 38-39 | VCNT ECOULES / IMAGES DE LA BOUCLE | — | 707 / 708 | la boucle a bien tourné ses 1800 images |
| 40-43 | IMAGE PREMIERE, IMAGE ARRET, CODE TEMPOREL, PTS SON | — | 0 | aucune image n'a été décodée |
| 45 | CONNEXION SUIVANTE PART VID | 304 | 104 | la carte ramène la couche de la vidéo de 03 à 01 (champ d'un bit ou révision) |
| 50 | ETAT APRES 94H IMAGE FIXE (relevé) | — | 0000002A | 94H bas = 1 accepté (préparation 1 des deux parties) |
| 51 | SECTEURS DEPOSES 10 11 12 (relevé) | — | 1 | **trois dépôts 64H, un seul secteur rangé** : notre protocole de dépôt perd des secteurs sur la vraie carte |
| 52 | A8 ECRIRE IMAGE : FIN | 0 | 1FF | le travail A8 est accepté mais ne finit pas (MPED absent en 60 images), faute des trois secteurs |
| 54-55 | A7 LIRE IMAGE : FIN, A7 SECTEURS PAR PLAN | 0, 10101 | FF, 0 | A7 rejetée parce que le travail A8 est resté en cours (un travail en cours fait rejeter le suivant) |
| 56-58 | A7 PLAN Y / CR / CB RELU | 400 | 0 | rien à relire |
| 59-60 | A8 MODE 0 : FIN, SECTEURS GARDES | 0, 3 | FF, 2 | A8 mode 0 rejetée ; 2 secteurs sur 3 seulement (même perte des dépôts) |
| 61 | ETAT APRES 94H TAMPON SECTEURS (relevé) | — | 0000002A | 94H bas = 4 accepté |
| 65-73 | AA/A9 : fins et contenus | 0, 0, 0, 2, 400, 400, 0, 0, C00 | FF, 1, FF, 0, 0, 0, FF, FF, 0 | tous les travaux suivants sont rejetés (le travail A8 est toujours en cours) ; un secteur disparaît quand même |

Les conformes (19) sont la mise en route, les relectures 9BH/9EH, les deux états après 94H et les
quatre rejets attendus : la carte répond, accepte les commandes de la démo et garde ses réglages.
Elle ne reçoit simplement jamais de secteurs, et le chemin des copies manuelles perd la plupart de
ses dépôts.

### Où la chaîne casse

1. **La carte n'est pas la cause côté MPEG.** Elle accepte 93H (MPED), 94H PAL (état 0x2A), les
   connexions et les flux (relus identiques) ; elle reste en préparation 1 parce qu'aucune donnée
   n'arrive dans la partition 0.
2. **Le bloc CD joue** : 30H accepté, 10H accepté, CSCT pour chaque secteur, PEND en fin de plage.
   Mais aucun secteur n'atteint la partition 0 (ni 1) aux images 60 et 120, et le compteur n'est
   pas relu plus tard : ces deux seules mesures ne prouvent pas l'absence totale, mais la carte
   n'est jamais sortie de la préparation 1, ce qui va dans le même sens.
3. **La configuration des filtres n'est pas vérifiée.** La démo envoie 48H, 30H, puis 42H/44H/46H
   deux fois, en rafale, sans regarder l'octet d'état de chaque réponse. Or sur la vraie carte ces
   commandes passent par des tâches asynchrones (4 pour les filtres, 5 pour 30H) et une commande
   répondue WAIT **n'est pas exécutée**. L'émulation les applique immédiatement : elle ne peut pas
   montrer la perte.
4. Le relevé de `HIRQ` (0x1FD5) ne contient ni DRDY ni BFUL : rien n'a transité par le tampon.

### Relevé sur console du disque v3 (PAL, 17 décembre) : 62 vérifications, 22 conformes, 40 écarts

Sept photos de l'écran des écarts (indices 0 à 88 du bloc, conformes non affichés). Ce qui ressort :

- **les réglages du bloc CD sont acceptés mais ne prennent pas** : 42H/44H/46H répondent CMOK, mais
  les relectures 43H/45H rendent 0 pour les deux filtres et 47H rend 0x00FF (filtre 0) et 0x01FF
  (filtre 1), c'est-à-dire l'état par défaut posé par 48H (`48H CR1 = FC` : sortie vraie vers la
  partition du même numéro, sortie fausse débranchée) ;
- **aucun réessai WAIT** (0 partout) : les réponses étaient donc CMOK ; un REJECT (0xFF) n'était pas
  relevé et serait passé inaperçu ;
- **31H = 0x000000FF** (aucun filtre relié au lecteur) et **32H = 0x000000FF** (aucun secteur
  distribué) ;
- 24 CD APRES PLAY DISK = 0 (BUSY) et 43 HIRQ VU = 0x00001FD5 (CSCT pour chaque secteur, PEND, MPED ;
  ni DRDY ni BFUL) : le bloc CD termine bien des secteurs, mais rien n'atteint les partitions ;
- état de la partie vidéo bloqué à 2 (préparation 1), aucun drapeau de 91H, 9FH à 0, aucun code
  temporel ; connexion suivante 0x0104 au lieu de 0x0304 (la couche vidéo retombe de 3 à 1) ;
- copies A7H-AAH : A8 rend 0x1FF (accepté, sans fin) et garde 2 secteurs sur 3 déposés ; A7/A9/AA
  rendent 0xFF (rejet) ou 0.

Lecture : la carte répond et la lecture tourne, mais les réglages des filtres ne prennent pas et
aucun secteur n'a de route. Deux causes restent possibles, toutes deux mesurables : la **porte de
distribution** (0x0f000788 ; ouverte par le contrôle du disque, et fermée, chaque secteur terminé
efface les connexions du lecteur — ce que 31H = FF montre) et une réponse REJECT ou une tâche qui
n'a pas pris le réglage alors que la réponse CMOK est mise en cache tout de suite.

### Disque de diagnostic v3 (construit et vérifié en émulation, 17 décembre)

Le banc (`tests/mpeg/rom/mpeg.c`) mesure maintenant la chaîne avec les précautions suivantes :

- **réessai sur WAIT** : `commande()` regarde désormais l'octet de statut de la réponse et renvoie la
  commande tant qu'elle vaut 80H (WAIT), une fois par image, en les comptant (`REESSAIS SUR WAIT`) ;
- **relecture de la configuration des filtres** : 43H (conditions), 45H (mode) et 47H (sorties) des
  filtres 0 et 1, neuf vérifications qui disent si les 42H/44H/46H ont bien été exécutées (9BH ne les
  montre pas : il lit les connexions de la carte, pas celles du bloc CD) ;
- **filtre relié au lecteur** : 31H à l'image 30, vérifié à 0 ; FFH voudrait dire que 30H a été perdue
  ou que la porte de distribution est fermée (échec du contrôle du disque) ;
- **partition atteinte** : 32H à l'image 120 (`PARTITION DU DERNIER SECTEUR`), 0 pour la vidéo, FFH
  si aucun secteur n'a été distribué ;
- **sondage continu des partitions** : 51H sur les partitions 0 et 1 à chaque image, avec le maximum
  gardé (`SECTEURS PART 0/1 MAXIMUM`) au lieu des seuls points 60 et 120.

En émulation : 62 vérifications, 62 conformes, 0 écart (référence `tests/mpeg/reference/resultats.tsv`
mise à jour). Relevés : partitions 0 et 1 à 0xA8 et 0x23 au plus, 31H = 0, 32H = 0, aucun réessai
(le bloc CD émulé applique tout de suite). Disques prêts : `~/.cache/kronos-mpeg/demo-v3`
(NTSC) et `~/.cache/kronos-mpeg/demo-pal-v3` (`mpeg-pal.cue`, PAL, 62 conformes aussi).

Le relevé v3 a tranché : aucun réessai WAIT et relectures 43H/45H à 0 — les réglages des filtres
n'ont pas pris, sans qu'une réponse WAIT l'explique. Le disque v5 ci-dessous mesure pourquoi.


### Disque v5 (construit et vérifié en émulation, 17 décembre)

Le relevé v3 montre que les réglages n'ont pas pris sans qu'on sache pourquoi (CMOK, pas de WAIT).
Le disque v5 (dans `~/.cache/kronos-mpeg/demo-pal-v5/mpeg-pal.cue` ; NTSC : `demo-v5`) lève
l'ambiguïté :

- **statut de chaque réglage** : `reglage()` relève l'octet de statut de la réponse de 42H/44H/46H
  (les deux filtres) et de 30H, groupés en deux relevés `STATUTS 42 44 46 FILTRE 0/1` et
  `STATUT 30H` ; un REJECT (0xFF) ne passe plus inaperçu ;
- **fin de tâche** : `reglage()` attend ESEL après chaque commande (tâche 4 pour les filtres, tâche
  5 pour 30H — `sector-buffer.md`, « Task 4 » et « Settings ») et compte les réglages sans ESEL en
  30 images (`ESEL MANQUANTS (REGLAGES)`) ;
- **ordre du lecteur officiel** : 48H, puis les filtres, puis 30H (la v3 liait le lecteur avant de
  régler les filtres) ;
- **contrôle du disque** : `E1` sous-code 0 relu (`CONTROLE DU DISQUE (E1 SOUS-CODE 0)`) — un
  résultat 3 ferme la porte de distribution et aucun réglage de filtre ne peut alors faire passer
  un secteur ; 31H est vérifié juste après 30H, avant la lecture.

L'écran des écarts tient désormais une entrée par ligne et 24 par page (lignes 1 à 24, pied aux
lignes 25-26) : sur console, 71 entrées non conformes, soit **trois photos au lieu de sept**.
Émulation : 63 vérifications, 63 conformes, 0 écart, 30 relevés (référence `resultats.tsv` mise à
jour ; 31H rend 0 et les statuts 0x01 partout).

À lire sur les photos : statuts à 0xFF = commande rejetée ; statuts à 0x01 mais ESEL manquants =
tâche qui n'a pas pris le réglage ; E1 sous-code 0 à 3 = porte de distribution fermée par le
contrôle du disque (le CD-R homebrew n'a pas la marque de sécurité) ; tout conforme (statuts 0x01,
ESEL présents, E1 à 4, 31H à 0, 43H/45H aux valeurs réglées) = chaîne des filtres réparée, la
vidéo devrait jouer.


### Disques v6 à v8 (17 décembre)

Le relevé console du v5 est resté à 30 conformes et 33 écarts, sans image. En comparant le flux du
banc au disque de vcdimager, deux secteurs du flux (0, en-tête de pack, et 2, paquet son) étaient
classés 0x60, sans bit vidéo ni son : le filtre du lecteur les jetait et le flux commençait au
milieu. `construire.sh` donne désormais à chaque secteur le genre du prochain paquet de données,
garde EOR sur le dernier secteur vidéo et le dernier son (ffmpeg n'écrit pas le code de fin B9) et
EOF sur le dernier secteur. Émulation : 63 conformes sur 63.

Le disque v7 (64 vérifications) ajoute une phase témoin avant les vérifications détaillées : elle
rejoue la configuration du lecteur officiel — un seul filtre, sans condition (44H mode 0, 42H à
zéro), tout vers la partition 0, 46H vrai → partition 0 et faux débranché, 30H, puis lecture. Pour
que l'image soit propre, la vidéo est seule connectée (9AH, son sur la partition FF) : deux
décodeurs sur une même partition se volent les secteurs, le mode de connexion (bit 04H) les
retirant au premier qui les prend ; et le transfert automatique de la vidéo est activé (95H, son
automatique coupé) pour que le décodeur attende le remplissage du tampon STD.

La phase témoin ne reprend pas le contrôle du numéro de fichier du lecteur (44H `4401`, fid 0) : la
carte émulée le compare au numéro du secteur (fichier 1 sur la piste 2) et jetterait tout ; sur un
vrai Video CD le lecteur ne peut donc pas être strict, et 44H mode 0 dit la même chose sans
ambiguïté. Émulation : 64 conformes sur 64, en PAL et en NTSC, mire visible dès le début du test
(image 900, compteur 5) ; référence `resultats.tsv` réécrite.

Le disque v8 (17 décembre) reprend le relevé console du v7 (30 conformes, 34 écarts, aucune image)
et cherche la cause dans l'image gravée elle-même. Elle est désormais bâtie comme une image de jeu :
piste 1 brute **MODE1/2352** (synchro, en-tête MSF, EDC, ECC P et Q ; `ode.py` reproduit octet pour
octet le secteur de WipEout), EDC sur les secteurs forme 2 de la piste 2 comme sur un vrai Video CD,
et surtout **prégap de 2 s déclarée** (INDEX 00/INDEX 01) avant la piste 2 : sans elle, le graveur
place quand même ses deux secondes réglementaires et les données se retrouvent 150 secteurs après
la FAD que le programme lit. La piste 2 commence donc à la FAD 4396 (`PISTE2` dans `rom/mpeg.c`) ;
l'ancien cue en deux fichiers (`MODE1/2048` puis `MODE2/2352` sans prégap) laissait ce décalage au
bon vouloir du graveur. Émulation : 64 conformes sur 64, mire visible (image 900, compteur 5) ;
`lancer.sh` construit en PAL par défaut et la référence est PAL.

Lecture sur console : si la vidéo apparaît dans la phase témoin mais pas dans la phase détaillée,
ce sont les conditions de sous-mode des filtres ou le partage en deux partitions qui sont en cause
sur la carte PAL ; si elle n'apparaît dans aucune des deux, la carte ou le CD-R sont en cause
(le Video CD PAL `vcd-pal/vcd-pal.cue`, un seul .bin vcdimager sans `FLAGS DCP`, sert alors de
témoin, bouton **C**).


## Cause possible explorée : balayage de 94H (17 décembre)

Les documents de rétro-ingénierie locaux
(`Sega-Saturn-CDblock-Reverse-Engineering-Documentation`, `docs/mpeg-cards.md` et
`docs/mpeg-firmware-revisions.md`) avaient donné une clé : la MK-80310 est la **seule** carte dont
le firmware SH-1 est la version 2 (ROM MPR-17896, en-tête « SEGASATURN VIDEO CD PLAYER PAL », version
1.105 du 19 juillet 1995, zone E) ; cette version **inverse le contrôle du balayage** de la commande
94H : quand le bit 7 de CR3 est clair, la version 1 rejette un mode dont le bit 1 est posé (PAL), la
version 2 rejette un mode dont le bit 1 est **clair** (NTSC). La démo posait `94H CR3 = 0100H` (NTSC,
flux 352 × 240) : la carte la refusait.

Correction : drapeau `REGION_PAL` dans `tests/mpeg/rom/mpeg.c` (`94H CR3 = 0200H`, taille attendue
288), activé par `REGION=pal tests/mpeg/construire.sh` (flux 352 × 288 à 25 images/s, en-tête zone
E) ; la version PAL passe 52 conformes en émulation.

**Résultat sur console (17 décembre) : la correction est acceptée (94H passe, état 0x2A) mais la
vidéo ne joue toujours pas.** Le balayage n'était donc pas la cause de l'absence d'image, même s'il
en était une condition nécessaire. Le disque PAL est dans
`~/.cache/kronos-mpeg/demo-pal/` (`mpeg-pal.cue`).

## PROVISOIRE (non mesuré sur console)

- Intervalle de la carte : un par VSYNC, juste après la fin d'image du VDP2 (VBLANK-IN).
- Délais : réponses et MPED immédiats (contrôles de la carte, activation, lecture de la ROM).
- Capacités des tampons de flux de la carte : 48 Ko pour la vidéo, 4 Ko pour le son.
- Cadence d'affichage : horloge à 90 kHz avancée d'un champ par intervalle (1501,5 tics en NTSC,
  1800 en PAL), une image par durée d'image de la séquence ; deux images décodées d'avance.
- Correspondance des fenêtres de la carte avec les points du VDP2 : x = x VDP2 + dox - 150 ;
  y = y VDP2 + doy - 38 + (240 ou 288 - lignes du VDP2) / 2 ; agrandissement d'après le format
  du guide (CDC_MpSetWinFrat). Sur Lunar MPEG-ban, la vidéo (320 x 224, bords noirs) remplit
  l'écran avec les réglages du jeu.
- Conversion YCbCr vers RVB : BT.601, plage réduite, en entiers (298, 409, 100, 208, 516).
- Version renvoyée par Get Hardware Info après E0H : 1 (carte version 1, les sept cartes NTSC) ;
  l'émulation ne sait pas encore choisir 2 (MK-80310 PAL) ni refuser le balayage NTSC à 94H comme
  le fait la version 2 — à trancher avec Francois (option, ou détection de région).
- Pause (96H) en lecture synchronisée : le son s'arrête avec l'image sans rien consommer.
- Fin de flux sur le bit EOF du sous-mode comme sur EOR ; transfert démarré dès qu'un secteur de fin
  est dans la partition (images fixes de vcdimager : quelques secteurs, le dernier marqué EOF) ;
  une seule image décodée suffit quand le flux est fini.
- Lecteur de Kronos : interface du lecteur CD du BIOS (appels du module, octet de GBR) relevée sur
  le BIOS v1.01 ; le lecteur démarre aussi avec les BIOS États-Unis v1.00, Europe, Japon v1.00 et v1.01.
- Fondu : octet bas du gain = luminance, octet haut = chrominance (ordre des octets de CR2 non
  vérifié).

- Copies A7H-AAH (tâche 9 de la carte) : un secteur par passage de `MpegCarteExec`, sans durée ;
  tampon de secteurs MPEG (512 Ko) séparé des bancs d'images (sur la carte, la même mémoire) ; bancs
  réduits à l'image décodée (hors d'elle, A7H lit 0 et A8H n'écrit rien ; banc jamais décodé : 352 × 240) ;
  plans Cr et Cb pris en (x / 2, y / 2) de la fenêtre, à demi-taille, sans vérification sur console.

## Copies d'images et de secteurs (A7H-AAH)

Formats des registres : ceux que remplissent `CDC_MpReadImg`, `CDC_MpWriteImg`, `CDC_MpReadSct` et
`CDC_MpWriteSct` (`cdc_mfb.o`, `cdc_mbu.o` de `SEGA_CDC.A`, SBL 6) :
- A7H : CR1 bas = filtre Y, CR2 = filtres Cr (haut) et Cb (bas), CR3 haut = banc ;
- A8H : CR1 bas = partition Y, CR2 = partitions Cr et Cb, CR3 = banc (haut) et mode d'effacement (bas) ;
- A9H : CR1 bas = filtre, CR3 = premier secteur MPEG, CR4 = nombre ;
- AAH : CR1 bas = partition, CR2 = position (FFFFH : la dernière), CR3 = premier secteur MPEG,
  CR4 = nombre (FFFFH : jusqu'à vider la partition).
Conditions et déroulement d'après la rétro-ingénierie (`mpeg-card/commands.md` « Image and sector jobs »,
`task-9.md` « Jobs ») : rejet si un travail est en cours ou un paramètre hors limites (filtres et
partitions 0-23, bancs 0-3, A9H/AAH : premier + nombre ≤ 256, position < 199), A7H/A8H seulement en image
fixe hors tampon de secteurs et fenêtre dans 352 × 240, A9H/AAH seulement en tampon de secteurs ; réponse
d'état puis MPED à la fin ; un travail attend (tampon plein, partition vide) sans finir ; 93H l'arrête
sans MPED. Secteurs rangés comme E2H (24 octets d'en-tête à 0, données de 2048 octets), plans Y puis Cr
puis Cb rangée par rangée, dernier secteur d'un plan complété de zéros. Sauvegardes d'état : section
`MPEG` version 2 (travail en cours et tampon de secteurs).

## Registres du décodeur (AEH, AFH)

Sens tirés des sources de la bibliothèque MPEG de Sega (SBL 6.01, `SEGALIB/MPG/MPG_SYS.C` et
`MPG_MVE2.C`, archive `SBL601.zip` d'antime.kapsi.fi ; fonctions non publiques `CDC_MpGetLsi` et
`CDC_MpSetLsi` de `SEGA_CDC.H`) :
- registre 06H, bit 14 : tampon VBV (vidéo) vide (`MPSYS_IsVbvEmpty`) ;
- registre 1AH, bit 12 à 0 : remise à zéro du VBV, bit 13 à 0 : remise à zéro du décodage (VLD)
  (`resetVbv` écrit le mot lu & CFFFH à l'arrêt d'une vidéo, `resetVld` & DFFFH sur une fin de
  séquence avant la première image).
Lunar MPEG-ban fait `resetVbv` puis attend le bit 14 quand on appuie sur START pendant une vidéo.
Les autres registres ne sont pas émulés (lecture : 0, écriture : ignorée).

## À FAIRE

- Interpolation et flou (A4H) ; recherche d'image (« picture search »).
- Lecteur de Kronos : son des Photo CD Portfolio ; limites dans `lecteur-vcd/LISEZMOI.md`.

## Vérifications

- Lunar - Silver Star Story (Japan) (MPEG-ban) : intro vidéo et son.
- Sauvegarde d'état en pleine vidéo (Lunar, image 2200) : aller-retour identique, 300 images
  identiques après chargement (toutes les sections, image et son).
- Sans carte : jeux de référence (`frontend/test/reference.sh`) identiques (image et son).
- Gungriffon (Japon), Moon Cradle, Vatlva : vidéos jouées.
- Homebrew `tests/mpeg/lancer.sh` (voir son LISEZMOI) : disque PAL par défaut, 64 vérifications,
  64 conformes (plus 32 relevés), référence PAL `tests/mpeg/reference/resultats.tsv` ; la mise en
  route passe par la séquence de la bibliothèque officielle (04H, 01H, SYS_CHKMPEG par 0x06000274),
  comme le lecteur de la ROM. Sur console, `bm_ecarts()` (fin de `mpeg.c`) affiche la page
  « INDICES DES ÉCARTS » puis écarts (rouge) et relevés (jaune) par pages de 24. Relevés console du
  17 décembre et corrections successives : voir « Disques v2 à v8 » ci-dessous.
- Lecteur Video CD de la ROM (Hitachi v1.011) sur le VCD de `tests/mpeg/vcd.py` : le bouton Play
  (manette, C) lance la lecture ; vidéo et compteur jusqu'à la fin, puis Stop. Il fallait que le bloc
  CD fasse son rapport périodique (et lève SCDQ) pendant une recherche : sans cela, la lecture de
  fichier du GFS (bibliothèque Sega) abandonne en gardant le lecteur réservé, et le serveur de flux
  (STM) refuse ensuite de lancer la lecture.
- Version d'INFO.VCD (17 décembre) : le lecteur relit les octets 8-9 en BCD ((o8 << 8) + o9, routine
  `0x604f5c8`) et n'accepte que 0200H (version 2.0) ou 0101H (1.1). `vcd.py` écrivait 0002H : le
  lecteur appelait `0x604eac0` (échec), posait `0x60a15ec = 1` et attendait 120 images de plus
  sans jamais lire la piste 2. Corrigé en 0200H : il lit alors INFO.VCD (FAD 300), ENTRIES.VCD
  (FAD 301), puis joue la piste 2 sur le bouton Play. Le relevé du 17 décembre montre aussi le
  début de lecture complet : 48H, 44H mode 46H (plage de FAD, canal et sous-mode), 42H
  (canal 1, sous-mode 02H), 40H plage 0258H-1FFFFFH, 46H vraie sortie → partition 0, 30H, 11H
  (recherche), 93H/94H, puis 10H Play Disc FAD 0258H.
- Disque Video CD complet (17 décembre) : sur la console, le VCD PAL fait par `vcd.py` affichait
  « unrecognized CD-ROM header ». Comparé à un vrai Video CD (`Archives/Saturn/VCD/SpyFamily`) et
  à vcdimager, il manquait trois choses : la signature **CD-XA001** dans le PVD (offset 1024),
  la disposition d'INFO.VCD (album sur 10-25, nombre de volumes 26-27, numéro 28-29, drapeaux
  30-31 avec 0100H = PAL ; `vcd.py` les écrivait un octet trop loin) et la classification des
  secteurs MPEG (un paquet de bourrage prend le genre du prochain paquet vidéo/son ; seuls le
  dernier secteur portent EOR et EOF). Corrigé dans `vcd.py`, qui produit désormais exactement les
  mêmes sous-en-têtes que vcdimager (0 secteur différent sur 746). Disque conforme prêt à graver :
  `~/.cache/kronos-mpeg/vcd-pal-split/vcd-pal.cue` (vcdimager, EDC/ECC correctes, découpé en deux fichiers comme un disque gravé par le banc) ; lectures
  vérifiées dans Kronos avec le lecteur officiel (`vcdim.1500.png`, mire et compteur).
- Oracle (`KRONOS_ORACLE`) : l'écran externe y est, calculé en entiers comme le programme des plans ;
  identique au rendu Vulkan sur la démo (1296 images) et l'intro de Lunar (1048 images).
