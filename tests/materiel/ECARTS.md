# Écarts de Mimas relevés par le banc matériel

État au 4 décembre 2026 (fin de soirée), après reprise de `modernisation` (commits 0722fb179 et
a1ee35c46 du fil VDP1/VDP2) : 881 vérifications, 704 conformes, 177 écarts. OpenGL et Vulkan donnent
les mêmes verdicts, mais sur 36 scènes (16 de zoom, les 20 de mosaïque) le nombre de points en
écart n'est pas le même d'un rendu à l'autre : les deux rendus ne font donc pas exactement la même image sur ces fonctions. Détail dans le rapport de `lancer.sh` ; pour une scène,
`banc-materiel-build/<copie>/<rendu>.scene-N.ecarts.ppm` montre en rouge les points en écart et
`.scene-N.modele.ppm` l'image attendue.

Les scènes à modèle (plans à contenu) : 443, dont 267 conformes. Sont conformes
partout : cellules et bitmaps en 16, 256 et 32 768 couleurs, CRAM modes 0 et 1, défilement
entier et fractionnaire sans zoom, agrandissement par 2 à défilement entier, défilement par
ligne en X et en Y à tous les intervalles, calcul de couleur par rapport et par addition,
calcul étendu, fenêtre de calcul, décalage de couleur, ombre normale (à un cran près sur 5 bits).
Tous les écarts des scènes à modèle sont maintenant expliqués, aucun n'est resté non trié.

**Attention** : le modèle de référence date du 4 décembre 2026. Il a été confronté à Mimas,
puis, le 5, au code du cœur MiSTer (`MISTER.md`), qui lui donne raison sur le zoom, la
mosaïque, les 2048 couleurs, le rapport du fond et l'ombre MSB. Un écart d'une scène à modèle dit que Mimas et ma lecture du manuel divergent ; il
reste à établir lequel a tort, par relecture ou par mesure sur console.

## Écarts ouverts

| Vérification | Source | Mimas |
|---|---|---|
| Plans en 2048 couleurs : 36 scènes de cellules (`P Nx 2K C ...`), 8 bitmaps (`B Nx 2K C Tn`), `B N0 2K CRAM MODE 0` | manuel 4.3 et table 4.10 : point sur 16 bits dont les 11 bits bas sont l'indice de couleur (10 bits en CRAM mode 0 ou 2) | écran noir sur NBG0 comme sur NBG1, quel que soit le mode de CRAM. La CRAM en mode 1 n'est pas en cause : `B N0 256C CRAM MODE 1` est conforme |
| Bitmap en 16 M de couleurs (`B N0 16M Tn`, 4 scènes) et `B N0 256C CRAM MODE 2` | couleurs sur 24 bits (4.10, chapitre 10) | chaque composante sort avec 1 ou 2 de plus que la valeur écrite (224 donne 225, 158 donne 160). Le banc compare sur 5 bits, donc ne voit l'écart que là où il fait changer le cinquième bit |
| Zoom et réduction de NBG0 et NBG1 : 44 scènes `Z Nx ...` (toutes sauf l'incrément 1 et l'agrandissement par 2 à défilement entier) | 5.2 : coordonnée affichée = incrément × compteur + défilement, partie fractionnaire jetée | Mimas échantillonne au centre du point d'écran : il prend (compteur + 0,5) × incrément. Vérifié ligne par ligne (`outils/lignes_sources.py`) : à 0,75 il affiche les lignes 0, 1, 1, 2, 3, 4, 4 là où le manuel donne 0, 0, 1, 2, 3, 3, 4. En réduction exacte par 2 la position tombe pile entre deux points du plan et le résultat dépend de l'arrondi du GPU, d'où un point d'écart entre OpenGL et Vulkan |
| Zoom par ligne (`L Nx ZOOM ...`, `L Nx X Y ZOOM`, 8 scènes) | 5.3 et 5.2 | même cause que le zoom : échantillonnage au centre du point d'écran |
| Défilement vertical par colonne (`L Nx COLONNES ...`, `L N0 N1 COLONNES`, 7 scènes) | 5.3 : les valeurs de la table sont prises « dans l'ordre à partir de la cellule de gauche de l'écran » | Mimas décale la table d'une entrée : la colonne c utilise l'entrée c + 1, même quand le défilement horizontal est multiple de 8. Vérifié colonne par colonne. À mesurer sur console : ce décalage a l'air voulu |
| Rapport de calcul pris sur la deuxième image quand celle-ci est l'écran de fond (`C PAR LE DESSOUS`, `C DESSOUS AVEC SPRITES`, `C ETENDU PAR LE DESSOUS`) | 12.1 et registre CCRLB : en mode « par la deuxième image », le fond a son propre rapport (BKCCRT) | écart sur les seuls points où le fond est la deuxième image (environ 270 par scène) : Mimas n'y applique pas BKCCRT |
| `C OMBRE MSB` (provisoire) | 14 : la phrase du manuel sur la priorité de l'ombre MSB transparente est ambiguë ; le cœur MiSTer applique la même règle qu'à l'ombre normale | une ombre de priorité 4 assombrit NBG0 de priorité 5 dans Mimas, ni dans le modèle ni dans MiSTer |
| Fonctions spéciales de priorité et de calcul de couleur (`S ...`, 7 scènes sur 11) | 11.2, 12.3, 10.3 | la règle est suivie presque partout : de 9 à 120 points en écart par image, groupés par cellules de 8 × 8. Hypothèse non vérifiée dans le code : deux cellules de même motif et de même palette, mais de bits spéciaux différents, rendues à l'identique |
| RBG0, paramètres A et B sans table de coefficients (`R ...`, 25 scènes sur 27) | chapitre 6, formules de la page 147 | Mimas affiche le bon plan mais perd un point passé le milieu de l'écran : pour x >= 160 il montre la colonne x - 1 du plan, pour y >= 112 la ligne y - 1. Vérifié sur l'identité en retrouvant dans le plan les blocs de la capture. Le quart haut gauche de l'image est conforme, et les deux scènes qui ne montrent que ce quart (`R ZONE 512`) le sont entièrement |
| RBG0 avec tables de coefficients et modes de paramètres 2 et 3 (`K ...`, 15 scènes) | 6.4 | toutes en écart à cause du décalage central ci-dessus ; dans le quart haut gauche, 12 scènes sur 15 sont exactes au point près : coefficients par ligne et par point, sur un ou deux mots, pour kx et ky, kx seul, ky seul, bit de transparence, bascule vers B en mode 2, fenêtre de paramètres en mode 3, table du jeu B |
| Coefficients en mode 3, « Xp tiré de la table » (`K LIGNE XP ...`, `K POINT XP`) | 6.4 et figure 6.7 | image entièrement différente, y compris dans le quart haut gauche. Le cœur MiSTer ne remplace pas Xp dans ce mode : pas d'arbitre, à mesurer sur console |
| Bord de la zone d'affichage de RBG0 (`R HORS ZONE TRANSPARENT`, `R PLAN 2X2 HORS ZONE`) | 6.x, PLSZ | une vingtaine à une cinquantaine de points en écart sur le bord, dans le quart haut gauche : la limite de la zone est décalée d'un point |
| Mosaïque verticale sur NBG0 (4 scènes) | 4.11 : tout le pavé prend la couleur de son coin haut gauche | Mimas prend la dernière ligne du pavé au lieu de la première (pavé de 2 : ligne + 1 ; pavé de 4 : ligne + 3) |
| Mosaïque sur NBG1, NBG2, NBG3 (15 scènes) | 4.11 | le plan n'est pas affiché du tout |
| `M N0 H02 V01` | 4.11 | conforme sauf la dernière ligne de l'écran, qui montre le fond |
| T908 TYPE F TAMPON 16 BITS (provisoire) | ticket 908, observé sur console, absent du manuel, confirmé par le cœur MiSTer : un type de sprite 8 bits sur un tampon de 16 bits ne regarde que les 8 bits bas | une colonne sur deux en noir |
| `DMAC DUREE 256 LONGS (CYCLES)` | SH7604 de MiSTer simulé (outils/temps-sh7604/scu, prog_dma.S, essai 55) : 2898 cycles pour 256 mots longs RAM haute -> RAM haute en vol de cycle | 2736 cycles (5,6 % trop vite). Avant le 9 décembre 2026, environ la moitié : la tranche du DMAC était doublée en adressage double (sh2core.c, DMAProc). Reste un écart du modèle par unité (dmacUnitQ) |

Les deux dernières lignes ne viennent pas du manuel : elles sont à mesurer sur MiSTer ou
console avant de toucher à l'émulateur. Les deux premières viennent du manuel, mais leur
modèle date du jour et n'a été confronté qu'à Mimas : à relire avant correction.

## Corrigés par le fil VDP1/VDP2 (95 vérifications repassées conformes)

Tout ce qui suit dans ce fichier est l'historique des écarts relevés par le banc avant ces
corrections : damier du maillage, ombre sur un fond sans bit 15, arrêt de ligne au second code
de fin, code de fin RVB avec ECD = 1, découpe système en (0, 0), polygone débordant du coin du
tampon, point unique effacé quand EWLR = EWRR = 0, ombre sur l'écran de fond, fenêtres d'un
point ou d'une ligne, fenêtre par ligne avec l'extérieur actif, logique ET des fenêtres (sans
fenêtre utilisée et avec la fenêtre de sprites). Les colonnes « Mimas » des tableaux
ci-dessous décrivent l'état d'avant.

## Corrigé dans cette branche

**Relecture du tampon de tracé périmée.** La copie du tampon que le processeur relit était
tirée du GPU une fois puis gardée jusqu'au changement de tampon suivant. En mode manuel, sans
changement de tampon, un second tracé n'était donc jamais visible à la relecture : au premier
passage, seules 10 vérifications sur 73 réussissaient, toutes les relectures rendant le
premier tracé. Corrigé dans `yabause/src/sys/vdp1/src/vdp1.c` (la copie est jetée après chaque
exécution de commandes). **À valider par le fil VDP1/VDP2** avec la non-régression des jeux :
je ne l'ai vérifié qu'avec le banc.

## Ouverts

| Vérification | Manuel ST-013-R3 | Mimas |
|---|---|---|
| MAILLAGE POLYGONE, ORIGINE IMPAIRE, LIGNE, SPRITE MAILLAGE | « Mesh Enable » : seuls les points où X + Y est pair sont tracés | trace les points où X + Y est impair (damier inversé) |
| OMBRE SUR FOND MSB 0 | ombre : si le bit 15 du tampon est à 0, le tampon est laissé tel quel | écrit la couleur de la commande (FFFF) |
| CODE DE FIN RVB ECD 0, MODE 0 et MODE 4 TRANSPARENT ET FIN | « End Code Disable » : au second code de fin d'une ligne, le tracé de la ligne s'arrête | les codes de fin sont transparents mais la ligne continue après le second |
| CODE DE FIN RVB ECD 1 | ECD = 1 : le code de fin est une couleur comme les autres | en mode RVB, 7FFF reste non tracé (en 4 bits, F est bien tracé) |

Aucun de ces attendus n'est provisoire : le texte du manuel est explicite. Ils restent à
confirmer sur MiSTer ou console comme tout le reste.

## Ouverts : fenêtres du VDP2 (chapitre 8 de ST-058-R2)

En logique OU, les 27 combinaisons sont conformes sur NBG0 comme sur les sprites, fenêtre de
sprites comprise. Tous les écarts sont en logique ET ou sur des fenêtres d'une ligne.

| Vérification | Manuel | Mimas |
|---|---|---|
| `W0- W1- SW- ET` (NBG0 et sprites) | bit xxLOG : sans aucune fenêtre utilisée, en ET, tout l'écran est zone active, donc l'écran est transparent | l'écran reste affiché |
| NBG0, fenêtre de sprites en ET : les 18 combinaisons avec SW | la zone active est le ET des fenêtres utilisées | image différente dans les 18 cas |
| Sprites, fenêtre de sprites en ET : 12 combinaisons sur 18 (toutes sauf celles où W0 est « intérieur ») | idem | image différente |
| `TOUS ...` (42 scènes sur 54) | idem, cinq écrans à la fois | conséquence des trois lignes ci-dessus |
| W0 UN POINT EN 0 0, EN 319 223, W0 UNE LIGNE, zone extérieure | 8.1 : les bords font partie de l'intérieur, donc une fenêtre dont le début égale la fin contient une ligne | avec l'extérieur actif, la ligne unique est traitée comme extérieure (une colonne unique est correcte) |
| W0 PAR LIGNE EXTERIEUR (provisoire) | fenêtre par ligne : début > fin sur une ligne, toute la ligne est à l'extérieur | 326 points faux, sur les lignes qui précèdent celles où début > fin et aux deux bouts de la fenêtre ; l'intérieur actif est conforme |

## Ouverts : valeurs limites du VDP1

| Vérification | Manuel | Mimas |
|---|---|---|
| DECOUPE SYSTEME 0 0 | découpe système en (0, 0) : le point (0, 0) reste traçable | rien n'est tracé |
| DEBORDEMENT DU TAMPON | un polygone qui commence en (511, 255) et sort du tampon trace ce point | rien n'est tracé |

Conformes : coordonnées de -1024 à 1023, origine locale à ±1000, sprites de 8 × 1, 8 × 255
et 504 × 1, découpe utilisateur d'un point, coin (511, 255) du tampon.

## Quatre erreurs du banc, corrigées en cours de route

Le premier passage des scènes accusait Mimas à tort sur deux points ; la relecture du manuel
lui a donné raison, et les attendus ont été corrigés :

- types de sprites à un ou deux bits de priorité : les bits absents sont ceux de poids fort
  (figure 9.1 : « PR1 PR0 »), ces types n'atteignent donc que les registres 0 à 3 ;
- adresse de la table de fenêtre par ligne : comptée en mots comme les autres tables ;
- adresse de la table de paramètres de rotation : même erreur, même correction (l'exemple du
  manuel, 00170H donne 002E0H, tranche) ;
- relecture du tampon du VDP1 trop tôt après le retour de trame (ticket 1327, relevé par le
  fil VDP1/VDP2).

C'est la raison d'être de la mention « provisoire » et de la confirmation sur matériel : un
écart peut venir de l'attendu.

## Cas tirés des tickets de FCare/Kronos

Les 1306 tickets GitHub ont été lus ; 338 portent des pièces jointes (493 archives), dont 432
sauvegardes d'état lisibles venant de 303 tickets. Deux usages :

1. **Les explications** : quand un ticket énonce une règle du matériel (souvent avec la page du
   manuel), elle devient une vérification qui porte son numéro.
2. **Les sauvegardes d'état** : `outils/tickets_yss.py` en tire les registres de fenêtres du
   VDP2 (positions, tables par ligne, réglage de chaque écran). Les 91 réglages distincts en
   résolution normale sont rejoués tels quels (`rom/tickets.h`, scènes `Txxxx FENETRES nn`).

| Ticket | Règle vérifiée | Résultat dans Mimas aujourd'hui |
|---|---|---|
| 691 (Powerslave) | deux polygones demi-transparents de suite se cumulent | conforme (provisoire : bit 15 après le premier) |
| 1327 (démo ReyeMe) | l'effacement ne touche pas ce qui est hors de la zone EWLR/EWRR | conforme. Le premier relevé donnait 60 points en écart : c'était le banc, qui relisait le tampon dès la fin du retour de trame, avant le changement de tampon que le manuel place au premier H-blank IN suivant (4.2). Le banc attend maintenant quatre lignes |
| 1351 (Decathlete) | zone d'effacement partielle | conforme |
| 1363 (Fighters Megamix) | EWLR = EWRR = 0 : l'effacement se réduit à un point en (0, 0) | le reste du tampon est bien gardé ; **écart** : le point (0, 0) n'est pas effacé |
| 902 (Decathlete, Oasis, FIFA 97) | ombre normale : l'écran dessous à demi-luminosité | conforme sur NBG0 |
| 614 (Need for Speed) | ombre MSB transparente et ombre MSB sur un sprite | conforme |
| 701 (démo Ponut64, ouvert) | ombre projetée sur l'écran de fond (BKSDEN) | **écart** : le fond n'est pas assombri, ombre normale comme ombre MSB |
| 690 (Valhollian) | le décalage de couleur s'applique après le calcul de couleur, avec le décalage de l'écran du dessus | conforme |
| 474, 557 | Gouraud et demi-luminosité sur des points en palette : le VDP1 calcule sur les trois champs de cinq bits | conforme |
| 957 (J. League Go Go Goal) | MSB ON avec maillage : le bit 15 n'est mis que sur les points du maillage | **écart** : c'est le damier inversé du maillage |
| 1036 (Darklight Conflict) | l'origine locale reste valable pour la liste suivante | conforme (provisoire) |
| 1466 (Virtual On) | EDSR en tracé automatique : 3 quand deux images de suite ont fini leur liste, puis 1, puis 0 | conforme |
| 568, 1002, 628 | fenêtre de calcul de couleur : pas de calcul dans la zone active, sur NBG0 comme sur les sprites | conforme |
| 771, 812 (Project Z-treme) | calcul de couleur étendu : deuxième image moyennée avec la troisième ; sans effet si BOKEN = 1 ; pour un sprite en deuxième image seul SPCCEN compte | conforme |
| 643, 667 (Fire Pro Gaiden) | tampon RVB et palette mêlés, point 8000 : noir avec le type de sprite 1, transparent avec les types 2 à 7 (observé sur console, absent du manuel) | type 1 conforme ; **écart provisoire** en type 3 : affiché noir |
| 908 (Kunoichi Torimonochou) | type de sprite 8 bits sur un tampon de 16 bits : seuls les 8 bits bas comptent (observé sur console) | **écart provisoire** : une colonne sur deux en noir |
| 986 (Batsugun), 665 (Doom), 678 (Decathlete), 764, 861, 1294, 720 | combinaisons et bords des fenêtres | couverts par les 162 scènes de combinaisons et par les réglages relevés : conformes en OU |
| 955 (Powerslave) | réglage relevé : W0 de (0, 0) à (0, 0), extérieur actif | **écart** : même défaut que « W0 UN POINT EN 0 0 » |
| 835 (Shining Force 3) | réglage relevé, provisoire (coordonnée hors écran) | **écart** de 8 points en colonne 0 |
| 1126 | sprite agrandi ou déformé à la taille de sa texture : aucune déformation | conforme (`AGRANDI ECHELLE 1`, `DEFORME ECHELLE 1`, le ticket appuie ces deux attendus provisoires) |
| 477 | lignes et polylignes | conforme (lignes sur les axes, à 45°, polyligne) |

Le classement des 338 tickets à pièces jointes est dans `TICKETS.md` : 46 couverts, 27 dont la
règle est identifiée et le test à écrire (écran de ligne en calcul étendu 622 ; priorité
spéciale avec défilement par ligne 696 ; bordure 1135...), 55 qui dépendent du temps, 73 qui
demandent des plans à contenu, 137 hors de portée d'un test matériel.

## Sprites : types 8 à F, sprites mêlés, condition par le bit de la palette (tranche V2-7)

15 scènes ajoutées (896 vérifications, 714 conformes).

- Sprites RVB et palette mêlés (SPCLMD) : conforme, trois scènes.
- Types 8 à F lus sur l'octet bas d'un tampon de 16 bits : conforme, huit scènes, provisoires
  (le manuel ne décrit ces types qu'avec un tampon de 8 bits ; attendu tiré du cœur MiSTer).
- Condition « bit de poids fort de la couleur » (SPCCCS = 3) : le bulletin SOA-7 dit que le rapport
  vient alors du registre 0 ; Mimas et le cœur MiSTer gardent le rapport choisi par les bits du point.
  Avec cette seule différence retirée du modèle, Mimas est exact. Deux scènes, provisoires.
- Point de couleur 0 dont d'autres bits sont à 1 : le manuel ne tranche pas. Selon MiSTer il est
  affiché (couleur 0 de la palette), sauf si seul le bit 15 est à 1. Mimas affiche 8000h en type 0
  (MiSTer : transparent) et rend transparent un point « bit 15 + priorité, couleur 0 » en type 3
  (MiSTer : affiché, assombri). Scènes « C COULEUR 0 » et « C OMBRE MSB », provisoires.

## RBG1, RBG0 en bitmap, écran de couleur de ligne, fond par ligne, gradation (5 décembre)

62 scènes et 2 relectures ajoutées : 958 vérifications, 727 conformes.

- **RBG1** (24 scènes `R1 ...`) : le modèle est exact dans le quart haut gauche sur toutes les
  scènes, et les blocs du reste de l'image se retrouvent dans le modèle un point à gauche ou au
  dessus : c'est le décalage central déjà relevé sur RBG0. Deux autres écarts :
  - `R1 MOSAIQUE` : avec la mosaïque de NBG0 en service (N0MZE, que RBG1 reprend), Mimas
    n'affiche plus RBG1 du tout ; l'image est celle du modèle sans RBG1.
  - `R1 CALCUL DE COULEUR` : conforme au cran d'arrondi près une fois la tolérance mise.
- **RBG0 en bitmap** (18 scènes `RB ...`) : sorties du quart haut gauche, écarts déjà connus
  (décalage central, 2048 couleurs noires, 16 M décalées de +1/+2, bord de la zone 512 exclu).
  Nouveau : les palettes 4 à 7 de BMPNB, en CRAM mode 0, lisent la moitié haute de la CRAM.
- **CRAM mode 0, moitié haute** (`CRAM MODE 0 MOITIE HAUTE` et `MOITIE BASSE`, nouvelles relectures) :
  la figure 3.10 dit que les deux moitiés portent les mêmes couleurs ; le cœur MiSTer écrit les
  deux à chaque écriture en mode 0 (`VDP2.sv` 3561-3563). Mimas n'écrit que la moitié visée, et
  lit la moitié haute pour un indice de 400H ou plus (bitmap de RBG0, table de couleur de ligne,
  `LC BIT 10 IGNORE`), là où la figure 7.3 et 10 disent que le bit de poids fort est ignoré.
- **Écran de couleur de ligne** (`LC ...`) : insertion sous l'image du dessus, une couleur ou
  une par ligne, rapport par le dessus ou le dessous, addition, sous les sprites : conforme.
  Calcul étendu avec écran de ligne (`LC ETENDU`, `LC ETENDU 3E SANS CC`) : le manuel (table 12.2,
  figure 12.3) et le cœur MiSTer mêlent la couleur de ligne à la troisième image (2:2:0) et à la
  quatrième (2:1:1) selon LCCCEN ; Mimas ne fait jamais ce mélange (vérifié : son image est celle du
  modèle sans calcul étendu sous l'écran de ligne).
- **Fond par ligne** (`LC FOND ...`) : conforme.
- **Gradation** (`G ...`, provisoires) : conforme sauf aux bords gauches de l'écran désigné (bord de
  l'écran, bord d'une barre de sprites qui le recouvre) ; le manuel ne dit pas ce qui sert à
  gauche du bord, le modèle suit le cœur MiSTer (le point lui-même), Mimas fait autrement.

## Modes d'écran (5 décembre)

10 scènes `E ...` (TVMD : 352, 640, 704 points ; 240 lignes ; fenêtre W0 en points de haute
résolution) : 968 vérifications, 732 conformes. 352, 640 et 704 points en 224 lignes sont conformes,
fenêtre comprise. En 240 lignes, Mimas montre sur les lignes 227 à 229 des points dont la couleur
n'est dans aucune entrée de la CRAM (des sprites RVB, le banc laissant SPCTL en RVB et palette
mêlés), alors que le tampon de sprites relu par le programme est vide sur ces lignes. Rendu OpenGL
seulement : le rendu Vulkan est conforme sur ces cinq scènes, seul cas où les deux rendus n'ont pas
le même verdict. Cause non cherchée dans Mimas. Restent à couvrir : entrelacés, 256 lignes (PAL), modes moniteur exclusif,
bordure (BDCLMD).

## VDP1 en 8 bits, haute résolution (5 décembre)

3 relectures `8 BITS POINT ...` et 10 scènes `H8 ...` : 981 vérifications, 732 conformes.

- Tracé du VDP1 avec TVMR = 1 (tampon de 1024 x 256 points d'un octet, tableau des modes du
  manuel VDP1) : un polygone tracé en (600, 100) puis relu par le processeur en
  100 x 1024 + 600 donne 0 au lieu de sa couleur, de même en (1005, 51). Rien de ce que trace le
  VDP1 de Mimas dans ce mode ne se retrouve où le manuel le place.
- Affichage par le VDP2 d'un tampon de 8 bits écrit directement par le processeur (types 8 à F,
  640 et 704 points) : en 640 points Mimas n'affiche aucune barre ; en 704 points les barres
  apparaissent à partir de la ligne 60 au lieu de 30, en bandes alternées. Le tampon semble lu en
  lignes de 512 octets au lieu de 1024 (une ligne écrite par le processeur occupe deux lignes à
  l'écran), mais une remise en forme dans ce sens n'explique pas tout : cause non cherchée.

## Registres lus : TVSTAT, HCNT, VCNT, VRSIZE (5 décembre, section 11)

20 vérifications et 5 relevés (`rom/registres.c`) : 1001 vérifications, 739 conformes.

- Drapeaux de TVSTAT (VBLANK, HBLANK, ODD hors entrelacement) et remise à 0 d'EXLTFG par la
  lecture de TVSTAT : conformes.
- Retour horizontal pendant le retour vertical : le manuel décrit HBLANK comme l'état du balayage
  horizontal, qui continue pendant le retour vertical ; Mimas ne fait jamais passer HBLANK à 1
  pendant VBLANK (0 début de HBLANK au lieu de 39 en 224 lignes).
- Compteur H (HCNT, verrouillé par la lecture d'EXTEN) : toujours 0 dans Mimas.
- Compteur V : Mimas compte 225 lignes affichées (VBLANK finit une ligne trop tôt), entre dans
  VBLANK à 225 au lieu de 224, en sort à 105H (261) et monte jusqu'à 106H pendant l'affichage. Le cœur
  MiSTer compte de 0 à ECH puis saute à 1E6H jusqu'à 1FFH (263 lignes) ; ces valeurs et les bords
  exacts des drapeaux ne viennent que de MiSTer, d'où les verdicts provisoires.

## Entrelacés (5 décembre)

6 scènes `E ... ENTRELACE ...` : 1007 vérifications, 743 conformes. Entrelacé simple (même image dans
les deux trames) et double densité (448 ou 480 lignes, chaque ligne une ligne du plan) : conformes,
y compris en 704 points. Deux écarts :
- `E ENTRELACE DOUBLE FENETRE` : en double densité, le bit 0 des coordonnées verticales des fenêtres
  est sans effet (table 8.2) ; avec un début à 37 la fenêtre commence donc à la ligne 36. Mimas la
  fait commencer à 37.
- `E ENTRELACE DOUBLE 240` : les lignes fantômes du mode 240 lignes (OpenGL), ici aux lignes 454 à 459.

## Changements en cours d'image (V2-12, 5 décembre)

8 scènes `T ...` (`sc_modele_coupe` : à chaque image, valeurs anciennes au retour vertical,
nouvelles au début de la ligne choisie, repérée en comptant les débuts de HBLANK ; le modèle
applique la liste à partir de cette ligne). Toutes provisoires : le moment exact où une écriture
prend effet suit les bords des drapeaux du cœur MiSTer. 1015 vérifications, 744 conformes.

- Priorité changée à la ligne 80 : conforme.
- Décalage de couleur (ligne 30) et CRAM (ligne 112) : seule la ligne du changement diffère, Mimas
  l'applique une ligne plus tard (à rapprocher de son VBLANK qui finit une ligne trop tôt).
- Défilement X (ligne 100), défilement Y (ligne 50) : le rendu OpenGL ne tient pas compte du
  changement (toute l'image garde l'ancienne valeur) ; le rendu Vulkan est conforme.
- Calcul de couleur (ligne 200) : les deux rendus gardent l'ancienne valeur.
- VRAM (16 noms de motif changés à la ligne 160) : en OpenGL, les cellules changées s'affichent
  aussi au-dessus de la ligne 160 (toute l'image rendue avec la VRAM de fin d'image) ; le rendu
  Vulkan est conforme (rendu par bandes, `docs/modernisation/RENDU_PAR_BANDES.md`).
- NBG1 allumé à la ligne 120 : au-dessus, là où NBG0 est transparent, Mimas montre du noir au lieu
  de la couleur du fond (1F64H en fin de VRAM).

## VDP1 : changement de tampon, effacement, arrêt forcé (V1-4, 5 décembre)

14 vérifications (`changement()` dans `rom/vdp1.c`) : changement manuel aller et retour sans
effacement, effacement manuel du seul tampon affiché, effacement et changement par VBE, CEF à 0
pendant un long tracé puis à 1, COPR avant la fin, LOPR et BEF après le changement, arrêt forcé par
ENDR (CEF reste à 0, la dernière commande n'est pas tracée) : toutes conformes.
1029 vérifications, 758 conformes.

## VDP1 : tracé quelconque (V1-2, 5 décembre)

35 scènes `V1 ...` (`rom/trace.c`) : listes de commandes tirées au hasard sur un fond de bandes ;
l'attendu est le tampon que rend le VDP1 du cœur MiSTer simulé par Verilator (`modele/vdp1_mister`),
comparé mot à mot sur 320 x 224. Toutes provisoires (arbitre de second rang). 1064 vérifications,
759 conformes.

Deux corrections avant de lire les écarts : les adresses de texture tirées au hasard n'étaient pas
alignées sur 20H octets (le manuel l'exige ; MiSTer ignore alors le bit bas de CMDSRCA en mode RVB) ;
et, en mode RVB, MiSTer et Mednafen ne tracent jamais un point dont le bit 15 est nul, alors que le
manuel (table des codes transparents) ne donne que 0000H : ils l'emportent (décision de Francois),
Mimas suit le manuel et trace ces points. Code de fin RVB : 7FFFH, celui de MiSTer, qui prime sur
Mednafen (tout point au bit 15 nul et au bit 14 à 1).

- `V1 NORMAUX` (sprites normaux, que le manuel fixe entièrement) : conforme, ce qui valide le banc.
- Polygones unis : à un point près sur quelques bords obliques (19 mots sur une scène).
- Lignes et polylignes : le VDP1 de MiSTer ajoute un point à chaque pas en diagonale (anticrénelage,
  manuel 1, « Anti-aliasing ») ; Mimas trace des lignes sans ce point.
- Points écrits deux fois : le manuel (1, « Distorted Sprites », « Polygons ») dit que le tracé par
  lignes avec anticrénelage écrit certains points deux fois, d'où un calcul de couleur appliqué deux
  fois ; MiSTer le fait (demi-transparence et ombre redoublées sur les points d'anticrénelage, puis
  cumulées quand des figures se recouvrent), Mimas jamais.
- Gouraud interpolé : écarts d'une unité par composante répartis sur toute la figure (arrondi du pas).
- Sprites déformés, agrandis, réduits, HSS : écarts de quelques points par ligne (échantillonnage de
  la texture, bords, anticrénelage), de quelques centaines à quelques milliers de mots par scène.
- `V1 NORMAUX MODE 1` : quelques débuts de ligne diffèrent (codes de fin), non tranché.

## Règle « MiSTer d'abord » appliquée (5 décembre, après-midi)

Décision de Francois : le cœur MiSTer est la référence prioritaire, puis Mednafen, puis la doc. Les
attendus tirés de MiSTer ne sont plus provisoires (il en reste 2 : `L Nx COLONNES X LIBRE`, que MiSTer
ne tranche pas). Changements de verdict :
- `C SPRITES BIT DE CRAM`, `C MELES BIT DE CRAM` (SPCCCS = 3) : le modèle suivait le bulletin SOA-7
  (rapport du registre 0) ; il suit maintenant MiSTer (rapport choisi par les bits du point) et Mimas,
  qui fait de même, devient conforme.
- Fenêtres aux coordonnées hors de l'écran (les deux modèles, `rom/scenes.c` et `modele/vdp2ref.c`,
  appliquent les règles de `W0_HIT`) : une fin horizontale >= 360H annule la fenêtre (`W0 FIN HORS
  ECRAN`, en écart : Mimas la borne au bord de l'écran) ; une fin verticale de F0H à 1EDH couvre toutes
  les lignes, y compris celles au-dessus du début (`T0768`, `T0888`, `T1072`, `T0902`, en écart : Mimas
  ne montre pas la fenêtre sur les 12 ou 50 premières lignes). Les 35 autres scènes de fenêtres des
  tickets, jusque-là provisoires, sont conformes.
- Sprites agrandi et déformé à l'échelle 1 : l'hypothèse « un point d'écran par point de texture »
  est confirmée par le VDP1 de MiSTer simulé.
1064 vérifications, 754 conformes (OpenGL).

## Cycles d'accès VRAM (V2-10) et simulation du VDP2 de MiSTer (5 décembre, soir)

Le VDP2 et le VDP1 du cœur MiSTer sont simulés ensemble par Verilator (`modele/vdp2_mister`,
`vdp2sim`) : VRAM chargée directement et servie comme par le contrôleur SDRAM du cœur, CRAM et registres
écrits par le bus, troisième image capturée. Limites : pas de haute résolution, d'entrelacé ni de
changements en cours d'image (refusés).

**Contrôle croisé** sur les 552 états de scène : la simulation rend exactement l'image du modèle écrit
d'après le manuel (`vdp2ref`) sur 463 scènes. Les 83 autres, à traiter (MiSTer fait foi) :
- haute résolution et changements en cours d'image : limites de la simulation, sans objet ;
- tables de coefficients de RBG0 et RBG1 (`K ...`, `R1 COEFFICIENTS`) : image entièrement différente,
  à vérifier d'abord du côté de la simulation (lecture des coefficients) ;
- zoom de NBG0 et NBG1 (`Z ... X400 Y400`, `Z ... X2AB Y7FF`) et défilement par colonne
  (`L Nx COLONNES ...`) : MiSTer diffère du modèle sur une partie de l'image ;
- `P N1 2K C ...` et `P N1 32KC ...` : MiSTer n'affiche pas tout le plan avec les quatre accès aux
  motifs que donne la scène (T0, T1, T2, T4) ; Mimas, qui ignore les cycles, est conforme au modèle ;
- `C ETENDU CONDITION FAUSSE` : Mimas et le modèle d'accord, MiSTer différent.

**Scènes de cycles** (9 scènes `CY ...`, attendu de la simulation) : sans accès aux noms de motif, sans
accès aux motifs, accès aux noms de motif dans une autre banque, motif lu avant le nom, nom au temps T3 :
MiSTer n'affiche pas le plan, Mimas non plus (conformes). 256 couleurs avec un seul accès aux motifs au
lieu de deux : MiSTer affiche une image partielle, Mimas autre chose (écart).
1073 vérifications, 762 conformes (OpenGL).

### Suite du tri (5 décembre, soir)

- `C ETENDU CONDITION FAUSSE` : réglé. MiSTer prend pour le calcul étendu le bit de calcul que l'image a
  en ce point (condition des sprites, fonctions spéciales, fenêtre de calcul), pas le seul bit de CCCTL ;
  le modèle fait de même. Mimas, qui suit le bit de CCCTL (SPCCEN), passe en écart.
- RBG0 et RBG1 sans table de coefficients : la simulation rend exactement l'image du modèle (`R IDENTITE`,
  `R1 DESSUS`...), ce qui confirme que le décalage d'un point passé le milieu de l'écran est propre à Mimas.
- Avec table de coefficients (`K ...`, `R1 COEFFICIENTS`) : la simulation diffère du modèle et de Mimas,
  qui s'accordent entre eux dans le quart haut gauche. Vérifié : MiSTer n'ignore pas la table, l'adresse
  qu'il calcule (`RxCTAddr` : KTAOF, KAst, KAy cumulé par ligne, KAx par lecture) est la même que celle
  du modèle, et décaler la ligne ou le point de lecture d'un cran n'explique pas l'écart. Reste à suivre
  l'usage du coefficient lu dans le cœur ; en attendant, l'attendu reste celui du modèle.
  Trouvé ensuite : dans la simulation, l'accumulateur de ligne KAy du cœur (VDP2.sv, vers 1977) n'est
  jamais remis à zéro en fin d'image, alors que Xst et Yst le sont au même endroit ; la ligne de table lue
  avance de 224 entrées par image (entrée 449 + y à la troisième image). Le format des données (CTData)
  et leur usage (kx, ky) sont les mêmes que dans le modèle. Anomalie du cœur ou de mon banc de
  simulation : à confirmer sur un vrai MiSTer avant d'en faire un attendu.
- `P N1 2K C ...`, `P N1 32KC ...` : MiSTer ne sert pas un accès aux motifs de NBG1 placé en T4 (deux points
  sur huit faux) ; essai fait sur la simulation : tout placement qui contient T4 échoue, T3, T5, T6 ou T7
  réussissent, et NBG0 accepte T4. Les scènes placent maintenant le quatrième accès en T7 et la simulation
  rend l'image du modèle sur les 36 scènes.
- Zoom au quart (`Z Nx ... X400 Y400`, `Z Nx ... X2AB Y7FF`) : quand le défilement n'est pas aligné, 8 points
  d'écran couvrent 5 cellules du plan et le VDP2 n'en lit que 4 ; MiSTer affiche alors deux points sur huit
  tirés d'une autre cellule, quel que soit le placement des accès. Ces scènes prennent leur attendu de la
  simulation (`sc_modele_sim`).
  Corrigé le 6 décembre 2026 (branche `filtres-reductions`) : l'explication par la cinquième cellule
  est fausse, l'écart existe aussi à défilement aligné (`Z N0 016C X400 Y400 F`, défilement multiple de 8).
  Règle retrouvée au point près sur les 8 scènes : dans chaque groupe de 8 points d'écran, la cellule
  j = 2 (comptée depuis la cellule du premier point) prend la palette et le retournement horizontal de la
  cellule j = 1 ; sur NBG1, la cellule j = 3 n'est pas affichée. Origine dans le cœur (`MISTER.md`) :
  indice de place du nom de motif partagé avec la réduction à la moitié en 256 couleurs. Mednafen suit
  le manuel. Mimas a été aligné sur MiSTer (d9e029de9), puis ramené au manuel et à Mednafen (règle de Francois du 6 décembre 2026, 19 h 33 UTC : le manuel corrigé prime ; quand il est clair, MiSTer seul ne l'emporte pas) :
  les 8 scènes restent en écart avec l'attendu de MiSTer simulé, écart MiSTer non suivi.
- Défilement vertical par colonne : la simulation tranche, une entrée par cellule du plan, la première pour
  la cellule en partie visible au bord gauche. Le modèle est aligné (plus de scène provisoire) ; l'écart de
  Mimas (entrée c + 1) est confirmé.

## Durées de tracé du VDP1 (V1-5, 5 décembre, nuit)

9 scènes `D ...` : la durée entre l'ordre de tracé et CEF, mesurée au compteur libre du SH-2 (FRT) et
rapportée au nombre de tics d'une image mesuré à côté, contre la durée que donne le VDP1 du cœur MiSTer
simulé. Provisoires : le banc de simulation sert la VRAM et le tampon sans attente (durée du cœur réel
peut-être plus longue), et la mesure dépend du FRT de l'émulateur.
- `FRT TICS PAR IMAGE A 1 %` : le FRT de Mimas compte de 320 000 à 390 000 tics par image selon les
  passes au lieu de 56 150 (φ/8 : 449 204 φ par image NTSC de 224 lignes) ; écart.
- Mimas met de 2,3 à 5,5 fois plus longtemps que la simulation : 4,6 images au lieu de 0,83 pour quatre
  polygones plein écran, 0,84 au lieu de 0,20 pour 60 lignes.
- Interruption de fin de tracé (bit 13 de IST du SCU, 3 vérifications) : posée à la fin du tracé, effacée
  par une écriture de 0 : conforme.

### Simulation étendue à la haute résolution et à l'entrelacé (5 décembre, soir)

`vdp2sim` capture maintenant la haute résolution (un point à chaque DCE_R et DCE_F) et l'entrelacé (deux
trames de suite pour la double densité). Nouveau contrôle croisé : 520 scènes sur 561 identiques au modèle ;
les 41 autres sont les tables de coefficients (anomalie ci-dessus), les changements en cours d'image (hors de
la simulation) et des scènes qui prennent déjà leur attendu de la simulation. Alignements :
- en haute résolution, le VDP1 envoie un octet haut à FFH avec chaque point : un type de sprite de 16 bits
  voit donc un sprite opaque partout. Le modèle le fait ; les scènes `E` en haute résolution passent en
  type 8 pour montrer les plans ;
- zone 512 de RBG0 (`R ZONE 512`) : MiSTer exclut la borne 512 (le manuel écrit « 0 <= X <= 512 ») ; le
  modèle suit, Mimas (borne comprise) passe en écart ;
- fenêtre en double densité : MiSTer compare aux lignes de l'image entière, bit 0 compris, comme Mimas ;
  `E ENTRELACE DOUBLE FENETRE` devient conforme ;
- gradation : les deux premières colonnes dépendent de ce que le VDP2 calcule avant le bord ; ces scènes
  prennent leur attendu de la simulation.
- Écriture du processeur en VRAM pendant un tracé (`COMMANDE CHANGEE PENDANT LE TRACE`) : la couleur d'une
  commande pas encore lue, changée juste après l'ordre de tracé, est bien celle qui est tracée : conforme.

## Console PAL, 256 lignes (5 décembre, soir)

Second disque, même programme, en zone E seule (`banc-pal.iso`) : Mimas démarre alors en PAL.
`tests/materiel/lancer.sh --pal` le fait tourner, avec ses propres références
(`reference/resultats-<rendu>-pal.tsv`). 1096 vérifications.
- Trois scènes en 256 lignes (`E PAL ...`, 320, 352 et 704 points) : la simulation de MiSTer en PAL rend
  l'image du modèle ; Mimas est conforme en Vulkan, et en OpenGL sauf les lignes fantômes (lignes 227 à 230).
- Registres relus en 256 lignes : 256 lignes affichées et VCNT à l'entrée du retour vertical conformes ;
  313 lignes par image attendues (MiSTer), Mimas n'a pas de HBLANK pendant le retour vertical.
- `RIEN APRES LA FIN` (VDP1) est en écart sur la seule passe PAL : 12 points du tampon encore à 0 à la
  relecture ; à reprendre (temps de tracé en PAL).

## Reprise de `modernisation` (909c35ab9), rendu Vulkan seul (5 décembre, soir)

OpenGL est abandonné (fil « Passer au rendu Vulkan seul ») : le banc ne garde que les références
Vulkan, NTSC (1131 vérifications, 818 conformes) et PAL (1140, 824). `lancer.sh --tout` fait les deux
passes en même temps (2 min 30) ; les scènes sont comparées en parallèle, un processus par scène.
- Banc des caches du SH7604 (`rom/cache.c`, venu de `modernisation`) : 38 vérifications, conformes.
- FRT : le relevé de tics par image change (0x5E955 → 0xD6953 en NTSC) avec la reprise du SH-2.
- `RIEN APRES LA FIN` devient conforme en PAL.

### Scènes instables

Onze scènes de réduction de NBG0 et NBG1 (`Z N0 016C X200 Y200 E` et `F`, `Z N0 016C X2AB Y7FF F`,
`Z N0 256C X200 Y200 E` et `F`, `Z N1 016C X200 Y200 E` et `F`, `Z N1 016C X400 Y400 E` et `F`,
`Z N1 256C X200 Y200 E` et `F`) sont déjà en écart, et Mimas n'en rend pas deux fois la même image :
d'un lancement à l'autre, des lignes entières changent (même disque, même état, même image attendue).
Vu aussi avec le cœur d'`ordonnanceur` (avant la reprise) : ce n'est pas la fusion. Les réductions par
2 et par 4 tombent pile entre deux points du plan, le rendu dépend alors de l'arrondi du GPU, et cet
arrondi ne serait pas reproductible (piste : coordonnées calculées en flottant, ordre des calculs).
Dans les références, la dernière colonne de ces scènes vaut `~` : on n'y compare que le statut
(`outils/reference.py`). Réglé par le calcul des NBG ligne par ligne sur le GPU (voir « Reprise de
`modernisation` (b6fd2a833) » plus bas) ; cause et preuve du déterminisme : `docs/modernisation/ETAT.md`,
« Réductions des NBG : déterminisme ».

### Calcul de couleur étendu en CRAM modes 1 et 2 (5 décembre, soir)

Huit scènes (`C ETENDU CRAM 1` et `2`, sans sprites, avec sprites RVB et palette mêlés, sous un écran
de couleur de ligne), attendu du VDP2 de MiSTer simulé, identique à celui du modèle (en CRAM modes 1
et 2, pas de mélange de la deuxième image avec la troisième si celle-ci est en palette). Mimas est
conforme en mode 1 sans écran de ligne ; en écart sur `C ETENDU CRAM 2` (589 points, les barres de
sprites) et sur `LC ETENDU CRAM 1` et `2` (environ 270 points chacune).

Le relevé `FRT TICS PAR IMAGE` change d'un lancement à l'autre (0xD6953, 0xDE953 en NTSC) : marqué
`~` dans les références.

### Décalage d'adresse en CRAM des NBG (CRAOFA, 5 décembre, soir)

Douze scènes `O Nn CRAM m DECALAGE d` (un plan, décalage tiré de 1 à 7, CRAM modes 0, 1, 2). Le modèle
et le VDP2 de MiSTer simulé donnent la même image sur les douze : l'adresse de couleur (décalage aux
bits 8 à 10 compris) est repliée sur la taille de la CRAM du mode, 1024 couleurs en modes 0 et 2,
2048 en mode 1. Mimas ne replie pas : écart sur tout l'écran dès que la somme dépasse (décalage 4 et
plus en modes 0 et 2, décalage 7 avec une palette haute en mode 1) ; 4 scènes conformes sur 12.
Six scènes `R CRAM m DECALAGE d` font de même pour RBG0 (CRAOFB), en 16 et 256 couleurs : modèle
identique à MiSTer ; Mimas en écart sur les six (son décalage d'un point de RBG0 passé x = 160 s'y
ajoute).

### Cellules en 16 M de couleurs (5 décembre, nuit)

Six scènes `P N0 16MC ...` (NBG0, nom de motif en B0, huit accès aux motifs par cycle en A1), attendu
du VDP2 de MiSTer simulé. Le modèle donne la même image sur cinq ; sur la sixième (deux mots, motifs
2 x 2) il diffère sur une cellule dont les données débordent de A1 dans B0, où MiSTer lit autre chose
(hors du manuel). Mimas rend les bons motifs mais avec le biais connu des couleurs sur 24 bits (+1 ou
+2 par composante) : écart sur les six.

### RBG0 : motif de dépassement et angles quelconques (5 décembre, nuit)

Attendu du VDP2 de MiSTer simulé (le modèle ne couvre pas ces fonctions).
- Angles quelconques (`R ANGLE 30`, `R ANGLE 200 ECHELLE`, `R PERSPECTIVE` et sa variante B) : Mimas
  est conforme sur toute la moitié gauche ; seul reste son décalage connu d'un point passé x = 160.
  Sa précision de calcul des coordonnées tournées est donc celle de MiSTer sur ces cas.
- Motif de dépassement (`R MOTIF DE DEPASSEMENT`, `R DEPASSEMENT 2X2 256C` et B) : hors de la carte,
  MiSTer affiche le motif désigné par OVPNRA/OVPNRB, lu comme un nom de motif sur un mot (avec les bits
  de PNCR), même quand les noms de motif du plan sont sur deux mots. Mimas ne l'affiche pas comme
  MiSTer : écart sur toute la zone hors carte, sur tout l'écran pour la scène en deux mots.

### RBG0 : fenêtres et sprites (5 décembre, nuit)

Onze scènes `R FENETRE ...`, `R SPRITES ...`, `R CALCUL ...` (fenêtres W0 et W1 sur RBG0, sprites au-dessus,
au-dessous et à égalité de RBG0, calcul de couleur sprites sur RBG0) : modèle identique à MiSTer.
Mimas est conforme partout sauf son décalage connu d'un point passé x = 160 (aucun écart dans le quart
haut gauche).

Coefficients en CRAM et couleur de ligne tirée des coefficients : en attente. Sur les scènes `K ...` la
simulation de MiSTer s'écarte du modèle dès la première image (pas seulement par l'accumulateur KAy
jamais remis à zéro), et entièrement sur les lectures par point : il faut comprendre ce que fait le cœur
avant d'en tirer des attendus.
Suite (6 décembre) : remettre KAy à zéro en fin d'image dans la simulation (essai, non gardé) ne change
rien. En lecture par point, MiSTer ne prend la donnée de la table que si l'adresse calculée tombe dans
la banque réservée (`RBG_CT_EN`) ; sinon il prend 0, et kx = ky = 0 donne l'écran uni observé. Le modèle
et Mimas, écrits indépendamment, s'accordent entre eux : la piste reste un réglage du banc que MiSTer
lit autrement (adresse de table, temps d'accès), à suivre avec les sorties de débogage du cœur.
Sondes posées dans la simulation (6 décembre, essai non gardé) sur `K POINT 2 MOTS` : l'adresse de la
table calculée par le cœur est la bonne (octet 60068H à la ligne 0, +8 par ligne, +4 par point), la
banque B1 est demandée pour les coefficients 1312 fois par ligne et la VRAM y contient bien les données,
mais `RBG_CT_EN` n'est jamais mis à 1 : la donnée lue est remplacée par 0 et RBG0 s'affiche d'une seule
couleur. Probable défaut du cœur MiSTer en lecture par point ; à confirmer sur un vrai MiSTer avant de
trancher. Les scènes `K ...` gardent l'attendu du modèle.

### Plusieurs changements par image (5 décembre, nuit)

Quatre scènes où chaque changement a sa ligne (`sc_modele_coupes`, liste « KBL2 » lue par le modèle) :
défilement X en quatre bandes et priorité avec défilement Y, conformes ; NBG1 éteint à la ligne 60
puis rallumé à la ligne 150, écart de 1731 points entre ces lignes ; huit couleurs de CRAM changées
toutes les 24 lignes, 2 points en écart (même petit retard que `T CRAM LIGNE 112`).

### VDP1 en double entrelacement (5 décembre, nuit ; revu le 6 décembre)

Cinq scènes `V1 ENTRELACE ...` (polygones, déformés, lignes ; FBCR avec DIE, DIL à 0 ou 1), attendu
du VDP1 de MiSTer simulé : seules les lignes de la parité de DIL sont tracées, rangées une ligne de
tampon sur deux. Mimas trace toutes les lignes comme sans double entrelacement : écart sur presque tout
le tampon. (Les premiers relevés, qui donnaient un tampon vide, venaient d'un défaut du banc : la scène
écrivait FBCR = 0, et le tampon changeait pendant la relecture ; corrigé, commit adaee28c6.)

Moniteur exclusif (HRESO 4 à 7, 480 lignes) : MiSTer a ces temps, mais ni le modèle ni la capture de
la simulation ne les gèrent encore ; Mimas ne les annonce pas au frontal. Bordure (BDCLMD) : hors de la
zone capturée par mimas-run et par la simulation, non testable par capture.

### VDP1 en mode rotation et 8 bits (5 décembre, nuit ; revu le 6 décembre)

Quatre scènes (`V1 ROTATION ...` avec TVMR = 3, tampon de 512 x 512 points de 8 bits ; `V1 8 BITS
DEFORMES 256C` avec TVMR = 1), attendu du VDP1 de MiSTer simulé, comparaison sur les mots bruts du
tampon relu par le processeur. Mimas s'en approche en rotation (1472 mots en écart sur les lignes,
de 18 000 à 25 000 sur les polygones et les déformés) et s'en écarte en 8 bits (contenu hors de la zone
de MiSTer passé l'octet 512 de la ligne). PROVISOIRE : la disposition du tampon de 8 bits vue par le
processeur n'est pas décrite en détail par le manuel ; à revoir avant de corriger Mimas.

## SMPC (6 décembre, nuit)

Nouvelle référence : le SMPC du cœur MiSTer simulé par Verilator (`modele/smpc_mister`), c'est-à-dire son
microcontrôleur HMCS400 qui exécute le vrai programme du SMPC (`smpc.mif` de la copie du cœur, jamais
dans le dépôt). Les scripts de `rom/smpc_scripts.h` sont joués à l'identique par la simulation, qui
produit les attendus à la construction (`smpc_attendus.h`), et par le disque. Il faut au programme du
SMPC plus de 0,2 s après le reset avant de servir vite les commandes : la simulation attend 1 s.

Manettes (INTBACK des périphériques, 8 vérifications) : attendu du manuel (manette numérique au repos,
F1H, 02H, FFH, FFH par port), Mimas conforme. À FAIRE : le programme du SMPC simulé ne reconnaît pas
encore la manette que la simulation lui présente (ports lus F0H, aucun périphérique).

33 vérifications, 12 conformes. Écarts de Mimas (confirmés dans `smpc.c`) :
- SETTIME (16H) n'est pas traité : l'horloge relue par INTBACK reste l'heure de l'hôte (ces lignes,
  qui changent d'un lancement à l'autre, sont marquées `~`), et OREG31 garde la commande précédente.
- SSHON et SSHOFF n'écrivent pas OREG31 (2 et 3 attendus) ; CDOFF et CDON non plus (9 et 8), et
  OREG11 ne montre pas l'état du CD après CDON (42H attendu, 0 rendu). CDOFF et CDON sont joués à la fin
  du banc, après le CD et le SCSP (`S_PAUSE` dans le script).
- SNDON et SNDOFF ne changent pas le bit SNDRES de OREG10 ; OREG10 vaut 34H (2EH puis 2FH attendus),
  OREG11 vaut 0 (42H attendu), OREG8 (cartouche) 0 (1 attendu), SR après INTBACK 40H (4FH attendu).
- Toutes les commandes finissent en une dizaine de cycles du SMPC ; MiSTer en met de 120 (SSHOFF,
  SNDON) à 1080 (INTBACK, état seul). Les durées sont marquées `~` (Mimas varie d'un ou deux cycles).
Conformes : SETSMEM et sa relecture, RESENAB/RESDISA (bit RESD), OREG31 de SETSMEM, SNDON, SNDOFF, INTBACK.

## SMPC : moment de la collecte des manettes (9 décembre, Jissen Mahjong)

Référence : le SMPC du cœur MiSTer piloté comme un jeu (`modele/smpc_mister/jeu.sh`). Sans optimisation,
interruption des manettes environ 6 lignes après la suite ou l'INTBACK (Mimas : 1500 cycles du SMPC,
conforme à une ligne près ; une collecte lancée juste avant V-BLANK-IN va à son terme). Demandée pendant
le retour vertical : ligne 4 chez MiSTer, ligne 4 aussi dans Mimas depuis le 22 décembre 2026 (`INTBACK SANS
OPT VBL LIGNE`, 1FFH avant : manettes rendues aussitôt V-BLANK-OUT, Batman Forever). Avec
optimisation du temps de collecte (IREG1 bit 1 = 0), MiSTer finit la collecte 18 lignes avant V-BLANK-IN
à partir de la deuxième, Mimas aussi (`INTBACK OPT ENSUITE TARD`, `INTBACK OPT VBL TARD`). Écart restant :
Mimas rend les données au moment même où la collecte commence. SF reste à 1 chez MiSTer quelques
lignes après l'interruption. Après l'arrêt (IREG0 C0H) écrit une fois les données rendues, SR reste C0H
(MiSTer, Mednafen) : conforme.

Branche `sgl-noirs` (9 décembre, soir) : en PAL, passe complète seulement, `SSHON DUREE` et `NMIREQ DUREE`
passent en écart (81 et 99 cycles du SMPC pour 126 et 144 attendus, reproductible ; conformes dans la
tranche SMPC seule et en NTSC). Mimas fait avancer le SMPC par décilignes (`SmpcExec`, environ 25 cycles
du SMPC en PAL) en décomptant la déciligne entière où la commande a été écrite : jusqu'à deux décilignes
d'erreur, au-delà des 25 % de tolérance selon la phase. La phase a bougé avec les durées corrigées plus tôt
dans le banc (DMAC du SH-2, bloc CD). À FAIRE : décompter depuis l'instant de l'écriture dans COMREG.

## Reprise de `modernisation` (b6fd2a833) : NBG calculés ligne par ligne (6 décembre)

Le rendu Vulkan calcule maintenant les NBG ligne par ligne sur le GPU (fil « Passer au rendu Vulkan
seul »). Sur le banc : 838 → 965 conformes en NTSC (1226 vérifications), 843 → 970 en PAL (1235),
aucune vérification perdue, 127 gagnées (zoom et réduction des NBG, mosaïque, défilement par ligne et
par colonne, scènes `T ... LIGNE n`). Les onze scènes de réduction instables rendent maintenant la même
image à chaque lancement : leur marqueur `~` est retiré (8 deviennent conformes). Restent marqués `~` :
le relevé du FRT, l'heure relue par INTBACK (`~*` : Mimas y rend l'heure de l'hôte, qui peut tomber juste) et les durées du SMPC.

## Bloc CD (6 décembre)

`rom/cd.c`, 23 vérifications. Attendus du manuel ST-038 et, pour les valeurs que le manuel ne donne pas,
de Mednafen (le bloc CD de MiSTer est un SH-1 qui exécute son propre programme, non simulé ici). Le
disque de test est porté à 4096 secteurs pour que la fin de disque soit connue (FAD 4246).
Conformes : sessions (Get Session Info), table des matières lue en 16 bits (piste 1 au FAD 150, A0, A1,
fin de disque), nombre de mots rendu par End Data Transfer, lecture des secteurs de la zone système
(« SEGA SEGASATURN ») et du descripteur de volume ISO 9660 par Play, Get Sector Number et Get Then
Delete Sector Data. Écarts de Mimas :
- la table des matières lue en 32 bits (registre 25818000H) rend 0 ; Mednafen sert la même file
  d'attente en 16 et en 32 bits, Mimas ne sert ce registre que pour les secteurs ;
- Get Hardware Info : CR2 = 1 (le manuel : bit 0 = relié à un émulateur de CD) et CR4 = 0400H ;
  Mednafen rend 2 et 0600H.

## Chantiers gardés pour la suite (6 décembre)

- Sprites en double densité : le VDP1 trace une trame sur deux (DIE, DIL alterné à chaque trame) et le
  VDP2 les entrelace ; il faut une scène sur deux trames, côté modèle et côté simulation.
- Manette dans le SMPC simulé : le programme du SMPC ne reconnaît pas la manette présentée par
  `smpcsim` (ports lus F0H). Constaté : il pilote TH une seule fois au démarrage, puis plus jamais, même
  pendant un INTBACK des périphériques, avec le retour vertical (INT2) et le bouton de reset (D3)
  branchés. Piste : le SMPC_HLE de MiSTer ne lit les manettes qu'à un moment calculé d'après la durée
  mesurée du retour vertical (INTBACK_OPTIM_TIME, INTBACK_NOT_OPTIM_TIME) ; le programme réel attend
  sans doute une condition semblable. En attendant, les manettes sont vérifiées d'après le manuel.

## SCSP vu du SH-2 (6 décembre)

`rom/scsp.c`, 13 vérifications, le 68000 arrêté par SNDOFF. Attendus du manuel ST-077 : durée d'une
minuterie = (FFH - TIM) x cycle de comptage, cycle = 22,6757 µs x 2^TxCTL (table 4.36).
Conformes : mémoire du son en 32, 16 et 8 bits (octet voisin intact), MCIRE qui efface le drapeau,
demande d'interruption vers le SCU (bit 6 de IST, seulement avec MCIEB), drapeau d'un échantillon (bit 10, verdict variable dans Mimas : marqué `~*`).
Écarts de Mimas : les drapeaux des minuteries A et B (MCIPD bits 6 et 7) ne montent pas au bon moment
et sans rapport régulier avec la durée attendue (une fois les durées ramenées au temps émulé, voir
plus bas : 16 µs au lieu de 340 µs pour TIMA = F0H, 2,2 ms au lieu de 2,9 ms pour TIMA = 80H). Le SCSP de
Mimas avance par paquets (fil du son), pas au rythme des échantillons. Leur verdict change d'un
lancement à l'autre : marquées `~*`.
## Corrections de l'émulateur (branche `ecarts-banc`, 6 décembre 2026)

Fil chargé de corriger Mimas sur les écarts relevés ici. Banc complet avant : 955 conformes sur
1194 (NTSC), 958 sur 1203 (PAL) ; après, avec la section SMPC en plus : 1016 sur 1226 et 1019 sur
1235. Références réenregistrées sur cet état.

| Correctif | Source | Vérifications repassées conformes |
|---|---|---|
| CRAM repliée : écriture dans les deux moitiés en mode 0, indice de couleur sur 11 bits, 1024 couleurs doublées en mode 2 | MiSTer et Mednafen (d'accord), figure 3.10 | `O Nn CRAM 0 DECALAGE` (2), `CRAM MODE 0 MOITIE HAUTE` et `BASSE`, `LC BIT 10 IGNORE`, `B N0 2K CRAM MODE 0` |
| Décalage de couleur rangé exactement (9 bits signés) : il ajoutait 1 à chaque composante de toute image | MiSTer (`Color555To888`, `ColorOffset`), manuel 13 | `B N0 16M` (4), `P N0 16MC` (5), `B N0 256C CRAM MODE 2`, `O Nn CRAM 2 DECALAGE` (4) |
| VDP1 : en RVB, bit 15 nul = transparent | MiSTer et Mednafen contre le manuel | `V1 NORMAUX` ; les autres scènes V1 ne gardent que les écarts de tracé |
| Fenêtres aux coordonnées hors de l'écran | MiSTer (`W0_HIT`) | `W0 FIN HORS ECRAN` (2), `T0768`, `T0888`, `T1072`, `T0902` |
| SMPC : SETTIME, OREG31, octets d'état d'INTBACK, durée des commandes | SMPC de MiSTer simulé, Mednafen | 19 (section SMPC : 32 sur 32 en NTSC) |
| Rapport de calcul du fond (BKCCRT) sur un fond d'une seule couleur | manuel 12.1, MiSTer | `C PAR LE DESSOUS`, `C DESSOUS AVEC SPRITES`, `C ETENDU PAR LE DESSOUS` |
| VDP1 : CEF tombe dès l'écriture de PTMR = 1 | MiSTer (`START_DRAW_PEND`) | `DECOUPE SYSTEME 0 0` (dépendait de la ligne où tombait l'écriture) |

Deux défauts du banc trouvés au passage :
- `rom/trace.c` écrivait FBCR = 0 avant chaque scène V1 depuis 1f858b4fa (changement de tampon à
  chaque image, donc pendant la relecture) : les 35 scènes V1 sortaient en écart complet. Corrigé ici
  (mode manuel gardé ; DIE et DIL écrits avec FCM = FCT = 1 et deux retours verticaux d'attente).
- `CODE DE FIN RVB ECD 1` (`rom/vdp1.c`) attend que 7FFFH soit tracé avec ECD = 1 et SPD = 0, d'après
  le manuel. MiSTer (`GetPattern` : `TP = ~DATA[15]`, quel que soit ECD) et Mednafen ne le tracent pas :
  l'attendu est à refaire. La vérification est en écart depuis le correctif du code transparent.

`construire.sh` accepte `BANC_TRANCHES=<masque>` (1 VDP1, 2 scènes, 4 plans, 8 registres, 16 tracé,
32 cache, 64 SMPC) pour ne jouer que les tranches touchées par un correctif.

### Suite des corrections (6 décembre, matin)

Après refusion de `modernisation` (RBG par ligne sur le GPU) et du banc à jour (ad4ee27ae) : 1278
conformes sur 1384 en NTSC, 1282 sur 1393 en PAL, aucune vérification passée de conforme à écart par
rapport aux références du banc.

| Correctif | Source | Vérifications repassées conformes |
|---|---|---|
| Bloc CD : table des matières et informations de fichier lues en 32 bits ; Get Hardware Info (CR2 = 0002H, CR4 = 0600H, PROVISOIRE) | Mednafen (le bloc CD de MiSTer exécute le programme d'origine) | `CD TOC EN 32 BITS` (2), `CD INFO MATERIEL CR2`, `CR4` |
| FRT : FRC, OCRA/OCRB, FICR accédés par octet passent par TEMP | MiSTer (`FRT.sv`) et Mednafen (`RW_Temp`) | les mesures au FRT ne sautent plus de 19 ms ; c'était l'essentiel du « FRT 16 fois trop vite » |
| SCSP : la part de ligne qui ne fait pas un échantillon passe à la ligne suivante (2 échantillons par ligne au lieu de 2,8, rattrapage d'un bloc en fin d'image) | manuel ST-077 | section SCSP 13 sur 13 (minuteries A et B) |
| Diviseur : plus de division de l'hôte qui déborde (SIGFPE sur 80000000H / FFFFFFFFH), dépassement décidé sur les trois premiers pas | MiSTer (`DIVU.sv`, transcrit et comparé à Mednafen sur 24 millions de cas ; seul écart : un quotient de -2^31 exact en 64 bits, MiSTer l'emporte) | tranches 512 et 1024 : 117 sur 117 |
| WDT : wdtcycles repart de zéro avec les cycles en début d'image (OVF montait à chaque image) | manuel SH7604, MiSTer (`WDT.sv`), Mednafen | `WDT OVF CKS 5`, `6`, `7` |

Le correctif du bloc CD a d'abord laissé un transfert d'informations ouvert détourner les lectures 32
bits des données : huit jeux de la campagne n'affichaient plus rien après 500 images. Un transfert de
données ou End Data Transfer ferme maintenant le transfert d'informations (a6abe2eba, d'après Mednafen).

`CODE DE FIN RVB ECD 1` est conforme avec le correctif du code transparent (7c226b1f3), sans autre
changement. Vitesse : VF2, 1500 images, la boucle prend 6,2 s de processeur avec le correctif du SCSP
contre 6,8 s sans (moins d'attente du fil son en fin d'image), SH-2 et SCU inchangés.

### Écarts restants (NTSC, 106)

| Famille | Nombre | Pourquoi ce n'est pas corrigé ici |
|---|---|---|
| Tracé du VDP1 (`V1`), y compris double entrelacement, rotation et 8 bits | 43 | tracé de Mimas (calcul sur GPU par figure) différent du matériel (lignes de Bresenham, anticrénelage) ; tampon de 512 x 256 agrandi au lieu des dispositions du matériel : réécriture du tracé |
| `H8` (10), `8 BITS POINT` (3), `T908` | 14 | même cause (tampon du VDP1 en 8 bits) |
| Réduction au quart (`Z`) | 8 | écart MiSTer non suivi : MiSTer prend pour la 3e cellule de chaque groupe de 8 points les attributs de la 2e (erreur d'indice probable de `VDP2.sv`, voir `MISTER.md`) ; Mimas suit le manuel et Mednafen (règle du 6 décembre 2026) |
| Durées de tracé du VDP1 (`D`) | 7 | modèle de temps du VDP1 (marquées `~*`, non comparées) |
| Compteurs (`VCNT` 6, `LIGNES` 4, `HBLANK` 2, `HCNT` 1) | 13 | 225 lignes affichées, pas de HBLANK pendant VBLANK ; convention « rangée r = ligne r + 1 » du rendu par ligne à revoir en même temps |
| `FRT TICS PAR IMAGE A 1 %` | 1 | le FRT est juste ; la ligne NTSC de Mimas dure 1817 cycles (horloge de 352 points) au lieu de 1708 en 320 points : changement global de l'ordonnanceur (CKCHG320/352), non fait |
| Gradation (`G`) | 5 | bord gauche calculé par MiSTer avant le bord |
| `LC` (4), `C` (4) | 8 | shader de composition, corrections tirées de jeux à reprendre une par une |
| `T CRAM` (2), `CY N0 256C UN SEUL MOTIF`, `P N0 16MC 2M0 2X2 PL0` | 4 | changement de CRAM en cours d'image, cycles VRAM |
| `R DEPASSEMENT 2X2 256C` (2) | 2 | RBG, fil Vulkan (aucun fichier RBG touché ici) |
| `RESDISA DUREE` | 1 | 80 cycles du SMPC mesurés pour 126 attendus depuis que les durées sont ramenées au temps émulé ; à reprendre |

## Reprises du fil des écarts (6 décembre, matin)

- `CODE DE FIN RVB ECD 1` : le manuel trace 7FFFH quand ECD = 1, mais MiSTer (`VDP1.sv` : un point RVB
  au bit 15 à 0 est transparent sans SPD) et Mednafen ne le tracent pas, et la ligne continue. Ils font
  foi : l'attendu suit, et Mimas (qui trace 7FFFH, d'après le manuel) passe en écart sur cette ligne.
- Scènes de durée du VDP1 (`D ...`) : leur verdict, à 10 % près, change d'un lancement à l'autre ; elles
  sont marquées `~*` (rien de comparé) dans les références.
- Passe partielle : `BANC_TRANCHES=<masque>` (1 VDP1, 2 scènes, 4 plans, 8 registres, 16 tracé, 32 cache,
  64 SMPC, 128 CD, 256 SCSP) ; ses verdicts ne se comparent pas aux références.

## Périphériques du SH7604 (6 décembre)

`rom/sh2.c` : diviseur (95 vérifications), DMAC voie 0 mémoire à mémoire (5), comparaison OCRA du FRT
(4). Cas normaux d'après le manuel du SH7604, dépassements du diviseur d'après Mednafen (relevés sur
console ; le SH7604 de MiSTer n'est pas encore branché sur ces essais).
- Mimas s'arrête net sur 80000000H / FFFFFFFFH (32/32, et 64/32 avec 8000000000000000H) : la division
  entière de l'hôte lève SIGFPE (`sh2core.c`, cas 0x104 et 0x114). Un jeu qui fait cette division ferait
  quitter l'émulateur. Ces deux cas ne sont joués qu'avec `BANC_TRANCHES` contenant 1024, sinon la passe
  entière serait perdue.
- Dépassements en 64/32 : quotient, reste et OVF différents de Mednafen sur 4 vérifications (Mimas met
  FFFFFFFEH dans le reste, « fix me » dans son code ; et -2^31 / -1, qui tient en 32 bits signés une fois
  le reste nul, est déclaré en dépassement).
- DMAC et FRT : conformes.

Le banc a aussi gagné : un bloc de résultats de 1915 entrées (1023 avant, au bord de la limite) et, dans
`lancer.sh`, un arrêt explicite quand mimas-run n'écrit pas de résultats, au lieu de relire ceux de la
passe précédente.

### Durées ramenées au temps émulé (6 décembre)

Toutes les durées du banc (SMPC, SCSP, WDT) se mesurent au FRT, que Mimas fait tourner bien trop vite
(0xDE953 tics par image au lieu de 56 150, relevé « FRT TICS PAR IMAGE »). Elles sont maintenant
rapportées aux tics nominaux d'une image (`bm_tics_vers_reels`, tics mesurés sur deux images) : l'écart
du FRT reste vérifié à part, et les autres durées ne le répètent plus. Le WDT en minuterie d'intervalle
(3 vérifications ; WTCNT écrit compteur en marche, car MiSTer et Mednafen ignorent l'écriture quand
TME = 0) est en écart et varie d'un lancement à l'autre (marqué `~*`).

### Corrections du banc signalées par le fil des écarts (6 décembre)

- SMPC simulé : l'entrée D3 (SRES_N, bouton de reset) n'était pas tirée à 1 ; le SMPC voyait le reset
  enfoncé (SR = 5FH après INTBACK). Corrigé : 4FH, comme Mednafen.
- Diviseur : un `else` mal rattaché remplaçait les cas limites par des valeurs tirées au hasard ;
  corrigé, deux cas limites passent en écart (80000000H / 1 en dépassement, et un quotient
  de 32 bits déclaré en dépassement par Mimas).
- WDT : WTCNT s'écrit maintenant compteur en marche.

### Bloc CD : tampons, filtres, système de fichiers (6 décembre)

18 vérifications de plus (`rom/cd.c`). Conformes : Get Buffer Size (200 blocs, 24 filtres), plage, mode,
sous-en-tête et connexions d'un filtre relus à l'identique, Change Directory vers la racine, Get File
Information de 0BANC.BIN (taille = celle du programme chargé), lecture de son premier secteur par Play à
son FAD et par Read File, égal au début du programme en mémoire. Écarts de Mimas : Get Filter Range et
Get Filter Subheader Conditions ne rendent pas le numéro du filtre dans l'octet haut de CR3 (Mednafen
le rend).

### INTC du SH7604 (6 décembre)

5 vérifications (`rom/sh2.c`) : interruption du diviseur par le vecteur de VCRDIV, retenue par un masque
du SR égal ou supérieur à son niveau, et, les deux en attente, le diviseur (niveau 10) servi avant la
comparaison du FRT (niveau 6). Mimas est conforme.

### SCSP : une tranche suivie par MSLC (6 décembre)

4 vérifications (`rom/scsp.c`) : la tranche 0 joue un PCM 16 bits en boucle à 44 100 échantillons par
seconde ; MSLC (100408H) la désigne et CA rend le nombre d'échantillons lus par pas de 4096, SGC l'état de
l'enveloppe (manuel, et Mednafen : `CurrentAddr >> 12`, `EnvPhase`). Attendus : état 1 (décroissance 1)
juste après une attaque instantanée, CA = 1 à 140 ms, CA = 3 à 330 ms, état 3 après le relâchement.
Mimas rend l'état 3 après l'attaque, CA = 11 puis 13, et l'état 0 au relâchement : son moniteur de
tranche ne suit pas la tranche jouée. Valeurs marquées `~` (statut seul comparé).

### SCSP : timer C et demandes vers le 68000 (6 décembre)

Minuterie C (marquée `~*`, comme A et B) ; côté 68000 : SCIPD voit la demande de la minuterie A, SCIRE
l'efface, le bit 5 de SCIPD s'écrit (demande manuelle) et SCIEB se relit. Mimas est conforme sur ces
quatre registres.

### SCSP : DMA (6 décembre)

6 vérifications (`rom/scsp.c`, formats et sémantique de Mednafen, `RunDMA`) : 16 mots entre la mémoire
du son et les coefficients du DSP (COEF, 100700H). Conformes : mémoire vers registres, DEXE remis à 0 à
la fin, bit 4 de MCIPD (fin de DMA), source intacte avec DGATE. Écarts de Mimas : dans le sens registres
vers mémoire (DDIR = 1), rien n'est écrit en mémoire du son, ni la copie ni les zéros de DGATE.

### SCU dans la machine : minuteries (6 décembre)

5 vérifications (`rom/scu.c`, tranche 2048) : drapeau de la minuterie 0 (IST bit 3) à la ligne T0C (40,
100, 200, à une ligne près), drapeau de la minuterie 1 à chaque ligne, et seulement sur la ligne de T0C
avec T1MD bit 8 ; et drapeaux V-blank IN (ligne 224, VBLANK à 1), V-blank OUT (VBLANK à 0), H-blank IN
(HBLANK à 1). Mimas est conforme sur les 9.

### VDP1 : rotation en 16 bits et HDTV (6 décembre)

Quatre scènes (`V1 ROTATION16 ...` avec TVMR = 2, `V1 HDTV ...` avec TVMR = 4 ; tampon de 512 x 256 en
16 bits), attendu du VDP1 de MiSTer simulé. Mimas est presque conforme sur les polygones (36 et 49 mots
en écart) et s'écarte sur les déformés (17 000 à 22 000 mots), comme en mode normal.

### RBG0 : table de coefficients en CRAM (6 décembre)

Trois scènes `K CRAM ...` (CRKTE, CRAM mode 1, coefficients d'un mot dans la seconde moitié de la CRAM,
lus à chaque point), attendu du VDP2 de MiSTer simulé : ce chemin du cœur (`CT_CRAM_Q`) ne passe pas par
la validation `RBG_CT_EN` qui bloque les tables en VRAM, et l'image rendue suit bien la table. Mimas
s'en écarte sur tout l'écran (62 000 à 69 000 points).
Une quatrième, `K CRAM COULEUR DE LIGNE` (KLCE, coefficients de deux mots dont les bits 30-24 donnent le
bas de l'adresse de la couleur de ligne, écran de couleur de ligne et calcul de couleur sous RBG0) :
Mimas en écart sur tout l'écran.

### SCU dans la machine : DMA (6 décembre)

6 vérifications (`rom/scu.c`) : niveau 0 vers la VRAM du VDP2, niveau 1 vers la mémoire du son (mode
direct, départ par DnEN, fin sur IST), niveau 2 en mode indirect avec une table de deux transferts.
Mimas est conforme.

### Changement au milieu d'une ligne (6 décembre)

`T CRAM MILIEU DE LIGNE` (`sc_modele_milieu`, liste « KBL3 ») : huit couleurs de CRAM changées au milieu de
la ligne 100. Le programme attend que HCNT atteigne le point 160, écrit, relève HCNT et donne ce point au
modèle, qui applique le changement à partir de là (la CRAM est lue à chaque point). Dans Mimas, HCNT reste
à 0 (écart déjà relevé) : le point relevé est 0, la scène ne vérifie donc que la ligne, et Mimas s'en
écarte de 274 points (la ligne 100 et quelques points plus bas). Sur une vraie console le point relevé
serait vers 160 ; la simulation de MiSTer ne joue pas encore les changements en cours d'image.

### Lecture du tampon du VDP1 pendant un tracé (6 décembre)

2 vérifications (`rom/trace.c`) : 40 polygones plein écran puis un petit polygone ; juste après l'ordre de
tracé, son point n'est pas encore dans le tampon relu par le processeur, il y est après CEF (le VDP1 du
cœur MiSTer met plus d'une image pour les 40 premiers). Mimas est conforme.

### Sprites en entrelacé (6 décembre)

Trois scènes (`E SPRITES 320X224`, `E ENTRELACE DOUBLE SPRITES`, `E ENTRELACE SIMPLE SPRITES`) : un tampon
de sprites tracé une fois, sans double entrelacement du VDP1, affiché en 224 lignes, en double densité
(448 lignes) et en entrelacé simple ; attendu du VDP2 de MiSTer simulé, qui en double densité montre
chaque ligne du tampon deux fois. Mimas n'affiche aucun sprite en double densité (écart de 92 000
points) et s'écarte de 1520 points en entrelacé simple ; il est conforme en 224 lignes.

Contrôle ajouté dans `barres()` (« BARRES DANS LE TAMPON ») : le tampon de tracé relu doit porter la
première barre. Il a montré qu'une passe partielle sans la tranche 1 laisse le VDP1 sans tracé (ses
sprites restent ceux d'avant) ; en passe complète, les 20 contrôles sont conformes.

### Manettes d'après le manuel du SMPC (6 décembre)

Sur la décision de Francois (« suivre la doc » : aucun émulateur, MiSTer compris, ne gère bien les
manettes), les manettes se vérifient d'après le manuel ST-169. Ajoutés : SR après un INTBACK des
périphériques (C0H : PDL = 1, NPE = 0, ports en 15 octets), port 1 en mode 0 octet (figure 3.11 : les
données du port 1 sont retirées, OREG0 commence par le port 2 ; SR = C3H), et le mode direct du SH-2
(IOSEL1, TH et TR en sortie, table 3.36 : les quatre quartets d'une manette standard au repos).
Mimas est conforme partout. SR en mode 0 octet était faux (C0H) : Mimas tirait les modes des ports
d'IREG0 au lieu d'IREG1, et ne les prenait pas pour un INTBACK des périphériques seuls ; corrigé dans
`smpc.c` (demande de Francois). L'essai du mode 0 octet écrivait d'abord un IREG1 faux (0BH), corrigé (3AH).

### SMPC : NMIREQ et CKCHG en fin de banc (6 décembre)

NMIREQ, CKCHG352 puis CKCHG320 sont joués en tout dernier (attendus du SMPC simulé). CKCHG remet à zéro
VDP1, VDP2, SCU et son et envoie une NMI au maître (Mednafen) : le programme compte trois NMI (conforme
dans Mimas) et remet l'affichage en place. Écarts de Mimas : CKCHG352 et CKCHG320 n'écrivent pas
OREG31 (0EH et 0FH attendus), OREG10 ne reflète pas le changement d'horloge (66H puis 26H attendus,
74H et 34H rendus), et les commandes durent bien moins que les 100 ms du SMPC (durées marquées `~`).
SYSRES reste hors du banc : il relance toute la machine.

### Bloc CD : piste 2 en mode 2, filtrage, copie et déplacement (6 décembre)

Le disque de test devient une image CUE : piste 1 (l'ISO, 4096 secteurs) puis piste 2, 8 secteurs en
mode 2 forme 1 aux sous-en-têtes connus (fichier 1 ou 2, canal, sous-mode 08H). Table des matières mise à
jour (piste 2 au FAD 4246, A1 = piste 2, fin au FAD 4254). 9 vérifications de plus, attendus du manuel et
de Mednafen (`TestFilterCond`, copie et déplacement vers un filtre) : un filtre « fichier = 1 » envoie
4 secteurs vers sa connexion vraie et 4 vers la fausse, le premier faux est le secteur de rang 1, la copie
garde la source, le déplacement la vide. Mimas est conforme sur les 9.

### DMAC sur demande de la SCI (6 décembre)

4 vérifications (`rom/sh2.c`) : voie 1 vers le registre d'émission de la SCI, à la demande TXI, octet par
octet ; TE, TCR, SAR et DAR après la fin. Mimas est conforme. Les demandes externes (DREQ) ne sont pas
reliées sur la Saturn ; la NMI est couverte par le SMPC (NMIREQ, CKCHG).

### SCSP : interruption reçue par le 68000 (6 décembre)

3 vérifications (`rom/scsp.c`) : un petit programme 68000 en mémoire du son (boucle qui compte,
gestionnaire de l'autovecteur de niveau 6 qui compte et efface SCIPD par SCIRE) ; la minuterie A est
reliée au niveau 6 par SCILV0-2 et permise par SCIEB. Le 68000 tourne après SNDON, prend
l'interruption et l'efface. Mimas est conforme.

### Changements du VDP2 par interruption de la SCU (6 décembre)

Deux scènes (`sc_modele_it`) : la minuterie 0 de la SCU (T0C = ligne) déclenche une interruption de
niveau 12 dont le gestionnaire écrit le défilement X (ligne 100) ou huit couleurs de CRAM (ligne 60),
comme les jeux ; même attendu que les scènes `T ... LIGNE n` faites par attente active. Mimas n'applique
pas le défilement changé ainsi (écart sur toute la fin de l'écran, alors que la même écriture faite par
attente active est conforme) et s'écarte de 218 points sur la CRAM.

### Bordure : BDCLMD (6 décembre)

Dans le cœur MiSTer (`BACK_DC` remis à zéro quand l'affichage est coupé et BDCLMD = 0) comme dans le
manuel, BDCLMD ne se voit que l'écran éteint (TVMD, DISP = 0) : l'image entière prend la couleur de
l'écran de fond (celle de chaque ligne ici) si BDCLMD = 1, du noir sinon. La zone de bord hors de l'image
active, elle, n'est sortie ni par Mimas ni par MiSTer. Deux scènes `E ECRAN ETEINT BDCLMD 0` et `1`
(`sc_modele_eteint` : attentes au FRT, TVSTAT n'étant plus un repère), attendu du modèle : la
simulation de MiSTer, partie d'un reset avec l'écran déjà éteint, n'a jamais chargé de couleur de fond
et rend du noir dans les deux cas. Mimas rendait du noir dans les deux cas (écart sur BDCLMD = 1) ; corrigé le soir même (voir plus bas).
Correction du banc au passage : la marque « SIM2 » d'une scène est effacée au début de la suivante
(`bm_etat_scene`), plus à la fin de la sienne.

### SCSP : durée des minuteries (6 décembre)

Signalé par le fil son-68k : le manuel compte FFH - TIM cycles avant le drapeau, MiSTer et Mednafen un de
plus (TIM chargé au premier cycle, drapeau quand le compteur atteint FFH). Ils concordent et font foi :
l'attendu devient (100H - TIM) x cycle.

### Moniteur exclusif (6 décembre, essai)

Quatre scènes en HRESO 4 à 7 ont été essayées puis retirées : Mimas sort 224 lignes au lieu de 480
(capture 320 x 224, 352 x 224, 640 x 224, 704 x 224), donc il ne gère pas ce mode ; mais le montage de
simulation du VDP2 de MiSTer ne sert pas la VRAM au bon moment à ce rythme de points (image noire, 160
points par ligne), et le modèle ne couvre pas le mode : pas encore d'attendu sûr. À reprendre en réglant
le service de la VRAM du montage pour HRESO[2] = 1.

### Écran éteint dans Mimas : corrigé (6 décembre, demande de Francois)

Deux défauts du rendu Vulkan : écran éteint, Mimas ne rendait que la première image, avec les registres
du début de cette image où l'écran était encore allumé, si bien que l'image restait figée ; et il
effaçait toujours au noir. Maintenant chaque image est rendue écran éteint, au noir, ou à la couleur de
l'écran de fond si BDCLMD = 1 (`vidcs.c`, `vk_backend.c`). Les scènes de l'écran éteint passent en une
seule couleur de fond (MiSTer garde la dernière couleur lue : sûr seulement avec une couleur pour tout
l'écran). Les deux scènes sont conformes ; jeux de référence identiques (reference.sh, 6000 images).
mimas-run : si le cœur ne rend plus d'image pendant 6 images, la capture prend la dernière.

### Bloc CD : temps de recherche (6 décembre)

Demande de Francois (le temps de recherche compte). Sources : le manuel matériel de la Saturn donne pour
le lecteur double vitesse un temps d'accès moyen sur un tiers de course de 500 ms au plus (borne vérifiée) ;
pour la durée elle-même, le modèle de Mednafen (`cdb.cpp` : démarrage de 255 500 unités de 44 100 x 256 par
seconde, 12 secteurs, 26 ou 28 unités par secteur parcouru, un secteur de plus vers l'arrière ou au-delà de
150 secteurs, puis un secteur de sous-code) ; les lecteurs double vitesse des années 1990 annonçaient 250 à
350 ms en moyenne, sur des courses bien plus longues que les 4096 secteurs du disque de test. Trois
recherches (+10, +4096, -4096 secteurs), attendus 109 à 126 ms à 25 % près : Mimas rend l'état PAUSE dès
le premier sondage (2 ms) : sa recherche est instantanée. Valeurs marquées `~` (sondage toutes les 2 ms).

Corrigé dans Mimas le même jour (demande de Francois : « fait en sorte que le temps de search soit
représentatif ») : `cs2.c` calcule la durée d'une recherche (commande Seek Disc par adresse et départ
de Play Disc) avec le même modèle que Mednafen, au lieu de son modèle radial pour Play et de rien pour
Seek. Seek passe par l'état SEEK puis PAUSE au bout de cette durée. Les trois recherches du banc sont
conformes. Jeux de référence : NiGHTS, Virtua Fighter 2 et 3D Baseball changent d'empreinte (chargements
décalés dans le temps, images comparées une à une, aucun défaut visible) ; nouvelles empreintes
enregistrées.

### SH-2 esclave, bus A (6 décembre)

`rom/esclave.c` (13 vérifications : SSHON, SSHOFF, nouveau départ, entrée posée par SYS_SETSINT, bit MASTER
de BCR1, diviseurs séparés, MINIT vers l'esclave, SINIT vers le maître) et registres du bus A, RSEL et
version de la SCU dans `rom/scu.c` (6) : tous conformes.

### SCSP : sortie des tranches (6 décembre)

`rom/scsp_tranche.c` : le DSP du SCSP recopie MIXS0 et MIXS1 dans EFREG0 et EFREG1, relus par le SH-2.
Une onde constante donne le gain d'une tranche, une rampe sa position. Attendus : manuel pour le sens et
les rapports (TL, hauteur, boucles, fréquences du LFO, décalage de la FM), modèle de Mednafen recalculé sur
le SH-2 pour les valeurs exactes et les durées de l'enveloppe (SCSP.sv de MiSTer suit le même modèle).
Conformes : TL, SDIR, IMXL, somme de deux tranches dans MIXS, PCM 8 bits, durées d'attaque (AR 10H, KRS),
de décroissance jusqu'à DL et de relâchement, EGHOLD, hauteur (OCT, FNS), les quatre boucles, période de
l'ALFO, FM à MDL 9 et A. Écarts de Mimas (`scsp.c`) :
- SBCTL et SSCTL ne sont jamais appliqués à l'échantillon (lus et rangés, pas utilisés) : inversion des
  bits et source nulle sans effet.
- ALFO deux fois trop profond : `((alfo + 1) >> (7 - ALFOS)) << 1` donne 40H en créneau à ALFOS 4 là où
  Mednafen et MiSTer donnent FEH >> 3 = 1FH.
- PLFO huit fois trop faible (13 échantillons d'écart en 20 ms au lieu de 108 à PLFOS 7 en créneau).
- MDL de 1 à 4 module déjà (le manuel, table 4.17 : aucun décalage de 0 à 4).
- Attaque lente trop rapide : à AR 2, Mimas fait deux pas en 2 ms (280H vers 233H) au lieu d'au plus un
  pas toutes les 4096 échantillons.
- MIDI : un octet écrit dans MOBUF ne part jamais (MOEMP reste à 0) ; Mednafen le fait partir au rythme
  du MIDI et la sortie redevient vide.

Correction du même soir : ces scènes ne sont pas instables. Deux passes complètes de suite donnent un
rapport identique au caractère près ; leur verdict ne changeait qu'avec le contenu tiré au hasard, qui
bouge quand on ajoute des scènes avant elles. Les marques `~*` sont retirées. Ce qui reste :
- `T IT SCU ...` : le banc était faux. Quand le SH-2 prend une interruption de la SCU, IMS revient à
  BFFFH (MiSTer et Mednafen) ; le gestionnaire ne récrivait pas IMS, et une interruption restée présentée
  pendant le masque partait d'abord : la minuterie 0 n'arrivait jamais. Les gestionnaires récrivent
  maintenant IMS, comme les jeux, et les vecteurs 40H à 4DH sont tenus pendant la scène. Nouvelle
  vérification dans `rom/scu.c` (`IT MINUTERIE 0 RECUES`, à la ligne 60). `T IT SCU CRAM LIGNE 60` devient
  conforme. `T IT SCU DEFILEMENT X 100` : Mimas applique le défilement écrit par le gestionnaire dès la
  ligne 99 (le relevé des registres de la ligne vient un pas de ligne après l'interruption HBLANK-IN, et
  prend l'écriture), le modèle à partir de la ligne 100. Avancer le relevé avant l'interruption décale
  les scènes faites par attente active : PROVISOIRE, à reprendre avec l'ordonnanceur.
- `T CRAM MILIEU DE LIGNE` : le rendu de Mimas relit la CRAM par ligne, pas par point ; un changement
  au milieu de la ligne 100 vaut pour toute la ligne. Écart de fidélité, déterministe.

Corrigé dans Mimas le même soir (Francois : « oui corrige ») : formes et profondeurs des LFO, PLFO,
SBCTL et SSCTL (bruit par le registre à 17 bits de Mednafen), MDL de 0 à 4 sans effet, enveloppe
reprise de Mednafen (RunEG ; départ de l'attaque à 280H, EGHOLD et EGBP sur le volume ; les rustines
« AR au moins 10H pour Darius Gaiden » et « EGHOLD force AR à 1FH » sont retirées), sortie MIDI vidée au
rythme de la ligne, moniteur de tranche (SGC de 0 à 3, EG tenu à 0 par EGHOLD), DMA des registres vers la
mémoire (adresses inversées) et DGATE. `TRANCHE ETAT APRES ATTAQUE` attend désormais 2 : avec DL = 0, la
décroissance 1 s'arrête aussitôt (MiSTer et Mednafen). Tranche SCSP : 71 conformes sur 72 (la minuterie
à deux cycles reste instable).

### Compteur H et drapeau HBLANK : corrigés (6 décembre au soir)

HCNT est calculé à l'instant de la lecture d'EXTEN, d'après HCT du VDP2 de MiSTer (un point toutes les 4
cycles du SH-2, saut de 15AH à 1B0H, HCNT = HCT << 1) et le repère de ligne de `vdp2bus.inc` ; il restait à
0. `HCNT MAX` devient conforme ; jeux de référence identiques. Le drapeau HBLANK pendant le retour vertical
a été essayé puis retiré : Mimas sortant du retour vertical deux lignes avant la ligne 0, les programmes
qui comptent les HBLANK depuis cette sortie se décalaient de deux lignes (T CRAM LIGNE 112) ; À FAIRE avec
le cadencement des lignes. Le reste du groupe (225 lignes affichées, fin du
retour vertical deux lignes avant la ligne 0, VCNT brut) relève du cadencement des lignes, confié au fil
du bus au cycle.

### SMPC : CKCHG corrigé (6 décembre au soir)

CKCHG352 et CKCHG320 durent 406 560 cycles du SMPC (101,6 ms) jusqu'à SF = 0 et la NMI, comme le SMPC de
MiSTer simulé avec son programme (Mimas : 1600 cycles), rendent OREG31 = 0EH ou 0FH, et le bit MSHNMI
d'OREG10 passe à 0 après eux (PROVISOIRE : son retour à 1 n'est pas connu). Jeux de référence : NiGHTS,
Virtua Fighter 2 et Sega Rally (jeux en 352 points) démarrent un peu plus tard ; images comparées à 1000,
3000 et 6000 images, seulement décalées ; empreintes réenregistrées.

### Bloc CD et réduction au quart (6 décembre au soir)

- `CD PREMIER FAUX = RANG 1` : régression venue de modernisation (a6abe2eba) : Get Sector Data remettait le
  type de transfert à -1, et la lecture du port de données en 16 bits rendait 0. Get Sector Data pose
  maintenant le type « données » comme Get Then Delete Sector Data. Get Filter Range, Get Filter Subheader
  Conditions, Get Filter Mode et Get Filter Connection rendent le numéro du filtre dans l'octet haut de CR3
  (Mednafen). Tranche CD : 56 conformes sur 56 ; jeux de référence identiques.
- Réduction au quart (`Z ... X2AB`, `X400`) : l'attendu suit le manuel et Mednafen (modèle de l'hôte), plus
  MiSTer simulé (règle de Francois, fe8b6296a) : les 8 scènes sont conformes.

### Minuterie 0, V-Blank OUT, coefficients en CRAM (7 décembre, nuit)

- Attendus refaits selon MiSTer et Mednafen, d'accord entre eux (le manuel ne le montre que par une
  figure) : V-Blank OUT arrive au début de la dernière ligne, le drapeau VBLANK vaut encore 1 à cet instant,
  HBLANK-IN compte aussi pendant le retour vertical : le drapeau de la minuterie 0 se lève à la ligne T0C - 2.
  Les scènes `T IT SCU` posent T0C = ligne + 1. Tout est conforme avec le cadencement des lignes fusionné.
- `K CRAM` : attendu de l'oracle du rendu (manuel et Mednafen ; la simulation de MiSTer s'en écarte),
  décision de Francois. Nouvelle marque ORA1 (`sc_modele_oracle`), oracle construit par `construire.sh`.

### Minuteries du SCSP, durées au FRT, horloge (7 décembre, matin)

- Minuteries A, B, C : TIM n'est chargé qu'au premier coup de l'horloge de la minuterie (tous les 2^CTL
  échantillons), puis le drapeau monte à FFH (Mednafen, MiSTer) : la durée tombe entre (FFH - TIM) cycles
  plus un échantillon et (100H - TIM) cycles. Attendu en fenêtre : les 6 vérifications sont conformes et
  stables, marques `~*` retirées.
- Les durées mesurées au FRT sont rapportées aux tics nominaux de la norme et de l'horloge (bit DOTSEL
  d'OREG10, relevé par un INTBACK au départ : 427 ou 455 points par ligne) et converties en µs avec la
  fréquence φ correspondante ; les scènes de durée du VDP1 rangent les cycles par image dans leur état.
  PAL : `FRT TICS PAR IMAGE` et les 8 durées du VDP1 deviennent conformes.
- NTSC : le FRT compte 59 730 tics par image au lieu de 56 150 alors que le SMPC dit horloge 320 : la table
  `cycles` de `yabause.c` est choisie par la norme (colonne NTSC à 1817 cycles par ligne, horloge 352) et non
  par l'horloge (`CurSH2FreqType`, jamais lu). Signalé au fil du bus au cycle, qui tient la boucle des lignes.
- SCSP : LFORE n'était pas appliqué et le LFO ne tournait que pour les tranches jouées ; corrigé (le LFO
  avance pour toutes les tranches, remis à zéro tant que LFORE vaut 1, comme Mednafen). Jeux de référence
  identiques. `T0 A LA LIGNE 40` attend une sortie du retour vertical après TENB (qui remet la minuterie 0 à
  zéro à l'instant de l'écriture).

### Sauvegarde, cartouches, SH-2 (7 décembre)

- Mémoire sauvegardée interne (`rom/sauvegarde.c`) : octets impairs, mots (octet bas, octet haut relu FFH),
  accès de 32 bits en deux mots (Mednafen ; MiSTer range aussi la donnée dans l'octet bas). Mimas corrigé
  (`memory.c`) : le mot relu portait l'octet en haut, l'écriture de mot rangeait l'octet haut, la lecture de
  32 bits rendait 0 ou 1.
- Bibliothèque de sauvegarde du BIOS (celle des jeux) : écriture, lecture, vérification, répertoire,
  suppression, dans la mémoire interne et dans la cartouche, et persistance d'un lancement à l'autre
  (mimas-run `--sauvegardes`, dossier `banc-materiel-build/<copie>/sauvegardes-<rendu>`) : conformes.
- Cartouches (`rom/cartouche.c`, `CARTOUCHE=...` pour lancer.sh, sauvegarde de 512 Ko par défaut) : Mimas
  corrigé (`cs0.c`) : l'identifiant des cartouches de sauvegarde n'était jamais rendu, les accès de 16 et 32
  bits étaient sans effet. Extensions de RAM de 1 et 4 Mo conformes.
- SH-2 (`rom/sh2_suite.c`) : FRT (comparaison B, CCLRA, débordement), DMAC (octets, unités de 16 octets,
  source fixe), WDT en chien de garde (Mimas corrigé : WOVF jamais levé, RSTCSR illisible en FFFFFE83H ;
  À FAIRE : la remise à zéro quand RSTE vaut 1). UBC et SCI hors du banc (décision de Francois).

### Manettes de tous types (7 décembre)

`rom/manettes.c` lit l'INTBACK des périphériques et vérifie ce qui est branché d'après le manuel du SMPC
(état de port, identifiant, taille, valeurs au repos) ; `tests/materiel/manettes.sh` joue chaque branchement
offert par le cœur libretro (manette, manette 3D, volant, souris, rien, adaptateur 6 joueurs ;
mimas-run `--manette1`, `--manette2`). Tout est conforme. Les axes analogiques sont relevés (80H au centre,
00H pour les gâchettes : le manuel ne fixe pas la valeur au repos). Le clavier, le pistolet et les manettes
à deux sticks ne sont pas offerts par le cœur libretro : non testés.

### VDP1 : avancée de COPR (7 décembre)

Les scènes de durée relèvent COPR à chaque tour de sondage et rangent l'instant de chaque changement ;
`outils/rapport.py` le compare à l'instant où le VDP1 de MiSTer simulé lit la table de la commande (journal de
vdp1ref), à 10 % de la durée totale près. Mimas corrigé (`vdp1.c`) : COPR passait à la commande suivante dès
que la précédente était exécutée d'un coup, avant que son temps de tracé soit écoulé (en avance d'environ la
moitié de la liste) ; il ne passe maintenant que quand le VDP1 peut commencer la commande. Jeux de référence
identiques. Reste : « D POLYGONES DEMI TRANSP » 17 % trop rapide (durée estimée de la demi-transparence dans
le tracé exact ; transmis au fil vdp1-exact).

### Bloc CD : piste audio, longueur de secteur ; VDP2 : HBLANK (7 décembre)

- Le disque de test a une piste 3 audio (150 secteurs, niveau constant) : pendant sa lecture, l'entrée
  EXTS du SCSP porte les échantillons du disque (conforme). Table des matières mise à jour.
- Set Sector Length vaut maintenant au transfert : un secteur rangé dans une autre longueur est relu sur le
  disque par son FAD et reconverti (`cs2.c`, Cs2ApplyGetSectLen). Tranche CD : 84 conformes sur 84.
- VDP2 (`rom/registres.c`) : durée de ligne au FRT conforme ; HBLANK trop long dans Mimas (69 tics au lieu de
  53 ; HCNT à la fin de HBLANK : point 46 au lieu de 2) : Mimas efface HBLANK au début de sa ligne (point 32)
  au lieu du point 2. Transmis au fil du bus (boucle des lignes).

### Durées du multiplieur et du diviseur (9 décembre 2026, branche `sh2-durees-mul`)

Section « SH7604 DUREES MULT DIVU » (`rom/sh2_durees.c`) : attendus du SH7604 de MiSTer simulé
(`outils/temps-sh7604`, `PROG=prog_durees.S`), multiplications enchaînées alignées sur le manuel. Mimas
compte maintenant l'occupation du multiplieur et l'attente du diviseur (`docs/modernisation/ETAT.md`).
Restent en écart, parce que Mimas ne compte pas le recouvrement des étages MA et IF (lecture des
instructions dans le cache) : 16 DMULS.L, MUL.L et DMULU.L (77 pour 79), 8 FIX16_MUL (80 pour 96),
8 DMULS.L + 5 NOP (56 pour 64), 8 MUL.L + STS MACL (56 pour 65), 8 MULS.W + STS MACL (24 pour 32) ;
16 MAC.W (66 pour 51) et 8 MAC.L + STS MACL (74 pour 67), lectures des opérandes de MAC comptées trop
cher, d'avant ; diviseur : lectures à 2 cycles au lieu de 2,5 (16 LECTURES DVDNTL 32 pour 40, DIVU puis
lecture 336 pour 344, 352 pour 356, 168 pour 172, 352 pour 360). Conformes : 16 MULS.W, 16 MAC.L,
16 ECRITURES DVSR, 8 FIX16_DIV, 4 DIVU 32 + 40 NOP.

Passe PAL : avec ces durées, trois vérifications basculent en écart, de façon stable d'une passe à
l'autre (NTSC inchangé) : `SSHON DUREE` (52H pour 7EH) et `NMIREQ DUREE` (63H pour 90H), durées de
commande du SMPC, et `BRUIT TRANCHE 1 DECALEE` (SCSP). Le programme de test, plus lent, lance ces
commandes et échantillonne le bruit à un autre instant : la durée d'une commande dans Mimas dépend de
l'instant où elle tombe par rapport à son pas de traitement du SMPC (même nature que l'instabilité
connue de `CDOFF DUREE`), alors que celle du SMPC de MiSTer n'en dépend pas. À reprendre avec le SMPC.

## Écarts connus par décision : réglages interdits (Francois, 7 décembre 2026)

Scènes dont l'attendu vient du VDP2 de MiSTer simulé sur des réglages que le manuel interdit ; MiSTer y
montre l'état de ses registres internes ou de son bus (VDP2.sv), pas la mémoire de l'image. Mimas (et
l'oracle) suivent la mémoire, comme le modèle du banc : écarts gardés tels quels dans les références.
Détail : `docs/RENDU_ORACLE.md`, « Cas arbitrés le 7 décembre 2026 ».

| Scène | Ce que fait MiSTer |
|---|---|
| `P N0 16MC 2M0 2X2 PL0` | motifs lus dans une banque sans accès : valeur de bus (31 points) |
| `CY N0 256C UN SEUL MOTIF` | un seul accès aux motifs en 256 couleurs : points 4 à 7 de chaque cellule gardés du registre `NBG_CDC` |
| `CY BM 32K ACCES EN A`, `CY BM 32K ACCES EN B` (8 décembre, réglage d'Aquazone) | bitmap lu dans la banque sans accès : sortie de la mémoire à la dernière adresse présentée (bandes verticales) ; Mimas, l'oracle et Mednafen : transparent. Sur l'état du jeu lui-même, le VDP2 de MiSTer simulé donne aussi du noir (aucun accès antérieur à la banque) |
| `G GRADATION NBG0`, `G GRADATION NBG1`, `G GRADATION ET ETENDU`, `G GRADATION PAR LE DESSOUS` | colonnes 0 et 1 : points du pipeline lus avant le bord gauche |

## Écarts restants corrigés (branche `ecarts-restants`, 7 décembre 2026)

- `EXC ADRESSE CPU : VECTEUR 9`, `EXC ADRESSE CPU : PC SUIVANT`, `EXC ADRESSE DMAC : VECTEUR 10` : Mimas émet
  maintenant les exceptions d'erreur d'adresse du processeur et du DMAC (manuel matériel SH7604, 4.3, 4.6,
  4.7, 4.8.3), dans l'interpréteur et le recompilateur (détail : `docs/modernisation/ETAT.md`, « Écarts
  restants du banc »).
- `R DEPASSEMENT 2X2 256C` et sa variante B : réglage interdit dans la scène, pas un défaut de Mimas. Les
  noms de motif sont en deux mots (PNCR = 0) ; le motif de dépassement (OVPNR) se lit comme un nom de motif
  d'un mot complété par les 10 bits bas de PNCR (manuel corrigé p. 115, MiSTer `PNData`, Mednafen
  `OverCharCase` : les trois d'accord). Avec SCN = 0, son numéro de motif tombe sous 400H, en A0, alors que
  RAMCTL (032CH) ne réserve que A1 aux motifs de RBG0. MiSTer prend alors le tampon de la dernière lecture
  de B1 (`RxCHS` vaut 3 faute de banque reconnue : valeur du bus), Mimas et l'oracle lisent 0 (Mednafen :
  banque sans accès lue à 0). La scène met désormais PNCR à 0004H (SCN = 4 : motif en A1, numéros
  1000H-13FFH ; sans effet sur les noms de motif en deux mots) : sur les deux états ainsi corrigés, l'oracle
  et le VDP2 de MiSTer simulé donnent la même image au point près.
- Banc après ces corrections : NTSC 1854 conformes sur 1860 (avant 1849), PAL 1863 sur 1869 (avant 1858) ; les six
  écarts restants sont les écarts connus par décision de Francois (`P N0 16MC 2M0 2X2 PL0`, `CY N0 256C UN SEUL
  MOTIF`, les quatre `G GRADATION`). Relevé PAL `SLEEP FRC AU REVEIL` : 3E9H au lieu de 3EAH (un tic du FRT,
  relevé sans attendu ; même valeur sur deux passes).


Branche `trois-jeux` (9 décembre, soir) : deux vérifications ajoutées (`SF BITS 7-1`, section SMPC SF). En PAL,
`DMAC DUREE 256 LONGS` passe à 2800 cycles pour 2898 attendus (hors des 3 % de tolérance) et `SSHON DUREE`
redevient conforme : sensibilité à la phase du programme de test, qui a grandi (même résultat sans la règle
d'écriture dans le code de l'autre SH-2). NTSC inchangé hors des nouvelles vérifications.

## Part fixe des commandes du VDP1 et Gouraud (branche `vdp1-cout-commande`, 27 décembre 2026)

Six scènes `D 1000 ...` (sprites 8 x 8, polygones 8 x 8, lignes de 8 points, sans puis avec Gouraud) : toutes en écart avant la
correction (16 à 21 % trop rapides), conformes après. Attendu : MiSTer simulé, sauf les polygones avec Gouraud, un tiers
de plus que sans (mesure de Sega, avril 1996, `docs/modernisation/VDP1_EXACT.md`). `SSHON DUREE` passe en écart en
NTSC (52H pour 7EH) : effet de phase déjà connu du programme de test qui grandit, même résultat avec les binaires de `master`.

Suite (branche `gouraud-quads`, 27 décembre 2026) : le Gouraud coûte le même nombre de cycles à tous les quadrilatères
(décision de Francois). Quatre scènes de plus (`D 1000 DEFORMES 8X8` sans et avec Gouraud, `D SPRITES GOURAUD`,
`D DEFORMES GOURAUD`) ; les scènes de sprites avec Gouraud sont en écart avec les binaires de `master` et conformes avec
la correction, NTSC et PAL. `SSHON DUREE` (écart en PAL aussi), `DMAC DUREE 256 LONGS` et `BRUIT TRANCHE 1 DECALEE`
changent de verdict d'une passe à l'autre : effet de phase déjà connu, sans rapport avec le VDP1.
