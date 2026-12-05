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
