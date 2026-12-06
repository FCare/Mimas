# Ce que dit le cœur MiSTer sur les points en écart

Francois n'ayant pas de MiSTer sous la main le 5 décembre 2026, les écarts du banc ont été
confrontés au code du cœur Saturn de MiSTer : `MiSTer-devel/Saturn_MiSTer`, commit 964714a du
4 novembre 2026, fichiers `rtl/Saturn/VDP2/VDP2.sv` et `VDP2_pkg.sv` (copie locale dans
`~/workspace/saturnVulkan-refs/Saturn_MiSTer`).

Ce n'est pas une mesure sur console. Le cœur est une réécriture du matériel, validée sur de
nombreux jeux et tests, donc une indication forte ; il peut se tromper lui aussi. Le manuel
reste la source de vérité quand il se prononce. Les numéros de ligne sont ceux de ce commit.

| Point | Manuel | Cœur MiSTer | Qui a raison |
|---|---|---|---|
| Zoom et réduction de NBG0 et NBG1 | 5.2 : incrément × compteur + défilement, fraction jetée | `VDP2.sv` 1661-1681 : la coordonnée part de 0 à chaque ligne et avance de l'incrément à chaque point, ajoutée au défilement ; aucun demi-point | le manuel et le modèle ; Kronos échantillonne à tort au centre du point |
| Réduction au quart de NBG0 et NBG1, 16 couleurs (`Z Nx 016C X400 Y400`, `X2AB Y7FF`) | 5.2 : même formule qu'au-dessus ; le manuel ne dit rien d'autre | `VDP2.sv` 2336 : les quatre noms de motif lus pour un groupe de 8 points sont rangés aux places 0, 4, 2, 6 (cellules j = 0 à 3 du groupe, comptées depuis la cellule du premier point) ; 2501-2504 (NBG0) et 2401-2405 (NBG1) : les données de la cellule j = 2 prennent la palette et le retournement horizontal de la place 4, c'est-à-dire de la cellule j = 1. Ce code est partagé avec la réduction à la moitié en 256 couleurs, où la place 4 est bien la cellule lue : erreur d'indice probable du cœur. De plus, sur NBG1 avec ces accès (motifs en T0, T1, T2, T7), la cellule j = 3 n'est pas affichée. Règle vérifiée au point près sur les 8 scènes (6 décembre 2026, modèle modifié hors dépôt) | Mednafen (`vdp2_render.cpp`, `T_DrawNBG`) suit le manuel, comme Kronos et le modèle ; MiSTer diverge par ce qui ressemble à une erreur de son code. Kronos a été aligné sur MiSTer (d9e029de9) puis ramené au manuel et à Mednafen (règle de Francois du 6 décembre 2026, 19 h 33 UTC : le manuel corrigé prime ; quand il est clair, MiSTer seul ne l'emporte pas) : écart MiSTer, probablement une erreur de `VDP2.sv`, non suivi |
| Défilement Y par ligne | 5.3, note de la figure 5.5 (ma lecture était provisoire) | 1715-1716 : la valeur de la table s'ajoute au défilement et l'avance verticale repart de 0, puis progresse de l'incrément vertical entre deux lectures | le modèle ; les scènes ne sont plus à tenir pour provisoires, et Kronos est conforme |
| Mosaïque verticale | 4.11 : couleur du coin haut gauche du pavé | 1690-1692 et 1731-1736 : la ligne est mémorisée quand le compteur de pavé vaut 0, donc la première | le manuel et le modèle ; Kronos prend à tort la dernière ligne |
| Mosaïque sur NBG1 à NBG3 | 4.11 : chaque écran | 3063-3067 : les quatre NBG et RBG0 | le manuel ; Kronos ne les affiche pas |
| Rapport de calcul pris sur la deuxième image quand c'est le fond | 12.1, CCRLB | 3298-3300 et 3482 : le fond porte BKCCRT et il sert en mode « par la deuxième image » | le manuel et le modèle ; Kronos ne l'applique pas |
| Ombre : condition de priorité | 14 (phrase ambiguë pour l'ombre MSB) | 3276-3282 : pour chaque écran, ombre si l'écran l'accepte (SDCTL) et si la priorité du sprite d'ombre est supérieure ou égale à celle de l'écran ; même règle pour l'ombre normale et l'ombre MSB ; sur le fond, pas de condition de priorité | le modèle (corrigé pour le fond) ; Kronos assombrit à tort un plan plus prioritaire que l'ombre MSB |
| Ombre : ordre des opérations | non dit | 3529-3531 : calcul de couleur, puis décalage de couleur, puis ombre | modèle aligné sur cet ordre (il faisait l'ombre avant le décalage) |
| Plans en 2048 couleurs | 4.3, table 4.10 : 11 bits bas du point de 16 bits | `VDP2_pkg.sv` 2328 : `DC = DCC[10:0]` | le manuel et le modèle ; Kronos affiche du noir |
| Couleurs de 15 bits vers 24 bits | non dit | `Color555To888` : cinq bits suivis de trois zéros | modèle conforme |
| Arrondi du calcul de couleur | non dit | `ColorCalcRatio` : sur 8 bits par composante, (dessus × (31 − r) + dessous × (r + 1)) / 32, tronqué | modèle conforme ; la tolérance d'un cran des scènes pourrait être ramenée à zéro |
| Bits de priorité des types de sprites | 9.2 (corrigé) : bits absents lus à 0 | `SpriteData` : type 0, `PR = {0, D15, D14}` | le manuel, le modèle et Kronos |
| Point 8000 en tampon RVB et palette mêlés (ticket 643) | non dit | `SpriteData` : noir, sauf type 2 à 7 avec la fenêtre de sprites en service, où il est transparent | mon premier attendu (transparent dès le type 2) était faux ; corrigé, Kronos est conforme |
| Type de sprite 8 bits sur un tampon de 16 bits (ticket 908) | non dit | `SpriteData` : seuls les 8 bits bas servent, pour la couleur comme pour la transparence | l'attendu du banc ; Kronos affiche une colonne sur deux en noir |
| RBG0 : précision des calculs | non dite | `RotCoord_t` : 16 bits entiers et 16 de fraction ; `MultRC` garde les bits 47 à 16 du produit | permettrait d'étendre le modèle aux angles quelconques, « selon MiSTer » ; le décalage d'un point de Kronos passé le milieu de l'écran n'a aucun équivalent dans ce code |
| Fenêtres aux coordonnées hors écran (ticket 1330) | non dit | 2184-2187 : un début >= 360H (864) vaut « depuis le bord gauche » ; une fin >= 360H, ou égale à 2ECH, annule la fenêtre sur la ligne ; règles voisines en vertical autour de 1FEH | appliqué aux deux modèles du banc (référence prioritaire) ; fin verticale de F0H à 1EDH : toutes les lignes |
| Coefficients en mode 3 (Xp tiré de la table) | 6.4 : la donnée remplace Xp | `CTData` décode la donnée (2184-2203) mais rien ne la substitue à Xp (2004-2030 : ce mode n'agit ni sur kx ni sur ky) | **pas d'arbitre** : le cœur ne fait pas ce mode |
| Mode de paramètres 2 : transparence après bascule vers B | table 6.4 | 2050 : c'est le bit de transparence du coefficient de B qui joue, si B a une table | modèle aligné |
| Types de sprites 8 à F : bits de priorité et de rapport | 9.1, figure 9.1 | `SpriteData` 2266-2273 : mêmes champs que la figure, lus sur les 8 bits bas | modèle aligné ; Kronos conforme (8 scènes, provisoires faute de vrai tampon 8 bits) |
| Condition de calcul « bit de poids fort de la couleur » (SPCCCS = 3) : quel rapport | bulletin SOA-7 : rapport du registre 0 pour tous les points | `ColorCalcRatio` garde le rapport choisi par les bits du point (`SCCRT`, 3305) | **désaccord** entre le bulletin et MiSTer ; Kronos fait comme MiSTer. Modèle aligné sur le bulletin, scènes provisoires |
| Point de couleur 0 avec d'autres bits à 1 | non dit (« tous les bits à 0 » = transparent) | `TP = ~(|DATA[14:8] | |DATA[7:0])` : transparent seulement si les bits 0 à 14 sont nuls ; le bit 15 seul compte pour l'ombre MSB transparente | modèle aligné ; Kronos diffère sur 8000h en type 0 et sur « bit 15 + priorité, couleur 0 » en type 3 |
| CRAM mode 0 : moitié haute | figure 3.10 : « mêmes couleurs » dans les deux moitiés | 3561-3563 : en mode 0 une écriture va dans les deux moitiés | le modèle (indice masqué à 10 bits) ; Kronos n'écrit qu'une moitié et lit la haute pour un indice >= 400H |
| Calcul étendu sous l'écran de couleur de ligne | table 12.2, figure 12.3 | `ExtColorCalc` 2413-2414, insertion 3401-3404 : 2e image = couleur de ligne (calcul selon LCCCEN, rapport LCCCRT), 3e et 4e = anciennes 2e et 3e ; arrondis : moitiés et quarts tronqués | modèle aligné ; Kronos ne mêle jamais sous l'écran de ligne |
| Gradation : bord gauche | non dit | 3476-3477 et 3489 : à gauche d'un point qui n'appartient pas à l'écran désigné, le point lui-même ; registres remis à zéro à chaque ligne | modèle aligné (provisoire) |
| RBG1 | 6.2 : jeu B, registres de NBG0 | 3070-3072 : RBG1 prend la place de NBG0 dans la pile ; mosaïque horizontale de NBG0 (3063) | modèle aligné |
| Compteurs H et V, bords de VBLANK | chapitre 2 : HCNT et VCNT donnent les compteurs, sans en fixer les valeurs | 286-316 : V compte en demi-lignes, de 0 à ECH puis saute à 1E6H et finit à 1FFH (263 lignes en NTSC 224) ; VBLANK de E0H à la fin de 1FFH ; H : 9 bits décalés d'un rang en 320 points, saut de 15AH à 3B0H ; lecture d'EXTEN : verrouille et met EXLTFG à 1 (4115-4118) | attendus du banc provisoires ; Kronos : HCNT à 0, pas de HBLANK pendant VBLANK, autre suite pour V |
| VDP1 : code transparent en mode RVB | table des codes transparents (Color Mode) : 0000H ; code de fin 7FFFH | `VDP1_pkg.sv` 283, `GetPattern` : transparent dès que le bit 15 est à 0 ; code de fin 7FFFH. Mednafen (`vdp1.cpp`, `TexFetch`) : transparent si les bits 15 et 14 sont à 0, code de fin si bit 15 à 0 et bit 14 à 1 | MiSTer et Mednafen d'accord sur le bit 15 : ils l'emportent. Code de fin : MiSTer (7FFFH) prime sur Mednafen (décision de Francois : la règle de Mednafen n'est étayée par rien, et la table 6.2 de l'édition HTML du manuel interdit 0001H à 7FFEH en mode RVB et donne 7FFEH pour code de fin, contre 7FFFH deux pages plus haut) |
| VDP1 : adresse de texture en mode RVB | 20H octets d'alignement exigés | `SprAddr` : bit 0 de CMDSRCA ignoré | sans objet si l'on respecte le manuel |
| VDP1 : tracé des figures | 1 : tracé par lignes, trous comblés par anticrénelage, points parfois écrits deux fois | `VDP1.sv` 796-1440 : arêtes en pas de Bresenham, lignes avec points d'anticrénelage, texture et Gouraud en pas d'erreur | MiSTer sert d'attendu (simulé tel quel) ; Kronos n'a ni l'anticrénelage ni les doubles écritures |
| Défilement vertical par colonne : quelle entrée pour la première colonne | 5.3 : « à partir de la cellule de gauche » | tranché par la simulation du cœur : une entrée par cellule du plan, la première pour la cellule en partie visible au bord gauche (colonne = (x + défilement & 7) / 8) | modèle aligné ; Kronos prend l'entrée suivante (c + 1) : écart confirmé |

## Règle d'arbitrage (6 décembre, soir)

Francois : le manuel corrigé fait foi. S'il n'est pas clair, on suit MiSTer. S'il est clair mais que
MiSTer et Mednafen s'accordent précisément contre lui, on suit MiSTer et Mednafen. MiSTer seul ne
l'emporte plus sur un manuel clair. Revue des attendus pris chez MiSTer contre le manuel :
- condition SPCCCS = 3 (bulletin SOA-7 : rapport du registre 0) : Mednafen (`MakeSpriteCCLUT`, rapport
  pris sur les bits du point) s'accorde avec MiSTer : on garde leur attendu ;
- zone 512 de RBG0 (manuel : 0 <= X <= 512) : Mednafen (`doxm = ~511`) exclut aussi 512 : on garde ;
- motif de dépassement (OVPNR) lu comme un nom de motif d'un mot : c'est aussi ce que dit le manuel (4.7) ;
- minuteries du SCSP (FFH - TIM au manuel) : MiSTer et Mednafen comptent un cycle de plus : on les suit ;
- les autres attendus pris chez MiSTer le sont là où le manuel ne dit rien (compteurs H et V, bord de
  la gradation, fenêtres hors écran, tracé du VDP1 en détail, cellules en 16 M de couleurs, coefficients
  en CRAM) : ils restent.
Aucun attendu ne change.

## Ce que ça change dans le banc

- Modèle : ombre appliquée après le décalage de couleur ; ombre sur le fond sans condition de
  priorité.
- Ticket 643 : attendus refaits d'après MiSTer (trois scènes provisoires, conformes).
- Aucun autre attendu ne change : sur le zoom, la mosaïque, les 2048 couleurs, le rapport du
  fond et l'ombre MSB, le cœur MiSTer va dans le sens du manuel et du modèle, contre Kronos.
