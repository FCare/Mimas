# Lecteur de CD : un portage qui passe dans Mimas et échoue sur console (Crash, 30 décembre 2026)

Note écrite depuis le projet du portage de Crash Bandicoot sur Saturn (`~/workspace/crash`, dépôt
privé crashbandicoot-saturn, branche `main`), à la demande de Francois, pour le fil qui développe
Mimas. Correction dans Mimas : voir la dernière partie ; le reste de la note décrit Mimas avant elle. Les disques cités contiennent les données du jeu :
ils restent dans le dépôt privé, ne pas les copier ici ni les publier.

## Où trouver les disques (dépôt privé, branche `main`, `release/`, git-lfs)

- ancienne paire, celle qui échoue sur console : commit 37b7305, `release/c1-saturn-pal.iso` (md5
  9f8d3711) et `release/c1-saturn-ntsc.iso` (md5 d44a2c39) ;
- essai C, toutes zones : commit 5468a97, `release/c1-saturn-essai-c.iso` (md5 5d9fc542) ;
- paire actuelle, même programme que l'essai C, zones séparées : commit 8b37baa,
  `release/c1-saturn-pal.iso` (md5 39ff61c7) et `release/c1-saturn-ntsc.iso` (md5 d43d1bc3).
  `release/` sur `main` contient toujours la dernière version sous ces deux noms : pour comparer,
  sortir l'ancienne paire par son commit (`git show` ou `git checkout 37b7305 -- release/`, puis
  `git lfs pull`).

Dans la suite, « essai C » et « paire actuelle » désignent le même programme.

## Ce qui est relevé (faits)

Sur la Saturn de Francois, avec un Fenrir, ancienne paire PAL et NTSC (commit 37b7305), sans
cartouche :

- au chargement du jeu depuis le Fenrir : arrêt « Exception 9 » (erreur d'adresse du SH-2), PC
  06037F7E, dans la boucle qui parcourt les entrées d'une page de niveau tout juste lue du CD ;
- ou arrêt du jeu lui-même : « Page 31 de S0000019.NSF : en-tete inattendu (0000) », c'est-à-dire
  une page de 64 Ko lue du disque dont les deux premiers octets valent 0 ;
- au premier lancement d'un niveau : textures du décor pleines de points faux, une caisse en
  fausses couleurs.

Les trois reviennent à un contenu de page faux en mémoire après une lecture du CD. Dans Mimas
(cœur `release/retroarch/linux/mimas_libretro.so` du 29 décembre), les mêmes disques démarrent et
jouent le niveau 1 en 50 et 60 Hz sans aucun de ces défauts.

Trace du lecteur (`MIMAS_CD_LOG=1`, NTSC, 4600 images, carte puis niveau 1) :

- ancienne paire : 7 réponses WAIT de la porte des données (5 sur 61H, 2 sur 63H, « transfert fini
  par la tâche 12 (EHST à venir) »). Après un 63H refusé, le jeu ne renvoie pas la commande : il
  relance toute la lecture, 48H puis 30H puis 10H à la suite, sans attendre ESEL. Dans la trace,
  10H (lecture) part avant « réglage 30 exécuté », et avant que la tâche 4 ait exécuté le 48H ;
- disque d'essai C (`release/c1-saturn-essai-c`, md5 5d9fc542) : 0 WAIT.

## Ce que fait le code du jeu

Ancienne paire (commit 37b7305, `src/saturn/sat_cd.c`) : les commandes passent par libyaul.

- `cd_block_cmd_execute` (libyaul `cd-block_execute.c` l.77) rend WAIT comme une erreur, sans
  renvoyer la commande ; le jeu réessaie tout de suite, 4 fois au plus, sans pause.
- `cd_block_cmd_selector_reset` (48H) efface EFLS et non ESEL avant d'attendre ESEL : l'attente passe
  sur un drapeau ancien. 30H et 10H suivent aussitôt.
- `cd_block_transfer_data` (libyaul `cd-block_init.c` l.163-208) : 63H, puis attente de
  « DRDY ou EHST », puis lecture du registre de données, puis 06H sans attendre EHST.
- 62H (`cd_block_cmd_sector_data_delete`) sans attendre EHST, puis 51H et 54H lus aussitôt pour
  décider de ce qui est dans le tampon.
- le chemin étalé (DMA du SH-2, canal 1, depuis 25890000h) efface DRDY, renvoie sur WAIT et attend
  DRDY seul.

Essai C (commit 5468a97) : toutes les commandes refaites sur le modèle de `tests/mpeg/rom/mpeg.c`
(`commande`) et `effets.c` (`ouvre_transfert`, `ferme_transfert`) : renvoi sur WAIT avec une pause,
attente d'ESEL après 48H et après 30H, d'EHST après 62H et après 06H, données lues après DRDY seul.
Francois doit l'essayer sur sa console ; le résultat n'est pas connu au moment où j'écris.

## Ce que Mimas fait aujourd'hui (`yabause/src/sys/memory/src/cs2.c`)

- l.1196-1217 `cs2_reglage_recu` : 30H, 40H à 48H, 52H, 55H confiés aux tâches 4 et 5, WAIT non
  exécuté si la tâche 4 a encore une demande, ESEL à l'exécution (l.1139-1160). Durées
  `CS2_TACHE4_US` 50 et `CS2_TACHE5_US` 20 (l.1133-1134). Un 30H en attente est remplacé
  (PROVISOIRE, l.1211).
- l.1223-1247 `cs2_porte_donnees` : WAIT à 61H, 63H, 64H tant que le transfert est ouvert ou que la
  tâche 12 n'a pas fini ; l.1917-1921 : après 06H, EHST au bout de 20 µs + 2 µs par secteur
  (PROVISOIRE, « durée non mesurée »).
- `Cs2GetSectorData` et `Cs2GetThenDeleteSectorData` lèvent CMOK, DRDY et EHST ensemble à
  l'exécution (l.2855, l.2936) ; `Cs2DeleteSectorData` (62H) lève EHST tout de suite ; 10H n'attend
  pas les tâches 4 et 5.

Ces règles viennent de vos relevés du 19 décembre (`MPEG_LOGICIELS.md` l.282-294,
`ECARTS_A_LA_DOC.md` « Carte MPEG », `tests/materiel/rom/cd.c` l.39-60 et l.270-280).

## Ce qui est supposé (non prouvé)

La cause du défaut sur console n'est pas établie. Hypothèses, de la plus à la moins étayée :

1. Sur console les tâches durent bien plus que 20 à 50 µs. Les 4 essais immédiats du jeu échouent
   alors, ou bien la relance 48H, 30H, 10H s'exécute dans un autre ordre : un 48H exécuté après le
   départ de la lecture vide la partition qu'on remplit, ou un 30H refusé laisse le lecteur débranché.
   Le jeu compte ensuite les secteurs (51H) et les prend pour ceux qu'il attend. À noter : il vérifie
   le FAD (54H) du premier et du dernier secteur d'un lot, pas ceux du milieu.
2. Sur console, 63H ne lève pas EHST en même temps que DRDY, ou DRDY vient après un délai. Un EHST
   tardif d'un 06H ou d'un 62H précédent ferait alors passer l'attente « DRDY ou EHST » de libyaul
   avant que les données soient prêtes : registre lu à zéro, comme votre plan Cr « lu à zéro ».
   Cela collerait à l'en-tête 0000.
3. 62H est aussi fait par une tâche sur console : 51H et 54H lus juste après rendraient l'ancien état.

Aucune de ces trois n'est visible dans Mimas avec les durées actuelles.

## Ce qui serait utile dans Mimas

- Mesurer sur console (banc matériel) les durées des tâches 4, 5 et 12, la durée de 62H, et l'ordre
  des drapeaux de 61H/63H (DRDY seul ? EHST à quel moment ?), puis remplacer les valeurs PROVISOIRE.
- Dire ce que fait un 10H reçu pendant qu'un 48H ou un 30H attend sa tâche.
- Vérification proposée, une fois l'essai de Francois connu : si le disque C passe sur console,
  l'ancienne paire devrait échouer dans Mimas (page à 0000, textures fausses ou exception 9) et le
  disque C passer. Lancement : `tests/saturn/mimas.sh` du dépôt de Crash, NTSC, Start à l'image 2800,
  B à l'image 3100, 4600 images. Si C échoue aussi sur console, la cause est ailleurs et cette note
  ne vaut que pour ses faits.

## Second point, à part : accès du processeur à la VRAM du VDP2

Le jeu range des pages de niveau dans la VRAM du VDP2 (bancs A et B) pendant l'affichage, par le
processeur et par DMA du SH-2. L'ancienne paire n'ouvre des créneaux E (processeur) que dans le banc
A ; les bancs B0 et B1 restent à FFFFFFFFh (libyaul `vdp2_vram_cycp_clear`). L'essai C met E partout
dans B0 et B1 (`src/saturn/sat_image.c`, `SatImageInit`).

Mimas simule déjà l'attente (`yabause/src/sys/vdp2/src/vdp2bus.inc`, d'après MiSTer) : un accès hors
créneau attend, il n'est pas perdu. Son en-tête dit « écritures : non mesurées ». Si l'essai A
(créneaux seuls, `~/workspace/crash/essais/c1-saturn-essai-a.cue`, hors dépôt) devait un jour
corriger le défaut sur console sans le changement du lecteur, ce serait un écart à chercher ici :
écritures du processeur et DMA à vol de cycle vers un banc dont tous les créneaux sont F. Pour
l'instant c'est une supposition, sans relevé.

## Correction dans Mimas (30 décembre 2026, branche `cd-drapeaux`)

L'écart de l'hypothèse 2 existait dans Mimas : d'après la description du micrologiciel (`data-transfer.md`,
« Transfer start », « Task 12 ») et Mednafen (`cdb.cpp`), 61H et 63H ne lèvent que DRDY, une fois le
transfert préparé ; EHST ne vient qu'après 06H, ou quand 62H a rendu ses secteurs. Le manuel ST-038 ne décrit
pas EHST. Mimas levait DRDY et EHST avec CMOK.

**Vraisemblable, pas prouvé.** L'ancienne paire plante dans Mimas (« Exception 9 ») parce que libyaul
(`cd_block_transfer_data`) attend « DRDY ou EHST » : un drapeau resté levé d'avant le fait lire avant que les
données soient prêtes, et le port rend alors l'ancien contenu de sa FIFO de 6 mots (lecture de MiSTer,
`YGR019.sv`, bit 3 de TRCTL ; Mednafen, lui, rend déjà les nouvelles données). Cette règle est PROVISOIRE,
aucun relevé sur console ne la confirme.

L'image publiée de Wipeout (`release/wipeout-saturn.bin`, commit ad2cbc8) plante elle aussi au démarrage : son
premier secteur est lu par la même fonction alors que DRDY est encore levé par la table des matières du BIOS.
Francois précise (30 décembre 2026) que Wipeout n'a pas été entièrement essayé sur console, seule l'image MPEG
démarrait : ce plantage ne contredit donc pas la règle, et c'est Wipeout qui est à corriger.

Ce que fait `cs2.c` maintenant :

- 61H, 63H : CMOK, puis DRDY seul après `CS2_PRET_US` (41 µs, 460 périodes à 11,2896 MHz de Mednafen) ;
- 62H : CMOK, puis EHST après `CS2_EFFACE_US` (43 µs, 485 périodes) ; partition 24 ou plus : CMOK seul ;
- port de données lu avant DRDY : l'ancien contenu de la FIFO de 6 mots, sans rien prendre au transfert
  (PROVISOIRE). Les données arrivent donc décalées d'autant de mots ;
- section CS2 de la sauvegarde d'état en version 5 ; banc matériel : `CD 61H`, `CD 62H`, `CD 63H`
  (12 vérifications, référence `CD RE DATA-TRANSFER TASK 12`).

Essais (Crash : sans cartouche, niveau 1, 4600 images ; Wipeout : 8000 images, démo en course) :

| Disque | Mimas corrigé | Lecteur ralenti (outil d'essai, non gardé) |
|---|---|---|
| ancienne paire, PAL | « Exception 9 », PC 060173D2, dans le niveau 1 | « Exception 9 », PC 06037F54, au chargement |
| ancienne paire, NTSC | 36 mots lus trop tôt, pas d'arrêt dans la durée de l'essai | « Exception 9 », PC 06037F54, au chargement |
| paire actuelle (8b37baa), PAL et NTSC | aucune lecture avant DRDY | aucune lecture avant DRDY |
| Wipeout publié (ad2cbc8), 50 et 60 Hz | « Illegal instruction » au démarrage | non refait |
| Wipeout corrigé (13d1d70), 50 et 60 Hz | aucune lecture avant DRDY | aucune lecture avant DRDY |

Lecteur ralenti : réponse aux commandes à 15 µs, fin de transfert à 60 µs plus 10 µs par secteur. Ces durées
sont choisies, pas mesurées. L'arrêt sur console est à PC 06037F7E, 42 octets plus loin.

**PROVISOIRE** : toutes les durées de la tâche 12, le port lu avant DRDY, et l'effet de 62H sur la partition,
visible dès la réponse comme dans Mednafen. Le banc matériel relève sur la console ce qui départagera :
`CD 63H : CMOK A DRDY`, `CD 06H : CMOK A EHST`, `CD 62H : CMOK A EHST` (pas du FRT, 8 périodes du SH-2) et
`CD 63H LU SANS DRDY : JUSTES` (1024 si les données sont justes sans attendre DRDY). L'essai de la paire
actuelle sur la console de Francois n'est pas encore connu.
