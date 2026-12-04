# Écarts de Kronos relevés par le banc matériel

État au 4 décembre 2026 (soir) : 313 vérifications, 224 conformes, 89 écarts. Les résultats
sont les mêmes en OpenGL et en Vulkan. Détail dans le rapport de `lancer.sh` ; pour une scène,
`banc-materiel-build/<copie>/<rendu>.scene-N.ecarts.ppm` montre en rouge les points en écart.

| Tranche | Vérifications | Écarts |
|---|---|---|
| VDP1, tampon de tracé relu (`rom/vdp1.c`) | 86 | 11 |
| Fenêtres : 54 combinaisons sur NBG0 seul | 54 | 19 |
| Fenêtres : 54 combinaisons sur les sprites seuls | 54 | 13 |
| Fenêtres : 54 combinaisons sur les cinq écrans à la fois | 54 | 42 |
| Fenêtres : bornes et fenêtre par ligne | 20 | 4 |
| Types de sprites 0 à 7 et registres de priorité | 32 | 0 |
| Priorités, égalités, priorité 0, sprites RVB et palette, décalages, calcul de couleur | 13 | 0 |

## Corrigé dans cette branche

**Relecture du tampon de tracé périmée.** La copie du tampon que le processeur relit était
tirée du GPU une fois puis gardée jusqu'au changement de tampon suivant. En mode manuel, sans
changement de tampon, un second tracé n'était donc jamais visible à la relecture : au premier
passage, seules 10 vérifications sur 73 réussissaient, toutes les relectures rendant le
premier tracé. Corrigé dans `yabause/src/sys/vdp1/src/vdp1.c` (la copie est jetée après chaque
exécution de commandes). **À valider par le fil VDP1/VDP2** avec la non-régression des jeux :
je ne l'ai vérifié qu'avec le banc.

## Ouverts

| Vérification | Manuel ST-013-R3 | Kronos |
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

| Vérification | Manuel | Kronos |
|---|---|---|
| `W0- W1- SW- ET` (NBG0 et sprites) | bit xxLOG : sans aucune fenêtre utilisée, en ET, tout l'écran est zone active, donc l'écran est transparent | l'écran reste affiché |
| NBG0, fenêtre de sprites en ET : les 18 combinaisons avec SW | la zone active est le ET des fenêtres utilisées | image différente dans les 18 cas |
| Sprites, fenêtre de sprites en ET : 12 combinaisons sur 18 (toutes sauf celles où W0 est « intérieur ») | idem | image différente |
| `TOUS ...` (42 scènes sur 54) | idem, cinq écrans à la fois | conséquence des trois lignes ci-dessus |
| W0 UN POINT EN 0 0, EN 319 223, W0 UNE LIGNE, zone extérieure | 8.1 : les bords font partie de l'intérieur, donc une fenêtre dont le début égale la fin contient une ligne | avec l'extérieur actif, la ligne unique est traitée comme extérieure (une colonne unique est correcte) |
| W0 PAR LIGNE EXTERIEUR (provisoire) | fenêtre par ligne : début > fin sur une ligne, toute la ligne est à l'extérieur | 326 points faux, sur les lignes qui précèdent celles où début > fin et aux deux bouts de la fenêtre ; l'intérieur actif est conforme |

## Ouverts : valeurs limites du VDP1

| Vérification | Manuel | Kronos |
|---|---|---|
| DECOUPE SYSTEME 0 0 | découpe système en (0, 0) : le point (0, 0) reste traçable | rien n'est tracé |
| DEBORDEMENT DU TAMPON | un polygone qui commence en (511, 255) et sort du tampon trace ce point | rien n'est tracé |

Conformes : coordonnées de -1024 à 1023, origine locale à ±1000, sprites de 8 × 1, 8 × 255
et 504 × 1, découpe utilisateur d'un point, coin (511, 255) du tampon.

## Deux erreurs de mes attendus, corrigées en cours de route

Le premier passage des scènes accusait Kronos à tort sur deux points ; la relecture du manuel
lui a donné raison, et les attendus ont été corrigés :

- types de sprites à un ou deux bits de priorité : les bits absents sont ceux de poids fort
  (figure 9.1 : « PR1 PR0 »), ces types n'atteignent donc que les registres 0 à 3 ;
- adresse de la table de fenêtre par ligne : comptée en mots comme les autres tables.

C'est la raison d'être de la mention « provisoire » et de la confirmation sur matériel : un
écart peut venir de l'attendu.
