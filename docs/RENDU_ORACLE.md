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

Ordre fixé par Francois : le cœur MiSTer Saturn d'abord (`VDP2.sv`, `VDP2_pkg.sv`), puis Mednafen
(`src/ss/vdp2_render.cpp`), puis le manuel corrigé. Si MiSTer et Mednafen concordent ils
l'emportent sur le manuel ; s'ils divergent, MiSTer gagne. Le modèle du banc (`vdp2ref.c`, manuel
puis aligné sur MiSTer, voir `tests/materiel/MISTER.md`) a servi de point de départ.

Ce que l'oracle prend à chacun :

| Sujet | Source retenue | Note |
|---|---|---|
| Composition : pile de trois images, ordre à priorité égale, insertion de la couleur de ligne, gradation, calcul étendu, calcul de couleur, décalage, ombre | MiSTer (`Priority`, `Dots color`, `ExtColorCalc`, `ColorCalc`, `ColorOffset`, `Shadow`) | arrondis entiers de MiSTer, sur 8 bits par composante |
| Données des sprites (types 0 à F, RVB mêlé, ombres normale, MSB, MSB transparente, fenêtre) | MiSTer `SpriteData` | |
| Fenêtres : `WinTest`, fenêtre de sprites active seulement avec SPCTL.SPWINEN, aucune fenêtre en service = jamais actif | MiSTer | Mednafen rend « actif » en ET sans fenêtre : MiSTer l'emporte |
| Fenêtres hors écran | MiSTer (`W0_HIT`) | repris de `vdp2ref` |
| Écrans éteints selon les couleurs et la réduction de NBG0/NBG1 | MiSTer (`N1ON` à `N3ON`, `N0_REDUCE`) | |
| PLSZ = 2 | MiSTer (comme 3) | |
| Calcul de couleur spécial mode 3 sur un point RVB | MiSTer et Mednafen (toujours permis) | Kronos lisait le bit de poids fort du point |
| Haute résolution : pas de calcul étendu ni de gradation, pas de calcul si la deuxième image est en palette en CRAM 1 et 2 | MiSTer | |
| Affichage coupé : fond si BDCLMD, sinon noir | MiSTer et Mednafen | |
| RBG : virgule fixe 16.16, produits tronqués, accumulateurs Xst/Yst/KAy par ligne, RPRCTL sans effet | MiSTer | Mednafen : 10 bits de fraction, RPRCTL ; MiSTer l'emporte |
| Coefficients : lecture par point ou par ligne, banque non réservée = 0, CRAM, mode 2, couleur de ligne | MiSTer `CTData`, Mednafen `SetupRotVars` (concordants) | |
| Coefficient mode 3 (Xp) | manuel et Mednafen | MiSTer décode sans brancher : PROVISOIRE |
| Motif de dépassement (OVPNR) | MiSTer et Mednafen (nom de motif d’un mot complété par PNCNR ; sans effet en bitmap) | |
| Cycles d'accès à la VRAM des NBG et RBG | Mednafen (`TileFetcher::Start`) : banques permises selon CYCxx et RDBS ; motif d'une banque sans accès lu à 0 | banque de noms de motif sans accès : rien d'affiché (MiSTer simulé, scènes « CY » du banc ; Mednafen affiche le motif 0) ; quatrième accès aux motifs en T7 en réduction au quart : non modélisé (MiSTer prend un autre motif) |
| Fenêtres, aucune fenêtre en service en logique ET | MiSTer (jamais actif) | le manuel corrigé et Mednafen disent « tout l'écran actif » : MiSTer l'emporte selon la règle, point à faire trancher par Francois |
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
3. efface au moment où Kronos efface (`VIDCSEraseWriteVdp1`), sur la zone de MiSTer (`ERASE_HIT` :
   X de X1 × 8 inclus à X3 × 8 exclu, en mots ; Y de Y1 à Y3 inclus), et suit l'échange de Kronos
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
et de fond relevés à chaque ligne par `vidcs.c`). `KRONOS_VDP2_COMPOSE=ancienne` (ou
`KRONOS_VDP2_RBG=cpu`) garde l'ancienne composition et l'ancien format.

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
