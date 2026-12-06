# Écarts à la doc

Comportements implémentés dans Kronos qui s'écartent des manuels Sega corrigés (VDP1
« ST-013-R3 Fixed v1.0 », VDP2 « ST-058-R2 Fixed v1.0 », Kronos Team Fixes), ou que ces
manuels ne décrivent pas. Le banc matériel (`tests/materiel`) suit la doc ; quand un jeu
montre autre chose, c'est le jeu qui fait foi et l'écart est noté ici.

## Vérifiés en jeu

Chaque entrée dit : le jeu et la scène, le contexte (réglages relevés), le comportement
implémenté, et où est l'écart à la doc.

### Sonic R : fenêtre de sprites activée sur un écran alors que SPWINEN = 0

- **Jeu et scène** : Sonic R (Europe), écran de course, image 4000 de la campagne
  `frontend/test/jeux.sh` (36 jeux). L'eau passe par RBG0 (déduit : sans RBG0, elle montre un
  reflet net du décor) ;
  sur la console, les reflets du décor y sont estompés et l'herbe reste visible à gauche
  (constaté par Francois sur le vrai jeu, 5 décembre 2026).
- **Contexte** : WCTLC = 00A0H, soit pour RBG0 : R0LOG = 1 (ET), R0SWE = 1 (fenêtre de sprites
  utilisée), R0SWA = 0 (zone active à l'intérieur), W0 et W1 non utilisées. SPCTL = 0320H :
  SPWINEN = 0, aucune fenêtre de sprites n'est produite.
- **Comportement implémenté** : un écran dont le bit xxSWE vaut 1 compte la fenêtre de
  sprites parmi ses fenêtres utilisées, même quand SPWINEN = 0 ; elle est alors vide (aucun
  point à l'intérieur). Ici : ET d'une seule fenêtre vide, zone active à l'intérieur, donc
  aucun point transparent ; RBG0 reste affiché. Code : `inSpriteWindow` et `inWindow` dans
  le shader de composition commun OpenGL/Vulkan (`opengl/common/src/common_glshader.c`).
- **Où est l'écart** : le manuel VDP2 (registre SPCTL, bit SPWINEN) dit que SPWINEN = 0
  « n'utilise pas la fenêtre de sprites », et (registres WCTL, bit xxLOG) que lorsque les bits
  d'activation de W0, W1 et SW sont tous à 0, la logique ET rend tout l'écran zone active.
  Lu ensemble, SPWINEN = 0 retirerait la fenêtre de sprites ; RBG0 n'aurait alors plus
  aucune fenêtre, et en ET tout l'écran deviendrait transparent. C'est ce que faisait Kronos
  du 4 au 5 décembre 2026 (commit a1ee35c46) : l'eau disparaissait et laissait voir le décor
  derrière, comme un reflet net. Le jeu montre que la console ne retire pas la fenêtre :
  xxSWE = 1 suffit à la compter, et SPWINEN = 0 ne fait que la vider. Le manuel ne décrit pas
  cette combinaison.
- **Non vérifié** : SPWINEN = 0 avec xxSWA = 1 (zone active à l'extérieur d'une fenêtre vide,
  donc tout l'écran transparent en OU comme en ET). Kronos applique la même règle ; aucun jeu
  de la campagne ne l'utilise à notre connaissance.

## Tranchés par le cœur MiSTer et Mednafen

Règle de Francois (5 décembre 2026) : quand le cœur MiSTer et Mednafen s'accordent contre le
manuel, ils l'emportent ; s'ils divergent, MiSTer prime. Chaque entrée porte un commentaire
« ÉCART À LA DOC » ou la source dans le code.

### VDP1 : code transparent en mode RVB

- **Manuel** (VDP1, table des codes transparents) : en RVB (mode de couleur 5), seul 0000H est
  transparent quand SPD = 0.
- **Implémenté** : tout point dont le bit 15 est nul est transparent quand SPD = 0, que ECD
  vaille 0 ou 1 ; le code de fin reste 7FFFH. Code : `vdp1_prog_compute.h`, mode 5 de `getColor`.
- **Sources** : cœur MiSTer, `VDP1_pkg.sv`, `GetPattern` (`TP = ~DATA[15]`) ; Mednafen, `vdp1.cpp`,
  `TexFetch`. Le banc matériel le vérifie par `V1 NORMAUX` (attendu du VDP1 de MiSTer simulé).

### VDP2 : fenêtres aux coordonnées hors de l'écran

- **Manuel** : ne décrit pas ces cas.
- **Implémenté** (`Vdp2WindowLine`, `vidcs.c`) : début horizontal >= 360H = depuis le bord
  gauche ; fin >= 360H ou égale à 2ECH = pas de fenêtre sur la ligne ; fin verticale de F0H (100H
  en 240 ou 256 lignes) à 1EDH = toutes les lignes, hors double densité ; début vertical 1FEH ou
  fin >= 1FEH = aucune ligne.
- **Sources** : cœur MiSTer, `VDP2.sv`, `W0_HIT` et `W1_HIT`. Mednafen a la même idée avec un
  seuil de 380H (marqué « kludge » dans son code) : MiSTer prime.

### VDP2 : réduction au quart des NBG en 16 couleurs

- **Manuel** (5.2) : coordonnée = incrément × compteur + défilement, rien d'autre. Mednafen fait de même.
- **Implémenté** (`vk_nbg.c`, shader NBG, `qj`) : dans chaque groupe de 8 points d'écran, la cellule
  j = 2 (comptée depuis la cellule du premier point du groupe) prend la palette, le retournement
  horizontal, la priorité et le calcul de couleur du nom de motif de la cellule j = 1 ; sur NBG1, la
  cellule j = 3 n'est pas affichée.
- **Sources** : cœur MiSTer, `VDP2.sv` 2336 (places 0, 4, 2, 6 des noms de motif) et 2501-2504 / 2401-2405
  (attributs pris à la place 4). Probablement une erreur d'indice de MiSTer (code partagé avec la
  réduction à la moitié en 256 couleurs) ; Mednafen suit le manuel. Aligné sur MiSTer (Francois, 6 décembre 2026 : « ok aligne sur mister »).
  Banc : 8 scènes `Z Nx 016C X400 Y400` et `X2AB Y7FF`.

### SMPC : valeur de OREG8 d'INTBACK

- **Manuel** : code de cartouche. **Implémenté** : 1, valeur du SMPC du cœur MiSTer simulé
  (Mednafen rend 0 avec un « TODO ») : MiSTer prime.
