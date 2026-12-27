# Tracé VDP1 exact au point près sur GPU : proposition (6 décembre 2026)

Document de proposition, aucune ligne de code n'est changée. Demande de Francois : un tracé du
VDP1 identique au VDP1 du cœur MiSTer, écritures multiples comprises, qui garde le parallélisme
du GPU (Vulkan compute), s'insère dans le rendu par ligne et dans le modèle temporel du VDP1
(vitesse de tracé calculée à part des points), et qui se vérifie avec le banc matériel.
Hors sujet : agrandissement et haute résolution interne.

Sources, dans l'ordre d'autorité décidé par Francois : le VDP1 du cœur MiSTer
(`~/workspace/saturnVulkan-refs/Saturn_MiSTer/rtl/Saturn/VDP1/VDP1.sv` et `VDP1_pkg.sv`,
MiSTer-devel commit 964714a ; « VDP1.sv:N » renvoie à une ligne de ce fichier), puis Mednafen
(`~/workspace/mednafen-git/src/ss/vdp1*.cpp`, `vdp1_common.h`), puis le manuel VDP1 corrigé
(« ST-013-R3 Fixed v1.0 », `~/workspace/saturnVulkan-refs/sega-docs/corrigee`).

## 1. En bref

- Le vrai VDP1 ne remplit pas des quadrilatères : il marche le long de deux arêtes (A vers D et
  B vers C) et trace entre elles `dmax + 1` lignes de Bresenham, `dmax` étant le plus grand des
  quatre écarts |Δx|, |Δy| des deux arêtes. Chaque pas en diagonale d'une ligne ajoute un point
  (anticrénelage). Deux lignes voisines se recouvrent dès qu'une arête est plus courte que
  `dmax` ou oblique : ces points sont écrits deux fois ou plus, et le calcul de couleur qui lit le
  tampon (demi-transparence, ombre, MSB) s'y applique autant de fois.
- Mimas trace aujourd'hui chaque commande par une répartition sur sa boîte englobante : chaque
  point cherche la dernière ligne qui le couvre et n'écrit qu'une fois, en flottants. Il ne peut
  donc reproduire ni l'anticrénelage exact, ni les écritures multiples, ni les arrondis entiers.
- Proposition en trois étages. (1) Sur le processeur, un « marcheur » porte bit à bit
  l'automate de MiSTer jusqu'au niveau de la ligne : il produit pour chaque ligne ses extrémités
  et les paramètres entiers de ses pas (texture, Gouraud), et le nombre exact de cycles du VDP1.
  (2) Sur le GPU, chaque point de chaque ligne est calculé indépendamment par des formules
  fermées, exactes en entiers. (3) L'ordre des écritures est rétabli mot par mot du tampon :
  chaque écriture porte une clé (rang de la ligne, rang du point) ; une passe de comptage, une
  somme préfixe et une passe de dépôt rangent les écritures par mot, puis un fil par mot les
  applique dans l'ordre des clés. Le résultat ne dépend pas de l'ordonnancement du GPU.
- Un lot couvre une liste de commandes entière (quatre répartitions et une somme préfixe au lieu
  d'une répartition et d'une barrière par commande). Un accès extérieur en cours de tracé coupe
  le lot à la ligne, voire au point, où en est le VDP1 au temps émulé.
- Le tampon du VDP1 devient un tampon de mots bruts dans les dispositions du matériel (16 bits,
  8 bits, rotation, double entrelacement) ; le rendu par ligne du VDP2 le lit tel quel.
- Coût estimé : le matériel borne la charge (au plus environ 450 000 écritures et 35 000 lignes
  par image NTSC, en pratique 5 à 10 fois moins). GPU : de 0,05 à 0,2 ms par image sur une carte
  de bureau au pire, de 0,5 à 2 ms sur un GPU mobile. Processeur : de 0,2 à 0,6 ms par image dans
  le fil des SH-2 pour un jeu 3D chargé.
- Vérification : un modèle C séquentiel de référence, comparé au VDP1 de MiSTer simulé par
  Verilator sur le journal complet des écritures (adresse, donnée, ordre, cycle), puis le GPU
  comparé au modèle C bit à bit, puis le banc matériel et la campagne de jeux.

## 2. Ce que fait le VDP1 (d'après MiSTer)

### 2.1 Processeur de commandes

- Lecture de la table de 32 octets, sauts (`JP`), appel et retour (une seule adresse de retour),
  fin (`END`), mise à jour de COPR à chaque lecture (VDP1.sv:608 à 777, 1441 à 1470).
- Les commandes de découpe et de coordonnées locales ne tracent rien ; les découpes système et
  utilisateur sont gardées en coordonnées locales (`SYS_CLIP_X1 = 0 - LOCAL.X` …,
  VDP1.sv:513 à 538). Tout le tracé se fait en coordonnées locales ; la coordonnée locale n'est
  ajoutée qu'au moment d'écrire le point (VDP1.sv:1519 à 1540).
- La table de couleurs (mode 1, 16 mots) et la table de Gouraud (4 mots) sont lues une seule
  fois, au début de la commande (`CMDS_CLT_LOAD`, `CMDS_GRD_LOAD`). Une écriture du processeur
  dans ces tables pendant le tracé de la commande n'a pas d'effet sur elle.
- Sommets (VDP1.sv:2310 à 2440) : sprite normal = A et taille ; sprite agrandi = A et B
  (taille) ou point de zoom (division par deux signée `SDiv2`, arrondie différemment à gauche et à
  droite) ; sprite déformé, polygone, polyligne, ligne = sommets donnés sur 13 bits. Largeur de
  texture nulle lue comme 1.

### 2.2 Quadrilatère : deux arêtes et dmax + 1 lignes

Sprites (normaux, agrandis, déformés) et polygones passent par le même chemin
(`CMDS_EDGE_INIT` à `CMDS_POLYGON_CALCTY`, VDP1.sv:796 à 937) :

- arête gauche de A à D, arête droite de B à C ; hauteur d'une arête = max(|Δx|, |Δy|) ;
  `COL_HEIGHT` = `dmax` = max des deux hauteurs ; `dmax + 1` lignes tracées, de la ligne A–B à
  la ligne D–C ;
- chaque arête avance par deux Bresenham imbriqués : une erreur « D » répartit les `hauteur`
  pas de l'arête sur les `dmax` lignes, et à chaque pas de l'arête deux erreurs « X » et « Y »
  décident si x et y bougent (VDP1.sv:359 à 409 et 1361 à 1404). Valeurs de départ `~hauteur`
  et `~dmax`, comparaisons à 0 ou -1 selon le signe. Mednafen (`EdgeStepper::Setup`,
  vdp1.cpp:653) fait exactement le même calcul : les deux sources s'accordent ici ;
- pas de bord partagé : une arête plus courte que `dmax` répète son sommet sur plusieurs lignes,
  une arête oblique avance tantôt en x, tantôt en y. Deux lignes successives partagent alors des
  points. Cas extrême : un triangle (C = D) dont toutes les lignes passent par le sommet commun,
  écrit `dmax + 1` fois.

### 2.3 Ligne : Bresenham, anticrénelage, pré-découpe

`CMDS_LINE_CALC` et `CMDS_LINE_DRAW` (VDP1.sv:1100 à 1194, 1288 à 1360) :

- axe principal = le plus grand de |Δx|, |Δy| ; `ROW_WIDTH = max + 1` points ; erreur de départ
  `(a - 2a) - 2b` ;
- à chaque pas où l'erreur franchit 1, la ligne fait un pas en diagonale décomposé en deux
  points : le point principal est posé décalé sur l'axe secondaire, puis l'état `CMDS_AA_DRAW`
  pose le point d'anticrénelage à `ancien point + (AA_X_INC, AA_Y_INC)`, sens choisi par les
  signes de Δx et Δy (VDP1.sv:1170 à 1191). Une ligne de longueur `L` et de petit côté `m` pose
  donc `L + 1 + m` points (moins ceux qu'une fin anticipée supprime). Le point d'anticrénelage
  reprend le texel et la couleur de Gouraud du point qui le précède (`DRAW_PAT` et
  `DRAW_GHCOLOR` ne sont pas rechargés, VDP1.sv:1541 à 1547) ;
- les sprites normaux et agrandis tracent des lignes horizontales, sans anticrénelage
  (`CMDS_NSPR_DRAW`, `CMDS_SSPR_DRAW`) ; sprites déformés, polygones, polylignes et lignes ont
  l'anticrénelage ;
- pré-découpe (PCLP = 0) : une ligne entièrement d'un côté de la zone système est sautée sans
  rien tracer (`LINE_LEFT_OVER` … , VDP1.sv:561 à 564 et 1222 à 1229) ; quand une arête entière est
  hors de la zone en x (`CLIP_H`, VDP1.sv:815 à 821), une ligne qui entre dans la zone est
  tracée à partir de son extrémité intérieure (extrémités échangées, texture et Gouraud parcourus
  à l'envers, `DIR[0]`), et une ligne s'arrête dès qu'elle sort de la zone dans son sens de
  marche (`LINE_VERTA_X_OVR`, `LINE_VERTA_Y_OVR`). L'échange change le motif de Bresenham, donc
  les points ; l'arrêt ne change que la durée (les points hors zone ne sont pas écrits) ;
- polyligne : quatre lignes A–B, B–C, C–D, D–A, chacune avec ses deux couleurs de Gouraud ; les
  sommets sont écrits deux fois (manuel corrigé, « Polylines »).

### 2.4 Texture

- Pas vertical (`TEXT_Y_ERROR`, VDP1.sv:338 à 357 et 861 à 872) : entre deux lignes, l'automate
  boucle dans `CMDS_ROW_DRAW` en sautant des rangées de texture tant que l'erreur le demande
  (réduction) ou garde la même rangée (agrandissement).
- Pas horizontal (`TEXT_ERROR`, VDP1.sv:297 à 336 et 1196 à 1233) : chaque cycle lit un texel,
  pose un point, ou les deux. La file de motifs (`PAT_FIFO`) lit chaque texel de la rangée une
  fois et dans l'ordre (à l'envers si retournement), quel que soit le rapport d'échelle. HSS
  (réduction rapide) ne lit qu'un texel sur deux, le premier choisi par EOS (VDP1.sv:1954).
- Codes de fin (ECD = 0) : tout texel lu passe par le test, même s'il n'est pas tracé ; au
  deuxième code de fin la ligne s'arrête (`EC_FIND`, VDP1.sv:1270, 1282, 1293 et 1328), et ce texel n'est
  pas écrit. Transparence (SPD = 0) : code 0 en palette, bit 15 nul en RVB (MiSTer et Mednafen,
  décision de Francois) ; code de fin RVB 7FFFH (`GetPattern`, VDP1_pkg.sv:272).

### 2.5 Gouraud

- Pas calculés par un diviseur sans restauration de 17 bits (`VDP1_DIV_24_12`, VDP1.sv:2853) :
  `pas = (|c2 - c1| << 12) / S` en virgule fixe 5.12 avec un bit de sens, par composante.
- Arêtes : de A à D et de B à C sur `S = dmax + 1`. Lignes : départ = valeur de l'arête
  **avec sa partie fractionnaire**, pas calculé sur les **parties entières** des deux bouts,
  `S = longueur + 1` (VDP1.sv:1243 à 1262). Le pas est ajouté à chaque point principal, pas aux
  points d'anticrénelage.
- Application : `GouraudAdd` (VDP1_pkg.sv:346) ajoute la couleur de Gouraud moins 10H à chaque
  composante, bornée à 0 et 1FH.
- Mednafen fait autrement (Bresenham par composante, `GourauderTheTerrible`) : désaccord, MiSTer
  fait foi.

### 2.6 Écriture d'un point

Dans l'ordre (VDP1.sv:1516 à 1600, 1636 à 1662, 2221 à 2245) :

1. point rejeté sans lecture du tampon : maillage (`MESH` et (x + y) impair), double entrelacement
   (`DIE` et parité de y différente de `DIL`), code de fin ;
2. écriture permise si : pas transparent ou SPD, pas code de fin ou ECD, dans la zone système
   (0 ≤ x ≤ X2, 0 ≤ y ≤ Y2, en coordonnées d'écran), dans ou hors de la zone utilisateur selon
   CMOD si CLIP ;
3. couleur d'origine : banque de couleur + texel, ou mot de la table de couleurs, ou mot RVB, ou
   CMDCOLR pour les polygones et lignes ;
4. calcul de couleur `ColorCalc` (VDP1_pkg.sv:361) quand le tampon est en 16 bits, avec lecture
   du tampon si CCB bit 0 ou MSB On :

   | CCB | Résultat | MSB écrit |
   |---|---|---|
   | 0 remplacement | origine | origine |
   | 1 ombre | fond / 2 si MSB du fond, sinon fond inchangé | fond |
   | 2 demi-luminosité | origine / 2 | origine |
   | 3 demi-transparence | origine/2 + fond/2 si MSB du fond, sinon origine | fond OU origine |
   | 4 Gouraud | GouraudAdd(origine) | origine |
   | 5 Gouraud + ombre | fond inchangé | fond |
   | 6 Gouraud + demi-luminosité | GouraudAdd / 2 | origine |
   | 7 Gouraud + demi-transparence | comme 3 avec GouraudAdd | fond OU origine |

   Les moitiés sont prises séparément puis additionnées (`(a >> 1) + (b >> 1)`), pas
   `(a + b) >> 1`. MSB On : on récrit le fond avec le bit 15 à 1 ;
5. adresse : 16 bits = `{y[7:0], x[8:0]}` ; 8 bits = octet `x[0]` du mot `{y[7:0], x[9:1]}` ;
   rotation 8 bits = `{y[8:0], x[8:1]}` ; `y` divisé par deux en double entrelacement. En 8 bits
   le calcul de couleur est coupé, et MSB On écrit les **deux** octets du mot avec le bit 15 à 1.

### 2.7 Points écrits plusieurs fois : d'où ils viennent

- Lignes voisines d'un même quadrilatère (2.2), d'autant plus nombreuses que la figure est
  oblique, réduite, ou dégénérée en triangle.
- Points d'anticrénelage d'une ligne qui retombent sur la ligne voisine.
- Sommets des polylignes.
- Recouvrement entre commandes (le cas courant, déjà ordonné aujourd'hui par les barrières).
- Reprise après arrêt forcé du tracé (manuel corrigé, FBCR) : la partie déjà tracée l'est deux
  fois.

Le manuel le dit lui-même (« Distorted Sprites », « Polygons », « Polylines » : certains points
sont écrits deux fois, la demi-transparence n'y est pas garantie). Le banc matériel le montre sur
le VDP1 de MiSTer simulé (`tests/materiel/ECARTS.md`, V1-2).

### 2.8 Temps de tracé

L'automate de MiSTer donne une durée exacte pour une configuration donnée ; ses grandes masses
(horloge du système, 53,69 MHz en 320 points ; le VDP1 avance sur `CE_R`, un cycle sur deux) :

- par commande : lecture de la table, délai fixe (`CMD_DELAY` : 23 cycles VDP1 pour un sprite
  sans Gouraud, 10 plus la lecture de la table avec Gouraud, 0 pour polygones et lignes,
  VDP1.sv:625 à 680), lecture de la table de couleurs, deux divisions de Gouraud d'arête de
  21 cycles d'horloge pour les quadrilatères ;
- par ligne : boucle des rangées de texture sautées, mise en place (`LINE_CALC`, `LINE_CALCTX`,
  `PRE_DRAW`), une division de Gouraud de 21 cycles **à chaque ligne** même sans Gouraud
  (`CMDS_GRD_CALC_LINE`), un cycle de `ROW_CLIP` si PCLP = 0 ; une ligne sautée par la
  pré-découpe ne coûte que sa mise en place ;
- par point : écriture seule 2 cycles d'horloge, lecture puis écriture 5 cycles, point rejeté
  2 cycles ; attente de la file de motifs (débit de la VRAM) ; pour les sprites normaux et
  agrandis, pénalité de changement de page tous les 16 points en x (`FBD_RAS`, 3 cycles VDP1),
  compensée par un compteur de crédit `PENALTY_CNT` (VDP1.sv:1584 à 1617) ;
- les accès du processeur au tampon et à la VRAM retardent le tracé (`CPU_VRAM_BUSY`).

Limite connue : le banc de simulation sert la VRAM et le tampon sans attente ; les durées
réelles peuvent être plus longues (`tests/materiel/ECARTS.md`, V1-5).

### 2.9 Désaccords entre les sources (MiSTer fait foi)

| Sujet | MiSTer | Mednafen | Manuel |
|---|---|---|---|
| Pas de Gouraud | diviseur 5.12, départ avec fraction | Bresenham par composante | non précisé |
| Demi-transparence | `a/2 + b/2`, MSB = fond OU origine | `(a + b) >> 1`, MSB de l'origine | « half the sum » : `(a + b) / 2` (suivi depuis le 6 décembre au soir) |
| Gouraud + ombre (CCB 5) | fond inchangé | écrit 0 | non précisé |
| Pré-découpe, échange des bouts | toute ligne qui entre dans la zone quand une arête entière est dehors en x | lignes horizontales seulement | « lignes verticales et horizontales » |
| Arrêt d'une ligne sortie de la zone | zone système, sens de marche | zone utilisateur en mode intérieur, sinon système | non précisé |
| Transparent RVB | bit 15 nul | bit 15 nul | 0000H seulement |
| Code de fin RVB | 7FFFH | bit 15 nul et bit 14 à 1 | 7FFFH |
| Durées | automate | table de coûts moyens | ordres de grandeur |

Les arêtes (2.2) et la structure des lignes (2.3) sont communes à MiSTer et Mednafen.

## 3. Mimas aujourd'hui

- `vdp1_compute.c` découpe chaque quadrilatère sur le processeur (`drawQuad`) : Bresenham
  classique sur les deux arêtes (pas l'automate du VDP1), lignes réparties par un compteur, couleur
  de Gouraud des bouts en flottants (`MIX` à `(i + 0,5) / n`), allocation et libération de
  mémoire à chaque commande.
- `vdp1_prog_compute.h` : une répartition par commande sur la boîte englobante ; chaque point
  parcourt les lignes de la commande de la dernière à la première et s'arrête à la première qui
  le couvre (test de pente en flottants, anticrénelage approché par `onChangeAliased`) ; texture
  et Gouraud en flottants (`uv`), codes de fin recherchés par rangée dans la mémoire partagée.
  Une seule écriture par point et par commande. Image `rgba8` (octets du mot en r et g).
- `vk_vdp1.c` : une barrière mémoire et une répartition par commande (et par tranche de
  512 lignes).
- `sys/vdp1/src/vdp1.c` : durée d'une commande estimée par sa surface (`getNormalCycles` …).
- Coût : il croît comme (surface de la boîte × nombre de lignes) par commande, plus une barrière
  par commande.
- Banc matériel : 43 écarts de tracé `V1` et 14 en 8 bits (`tests/materiel/ECARTS.md`, « Écarts
  restants ») ; durées 2 à 5 fois plus longues que la simulation de MiSTer.

## 4. Architecture proposée

```
fil des SH-2 (temps émulé)                fil VDP1                 GPU (un lot)
-------------------------                 --------                 ------------
processeur de commandes  ──┐
marcheur d'arêtes et de    │ enregistrements    ┌─> tampons du lot ──> A  compte par mot
  lignes (automate MiSTer) ├─ de commande et ───┤                      B  somme préfixe
modèle de temps            │ de ligne, VRAM,    └─> coupures           C  dépôt des écritures
  (cycles exacts)        ──┘ événements                                D  résolution ordonnée
```

### 4.1 Étage 1 : le marcheur (processeur)

Un port en C, entier et bit à bit, de l'automate de MiSTer jusqu'au niveau de la ligne : lecture
des commandes, sommets, arêtes (2.2), pas vertical de la texture, Gouraud d'arête et de ligne
(divisions exactes du diviseur 17 bits, vérifiées sur les 32 × 4096 cas possibles), pré-découpe,
échange des bouts, nombre de points de chaque ligne. Il ne calcule aucun point.

Il tourne dans le fil des SH-2, là où Mimas lit déjà la liste de commandes et compte les cycles
du VDP1 par ligne : il est à la fois la source du tracé et celle du temps (4.8), ce qui évite deux
calculs qui pourraient diverger. Il est reprenable à la frontière de ligne (comme les
`RESUME_*` de Mednafen) pour suivre le budget de cycles de chaque ligne d'affichage.

Codes de fin : la position du deuxième code de fin d'une rangée (dans l'ordre de lecture, HSS
compris) change à la fois les points et la durée. Le marcheur la calcule en lisant la rangée dans
la VRAM du VDP1, avec un petit cache par (adresse, mode, largeur, sens) remis à zéro par les
écritures dans la VRAM (blocs de 256 octets, comme le suivi du VDP2).

Enregistrement de commande (64 octets, un par commande tracée) : CMDPMOD, CMDCOLR, adresse de
texture, largeur, mode, table de couleurs recopiée (16 mots), découpes système et utilisateur,
coordonnée locale, bits de TVMR et FBCR utiles (8 bits, rotation, DIE, DIL, EOS).

Enregistrement de ligne (32 octets) : rang de la commande ; point de départ et extrémité après
échange ; signes et |Δ| ; erreur de départ de Bresenham ; adresse de la rangée de texture ;
paramètres du pas horizontal (erreur, incrément, ajustement, HSS, sens, premier texel) ; rang du
texel d'arrêt (code de fin) ; Gouraud de départ (3 × 17 bits) et pas (3 × 18 bits) ; rang du
premier point de la ligne dans le lot (somme préfixe des nombres de points, faite par le
marcheur).

### 4.2 Étage 2 : les points d'une ligne en parallèle (GPU)

Chaque invocation traite une écriture potentielle `i` du lot : elle retrouve sa ligne (table
« premier rang de ligne par paquet de 256 écritures », puis recherche locale) et son rang `k`
dans la ligne, puis calcule en formules fermées, sans boucle :

- la position : le nombre de pas sur l'axe secondaire après `k` pas est un quotient entier de
  l'erreur de Bresenham, `floor((e0 + k·inc − seuil) / |adj|) + 1` borné à 0 ; les rangs des
  points d'anticrénelage s'intercalent après chaque pas en diagonale, et le rang d'un point
  principal se déduit du nombre de pas secondaires déjà faits ;
- le texel : même forme pour l'erreur du pas horizontal (nombre de lectures avant le `k`-ième
  point), plus le premier texel, le sens, HSS ;
- le Gouraud : `g0 + n·pas` sur 17 bits (le pas négatif s'écrit `~pas + 1` dans MiSTer, ce qui
  revient à la soustraction exacte), `n` = nombre de points principaux avant le point ;
- les tests indépendants du tampon : maillage, double entrelacement, transparence, code de fin
  (rang de texel ≥ texel d'arrêt), découpes système et utilisateur.

Chaque formule est testée contre la boucle de l'automate sur toutes les lignes jusqu'à
1024 × 1024 dans les quatre sens (quelques secondes sur l'hôte). Le même test vérifie qu'une
ligne ne passe jamais deux fois par le même point ; si ce n'était pas vrai dans un cas limite,
la clé de 4.3 contient de toute façon le rang du point.

### 4.3 Étage 3 : l'ordre des écritures

Clé d'une écriture : `rang de la ligne dans le lot << 13 | rang du point dans la ligne`
(32 bits : 512 000 lignes par lot, 8192 points par ligne ; le matériel trace au plus environ
35 000 lignes par image). L'ordre des clés est l'ordre du VDP1.

Unité de résolution : le mot de 16 bits du tampon (131 072 mots), pas le point, pour couvrir le
mode 8 bits où deux points partagent un mot et où MSB On écrit le mot entier. Une écriture porte
un masque d'octets.

Passes d'un lot :

- **A, comptage** : chaque écriture visible (étape 2) fait `atomicAdd(compte[mot], 1)`.
- **B, somme préfixe** sur `compte` (131 072 entrées, une répartition en deux niveaux), qui
  donne le début de la liste de chaque mot.
- **C, dépôt** : chaque écriture visible est recalculée (même fonction que A) et rangée à
  `début[mot] + atomicAdd(curseur[mot], 1)` : clé (32 bits) et charge (32 bits : couleur
  d'origine 16 bits, Gouraud 15 bits, octet visé). Le mode de calcul se retrouve par la clé
  (ligne puis commande).
- **D, résolution** : un fil par paire de mots (un `uint` du tampon, pour qu'aucun mot ne soit
  écrit par deux fils) lit ses écritures, les trie par clé (tri par insertion, presque toujours
  0 à 4 éléments ; repli sur un tri en mémoire partagée au-delà de 32), puis les applique dans
  l'ordre en partant de la valeur du tampon : `ColorCalc` de 2.6, règles 8 bits, MSB On.
  Une écriture de demi-transparence appliquée deux fois l'est donc deux fois, comme sur le
  matériel. Un seul `store` par mot.

L'ordre de dépôt dans une liste dépend de l'ordonnancement, mais le tri par clé le rend
indifférent : le tampon obtenu est le même à chaque passage (déterminisme demandé pour les
sauvegardes d'état).

Recalculer l'étape 2 en A et en C coûte moins que stocker les écritures invisibles et évite un
tampon de taille inconnue : la taille des listes est connue après B. Le tampon des listes est
dimensionné par la borne matérielle (450 000 écritures × 8 octets ≈ 3,6 Mo par image de temps
émulé) et agrandi si un lot la dépasse (tracé de plusieurs images d'affilée).

Voie rapide possible plus tard, à mesurer d'abord : pour un lot sans aucune commande qui lit le
tampon (ni CCB bit 0, ni MSB On, ni ombre), un `atomicMax` sur la clé suffit (passe A), puis une
passe écrit la couleur de la clé gagnante. Le cas général reste la référence.

### 4.4 Tampon en mots bruts

Les deux tampons du VDP1 deviennent deux tampons de stockage de 256 Ko chacun (un `uint` pour deux
mots), dans les dispositions du matériel de 2.6 : 512 × 256 mots, 1024 × 256 octets en 8 bits,
512 lignes de 256 mots en rotation 8 bits, une ligne sur deux en double entrelacement. Plus de
conversion `rgba8` ; les accès du processeur au tampon (lecture, écriture, effacement) visent
directement ces adresses. Ceci règle aussi les écarts « 8 bits » du banc (`H8`, `8 BITS POINT`,
`T908`), dus au tampon 512 × 256 agrandi actuel.

### 4.5 Coupures d'un lot

Un lot regroupe tout ce que le VDP1 trace entre deux événements extérieurs ; dans le cas courant,
toute la liste de commandes d'une image (le comportement actuel « lot envoyé dès la fin de sa
liste » est gardé). Le modèle de temps sait à quelle ligne, et à quel point dans la ligne, le VDP1
est arrivé au temps émulé ; un événement coupe le lot à cet endroit :

- écriture du processeur dans la VRAM du VDP1 sur un bloc lu par une ligne déjà émise mais pas
  encore tracée (texture) : les écritures sont appliquées à la copie VRAM du GPU entre deux lots,
  dans l'ordre ;
- lecture ou écriture du tampon de tracé par le processeur pendant le tracé (V1-5) : le lot est
  tracé jusqu'à la clé atteinte, puis l'accès est servi ;
- arrêt forcé, changement de tampon, nouvelle écriture de PTMR : coupure à la clé atteinte ;
  la reprise refait les points déjà tracés, d'où la double application que décrit le manuel.

### 4.6 Intégration au rendu par ligne

- Le VDP2 lit le tampon d'**affichage** du VDP1, qui ne change pas pendant l'image (hors
  écritures du processeur, déjà suivies) : le shader de composition par ligne lit les mots bruts
  et les interprète avec SPCTL et TVMR de la ligne, comme il lit déjà la VRAM des NBG.
- Le tracé ne touche que le tampon de **tracé** ; le changement de tampon reste au retour de
  trame (ou manuel), au moment émulé.
- L'effacement (FBCR, EWDR, EWLR, EWRR) écrit des mots bruts. Dans MiSTer l'effacement au retour
  de trame avance d'un point par cycle VDP1 pendant le retour de trame (VDP1.sv:1771 à 1794) : il
  peut ne pas finir. Il se modélise comme une suite de rangées effacées par ligne d'affichage,
  avec le même mécanisme que les bandes du VDP2. À traiter avec V1-4.

### 4.7 Fil VDP1 et GPU

Le fil VDP1 reçoit les enregistrements par la file sans verrou actuelle, les recopie dans l'anneau
de transfert, et enregistre à la clôture d'un lot : copie des blocs de VRAM modifiés, passes A à
D, barrière. Plus de répartition par commande. Les fichiers `vdp1_compute.c` (découpage en
flottants), `vdp1_prog_compute.h` (shader par boîte) et l'image `rgba8` disparaissent ;
`vk_vdp1.c` garde l'anneau, la relecture et l'effacement.

### 4.8 Modèle de temps

Le marcheur additionne pour chaque commande, chaque ligne et chaque point les coûts de 2.8,
obtenus en comptant les passages de l'automate de MiSTer dans chaque état (4.9, étape 2). Le fil
des SH-2 avance le VDP1 du budget de cycles de chaque ligne d'affichage, comme aujourd'hui ;
COPR, LOPR, CEF, l'interruption de fin de tracé et la position de coupure (4.5) en découlent.
La vitesse de tracé reste ainsi séparée du calcul des points : le GPU ne participe jamais au
temps.

Les attentes dues aux accès du processeur (`CPU_VRAM_BUSY`) et aux mémoires réelles sont
modélisées par des coûts moyens tant que la simulation ne les reproduit pas ; ces durées restent
marquées PROVISOIRE.

### 4.9 Si le fil des SH-2 est trop chargé

Mesurer d'abord. Repli prévu : les extrémités et paramètres d'une ligne sont aussi des formules
fermées des erreurs d'arête (même méthode qu'en 4.2), donc l'étage 1 peut passer sur le GPU
(une invocation par ligne) ; le fil des SH-2 ne garde qu'une marche réduite qui compte les
cycles (longueurs de ligne et pré-découpe, sans Gouraud ni texture).

## 5. Vérification

1. **Modèle C de référence** (`tests/materiel/modele/vdp1_c`, hors du cœur) : l'automate de
   MiSTer porté point par point, séquentiel, qui produit le journal ordonné des écritures
   (adresse, donnée, masque) et la durée. C'est la spécification exécutable que le marcheur et le
   GPU doivent égaler.
2. **Modèle C contre MiSTer** : `vdp1ref.cpp` (Verilator) gagne une option qui écrit le journal
   de toutes les écritures dans le tampon avec leur cycle. Comparaison du journal entier, pas
   seulement de l'image finale : on voit ainsi les écritures multiples et leur ordre. Corpus : les
   35 scènes `V1` du banc plus un générateur sur l'hôte qui fabrique directement des états KBV1
   (listes aléatoires biaisées vers les cas limites : triangles, figures réduites, retournements,
   HSS, codes de fin, découpes à cheval, coordonnées locales, débordements sur 13 bits, 8 bits,
   rotation, double entrelacement, tous les CCB, maillage). Objectif : des dizaines de milliers
   de commandes sans écart. Verilator tourne dans l'image Docker `mimas-verilator`.
3. **Durées** : la même simulation compte les cycles passés dans chaque état par commande ; le
   modèle de temps du marcheur doit retrouver ces comptes exactement, commande par commande.
4. **Formules fermées** contre les boucles du modèle C, de façon exhaustive (4.2).
5. **GPU contre modèle C**, bit à bit : un outil sans fenêtre lance les passes Vulkan sur les
   mêmes états KBV1 et compare les deux tampons ; scènes de recouvrement en demi-transparence,
   ombre et MSB empilées sur plusieurs commandes pour éprouver l'ordre.
6. **Banc matériel** (`tests/materiel/lancer.sh`, il prend lui-même le verrou) : les scènes `V1`,
   8 bits, rotation et double entrelacement doivent devenir toutes conformes, avec pour attendu le
   VDP1 de MiSTer simulé ; nouvelles scènes « recouvrement » (triangle demi-transparent, ombre sur
   polygone réduit, polyligne demi-transparente) ; scènes de durée `D` comparées à la simulation à
   tolérance près (elles sont aujourd'hui marquées `~*`).
7. **Jeux** : `frontend/test/jeux.sh` sur les 36 jeux et les 8 de référence, comparaison point
   par point avant et après, chaque jeu dans son propre emplacement
   de campagne (`mimas-verrou`) ; planche des différences à faire valider par Francois.

## 6. Estimation de performance

Bornes données par le matériel (simulation de MiSTer, 320 points, NTSC, 896 000 cycles d'horloge
par image) : au mieux 2 cycles par point écrit, soit au plus environ 450 000 écritures par image
de temps émulé (180 000 si toutes lisent le tampon) ; au moins 25 cycles environ par ligne, soit au
plus environ 35 000 lignes. Un jeu 3D chargé reste en pratique entre 5 000 et 15 000 lignes et
entre 50 000 et 200 000 écritures par image.

| Poste | Jeu 3D typique | Pire cas matériel |
|---|---|---|
| Marcheur (fil des SH-2), 30 à 60 ns par ligne | 0,2 à 0,6 ms | 1,5 à 2 ms |
| Transfert des enregistrements (32 o par ligne) | 0,3 Mo | 1,1 Mo |
| GPU de bureau, passes A à D | 0,03 à 0,1 ms | 0,1 à 0,2 ms |
| GPU mobile (milieu de gamme) | 0,3 à 0,8 ms | 1 à 2 ms |
| Mémoire GPU (listes, comptes, deux tampons) | 6 Mo | 6 Mo |

Comparaison : aujourd'hui une répartition et une barrière par commande, et un coût par commande
proportionnel à (surface de la boîte × nombre de lignes) : un quadrilatère plein écran de
224 lignes fait environ 16 millions de tests point-ligne. Avec la proposition, le coût suit le
nombre d'écritures réelles et un lot ne fait que quatre répartitions. Mesures existantes à
reprendre pour comparer : 0,20 ms par lot VDP1 sur VF2 (`MIMAS_TIMING=1`), environ 0,5 ms de GPU
par image au total.

Le coût processeur est la seule charge nouvelle notable ; il est à mesurer sur les jeux les plus
chargés en polygones dès le premier jalon, avec le repli de 4.9 si besoin.

## 7. Jalons

1. Modèle C de référence et journal des écritures dans `vdp1ref` ; générateur KBV1 ; zéro écart
   sur le corpus (étapes 1 et 2 de 5).
2. Comptes d'états et modèle de temps dans le modèle C (étape 3).
3. Marcheur dans le cœur (fil des SH-2) à la place de l'estimation par surface ; durées du banc
   comparées.
4. Tampons en mots bruts et lecture par le VDP2 (4.4, 4.6) avec l'ancien tracé encore en place.
5. Passes GPU A à D ; outil de comparaison GPU / modèle C (étapes 4 et 5).
6. Coupures de lot (4.5) et accès du processeur pendant le tracé (V1-5).
7. Banc complet, campagne de jeux, mesures ; retrait de l'ancien tracé après validation de
   Francois.

## 8. Questions pour Francois

- Accepter un coût processeur de quelques dixièmes de milliseconde par image dans le fil des SH-2
  pour avoir un seul calcul, exact, du tracé et du temps (4.1), ou viser d'emblée le marcheur sur
  GPU avec une marche réduite pour le temps (4.9) ?
- Durées : prendre les coûts de la simulation de MiSTer comme vérité tant qu'aucune mesure sur
  console n'existe, en les marquant PROVISOIRE ?
- Granularité des coupures de lot : la ligne suffit-elle dans un premier temps (le point demande
  que le modèle de temps suive l'intérieur des lignes) ?

## 9. Implémentation (6 décembre 2026, branche `vdp1-exact`)

Décisions de Francois (6 décembre) : implémenter avec les trois options recommandées (marcheur
dans le fil des SH-2, durées de MiSTer marquées PROVISOIRE, coupures de lot à la ligne) et
garder l'ancien tracé en repli.

### Ce qui est fait

| Pièce | Où | Vérifié par |
|---|---|---|
| Port C de l'automate de MiSTer (marcheur et tracé d'une ligne) | `yabause/src/sys/vdp1/src/vdp1_exact.c`, `include/vdp1_exact.h` | `tests/vdp1/lancer.sh` : 10 000 états aléatoires sur 10 000 identiques à MiSTer simulé, écriture par écriture |
| Méthode du GPU (lignes à part, écritures rangées par mot, appliquées dans l'ordre des clés) | idem, rejouée sur le processeur par `tests/vdp1/compare.c gpu` | même banc : tampons identiques |
| Passes GPU : compte, somme préfixe (trois), dépôt, résolution | `yabause/src/core/video/vulkan/vdp1x_glsl.h`, `vk_vdp1x.inc` (inclus par `vk_vdp1.c`) | banc matériel : 1315 conformes sur 1384 (ancien tracé 1278) ; scènes V1 de MiSTer toutes conformes hors 8 bits, rotation et double entrelacement |
| Marcheur dans le fil des SH-2, lignes envoyées au fil VDP1 | `sys/vdp1/src/vdp1.c` (`v1x_exec`, crochets `g_v1x_*`), `vk_vdp1_fil.c` (`V1_XCMD`, `V1_XLIGNE`) | jeux de référence, sauvegardes d'état |
| Durée de chaque commande | `v1x_couts` dans `vdp1_exact.c`, calée par `tests/vdp1/temps.py` | écart médian par commande de 1 à 6 % contre MiSTer simulé (90e centile 8 à 22 %) |
| Sauvegardes d'état | section VDP1 version 5 (`g_v1x_etat`) | `frontend/test/savestate.sh` : Sega Rally (image 3200, en course) et Virtua Fighter 2 identiques après chargement |

L'ancien tracé (`MIMAS_VDP1=ancien`, et le tracé agrandi 2X, 4X qui le gardait) a été retiré le
21 décembre 2026, à la demande de Francois : le tracé exact est le seul tracé du VDP1.

### Coût du Gouraud et part fixe d'une commande (27 décembre 2026)

Jusqu'à cette date, `v1x_commande` relevait les grandeurs après avoir compté la commande : ses coûts
fixes (commande, table de couleurs, Gouraud) étaient perdus. Il manquait 72 cycles du VDP1 par sprite,
48 par polygone, 22 par ligne, et le Gouraud ne coûtait rien. Corrigé, vérifié par
`tests/vdp1/durees.py` et les scènes `D 1000 ...` du banc matériel.

Surcoût du Gouraud par primitive, en cycles du VDP1, quelle que soit la taille :

| Source | Sprites (0 à 3) | Polygone | Polyligne | Ligne |
|---|---|---|---|---|
| Mimas (suivi) | celui du polygone de même forme | un tiers de la durée sans Gouraud (Sega, 1996) | comme MiSTer | comme MiSTer |
| MiSTer simulé | -6 à -7 (délai fixe de 10 au lieu de 23, plus la lecture de la table) | +7 | +7 | +6 à +7 |
| Mednafen | +4 | +4 | +8 | +2 |
| Manuel corrigé | la table est lue en plus, aucun chiffre | idem | idem | idem |
| Tutoriel Sega « Workshop 95 » (page PDF 8), sprites | environ +230, formule « provisoire » | | | |

Le manuel est muet. Décisions de Francois (27 décembre 2026) : la mesure de Sega prime sur MiSTer, et le
Gouraud coûte le même nombre de cycles à tous les quadrilatères, sprites normaux, agrandis et déformés compris. DevelopMental, avril 1996 (DTS-0496.pdf, antime.kapsi.fi), question au support technique : le temps
de tracé de « plusieurs centaines de polygones sans texture », avec et sans Gouraud, montre que le Gouraud
ralentit le VDP1 « d'environ un tiers » ; « il n'est pas clair » que la pénalité soit la même avec des
textures. C'est tout ce que la note dit de la durée du VDP1. Elle ne donne ni taille, ni nombre exact, ni
cycles, ni la machine de mesure, et ne permet pas de savoir si le surcoût est par point, par ligne ou par
polygone. PROVISOIRE :
- « un tiers » est lu comme un temps multiplié par 4/3 (et non une vitesse divisée d'un tiers, soit 3/2) ;
- le surcoût est pris en proportion de la durée du polygone, ce qui respecte la mesure à toute taille ;
- il est calculé sans les lectures du tampon (demi-transparence, MSB), que la note n'évoque pas ;
- un sprite reçoit le tiers de la durée du polygone sans texture de même forme (mêmes lignes, mêmes points),
  pas le tiers de sa propre durée : 74 cycles en 8 x 8, 1676 en 64 x 64 dans les deux cas ;
- lignes et polylignes, non mesurées : règle habituelle, donc MiSTer.
À trancher sur console par le disque `tests/vdp1/disques/vdp1-gouraud-pal.cue` (`tests/vdp1/disque.sh`), qui sépare le
coût par figure, par ligne et par point ; lecture de l'écran dans `tests/vdp1/disques/LISEZMOI.md`.

### Écarts à la proposition

- **Pas de formules fermées sur le GPU** : une invocation par ligne refait la boucle de l'automate
  (pas à pas, comme `v1x_tracer_ligne`). C'est la transcription directe du port vérifié, et les
  lignes sont courtes ; le parallélisme vient des lignes et, à la résolution, des mots du tampon.
- **Pas de modèle C écrit à part de MiSTer** : le port lui-même est comparé à la simulation de
  MiSTer, écriture par écriture, sur des dizaines de milliers d'états tirés au hasard.
- **Tampon** : le tracé exact écrit dans les images `rgba8` existantes (octet bas en r, haut en g ;
  en 8 bits un point par octet), pour garder tel quel tout ce qui les lit (composition, relecture,
  sauvegarde, ancien tracé). Le tampon en mots bruts aux dispositions du matériel n'est pas fait :
  le 8 bits et la rotation restent en écart au banc, comme avec l'ancien tracé (la relecture par
  le processeur ne voit pas tout le tampon dans ces modes).
- **Coupures** : un lot part à la fin de la liste, à chaque synchronisation du fil VDP1 (relecture
  ou écriture du tampon, effacement, échange, composition, sauvegarde) et avant toute écriture
  dans la VRAM du VDP1 pendant qu'il est ouvert (PROVISOIRE : coupure plus large que nécessaire).

### Ce que MiSTer fait et qu'il a fallu suivre

- La file de motifs ne fait que **deux mots** (`VDP1_PAT_FIFO` garde son paramètre `l = 1`) : une
  lecture au-delà du dernier motif de la rangée (sprite retourné et agrandi, par exemple) relit
  le motif écrit deux places plus tôt, ou celui d'une ligne précédente.
- Le premier motif lu (PAT_CNT) dépend du **HSS_EN de la ligne précédente** (registre mis à jour
  dans le même cycle que la remise à zéro de la file).
- `CLIP_H` est gardé d'une commande à l'autre (posé par les quadrilatères, lu par les lignes).
- La commande de découpe système recopie X2 et Y2 dans la découpe utilisateur ; la commande BH est
  une découpe utilisateur.
- Les tables de couleurs et de Gouraud ne sont relues que par les commandes qui s'en servent ; les
  autres gardent les anciennes valeurs.

### Règle d'arbitrage (Francois, 6 décembre 2026 au soir)

Le manuel corrigé fait foi ; s'il n'est pas clair, MiSTer ; s'il est clair mais que MiSTer et
Mednafen s'accordent précisément contre lui, MiSTer et Mednafen. Appliquée au tracé exact :
- **demi-transparence** (CCB 3 et 7) : le manuel écrit « one half (average) the sum », soit
  `(a + b) / 2` par composante, comme Mednafen ; MiSTer seul prend `a/2 + b/2`. Le tracé exact et la
  simulation de MiSTer du banc (`tests/materiel/modele/vdp1_mister/adapte.py`) suivent le manuel ;
- **anticrénelage des lignes et polylignes** : le manuel ne le décrit que pour les sprites déformés
  et les polygones et ne dit rien des lignes ; pas clair, MiSTer fait foi (points d'anticrénelage,
  Mednafen n'en met pas). `LIGNE DIAGONALE 45` attend donc les points en (i, i − 1) ;
- **code transparent RVB** (bit 15 nul) : MiSTer et Mednafen d'accord contre le manuel, inchangé ;
- arrondis du Gouraud, file de motifs, pré-découpe, CCB 5 : le manuel ne dit rien, MiSTer.

Banc matériel après ces choix : 1331 conformes sur 1384.

### Mesures

Script (retiré avec l'ancien tracé le 21 décembre 2026) : `frontend/test/vdp1-mesure.sh`, à reprendre dans l'historique git.

Temps GPU des lots VDP1 et RBG (le travail RBG est le même des deux côtés), 4000 images, RTX 2060
SUPER, ancien tracé → tracé exact, après la résolution linéaire (coupe à la dernière écriture qui
ne lit pas le fond, tri local jusqu'à 32 écritures, passe de groupe au-delà) :

| Jeu | GPU par lot, moyenne | Pointe |
|---|---|---|
| Sega Rally | 3,81 → 0,67 ms | 34,5 → 3,1 ms |
| 3D Baseball | 1,33 → 1,12 ms | 3,8 → 4,7 ms |
| Daytona USA | 6,62 → 1,83 ms (avant la résolution linéaire) | 54,4 → 8,9 ms |
| Virtua Fighter 2 | 3,54 → 0,86 ms (idem) | 18,5 → 4,1 ms |
| NiGHTS | 1,77 → 1,14 ms (idem) | 18,0 → 4,2 ms |

Processeur : le marcheur prend 0,1 à 0,4 ms par image dans le fil des SH-2 (Sega Rally : 1,44 s
sur 4000 images). Sega Rally, boucle complète : 23,9 s contre 31,9 s avec l'ancien tracé, machine
peu chargée. Sur une machine chargée, le fil des SH-2 attendait que le fil VDP1 vide sa file :
messages raccourcis, attente mesurée (`MIMAS_TIMING`, « file de messages pleine »).

Campagne des 36 jeux (6000 images) : les 36 vont au bout avec les deux tracés ; images finales
identiques sur 19 jeux, les autres diffèrent de quelques points ou, pour cinq jeux (Panzer Dragoon
II, Quake, Burning Rangers, Batsugun, Sonic R), par l'état du jeu : les durées du VDP1 ont changé et
décalent la partie (vérifié à l'œil : rendu correct des deux côtés).

### Reste à faire

- Tampon en mots bruts (8 bits, rotation, accès du processeur à tout le tampon).
- Coupure de lot seulement quand l'écriture en VRAM touche une texture d'une ligne en attente.
- Marcheur plus rapide (0,4 µs par ligne) ; lecture des codes de fin pour la durée mise en cache.
- Mémoire de la file de motifs pour les rangées d'un seul motif : estimée par le marcheur
  (PROVISOIRE ; exacte dans le modèle de référence).
