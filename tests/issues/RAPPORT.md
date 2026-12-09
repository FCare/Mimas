# Issues GitHub ouvertes : état dans la modernisation (8 décembre 2026)

273 issues ouvertes sur FCare/Kronos (relevé du 8 décembre 2026, lecture seule). Classement complet :
`catalogue.tsv`. Vérification sans fenêtre : `verifier.py` (Kronos et Mednafen patché, mêmes appuis,
planches jugées à l'œil). Campagne complète sur `2ac81cdc0` ; Aquazone, X-Men vs. Street Fighter,
Die Hard Trilogy et les trois jeux qui ne démarrent plus ont été rejoués sur `55708254b` (tête de
modernisation à 23 h).

Statuts : **corrigée** (même comportement que Mednafen sur la scène de l'issue), **toujours là**,
**probablement corrigée** (rien de faux sur les captures, mais la scène exacte de l'issue n'est pas
sûre), **non concluant** (défaut de cadence ou de son, ou scène non atteinte par les appuis
programmés), **non vérifiable** (voir le catalogue), **jeu absent**.

## Bilan

| Vérification | Issues |
|---|---|
| Vérifiées sans fenêtre (Saturn et ST-V) | 92 scénarios, 89 issues |
| Jeu absent de l'archive | 16 |
| Non vérifiables sans fenêtre (interface Qt, Windows, son à l'oreille, scène profonde, sauvegarde d'état de l'ancien format, demandes de fonction) | 152 |

## Démarrage

**Toujours là : écran noir après le BIOS** (Mednafen va jusqu'à l'écran titre ou au jeu) :
#1042 Device Reign, #1179 Another Memories, #1180 Bedlam (proto USA), #1183 Discworld (J),
#1186 Mini Yonku Super Factory, #1190 GunBlaze-S, #1222 Sol Divide (MSH2 invalid opcode),
#1227 Tennis Arena, #1229 Tilk, #1241 Yoshimoto Mahjong Club, #1242 Yuukyuu Gensoukyoku Ensemble,
#1243 Zero4 Champ DooZy-J, #1322 Murakoshi Seikai, #1374 Photo Genic, #1445 Independence Day (USA),
#1501 Roommate Summer Vacation, #1542 Shichuu Suimei Pitagraph, #526 Tunnel B1 (USA) et Finalist (J).

**Toujours là, plus loin** : #1189 Ginga Eiyuu Densetsu Plus (noir après la vidéo d'intro),
#1194 Hissatsu Pachinko Collection (figé sur le logo SEGA, pire qu'avant : l'issue allait jusqu'au
press start), #1499 TNN HardCore 4x4 (USA) (figé sur la vidéo du logo), #976 Die Hard Trilogy (figé
sur le logo SEGA à `55708254b` ; un autre fil a une correction du SH-2, pas encore fusionnée).

**Ne démarrent plus du tout** (l'issue parlait d'un défaut d'affichage) : #1111 Hyper 3D Pinball,
#1503 Pro Yakyuu Greatest Nine '97 Make Miracle, #1159 Jissen Mahjong. Toujours le cas à `55708254b`.

**Corrigées** : #1039 Densetsu no Ogre Battle (jusqu'au jeu), #1200 Sound Novel Machi,
#1381 BattleSport (passe le logo Acclaim), #1502 Heisei Tensai Bakabon, #1513 Chisato Moritaka,
#1417 Zero Divide The Final Conflict, #532 Fighting Vipers (démarre ; personnages entiers en
combat, une silhouette blanche à l'entrée d'un personnage à confirmer).

**Non concluant** : #1210 Real Sound Kaze no Regret (écran noir aussi dans Mednafen : jeu sonore),
#1178 Amagi Shien (le .cue de l'image nomme le .bin en majuscules : ni Kronos ni Mednafen ne la lisent).

## Blocages plus loin

**Toujours là** : #81 Bootleg Sampler (noir au lancement d'une démo), #663 Kuro no Danshou (figé après
start), #1101 Hop Step Idol (reste sur l'écran rose où Mednafen entre en jeu), #1185 Flash
SegaSaturn Vol. 1 (retour au logo SEGA après le choix d'un jeu), #1446 WWF In Your House (figé en
combat, Mednafen continue).

**Corrigées** : #1357 Mr. Bones (USA) (le niveau 1 se charge), #1504 Toshinden URA (passe l'écran
titre), #1511 Bubble Bobble (vidéos et press start), #1217 Sexy Parodius (sélection du vaisseau puis
mission 1), #1354 Ochigee Designer Tsukutte Pon!.

**Non concluant** : #1213 SatMag Sono CD (menu atteint, aucune vidéo choisie).

## Écrans (jugés à l'œil contre Mednafen)

**Corrigées** : #1536 Monster Slider (press start lisible), #1316 et #1419 Digital Ange (press start
entier), #911 Thunder Storm (écran titre), #1533 Seikai Risshiden (logo Gather & Fly), #694 DecAthlete
(logo Sega Sports), #1405 Teitoku no Ketsudan III (arrière-plan du press start), #1230 Tokimeki
Memorial Forever with You, #952 HatTrick Hero S (joueurs entiers), #520 True Pinball (tables
affichées), #1361 Panzer Dragoon Saga (saisie du nom), #772 Aquazone (écran titre, corrigé par
`55708254b` ; encore corrompu à `2ac81cdc0`).

**Probablement corrigées** : #1406 Tempest 2000, #1237 World Cup France '98, #1110 Hudson New Soft
Line Up, #843 Sega Rally (avant de la voiture), #1450 Daytona USA CCE (pas de traits blancs),
#226 Fantastep (sprites présents), #1448 LuLu, #269 Lifescape 2.

**Toujours là** : #973 X-Men vs. Street Fighter démarre sans cartouche (Mednafen affiche le message
de cartouche requise) : `libretro.c` force `yinit.auto_cart = 1`, sans option pour le couper.

**À trancher par Francois** : #1289 Mega Man X3 (image rayée entre deux écrans, est-ce la rémanence
de l'issue ?).

**Non concluant** (cadence, clignotement, déchirure ou son, invisibles sur des captures espacées) :
#1305, #1233, #980, #960, #1048, #1016, #1488, #402, #1359, #1437, #1033, #1269, #1560, #1515
(Rayman : le menu de langue n'est pas atteint), #882.

**Non vérifiable** : #699 (pistes APE illisibles), #1378 (disque maître Aquazone exigé), #1040
(manette Densha de Go exigée).

## ST-V (kronos-run lance maintenant le ST-V : `--stv-bios`, pièce = `select`)

**Corrigées** : #146 Columns '97 (pas de blocage, partie de démonstration), #1436 Golden Axe The
Duel, #1551 Othello Shiyouyo (start accepté après les pièces).
**Toujours là** : #926 Batman Forever (écran noir après l'écran titre).
**À trancher par Francois** : #172 Funky Head Boxers (sol du ring blanc sur une capture),
#153 Pebble Beach (grand rectangle vert sur une capture), #820 Final Fight Revenge (rien vu,
le défaut est intermittent).

## Fils de correction proposés (par cause probable)

D'après le journal du bloc CD (`KRONOS_CD_LOG=1`, 2400 images, `55708254b`) et la bissection.

1. **Régressions de la modernisation (les plus urgentes)** :
   - #1111 Hyper 3D Pinball : cassé par `cd40a416b` (bloc CD : rapport périodique et SCDQ pendant
     une recherche, branche carte-mpeg). Le jeu boucle ensuite sur 00H / 51H.
   - #1159 Jissen Mahjong : cassé par `163a62727` (SMPC : INTBACK en plusieurs paquets, suite et
     arrêt). Bon juste avant, noir juste après.
   - #1503 Greatest Nine '97 : bon à `b5033ebc0` (6 décembre), noir à `f468b3572`. La bissection désigne la fusion `3e2d12d88`
     (modernisation dans banc-materiel) : ses deux parents démarrent, `b5033ebc0` (temps de recherche du
     CD selon Mednafen) et `05d2717f5` (mode exact de l'ordonnanceur), mais pas leur réunion. Jeu très
     sensible au temps de recherche : l'écran du titre arrive déjà à des images différentes selon le
     commit.
2. **Réinitialisation du bloc CD sans suite (10 jeux)** : la dernière séquence est 06H (fin de
   transfert), 75H (abandon du fichier), 04H avec CR1 = 0401H (réinitialisation logicielle du bloc
   CD), puis plus aucune commande : le jeu attend quelque chose qui ne vient pas après le 04H.
   Device Reign, Another Memories, Bedlam, Tennis Arena, Tilk, Yuukyuu Ensemble, Zero4, Photo
   Genic, Roommate, Murakoshi (#1042, #1179, #1180, #1227, #1229, #1242, #1243, #1374, #1501, #1322).
   Un seul fil : le même correctif devrait les débloquer tous.
3. **Attente sans fin d'un état du lecteur (boucle 00H / 48H / 51H)** : Discworld (J), Mini Yonku,
   GunBlaze-S, Ginga Eiyuu Densetsu Plus, Pitagraph (48H / 11H), Tunnel B1 et Finalist
   (06H / 62H / 48H), ainsi que Hyper 3D Pinball et Greatest Nine du groupe 1 (#1183, #1186, #1190,
   #1189, #1542, #526). À traiter après le groupe 1, qui touche le même code.
4. **Opcode invalide du maître juste après un chargement (10H / 63H / 06H)** : Sol Divide,
   Yoshimoto Mahjong Club, Independence Day (USA) (#1222, #1241, #1445). Independence Day boucle sur
   l'erreur et kronos-run ne s'arrête plus (journal de 12,8 Go) : kronos-run devrait s'arrêter
   après une erreur d'opcode qui se répète.
5. **Blocages plus loin**, un fil par jeu (causes sans lien apparent) : #1446 WWF In Your House
   (figé en combat), #1185 Flash SegaSaturn Vol. 1, #81 Bootleg Sampler, #663 Kuro no Danshou,
   #1101 Hop Step Idol, #1194 Hissatsu Pachinko (figé sur le logo SEGA), #1499 TNN 4x4 (USA),
   #926 Batman Forever (ST-V).
6. **Cartouche** : #973, option pour couper la sélection automatique (`yinit.auto_cart`).

Die Hard Trilogy (#976) a déjà son fil.
