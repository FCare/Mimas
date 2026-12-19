# Logiciels qui utilisent la carte MPEG : comment ils la pilotent

Étude du 19 décembre 2026 (demande de Francois : « rien ne marche sur une vraie console PAL ; ni
Mednafen ni MiSTer n'ont raison »). Objet : trouver les logiciels commerciaux qui se servent de la
carte MPEG (Movie Card, Video CD Card, Twin Operator), voir lesquels sont dans les archives, et
relever précisément comment ils la pilotent, en particulier ce qui change entre NTSC et PAL.
Complète `CARTE_MPEG.md` (ce que Kronos émule) et `ETUDE_CARTE_MPEG.md`.

## Conclusions

1. **Aucun logiciel commercial étudié ne pose un balayage PAL.** Les huit jeux et logiciels qui
   ont piloté la carte dans Kronos, et les lecteurs Video CD des cinq ROM de cartes NTSC (y compris
   sur un Video CD PAL 352 × 288 à 25 images/s), envoient tous `94H` avec un balayage NTSC dans
   CR3 (00H entrelacé ou 01H non entrelacé). Aucun ne touche au chemin PAL que prévoit la
   bibliothèque Sega (`MPG_Init` avec le bit PAL, puis `CDC_MpSetWinDofs(150, 45)`).
2. **La carte PAL MK-80310 refuse ce balayage.** Son code SH-1 (version 2, seule carte dans ce cas)
   inverse le contrôle de `94H` : elle rejette un balayage dont le bit 1 est clair (NTSC), quand la
   version 1 des sept autres cartes rejette le bit 1 posé (PAL) (RE
   `mpeg-firmware-revisions.md`, « Video mode »). Simulé dans Kronos (`KRONOS_MPEG_VERSION=2`,
   ci-dessous), ce rejet fait échouer `MPG_Init` dans tous les logiciels :
   - **Lunar MPEG-ban** (la carte y est obligatoire) refuse de démarrer : « cette application
     demande la Twin Operator, la Movie Card ou la Hi-Saturn » ;
   - Gungriffon, Moon Cradle et Vatlva retombent sur leurs films logiciels (Duck TrueMotion pour
     Gungriffon, décodage logiciel pour les deux autres) ; Sentimental Graffiti (Second Window) et
     Wangan Dead Heat + Real Arrange sautent le film d'introduction.

   C'est l'explication mécanique de la remarque de Sega Retro « la MK-80310 est incompatible avec
   tous ces jeux ». Prédiction vérifiable sur la console de Francois (MK-80310) avec Lunar MPEG-ban,
   si la console lit les disques japonais.
3. **Le seul logiciel qui pilote la carte en PAL est le lecteur Video CD de la MK-80310**, dans la
   ROM de cette carte (récupérée le 19 décembre, relevé au § 5 : balayage 03H, affichage 352 × 288). Les lecteurs des cartes NTSC
   jouent un Video CD PAL en laissant le balayage NTSC : ils ne disent rien de ce qu'attend la
   version 2.
4. **Kronos, Mednafen et MiSTer** : Kronos accepte tout balayage et ne distingue pas les versions
   (d'où une démo qui passe dans Kronos et échoue sur console) ; Mednafen amont n'a pas de carte ;
   MiSTer exécute le vrai firmware du bloc CD mais ne simule pas la carte (le firmware ne la
   reconnaît donc jamais). Beetle Saturn (HLE, 2026) accepte aussi tout balayage. Détail plus bas.

## Méthode et outils (versés dans `outils/mpeg-logiciels/`)

| Outil | Rôle |
|---|---|
| `recenser.py <archives redump> [sortie.tsv]` | Pour chaque .zip, lit le .cue ; pour les pistes MODE2 au-delà de la première, décompresse les 1500 premiers secteurs à la volée et compte ceux qui contiennent un en-tête de pack ou de séquence MPEG-1 |
| `iso.py liste/ip/extraire/lire <disque.cue>` | Système de fichiers ISO 9660 et en-tête IP.BIN d'une image redump (pistes mises bout à bout) |
| `tracer.sh <nom> <disque.cue> [images] [options kronos-run]` | Lance le jeu dans Kronos (via `kronos-verrou`), carte branchée : trace du bloc CD avec pile (`KRONOS_CD_LOG=2`), journal de la carte, captures et états toutes les 600 images, dans `~/.cache/kronos-mpeg-etude/traces/<nom>` |
| `resume.py <trace.log> [--depuis 93]` | Table des commandes de la carte (valeurs CR, statuts de réponse) et séquence chronologique condensée |
| `memoire.py <etat.kss> <dossier>` | Mémoires haute et basse d'un état KSS, dans l'ordre du SH-2, à passer à `sh-elf-objdump -b binary -m sh2 -EB` |
| `appels.py <trace.log> <dossier mémoire> [--cmd 94,93] [--sig N]` | Chaîne d'appels de chaque commande : mots de la pile dont l'instruction 4 octets avant est un appel (JSR, BSR, BSRF) ; `--sig` donne les octets autour de chaque retour, pour reconnaître la même bibliothèque d'un jeu à l'autre |
| `signatures.py faire/chercher` | Signatures des fonctions CDC_Mp* et MPG_* des objets COFF de SBL 6.01 (version GCC) ; aucun jeu étudié n'est lié à cette version (ils utilisent la version SHC), l'outil sert pour un homebrew ou un jeu tardif |

Ajouts à Kronos (outils d'étude, sans effet si les variables ne sont pas posées) :

- `KRONOS_CD_LOG=1` note maintenant PC et PR du maître à chaque commande ; `KRONOS_CD_LOG=2` ajoute
  les mots de la pile qui ressemblent à des adresses de code (pile d'appels approchée). Exacts avec
  `KRONOS_SH2=interp`.
- `KRONOS_MPEG_VERSION=1|2` : la carte rend cette version à `01H` et `94H` applique le contrôle du
  balayage du code SH-1 de cette version (`mpeg_carte.c`, `version_etude()`, PROVISOIRE). Sans la
  variable, rien ne change (version 1, aucun contrôle).

Les traces de cette étude ont été faites avec le BIOS multinorme v1.01 (et le BIOS européen v1.01a
pour les disques européens), interpréteur SH-2, 2400 à 9000 images, appuis START (et A pour les
titres à menus) à partir de l'image 2400.

## Recensement

### Ce que disent les sources

Listes de titres compatibles : mdnomad.com (« セガサターン用ムービーカードについて »), Sega Retro
(MK-80310, RG-VC2, RG-VC3 ; page non lisible par script, extraits de recherche), retro-gamer.jp,
forums libretro. Seul **Lunar MPEG-ban** exige la carte ; les autres l'utilisent si elle est là.

### Ce que contiennent les archives (`Sega - Saturn - redump`, 2092 disques)

`recenser.py` sur les 2092 archives : 209 disques ont une piste MODE2 ; ceux qui portent un vrai flux
MPEG-1 sur une piste Video CD (milliers de secteurs, un pack par secteur) sont exactement les jeux
connus pour la carte : Gungriffon (Japon), Lunar MPEG-ban (« Silver Star Story Complete » dans le
nommage redump, T-27904G), Moon Cradle (3 disques), Sentimental Graffiti Second Window (3 éditions),
Ultraman Zukan 1, 2 et 3, Wangan Dead Heat + Real Arrange (2 disques). Les titres Sofdec (Vatlva,
Nightruth, Sakura Taisen Hanagumi Tsuushin et Jouki Radio Show, Falcom Classics, Chisato Moritaka…)
rangent leurs films en secteurs forme 1 (fichiers .SFD), d'où quelques dizaines de secteurs
seulement dans le relevé. Les disques à un seul secteur trouvé (NiGHTS, Saturn Super…) sont du bruit
(motif rencontré dans d'autres données).

| Titre (archive) | Produit, date | Dans l'archive | Piloté dans Kronos | Bibliothèque |
|---|---|---|---|---|
| Lunar - Silver Star Story MPEG-ban | T-27904G, 1997-05 | oui (redump et `Saturn no redump`) | oui (intro) | SBL MPG |
| Gungriffon - The Eurasian Conflict | T-4502G, 1996-01 | oui | oui (intro) | SBL MPG (version ancienne) |
| Gungriffon (USA) / Gun Griffon (Europe) | MK-81046, 1996-04/05 | oui | non : `MOVIEMPG.BIN` retiré, seul `MOVIEDUK.BIN` reste | — |
| Moon Cradle | T-9109G, 1997-05 | oui (3 disques) | oui (intro) | bibliothèque CDC d'une autre version (code différent) |
| Vatlva | T-31501G, 1996-11 | oui | oui (intro) | SBL MPG (même code qu'Ultraman et Wangan) ; Sofdec pour les films logiciels |
| Ultraman Zukan | T-25501G, 1996-07 | oui (1, 2, 3) | oui (mise en route, pas de film en 3600 images) | SBL MPG |
| Wangan Dead Heat + Real Arrange | T-9103G, 1996-07 | oui (2 disques) | oui (intro) | SBL MPG |
| Sentimental Graffiti (Second Window) | T-20106G, 1997-12 | oui | oui (intro) | bibliothèque CDC d'une autre version (code différent) |
| Nightruth Voice Selection Radio Drama-hen | T-20207G, 1997-02 | oui | oui (menus, 7 mises en route de la carte) | Sofdec 1.15 (« SFD Version 1.15 1996-12-13 ») : décodage par la carte quand elle est là |
| Making of Nightruth II Voice Selection | T-20205G, 1996-09 | oui | non (films Sofdec logiciels, aucun contrôle de la carte) | Sofdec |
| Sakura Taisen Hanagumi Tsuushin | GS-9134, 1997-01 | oui | contrôle seulement (écran Sofdec « vérification de la Movie Card ») | Sofdec 1.22 |
| Sakura Taisen Jouki Radio Show | GS-9160, 1997-10 | oui (2 disques) | non atteint | Sofdec |
| Falcom Classics | T-31503G, 1997-09 | oui (2 disques) | non atteint | ? |
| Chisato Moritaka Watarase Bashi / Lala Sunshine | GS-9172, 1997-08 | oui (2 disques) | non atteint (écran Sofdec, puis menus) | Sofdec |
| Yuukyuu no Kobako Official Collection | T-27806G, 1997-10 | oui | non atteint (écran noir en 9000 images) | ? |
| Battle Ba (バトルバ, Victor) | — | absent | — | — |
| Lecteurs Video CD (5 ROM de cartes NTSC) | Hitachi v1.009, v1.011 ; Victor RG-VC2 v2.000, v2.001 ; JVC RG-VC20 v3 | oui (`Saturn no redump`) | oui (Video CD PAL « Crocodile Dundee II (UK) ») | lecteur de la ROM |
| Photo CD Operating System (Europe), Photo CD Operator (Japon) | SEGAVIEWER, 1995 | oui | — | lecteur Photo CD sur disque, sans la carte |

« Non atteint » : le titre n'a pas émis de commande 93H dans la partie jouée (les films utilisant la
carte sont dans des menus que les appuis automatiques n'ont pas ouverts). Les Video CD de Francois
(`Archives/Saturn/VCD`) sont PAL : Crocodile Dundee II (UK) et Flashdance (France) en VCD 1.1,
SpyFamily en VCD 2.0, tous en 352 × 288 à 25 images/s.

## Comment les logiciels pilotent la carte

### 1. Détection

Deux étapes, toujours dans cet ordre :

1. `01H` (Get Hardware Info) : bit MPEG du drapeau matériel (CR2 haut, `0202H` dans Kronos), et
   version MPEG dans CR3 (0 tant que la carte n'a pas été contrôlée, 1 après).
2. si la carte n'est pas encore utilisable : vecteur BIOS `SYS_CHKMPEG` (`06000274H`), qui envoie
   `E0H` sous-code 1 puis `E1H` sous-code 1 et accepte la carte si l'octet bas de CR2 vaut 2. La
   bibliothèque Sega (`MPG_SYS.C`, `checkMpeg`) le tente **deux fois** avant d'abandonner ; le code
   de Sakura Taisen Hanagumi Tsuushin (`0601310AH`) fait de même (deux appels, retour 1 si l'un
   réussit). Gungriffon fait ce contrôle au démarrage (image 824) pour choisir entre `MOVIEMPG.BIN`
   et `MOVIEDUK.BIN`.

Au démarrage, le BIOS (multinorme et européen) fait aussi `E0H` sous-code 0 (contrôle du disque),
sans rapport avec la carte.

### 2. Mise en route (`MPG_Init` de SBL, ou son équivalent)

Relevé identique (à l'ordre près) dans Lunar, Gungriffon, Moon Cradle, Vatlva, Ultraman Zukan,
Wangan Dead Heat, Sentimental Graffiti et Nightruth :

| Pas | Commande (CR1 CR2 CR3 CR4) | Rôle | Attente |
|---|---|---|---|
| 1 | `04H` `0401 FFFF 0000 FFFF` | `CDC_CdInit` : remise à zéro logicielle du bloc CD, paramètres inchangés | ESEL (jusqu'à 400 000 tours) |
| 2 | `01H` | carte présente ? | — |
| 3 | `E0H`/`E1H` sous-code 1 (par `SYS_CHKMPEG`) | contrôle de la carte, si pas déjà fait | réponse de `E1H` |
| 4 | `93H` `9300 0001 0000 0000` | `CDC_MpInit(ON)` : mise en route, réglages initiaux | **MPED et MPCM, et au moins ~2 VSYNC** (`MINI_CNT` = 53 000 tours) : 6 à 8 images entre 93H et la commande suivante dans les traces |
| 5 | `92H` `9200 0500 0000 0000` | `CDC_MpSetIntMsk(PSTRT | SQEND)` | — |
| 6 | `94H` `94FF FFFF ss00 0000` | `MPSYS_DoSetMode(inchangé, inchangé, inchangé, ss)` : **seul le balayage** | — |
| 7 | `9BH`, `9EH` (jeux 0 et 1) | relecture des connexions et des flux | — |

Valeur `ss` relevée : **00H** (entrelacé NTSC) dans Lunar, Moon Cradle et Sentimental Graffiti ;
**01H** (non entrelacé NTSC) dans Gungriffon, Vatlva, Ultraman Zukan, Wangan Dead Heat, Nightruth
et les lecteurs Video CD. Jamais 02H ni 03H. Chez Gungriffon l'argument vient de la variable du jeu
passée à `MPG_Init` (`0601A87CH` : `MPG_Init(*p)` ou, si la carte est déjà prête, la remise à zéro
`MPG` en `060261C6H`) ; un échec rend -1 et le jeu passe aux films TrueMotion.

Un échec de `94H` (REJECT, statut FFH) est retenté par la couche CDC : 50 fois dans Gungriffon et
Lunar (`RTRY_NUM` = 50 de `MPG_SYS.C`), une ou deux fois dans les autres, puis `MPG_Init` rend une
erreur.

### 3. Lecture d'un film

Exemple Gungriffon (image 1695), même schéma dans Lunar, Wangan, Vatlva, Ultraman :

1. **Filtres du bloc CD** : `30H` `3000 0000 FF00` (lecteur débranché de tout filtre), puis pour le
   filtre 0 (vidéo) : `44H` mode `45H` (plage de FAD + sous-mode + numéro de fichier), `42H`
   `42FF 02FF 0000 02FF` (sous-mode masque 02H = 02H : secteurs vidéo, fichier 0), `40H` plage de FAD
   du film, `46H` `4603 00FF` (vrai → partition 0, faux débranché) ; même chose pour le filtre 1
   (son : sous-mode 04H, partition 1) ; puis `46H` `4603 0001 0000` (faux du filtre 0 → filtre 1),
   et relecture `45H`/`43H` des deux filtres.
2. **Fenêtres** : `A1H` sous-codes 0 à 3 (position de l'image, rapport, position et taille
   d'affichage ; Gungriffon 352 × 240, Lunar 320 × 224, Nightruth 240 × 160), `A2H` (bord), `A3H`
   (fondu), `A4H` `A400 0F00` (effets), `A0H` `A000 0100` (affichage allumé).
3. **Mode** : `94H` `94FF 0000 FF00` (décodage sur VSYNC, sortie VDP2, film et balayage inchangés).
   Nightruth (Sofdec) pose au contraire `94FF 0100 FF00` (décodage commandé par l'hôte) puis envoie
   `97H` à chaque image.
4. **Décodage et lecture** : `96H` `9604 0001 0000 0001` (son coupé 04H, pause et gel relâchés),
   `95H` `9500 FF00 0000 00FF` (lecture synchronisée, transfert vidéo automatique ; Vatlva et
   Nightruth : `9501`), `9DH` (flux), `9AH` `9A06 0001 0026 0000` ou `…C000` (connexion courante) ;
   Vatlva et Nightruth : `9AFF 00FF 0027 0000/0003`.
5. **Lancement du disque** : `10H` Play sur la plage du film (Gungriffon `1080 89BA 0080 6019`), après
   `9AH`.
6. **Suivi** : `90H`, `9BH`, `9EH` (et `98H` code temporel) à chaque image ; fin par `9AH`
   `9A00 00FF 01FF 00FF` et `9AFF 00FF 0100 00FF` (connexions vidées), `A0H` `A000 0000`
   (affichage éteint). Lunar relit ensuite le registre 1AH de la LSI (`AEH`), l'écrit (`AFH`
   `AF00 001A 0000 CF7E`, remise à zéro VBV/VLD de `resetVld` dans `MPG_MVE2.C`) et lit le registre
   06H (`AFH` `AF01 0006`).

Format des secteurs des films de jeux (sous-en-tête de la piste MPEG) : **fichier 0**, sous-mode
62H (forme 2, temps réel, vidéo) ou 64H (son), information de codage 0FH/7FH — sauf Vatlva (forme 1,
sous-mode 02H/04H, canaux 1 et 2) et Ultraman Zukan (forme 1, sous-mode 08H, données). Un Video CD
met le flux dans le fichier 1 : un filtre réglé sur le fichier 0 ne laisse rien passer.

Aucun jeu n'utilise le mode tampon de secteurs (`94H` mode 4) ni les copies `A7H`-`AAH`.

### 4. Lecteurs Video CD des cartes NTSC sur un Video CD PAL

Les cinq ROM (Hitachi v1.009 et v1.011, Victor RG-VC2 v2.000 et v2.001, JVC RG-VC20 v3), lancées
par le BIOS sur « Crocodile Dundee II (UK) » (352 × 288, 25 images/s), bouton C à l'image 1500 :

- mise en route : `93H` (CR2 = 0 puis 1), `94H` `94FF FFFF 0100` (**NTSC non entrelacé**), puis
  `94H` `94FF 0000 FF00` ;
- lecture : `92H` `9200 0008`, `96H`, `95H` `9500 FFFF 0000 00FF`, `9AH` `9A06 0001 0026 C000` ;
- à chaque image : `94H` `94FF FF00 FF00` (sortie VDP2), `A0H`-`A4H` (fenêtres reposées, taille
  d'affichage `A103 0001 0160 00F0` = 352 × 240), `AFH` `AF03 0008` ;
- la v3 (RG-VC20, annoncée compatible PAL par Victor) lit en plus la taille de l'image (`9FH`) une
  fois : c'est le seul indice d'un traitement propre au PAL, et il ne change pas le balayage.

Les lecteurs NTSC jouent donc un Video CD PAL sur une carte version 1 sans jamais poser le bit PAL ;
sur une MK-80310 ils seraient rejetés dès leur premier `94H` (sans conséquence pratique : la
MK-80310 a son propre lecteur PAL).

### 5. Lecteur Video CD de la MK-80310 (PAL), relevé le 19 décembre

ROM récupérée par Francois dans l'historique de retrobios (commit 15568b37, `bios/Sega/Saturn/mpeg_card.bin`,
rangée sous `Archives/Saturn/mpeg_card_mk-80310.bin`) : SHA-1 `2f5ebd434f6d5b82e93d03e5626007bd5380f652`,
en-tête « SEGAVIEWER V1.105 1995-07-19 », zone E, « SEGASATURN VIDEO CD PLAYER PAL ». Le
`mpeg_card.bin` actuel de retrobios est la Movie Card japonaise HSS-0119 (v1.102, SHA-1 `f7171b2a…`),
rangée sous `Archives/Saturn/mpeg_card.bin`.

Lancée par le BIOS européen v1.01a sur « Crocodile Dundee II (UK) », console européenne
(`KRONOS_REGION=12`, sinon un Video CD sans zone donne une console japonaise et le BIOS refuse
l'en-tête de zone E : « Disc requires system application »), carte en version 2
(`KRONOS_MPEG_VERSION=2`), bouton C à l'image 1500 : la vidéo PAL joue (générique Paramount), aucun
rejet. Différences avec les lecteurs NTSC, tout le reste étant identique :

| Commande | Lecteurs NTSC | Lecteur MK-80310 |
|---|---|---|
| `94H` mise en route | `94FF FFFF 0100` (balayage 01H, NTSC non entrelacé) | `94FF FFFF 0300` (balayage **03H, PAL non entrelacé**) |
| `A1H` sous-code 3 (taille d'affichage) | `A103 0001 0160 00F0` (352 × 240) | `A103 0001 0160 0120` (352 × 288) |
| `A1H` sous-code 0 (position de l'image) | `A100 0001 0010 0022` | `A100 0001 0010 0000` |
| `E2H` (lecteur chargé) | 64 pages (`E200 0004 0000 0040`) | 160 pages (`E200 0004 0000 00A0`) |
| `9FH` | une fois (RG-VC20 v3) | jamais |

C'est la référence PAL qui manquait : un balayage avec le bit 1 posé (03H, ou 02H entrelacé), une
fenêtre d'affichage de 288 lignes, et rien d'autre de propre au PAL dans les commandes.

## PAL et NTSC

| | Carte version 1 (7 cartes NTSC) | MK-80310 (version 2, PAL) |
|---|---|---|
| `01H` version MPEG | 1 | 2 |
| `94H` balayage, bit 7 clair | rejette bit 1 posé (02H, 03H) | rejette bit 1 clair (00H, 01H) |
| `94H` balayage FFH (inchangé) | accepté | accepté |
| Seuils de l'entrée 47 (images entrelacées) | 525, 1008, 437, 875 | 3000, 1500, 625, 1250 |
| Lecteur Video CD de la ROM | NTSC (balayage 01H, même sur un VCD PAL) | « VIDEO CD PLAYER PAL » (non disponible) |

(Firmware : RE `mpeg-firmware-revisions.md`.) La bibliothèque Sega prévoit le PAL (`MPG_SYS.C` :
`SCANMODE_PAL` = 02H, décalage de fenêtre d'affichage 150 × 45 points par `A1H`/`CDC_MpSetWinDofs`),
mais aucun logiciel commercial étudié ne l'utilise : tous ont été faits pour le Japon.

Mesure dans Kronos avec `KRONOS_MPEG_VERSION=2` (version 2 et contrôle du balayage), même BIOS et
mêmes appuis que la version 1 :

| Logiciel | Carte version 1 | Carte version 2 simulée |
|---|---|---|
| Lunar MPEG-ban | intro MPEG, titre | `94H` rejeté 50 fois ; écran « このソフトにはツインオペレーター・ムービーカードもしくはハイサターンが必要です », le jeu s'arrête là |
| Gungriffon (Japon) | intro MPEG | `94H` rejeté 50 fois ; intro TrueMotion (`MOVIEDUK.BIN`) |
| Moon Cradle | intro MPEG | 1 rejet ; intro par décodage logiciel |
| Vatlva | intro MPEG | 1 rejet ; intro Sofdec logicielle |
| Sentimental Graffiti (Second Window) | intro MPEG | 2 rejets ; pas d'intro, titre directement |
| Wangan Dead Heat + Real Arrange | intro MPEG | 1 rejet ; pas d'intro, titre directement |
| Ultraman Zukan | mise en route | 1 rejet ; pas de commande de carte ensuite |

Conséquence pour un programme maison destiné à la MK-80310 : le balayage doit avoir le bit 1 posé
(02H ou 03H) ou rester inchangé (bit 7 posé), comme le fait déjà le disque PAL de `tests/mpeg`
(`94H CR3 = 0200H`). Le rejet du balayage n'explique donc pas, seul, l'absence d'image relevée sur la
console de Francois (relevés du 17 décembre dans `CARTE_MPEG.md`).

### Différences entre les jeux et la démo `tests/mpeg` (à vérifier sur console)

Points où la démo s'écarte de tous les logiciels commerciaux relevés :

- les jeux font `04H` (`0401 FFFF 0000 FFFF`, remise à zéro logicielle) juste avant `01H`, `E0H`/`E1H`
  et `93H`, puis attendent MPED **et** MPCM et au moins deux VSYNC avant toute autre commande ;
- les jeux n'envoient que `93H` CR2 = 1 (une fois, ou avant chaque film : 3 fois dans Vatlva, 4
  dans Sentimental Graffiti, 7 dans Nightruth), jamais `93H` CR2 = 0 ; seuls les lecteurs Video CD
  arrêtent la carte par `93H` CR2 = 0 ;
- les jeux règlent le balayage seul (`94FF FFFF ss00`), puis plus tard le décodage et la sortie
  (`94FF 0000 FF00`) sans toucher au mode ; la démo pose tout en une fois (`9400 0000 0200`) ;
- masque d'interruption : `9200 0500` (PSTRT et SQEND) contre `92FF FFFF` ;
- connexion : `9A06 0001 0026 …` (jeux) contre `9A07 00FF 0027 0000` (démo) ;
- `95H` : transfert du son inchangé (FFH) et vidéo automatique (00H) dans les jeux, contre son manuel
  (01H) dans la démo ;
- filtres : les jeux débranchent le lecteur (`30H` CR3 = FF00H) avant de régler les filtres, filtrent
  sur la plage de FAD **et** le sous-mode **et** le numéro de fichier (mode 45H), chaînent le faux du
  filtre 0 vers le filtre 1, relisent `45H`/`43H`, et lancent `10H` sur la plage exacte du film ;
- aucun jeu n'utilise `A7H`-`AAH` ni le mode tampon de secteurs.

## Relevés sur console PAL (19 décembre) : ce qui faisait échouer la démo

Console PAL de Francois, carte MK-80310, disque `tests/mpeg/disques/effets-pal` (programme
`tests/mpeg/rom/effets.c`) gravé ou sur ODE. Chaque étape a été mesurée par des lignes de diagnostic à
l'écran (`tests/mpeg/disques/LISEZMOI.md`), photographiées par Francois. Kronos affichait la vidéo à
chaque étape : aucun de ces défauts n'y était visible.

| Étape | Relevé console | Cause | Correction dans la démo |
|---|---|---|---|
| 1 | `94H` rejeté (relevés du 17 décembre) | balayage NTSC (0100H), que la MK-80310 (code SH-1 v2) rejette | balayage seul d'abord, 03H en PAL, comme le lecteur de la MK-80310 |
| 2 | 31H = FFH, 43H/45H relus à 0, aucun secteur dans les partitions | réglages 40H-48H et 30H exécutés par des tâches du firmware après la réponse ; 48H FCH en retard défaisait les filtres et débranchait le lecteur ; commande WAIT non renvoyée | ordre et valeurs du lecteur de la MK-80310, attente d'ESEL après chaque réglage, renvoi sur WAIT, lecture (10H) lancée ~20 images avant 94H/96H/95H/9AH |
| 3 | 93H 01, 94H 01, 31H 00, partition 0 = 26H, partition 1 = 5 secteurs, 9AH accepté ; mais 90H = 36H : vidéo en **reprise** (6), son en préparation 2 | — (la chaîne CD est bonne) | — |
| 4 | 91H cumulé 010B15H : séquence, GOP, images détectés, **VDERR** ; jamais VOSTRT, AORDY ; vidéo en reprise presque tout le temps | décodeur HD814102 en erreur sur notre flux | flux ffmpeg à paramètres contraints (drapeau à 1), aspect 4/3 : **toujours en reprise** |
| 5 | **Disque témoin** (même programme, piste 2 = 62 s du Video CD PAL « Crocodile Dundee II ») : 90H = 44H (son et vidéo en transfert), V6 = 0, 91H = 3D0B1DH, image affichée | console, carte et pilotage bons ; **notre flux ffmpeg est refusé** | flux refait (GOP 12, avance de 0,8 s) ; témoin remultiplexé par ffmpeg pour séparer codeur et multiplexeur (résultat attendu) |
| 6 | Image du témoin en couleurs fausses (bruit coloré) | CHCTLA à 0 : NBG1 en 16 couleurs ; le manuel VDP2 (table 2.2) applique les réglages de NBG1 à l'écran externe | CHCTLA = 3000H (NBG1 en 32 768 couleurs), comme Lunar (3011H) |
| 7 | Bandes bleu clair en haut et en bas avec EXTEN = 0003H | DASEL (bit 1) : écran externe dans toute la zone d'affichage standard ; le lecteur de la MK-80310 le pose | gardé en PAL (le bit 8, EXSYEN, n'est posé par personne) |

Valeurs brutes relevées (lignes 26-27 de la démo) :

| | 90H CR1 CR2 CR3 CR4 | 91H cumulé | relevés vidéo en transfert / en reprise |
|---|---|---|---|
| Console, notre flux | 0336 004F..0173 02C0 0106 | 010B15 | 0 à 0DH / 08H à 8EH |
| Console, témoin Crocodile Dundee | 0344 004F..0163 02C1..03C1 0103..0143 | 3D0B1D | 08H à 4DH / 0 |
| Kronos, notre flux | 0444 00F6 02C1 0101 | 0D0B0D | 36H / 0 |

Lecture : CR1 = statut du bloc CD et état MPEG (son en haut, vidéo en bas : 1 arrêt, 2-3 préparation,
4 transfert, 6 reprise) ; 91H : bits de `CDC_MPINT_*` de SBL (VSRDY 1, VORDY 4, VOSTRT 8, VDERR 10H,
PSTRT 100H, GSTRT 200H, SQSTRT 800H, ASRDY 10000H, AORDY 40000H, AOSTRT 80000H, ADERR 100000H, ASERR
200000H). Sur console, VDERR apparaît même avec le flux réel (sans empêcher la lecture), et ADERR, ASERR
aussi ; Kronos ne les produit jamais.

Différences de flux entre Crocodile Dundee (joue) et notre premier flux ffmpeg (refusé) : drapeau de
paramètres contraints 1 / 0, aspect 8 / 1, images IBBP / IPPP, GOP 12 / 15, 12 / 16 tranches par image,
matrice de quantification non intra chargée / non, f_code 4 fixe / 1 à 3, PTS de la 1re image 0,81 s /
0,48 s. Le flux réel a aussi quelques secteurs vides (sous-mode 60H, canal 0) entre les paquets.

### Ce que dit la documentation Sega sur les flux

- *CD communication I/F (MPEG part)* (guide du programmeur, `saturnVulkan-refs/sega-docs/cdmp`) :
  « STD buffer size : la taille de tampon donnée par le décodeur cible du système. Avant de lancer la
  lecture, il faut avoir reçu cette quantité de données ». En transfert automatique (95H), la vidéo
  démarre « quand la partition contient la taille du tampon STD + 16 Ko » ; VSRDY dit la même chose ; le
  son démarre à deux secteurs. La carte lit donc la taille P-STD du flux système : sans elle (multiplexage
  de ffmpeg), le transfert part sur 16 Ko seulement et le décodeur se vide (reprise, VDERR).
- Même guide : « Audio illegal : anomalie de couche MPEG/Audio, de fréquence d'échantillonnage ou de
  débit » (bit 3 de l'état du son) ; le mode haute définition en film n'est « pas pris en charge ».
- *MPEG Stream Build Precautions* (ST-129-R2-SP2, `docs-sega-mpeg`) : charge utile de **2296 octets par
  secteur vidéo** et **2279 par secteur son** (formule du débit de secteurs : BR(NV)/2296 + BR(NA)/2279 +
  BR(F1)/2048 + BR(F2)/2324), et des secteurs vides comblent l'écart entre débit de secteurs et débit du
  flux. C'est la structure du Video CD réel (paquets vidéo de 2306 octets avec PTS/DTS = 2296 utiles,
  paquets son de 2304 octets) que reproduit `tests/mpeg/vcdmux.py`.

Fin des relevés (19 décembre) : multiplexage par `tests/mpeg/vcdmux.py` (charges vidéo paires, taille
P-STD) et lecture d'un mot sur deux de MPEGRGB quand `A5H` annonce une largeur double : sur la console PAL,
la vidéo, l'écran externe et les copies vers le VDP1 de la démo des effets sont justes (parties 0 à 6).
Parties 7 (`A8H`, écriture d'image) et 8 (`A9H`/`AAH`, tampon de secteurs) : mesurées par
`tests/mpeg/rom/formats.c` (disque `formats-pal`). `A8H` ne finit que si chaque partition contient au moins
un secteur de plus que nécessaire ; `AAH` n'aboutit qu'avec un secteur à la fois ; un travail resté en cours
fait rejeter les commandes `A7H`-`AAH` suivantes. Formats (Y W × H, Cr et Cb séparés) conformes à ce que
suppose Kronos. Démo corrigée en conséquence (marge d'un secteur, `AAH`/`A9H` secteur par secteur) ;
détail dans `ECARTS_A_LA_DOC.md`, points 8 et 9.

## À corriger dans Kronos (pour que l'émulation montre ce que montre la console)

**Fait le 19 décembre (branche `mpeg-console`)**, sauf DASEL (point 4). Résumé de ce qui a été
émulé, et où :

| # | Kronos | Où |
|---|---|---|
| 1 | Option `kronos_mpeg_card` : `enabled` (NTSC, version 1) ou `mk80310` (version 2) ; contrôle du balayage de 94H toujours actif | `mpeg_carte.c` (`cmd_94`), `libretro.c`, interface (Réglages) |
| 2 | 40H, 42H, 44H, 46H, 48H, 52H, 55H : réponse tout de suite, exécution 50 µs plus tard par la « tâche 4 », ESEL à la fin ; WAIT (non exécuté) si une demande attend ; 30H par la « tâche 5 » (20 µs) ; 48H bit 5 débranche le lecteur ; 43H/45H ne lèvent plus ESEL | `cs2.c` (`cs2_reglage_recu`), banc matériel « CD RE SECTOR-BUFFER TASK 4 » |
| 3 | NBG1 autre que 32 768 couleurs : le mot RVB 555 de la carte est lu comme un point en palette (bruit coloré) | `vk_nbg.c` (`exbg`), `vdp2_oracle.c` |
| 4 | DASEL : **pas fait** (la zone hors affichage réglé n'est pas rendue par Kronos) | — |
| 5 | VDERR (fautes de syntaxe du flux vidéo, trois octets nuls ou plus qui ne précèdent pas un code de départ), ADERR (trame son sans synchronisation, trames reprises à leur place), audio illégal, ASERR (paquet qui n'est pas du son, secteur son sans pack), un seul paquet par secteur, reprise dès la partition vide avec l'image en pause (0106H), seuil STD + 16 Ko avec une taille 0 sans P-STD, vidéo par mots de 16 bits | `mpeg_carte.c`, `mpeg_dec.c` |
| 6 | 90H : bit « image affichée », champ seulement en balayage entrelacé | `mpeg_carte.c` (`MpegCarteIntervalle`) |
| 7 | A5H en résolution normale : CR3 = largeur × 2, deux mots par point | `mpeg_carte.c` (`cmd_a5`) |
| 8 | A8H sans secteur de marge et AAH de plusieurs secteurs restent en cours ; commandes A7H-AAH suivantes rejetées ; 93H efface (branche `mpeg-copies`) | `mpeg_carte.c` (`passe_a8`, `passe_aa`) |
| 9 | 61H, 63H, 64H en WAIT tant que le transfert précédent est ouvert, puis jusqu'à EHST après 06H (branche `mpeg-copies`) | `cs2.c` (`cs2_porte_donnees`) |

Disque témoin `temoin-croco-pal` dans Kronos (carte MK-80310, BIOS multinorm, `KRONOS_REGION=12`) :
90H = 0344 077B 03C1 0103, 91H cumulé 2D0B1D (VDERR et ASERR viennent de secteurs nuls marqués vidéo ou
son), aucune reprise : comme la console (3D0B1D ; il manque ADERR, cause non trouvée). L'octet d'état
du bloc CD vaut 03H comme sur console ; avec `effets-pal` Kronos rend encore 04H (tampon du bloc CD
plein : Kronos se met alors en SEEK), écart non étudié.

Constat : la démo marchait dans Kronos à chaque étape où la console échouait. Ce qu'il faut émuler, du
plus simple au plus long :

1. **Version de la carte** : option NTSC (version 1, 01H rend 1) ou MK-80310 (version 2, 01H rend 2), et
   contrôle du balayage de 94H toujours actif (v1 rejette le bit 1 posé, v2 le bit 1 clair, bit 7 =
   inchangé). Existe déjà comme outil (`KRONOS_MPEG_VERSION`, `mpeg_carte.c`, `version_etude()`).
2. **Réglages asynchrones du bloc CD** : 40H, 42H, 44H, 46H, 48H, 52H, 55H (tâche 4) et 30H (tâche 5)
   répondent tout de suite et agissent plus tard, en levant ESEL à la fin ; un réglage envoyé pendant
   qu'un autre attend que la tâche le prenne reçoit WAIT et **n'est pas exécuté** ; 48H avec le bit 5
   débranche le lecteur du filtre choisi par 30H (RE `sector-buffer.md`, « Task 4 » et « Settings »).
   Kronos applique tout immédiatement (`cs2.c`).
3. **CHCTLA pour l'écran externe** : les données de la carte passent par les réglages de NBG1 ; avec un
   nombre de couleurs autre que 32 768 la console affiche du bruit coloré. Kronos affiche l'image juste
   quel que soit CHCTLA (`vk_nbg.c`, chemin EXBG).
4. **DASEL** (EXTEN bit 1) : zone d'affichage de l'écran externe (zone réglée ou zone standard). Kronos
   l'ignore.
5. **Décodeur strict** : le HD814102 refuse le flux ffmpeg (VDERR, reprise sans fin) ; pl_mpeg décode
   tout. Il faut au moins : VDERR (bit 4 de 91H, bit 7 de l'état vidéo), la reprise quand la partition
   vidéo est vide (état 6, `task-8.md`), ADERR/ASERR, et le **seuil de transfert automatique** (taille
   P-STD du flux + 16 Ko, documentation Sega) : c'est lui qui fait refuser le multiplexage de ffmpeg
   (flux réel remultiplexé par ffmpeg refusé sur console, 19 décembre).
6. **Sortie hôte** : `A5H` doit annoncer en CR3 la largeur en points lumineux (double en résolution
   normale) et MPEGRGB rendre deux mots par point, comme la console (Kronos : un mot par point,
   CR3 = 0A00H).
7. **Compteurs de 90H** : CR2 (compteur d'intervalles) et CR4 (état vidéo) diffèrent ; à aligner sur
   `video-and-audio.md` et sur ces relevés.

## Kronos, Mednafen, MiSTer

| Point | Matériel (RE du firmware, traces) | Kronos (`mpeg_carte.c`) | Mednafen amont (2024) | Beetle Saturn (mpeg.c, 2026) | MiSTer (Saturn_MiSTer, nov. 2026) |
|---|---|---|---|---|---|
| Carte présente | firmware du bloc CD : contrôles `E0H` (séquence vidéo, mots son, 512 Ko de mémoire relus), puis code SH-1 de la carte chargé | option, contrôles réussis d'office, MPED immédiat (PROVISOIRE) | pas de carte : `E0H` ne connaît que le contrôle du disque | option, HLE | firmware réel du bloc CD exécuté par le SH-1 ; port de la carte réduit à une lecture fixe (`006CH` au registre 02H, 0 ailleurs) : les contrôles échouent, carte jamais reconnue |
| Version (`01H`) | 1 (NTSC) ou 2 (MK-80310) | 1 ; 2 avec `KRONOS_MPEG_VERSION=2` | — | 1 | — |
| `94H` balayage | v1 rejette PAL, v2 rejette NTSC | accepté sans contrôle ; contrôle avec `KRONOS_MPEG_VERSION` | — | accepté, ne règle que la cadence | — |
| Fenêtre PAL (décalage 150 × 45 de SBL) | appliquée par la carte | non distinguée | — | non | — |
| `94H` WAIT (drapeaux de registre) | réponse WAIT possible | jamais | — | jamais | — |
| Tâches asynchrones des filtres (ESEL) | WAIT si occupé, réglage différé | appliqué tout de suite | (bloc CD) | (bloc CD) | firmware réel |

Ce que Kronos devrait changer pour coller aux logiciels relevés (non fait, décision de Francois
attendue) : choisir la version de la carte (option : NTSC version 1 par défaut, MK-80310 version 2)
et appliquer le contrôle du balayage de `94H` dans les deux cas. Avec la version 1, la démo PAL de
`tests/mpeg` (balayage 02H) serait alors rejetée dans Kronos comme elle le serait sur une carte NTSC.

## Reste à faire

- Atteindre les films par la carte de Hanagumi Tsuushin, Jouki Radio Show, Falcom Classics,
  Chisato Moritaka et Yuukyuu no Kobako (menus à parcourir à la main, F9 pour enregistrer une
  partie) ; Sofdec 1.15 (Nightruth) pilote la carte, Sofdec 1.22 (Hanagumi) la contrôle à son écran
  de démarrage.
- Vérifier que la ROM de retrobios est celle de la carte de Francois : SHA-1 calculé sur la console
  à partir des pages lues par `E2H`.
- Trouver ce qui, dans le flux ffmpeg, fait refuser le décodeur (relevé du témoin remultiplexé), puis
  les corrections de Kronos listées plus haut.
