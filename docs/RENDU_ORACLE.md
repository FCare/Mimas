# Rendu oracle du VDP2 (branche `rendu-oracle`, 6 décembre 2026)

Le plan (`docs/modernisation/PLAN.md`, décision « Rendu ») prévoit une file de commandes par ligne,
un rendu logiciel de référence, puis Vulkan, pour comparer au point près. Le rendu Vulkan existe ;
ce document décrit le rendu de référence (« oracle ») et le mode de comparaison.

## En bref

| Pièce | Où | Rôle |
|---|---|---|
| Oracle du VDP2 | `yabause/src/core/video/oracle/vdp2_oracle.{h,c}` | C portable, mono-fil, déterministe, sans dépendance à Kronos : rend une rangée à partir des registres de la ligne, de la VRAM, de la CRAM et des points du VDP1 |
| Branchement dans le cœur | `yabause/src/core/video/vulkan/vk_oracle.c`, crochets dans `vk_vdp2_snap.c` et `vk_backend.c` | relève la file de commandes envoyée au fil VDP2, la rejoue sur l'oracle à la composition, compare à la sortie Vulkan |
| Banc des scènes | `tests/oracle/` | oracle contre le VDP2 de MiSTer simulé (`vdp2sim`) et contre le modèle du manuel (`vdp2ref`) sur les états de scène du banc matériel |

Activation : `KRONOS_ORACLE=<dossier>` (aucun coût sinon, hors un test par écriture en VRAM).

## Sources de vérité

Règle de Francois (6 décembre 2026, 19:31 UTC) : **le manuel (corrigé) est la référence**. S'il n'est
pas clair, le cœur MiSTer Saturn (`VDP2.sv`, `VDP2_pkg.sv`, `VDP1.sv`) tranche. Si le manuel est clair
mais que MiSTer et Mednafen (`src/ss`) sont précisément d'accord entre eux contre lui, on prend leur
comportement. (Avant cette règle, l'oracle donnait la priorité à MiSTer ; les lignes du tableau
ci-dessous où MiSTer l'emporte seul contre un manuel clair sont à revoir : voir « À revoir ».)

Ce que l'oracle prend à chacun :

| Sujet | Source retenue | Note |
|---|---|---|
| Composition : pile de trois images, ordre à priorité égale, insertion de la couleur de ligne, gradation, calcul étendu, calcul de couleur, décalage, ombre | MiSTer (`Priority`, `Dots color`, `ExtColorCalc`, `ColorCalc`, `ColorOffset`, `Shadow`) | arrondis entiers de MiSTer, sur 8 bits par composante |
| Données des sprites (types 0 à F, RVB mêlé, ombres normale, MSB, MSB transparente, fenêtre) | MiSTer `SpriteData` | |
| Fenêtres : `WinTest`, fenêtre de sprites active seulement avec SPCTL.SPWINEN | MiSTer | |
| Fenêtres, aucune fenêtre en service : tout l'écran actif en ET, rien en OU | manuel corrigé (bit xxLOG), Mednafen | MiSTer : jamais actif ; le manuel est clair : il fait foi (règle du 6 décembre). Oracle et composition Vulkan |
| Fenêtres hors écran | MiSTer (`W0_HIT`) | repris de `vdp2ref` |
| Écrans éteints selon les couleurs et la réduction de NBG0/NBG1 | MiSTer (`N1ON` à `N3ON`, `N0_REDUCE`) | |
| PLSZ = 2 | MiSTer (comme 3) | |
| Calcul de couleur spécial mode 3 sur un point RVB | MiSTer et Mednafen (toujours permis) | Kronos lisait le bit de poids fort du point |
| Haute résolution : pas de calcul étendu ni de gradation, pas de calcul si la deuxième image est en palette en CRAM 1 et 2 | MiSTer | |
| Affichage coupé : fond si BDCLMD, sinon noir | MiSTer et Mednafen | |
| RBG : virgule fixe 16.16, produits tronqués, accumulateurs Xst/Yst/KAy par ligne | MiSTer | manuel peu précis sur l'arithmétique : MiSTer |
| RBG : RPRCTL (RxXSTRE, RxYSTRE, RxKASTRE) fait relire Xst, Yst, KAst à la lecture suivante, puis retombe à 0 ; première rangée toujours relue | manuel corrigé (registre de commande de lecture), Mednafen | MiSTer l'ignore ; le manuel est clair. Remise à 0 faite par `vdp2.c` après chaque ligne relevée (RBG en service, affichage en service) ; oracle et Vulkan relisent si le bit de la ligne est à 1 |
| Paramètres de rotation lus seulement RBG en service et affichage en service (DISP_INT) | MiSTer (`RPA_FETCH`), Mednafen (`BGON & 0x30`, `InternalVB`) | |
| TVMD.DISP : affichage coupé aussitôt, rétabli seulement au retour vertical suivant | MiSTer (`DISP_INT`), Mednafen (`InternalVB`) | le manuel ne le précise pas |
| Fenêtres en haute résolution : coordonnées horizontales en points de 640/704 | MiSTer (`W0_HIT`), manuel | Vulkan prenait la résolution de l'image précédente : corrigé |
| Coefficients : lecture par point ou par ligne, banque non réservée = 0, CRAM, mode 2, couleur de ligne | MiSTer `CTData`, Mednafen `SetupRotVars` (concordants) | |
| Coefficient mode 3 (Xp) | manuel et Mednafen | MiSTer décode sans brancher : PROVISOIRE |
| Motif de dépassement (OVPNR) | manuel corrigé p. 115, MiSTer et Mednafen (nom de motif d’un mot complété par PNCNR, même quand le plan est en deux mots ; sans effet en bitmap) | motif hors des banques réservées aux motifs : MiSTer lit la valeur du bus (scènes `R DEPASSEMENT 2X2 256C` corrigées le 7 décembre 2026, voir `tests/materiel/ECARTS.md`) |
| Cycles d'accès à la VRAM des NBG et RBG | Mednafen (`TileFetcher::Start`) : banques permises selon CYCxx et RDBS ; motif d'une banque sans accès lu à 0 | banque de noms de motif sans accès : rien d'affiché (MiSTer simulé, scènes « CY » du banc ; Mednafen affiche le motif 0) ; quatrième accès aux motifs en T7 en réduction au quart : non modélisé (MiSTer prend un autre motif) |
| Gradation, colonnes 0 et 1 | non modélisé | MiSTer y mêle des points calculés avant le bord gauche |
| Défilement par colonne | MiSTer (une entrée par cellule, première pour la cellule en partie visible) | repris de `vdp2ref` |

## La file de commandes par ligne

Le rendu Vulkan reçoit, dans le fil principal, une file de messages destinée au fil VDP2
(`vk_vdp2_snap.c`) : écritures en VRAM et en CRAM (adresse, taille, valeur), fin de chaque ligne
affichée (HBlankIN) avec les registres de la ligne (`Vdp2Lines[line]`), fin d'image (VBlankIN), et
une resynchronisation sur la mémoire vivante à la ligne 0 quand il le faut (chargement d'état,
file pleine). L'oracle relève exactement ces messages au même endroit (`vk_oracle_ecriture`,
`vk_oracle_ligne`, `vk_oracle_fin_image`, `vk_oracle_resync`) et les garde jusqu'à la composition.

À la composition (`VIDCSRender`, ligne MaxLineCount − 2, avant l'échange des tampons du VDP1) il
rejoue la file jusqu'à la dernière fin d'image :

- écriture : appliquée à sa propre VRAM ou CRAM (ordre de la Saturn) ;
- fin de la ligne L ≥ 1 : rangée L − 1 rendue avec les registres de la ligne L et la mémoire de ce
  moment ; la dernière rangée est rendue à la fin d'image (registres de la dernière ligne, mémoire de VBlankIN ; même règle côté Vulkan depuis cette branche). C'est la convention du rendu
  Vulkan (`vk_nbg.c` : « rangée r = état relevé à la ligne r + 1 ») : la file est la même, le
  consommateur l'interprète de la même façon ; ce n'est pas l'oracle qui juge du moment.
- double densité : rangée 2 × ligne + trame (trame tirée du bit ODD de TVSTAT de la ligne 0,
  comme la composition Vulkan).

Les messages qui suivent la dernière fin d'image (écritures pendant le retour vertical)
appartiennent à l'image suivante. Si aucune composition n'a lieu pendant longtemps (affichage
coupé), la file est vidée au-delà de 4 M messages et l'oracle repart de la mémoire vivante.

L'oracle n'ajoute aucun état émulé : il ne change pas les sauvegardes d'état (sa mémoire est
resynchronisée après un chargement, comme celle du fil VDP2).

## Les points du VDP1 : interface

`Vdp2oEntree.vdp1` : pour chaque point affiché de la rangée, le mot que le VDP1 envoie au VDP2
(16 bits ; en mode 8 bits, octet haut à FFH comme `VOUTO` de MiSTer). L'oracle ne connaît rien du
tampon du VDP1, de sa disposition ni de son tracé.

**Mode A (fait)** : le tampon affiché du rendu Vulkan est relu (`vk1_state_read`) et lu aux
coordonnées où la composition Vulkan le lit (`getFBCoord`, rapports `vdp1ratio`, densités). La
comparaison porte alors sur le VDP2 et la composition, pas sur le tracé du VDP1 ni sur la
disposition du tampon (8 bits, rotation, double entrelacement), qui restent ceux de Kronos.

**Mode B (écrit, `vulkan/vk_oracle_vdp1.c` ; actif dès que `vdp1-exact` est fusionnée)** : la
branche `vdp1-exact` a un port C vérifié de l'automate de tracé de MiSTer (`sys/vdp1/src/vdp1_exact.c`)
et des crochets dans `vdp1.c` (`g_v1x_cmd_hook`, `g_v1x_ligne_hook`) qui rendent chaque ligne
tracée sous forme d'un enregistrement (`V1xCmd`, `V1xLigne`). Le mode B n'écrit aucun tracé : il
tient deux tampons de 131 072 mots sur le processeur, en disposition matérielle, et

1. s'intercale sur les crochets (les appels suivants du rendu Vulkan sont conservés) et trace chaque
   ligne reçue dans son tampon de tracé avec `v1x_tracer_ligne(c, l, &mem, perime, NULL, …)` (le même
   code que le modèle de référence du banc `tests/vdp1`), au moment où le marcheur la rend (dans le
   fil des SH-2, donc avec la VRAM du VDP1 de cet instant, comme MiSTer) ;
2. reçoit les écritures du processeur dans le tampon au moment où elles ont lieu, par un crochet
   ajouté à `vdp1.c` (`g_vdp1_fb_hook(addr, val, taille)`, appelé par les six
   `Vdp1FrameBuffer*Write*`) et les applique comme une mémoire (octet, mot, long ; un octet n'écrit
   que sa moitié du mot, contrairement à Kronos qui remplace le mot) ;
3. efface au moment où Kronos efface (`VIDCSEraseWriteVdp1`), sur la zone du manuel VDP1 corrigé
   (4.4 : X1 = réglage × 8, X3 = réglage × 8 − 1 en mots, Y1 à Y3 ; un point en (X1, Y1) si X1 >= X3 ou
   Y1 > Y3 — le manuel est clair, MiSTer n'efface rien, Mednafen 2 ou 8 points), et suit l'échange de Kronos
   (`_Ygl->drawframe` / `readframe`) ;
4. reprend les deux tampons du rendu (`VIDCSStateVdp1FB`, vue de la machine) à chaque
   resynchronisation (démarrage, chargement d'état, file pleine) ;
5. fournit à l'oracle les points de chaque rangée d'après la disposition matérielle (`VDP1.sv`,
   `FB_DISP_A`, `VOUTO`) : mot `y × 512 + x` en 16 bits, octet `y × 1024 + x` (mot `FFxx`) en 8 bits
   haute résolution ; les coordonnées (x, y) sont celles que lit la composition Vulkan. Les modes à
   rotation (TVM 2 et 3) et les listes tracées par l'ancien tracé (rendu agrandi) retombent en mode A,
   compté dans le bilan ;
6. compare à chaque image comparée son tampon affiché à celui du GPU, mot à mot (16 bits seulement :
   en 8 bits le tampon du rendu n'a pas encore la disposition matérielle) : ligne « tampon du VDP1 :
   n mots en écart » dans `oracle.log`. C'est une comparaison directe du tracé exact GPU contre le
   tracé exact processeur.

`KRONOS_ORACLE_VDP1=A` force le mode A.

Ce qui dépend de `vdp1-exact` : `vdp1_exact.h` (types `V1xCmd`, `V1xLigne`, `V1xMemoire`, fonction
`v1x_tracer_ligne`), les crochets `g_v1x_*` de `vdp1.c`. `vk_oracle_vdp1.c` teste la présence de
l'en-tête (`__has_include`) : sans lui, il ne fournit que des fonctions vides et l'oracle reste en
mode A ; rien d'autre ne change à la fusion. Essai : branche jetable `oracle-vdp1x-essai`
(rendu-oracle + vdp1-exact, à ne pas fusionner), worktree `.worktrees/oracle-vdp1x-essai`.

## Validation de l'oracle sur les scènes du banc

`tests/oracle/lancer.sh <dossier d'états>` rend chaque état de scène (`.etat`, format KBE1 du banc
matériel) avec l'oracle et le compare au VDP2 de MiSTer simulé (`vdp2sim`, référence prioritaire)
et au modèle du manuel (`vdp2ref`). Sur 824 états d'une passe du banc (780 du VDP2) :

- contre MiSTer simulé : 744 identiques au point près sur 772 ; les 28 autres sont des cas connus :
  15 scènes de coefficients lus par ligne (la simulation rend RBG0 transparent, défaut connu du banc,
  `MISTER.md` ; l'oracle y est identique au modèle du manuel), 8 réductions au-delà des limites
  (X 2,AB ou 4 avec Y 7,FF ou 4 : quatrième motif lu en T7), 4 gradations (colonnes 0 et 1), 1 NBG0
  en 256 couleurs avec un seul accès aux motifs ;
- contre le modèle du manuel : 776 identiques sur 780 ; les 4 autres sont les scènes de cycles
  d'accès où MiSTer donne raison à l'oracle.

## Composition exacte du rendu Vulkan (correction issue de l'oracle)

Premier essai (Sega Rally, 682 images) : 324 images en écart, toutes d'un à cinq crans par
composante. Cause : l'ancienne composition (`vdp2_compose_glsl.c`, héritée d'OpenGL) calcule en
flottants, avec des rapports k / 31 au lieu de (31 − k) / 32 et (k + 1) / 32 tronqués, des poids
2/3 - 1/3 au calcul étendu, et arrondit au plus proche ; le fond par ligne y portait le décalage de
couleur sans saturation haute.

Remplacée par `vulkan/vk_compose_exacte.inc` : transcription GLSL de la composition de MiSTer, en
entiers (même logique que l'oracle, écrite à part). Les plans calculés par `vk_nbg.c` sortent un
format exact (couleur 24 bits ou indice de CRAM, priorité, calcul permis, palette) au lieu d'une
couleur déjà résolue avec le bit de calcul dans le bit bas du bleu ; la composition lit les
registres de chaque rangée dans le même tampon que les plans (fenêtres, mots de couleur de ligne
et de fond relevés à chaque ligne par `vidcs.c`). `KRONOS_VDP2_COMPOSE=ancienne` garde l'ancienne composition et l'ancien format.

Autres écarts corrigés côté Vulkan : NBG éteints selon les couleurs et la réduction de NBG0/NBG1
(MiSTer, que NBG0/NBG1 soient en service ou non) ; calcul spécial mode 3 toujours permis pour un
point RVB ; code de fonction spéciale d'un point RVB pris sur la couleur 24 bits ; couleur de ligne
des coefficients prise que le point de RBG0 soit affiché ou non ; paramètres de rotation de la
dernière rangée (ils restaient ceux d'une image précédente) ; affichage coupé : fond si BDCLMD.

Après correction, Sega Rally (1500 images, une sur cinq comparée) : 196 images identiques sur 196.

## Mode de comparaison

`KRONOS_ORACLE=<dossier>` : à chaque image composée, l'oracle rend l'image ; à l'image suivante,
avant de recomposer, la sortie de la composition Vulkan (avant agrandissement et filtres) est relue
(attente du GPU : lent, réservé aux essais) et comparée point par point, sur 8 bits par composante.

- `<dossier>/oracle.log` : une ligne par image, « identique » ou nombre de points en écart, premier
  point en écart (rangée, point), écran du dessus selon l'oracle, les deux couleurs, décompte par
  écran ; bilan à la sortie.
- `<dossier>/ecart-NNNNNN.ppm` : les premières images en écart (`KRONOS_ORACLE_CAPTURES`, 10 par
  défaut), oracle | Vulkan | écarts en rouge.
- `KRONOS_ORACLE_DEPUIS=<n>` : ne compare qu'à partir de l'image n.

La sortie Vulkan doit être à la taille de l'image Saturn (pas de rendu agrandi) ; sinon l'image est
notée « comparaison impossible ».

## À revoir avec la règle du 6 décembre (manuel d'abord)

Lignes du tableau des sources où MiSTer seul l'emportait sur Mednafen et peut-être sur un manuel
clair ; à relire contre le manuel corrigé :

- fenêtres : aucune fenêtre en service en logique ET : passé au manuel (fait, oracle et Vulkan) ;
- RBG : RPRCTL : passé au manuel (fait, oracle, Vulkan et `vdp2.c`) ; l'arithmétique 16.16 reste
  celle de MiSTer (le manuel ne la fixe pas) ;
- banque de noms de motif sans accès : rien d'affiché (MiSTer) contre motif 0 (Mednafen) : le manuel
  ne le décrit pas, MiSTer reste.
- effacement du VDP1 réduit à un point : passé au manuel (fait).
- relus sans changement (manuel muet ou peu clair, ou MiSTer et Mednafen d'accord) : données des
  sprites, fenêtres hors écran, PLSZ = 2, défilement par colonne, gradation, écrans éteints selon les
  couleurs et la réduction, calcul spécial mode 3 sur un point RVB, affichage coupé, coefficients,
  motif de dépassement, cycles d'accès (banque sans accès : le manuel interdit le réglage sans dire
  ce qui s'affiche) ; écriture d'un octet dans le tampon du VDP1 (mode B) : mémoire ordinaire, un
  octet seul écrit (manuel : le tampon est une mémoire adressable à l'octet ; Kronos remplace le mot,
  écart de Kronos hors du rendu).

## Résultats (6 décembre 2026, soir)

Banc matériel NTSC, toutes les images composées comparées (`ORACLE=1 tests/materiel/lancer.sh`) :

| Étape | Images identiques sur 21091 |
|---|---|
| départ de cette session | 19032 |
| oracle : dernière rangée NTSC rendue une seule fois | 20919 |
| Vulkan : fenêtres en haute résolution selon le TVMD de la ligne ; accumulateurs RBG en fin d'image | 20992 |
| règle du manuel (fenêtres en ET, RPRCTL) | 20992 (banc : 1287 conformes, 1281 avant) |

Restent 99 images, connues :
- 36 images de l'écran de fin du banc (`20792` et suivantes) : tampon du VDP1 en mode rotation (TVM 2
  et 3) ; l'oracle ne lit pas encore le tampon par les paramètres de rotation (à faire : MiSTer
  `FB_DISP_A` avec `OUT_RX`/`OUT_RY`, mot `00xx` en TVM 3) ;
- 19 images (`11742` à `11760`) : une cellule de NBG0 dont les motifs débordent sur une banque sans
  accès aux motifs (hors du manuel ; MiSTer lit autre chose, l'oracle lit 0 comme Mednafen) ;
- 32 images (`19266` à `19281`, `19416` à `19431`) : un seul point de NBG0 en écart, non expliqué ;
- des images isolées (`4500`, `7934`, `9418`, `12961` à `13101`, `19051` à `19130`, `19814`) :
  changements en cours d'image au moment où une scène est posée.

Avec le tracé exact du VDP1 (branche d'essai rendu-oracle + vdp1-exact, mode B) : tampon du VDP1 du
GPU identique à celui de l'oracle sur 20823 images comparées sur 20832 ; écarts : effacement réduit
à un point (corrigé depuis dans l'oracle selon le manuel) et les sprites en 8 bits haute résolution,
que le tracé exact du GPU ne range pas encore dans la disposition matérielle (constat pour vdp1-exact).

Jeux de `JEUX_DE_TEST.md` (`tests/oracle/jeux.sh`, 2400 images, une image composée sur 20) :
identiques : Quake, Albert Odyssey, Burning Rangers, Daytona USA CCE, Street Racer, Elevator Action²,
Grandia, X-Men vs. Street Fighter, Mega Man X4, Radiant Silvergun, Virtual Mahjong, Doom, Sonic Jam
(entrelacé 640 × 480 compris : la sortie Vulkan a 512 rangées, les 480 premières sont comparées),
Thunder Force V, Sakura Taisen ; Sega Rally (mode B) identique. Une passe de Doom sous l'oracle
s'est traînée une fois (machine chargée, non reproduit : 106 images sur 106 identiques ensuite). Écarts : Panzer Dragoon II (1 image : dernière rangée PAL), Golden Axe The Duel
(15 images : dernière rangée PAL, voir ETAT.md, VBlankLineCount borné à 256), Sonic R (5 images,
texte « PRESS START », calcul de couleur : à examiner).

Relancer :

```bash
ORACLE=1 tests/materiel/lancer.sh                                  # banc, journal banc-materiel-build/<copie>/oracle-vulkan/oracle.log
tests/oracle/jeux.sh ~/.cache/kronos-oracle/jeux 2400 20 -- @tests/oracle/jeux-oracle.txt   # les 19 jeux
tests/oracle/jeux.sh ~/.cache/kronos-oracle/jeux 2400 20 -- "Sonic R (Europe)" "Golden Axe - The Duel (Europe)"
tests/oracle/banc-image.sh ~/.cache/kronos-oracle/img 20785 4       # banc complet, captures à partir de l'image composée 20785
tests/oracle/reference.sh ~/.cache/kronos-oracle/ref-apres          # jeux de référence, un par emplacement (avant/après)
KRONOS_ORACLE=/chemin KRONOS_ORACLE_DEPUIS=<image composée> KRONOS_ORACLE_CAPTURES=4 build/frontend/kronos-run ...
```

Jeux de référence (`frontend/test/reference.sh`, 6000 images) contre modernisation d75bd894e : Sega
Rally identique ; les sept autres changent, surtout d'un cran sur le bleu (l'ancienne composition
rangeait le bit de calcul de couleur dans le bit bas du bleu ; la composition exacte ne le fait plus),
Virtual Hydlide jusqu'à 9 crans dans un fondu (rapports de MiSTer (31 − k)/32 et (k + 1)/32 au lieu de
k/31), 3D Baseball 2 à 4 crans sur quelques points, NiGHTS (image 1000) une bande sombre en dégradé
de RBG0 sur les rangées 91 à 147 (RBG0 allumé en cours d'image : accumulateurs sans l'avance d'une
rangée de trop en fin d'image précédente, comme Mednafen ; l'oracle et Vulkan sont d'accord).
Planche : `~/workspace/kronos-deps/captures/rendu-oracle-avant-apres.png`. Les empreintes de
`docs/modernisation/empreintes-reference.txt` ne sont pas réenregistrées : à faire après validation
de Francois.

## Cas arbitrés le 7 décembre 2026

| Cas | Manuel corrigé | MiSTer | Mednafen | Choix |
|---|---|---|---|---|
| Décalage de 8 points d'un NBG quand ses motifs sont lus hors de la fenêtre autorisée après le nom de motif | réglage interdit, effet non décrit | décale (vdp2sim : Akumajou Dracula X, écran du nom ; Sonic R ; Doom, identiques à l'oracle corrigé au point près) | ne décale pas | MiSTer (et ancienne règle de Kronos) : oracle et Vulkan décalent |
| T812 et C ETENDU CONDITION FAUSSE : sprite en deuxième image du calcul étendu, condition de calcul des sprites fausse | clair (12.1, p. 236) : « l'addition des deuxième et troisième images suit le bit de validation du calcul de couleur de l'écran de la deuxième image » | prend la condition de calcul des sprites | bit de l'écran seul (`PIX_LAYER_CCE`, SPCCEN pour les sprites) | manuel, Mednafen et le ticket 812 relevé sur console : seul SPCCEN compte ; l'attendu de « C ETENDU CONDITION FAUSSE » (tiré de MiSTer, `vdp2ref.c` : `pile[1].cc`) est à corriger côté banc |
| Gradation, colonnes 0 et 1 | non décrit | mêle des points d'avant le bord gauche, lus par le pipeline de lecture avant le premier point affiché | non vérifié | non modélisé : calculer les deux points d'avant le bord comme les autres ne donne pas les valeurs de MiSTer (essayé, écart inchangé) ; comme pour CY N0 256C, la valeur dépend du contenu des registres du pipeline ; écart connu |
| CY N0 256C UN SEUL MOTIF (NBG0 256 couleurs, un seul accès aux motifs par cycle) | réglage interdit, effet non décrit | VDP2.sv : chaque lecture de motif (32 bits) range 4 points dans le registre `NBG_CDC` à la moitié de cellule donnée par le compteur de lectures (`NCNT[0]`) ; avec une seule lecture, les points 4 à 7 ne sont jamais réécrits et gardent ce que le registre contenait (lectures d'avant le bord, scène précédente) : d'où une couleur constante (F06058 sur la scène 939) | non vérifié | non modélisé : la valeur dépend de l'histoire du registre, pas des données de l'image ; oracle et Vulkan affichent les 8 points (comme le modèle du banc) ; écart connu |
| P N0 16MC 2M0 2X2 PL0 (cellule 16 M de couleurs dont les motifs débordent de A1, qui a les accès, dans B0, qui n'en a pas) | réglage interdit | lit « autre chose » sur 31 points de la cellule (ni zéro, ni la VRAM de B0, ni A1 au même décalage : essayé) | motif lu à 0 | oracle et Vulkan suivent Mednafen (transparent) ; MiSTer reste l'attendu du banc ; écart connu, 31 points |

### Écarts connus par décision (Francois, 7 décembre 2026)

Les trois réglages interdits ci-dessus (`P N0 16MC 2M0 2X2 PL0`, `CY N0 256C UN SEUL MOTIF`, gradation des
colonnes 0 et 1 : `G GRADATION NBG0`, `NBG1`, `ET ETENDU`, `PAR LE DESSOUS`) restent des écarts connus :
on n'imite pas l'état interne de MiSTer (registres du pipeline, bus). Le banc les garde en `ECART` dans
ses références (`tests/materiel/reference/resultats-vulkan.tsv`) et les liste dans `tests/materiel/ECARTS.md`.
