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
| Cycles d'accès à la VRAM des NBG et RBG | Mednafen (`TileFetcher::Start`) | MiSTer lit au cycle : PROVISOIRE, à confronter à `vdp2sim` |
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
  moment ; la dernière rangée reprend l'état de la dernière ligne. C'est la convention du rendu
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

**Mode B (à brancher quand `vdp1-exact` sera fusionnée)** : la branche `vdp1-exact` a un port C
vérifié de l'automate de tracé de MiSTer (`sys/vdp1/src/vdp1_exact.c`) et des crochets dans
`vdp1.c` (`g_v1x_cmd_hook`, `g_v1x_ligne_hook`) qui rendent chaque ligne tracée sous forme d'un
enregistrement (`V1xCmd`, `V1xLigne`). Le mode B n'écrit aucun tracé : il tient deux tampons de
131 072 mots sur le processeur et

1. trace chaque ligne reçue par les crochets dans son tampon de tracé avec `v1x_tracer_ligne(c, l,
   &mem, perime, NULL, NULL, NULL)` (le même code que le modèle de référence du banc
   `tests/vdp1`), au moment où le marcheur la rend (dans le fil des SH-2, donc avec la VRAM du
   VDP1 de cet instant, comme MiSTer) ;
2. reproduit l'effacement et l'échange des tampons (`VIDCSEraseWriteVdp1`,
   `VIDCSFrameChangeVdp1`) et les écritures du processeur dans le tampon ;
3. fournit à l'oracle les points de chaque rangée d'après la disposition matérielle du tampon
   (mot `y × 512 + x` en 16 bits ; octet `y × 1024 + x` en 8 bits haute résolution, octet `2x` en
   8 bits basse résolution ; une seule trame en double entrelacement ; rotation 8 bits par les
   paramètres A de la ligne).

Ce qui dépend de `vdp1-exact` : `vdp1_exact.h` (types `V1xCmd`, `V1xLigne`, `V1xMemoire`,
fonction `v1x_tracer_ligne`), les crochets `g_v1x_*` de `vdp1.c`. Rien dans l'oracle du VDP2 ne
change : seul `vk_oracle.c` gagne une source de points.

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
