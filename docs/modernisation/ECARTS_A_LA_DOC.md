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

## Vérifiés sur console, à reproduire dans Kronos

### VDP2 : bitmap RVB 16 bits de NBG0 mal lu avec 6 créneaux NBG0 et 2 créneaux CPU

- **Constaté** : portage Wipeout (`~/workspace/WipeoutSaturn`), Saturn PAL de Francois, 19 décembre
  2026. L'image de chargement (bitmap 512 x 256, RVB 32768 couleurs, banques A0 et A1) sort en
  escalier : les points y sont déplacés par groupes de 4, et une diagonale d'un point à 45° devient
  des paires de tirets de 4 points décalées de 4. Kronos et Mednafen l'affichent proprement.
- **Ce n'est pas la VRAM** : le programme relit la VRAM après l'écriture et la trouve exacte. Le
  défaut est dans la lecture du bitmap par le VDP2 pour l'affichage.
- **Banc** : `WipeoutSaturn/test-iso/wipeout-diag6.iso` (source `src/saturn/diag_ecran.c`, construit
  par `ECRAN_SEUL=ON DEFS_EXTRA=-DDIAG_CYCP make`). Une image photographique puis des diagonales,
  pour 7 réglages de CYCA0/CYCA1 (mêmes valeurs pour A0 et A1). Résultats sur la console (photos de
  Francois) :

  | Réglage | T0-T7 de A0 et A1 | Console |
  |---|---|---|
  | 1 | NBG0 ×4, puis F ×4 | propre |
  | 2 | NBG0 ×8 | propre |
  | 3 | NBG0 ×6, puis E (CPU) ×2 | **escalier** |
  | 4 | NBG0 ×4, puis E ×4 | propre |
  | 5 | NBG0 ×2, puis F ×6 | **escalier** (et colonnes noires sur la photo) |
  | 6 | comme 1, RAMCTL VRAMD = 1 | propre |
  | 7 | comme 1, RAMCTL VRAMD = 0 | propre |

  Codes : 4 = lecture des données de caractère/bitmap de NBG0, E = lecture/écriture CPU, F = sans
  accès. RAMCTL laissé comme libyaul le règle pour les réglages 1 à 5. TVMD : 320 points, PAL,
  essayé en 224, 240 et 256 lignes, avec et sans changement d'horloge (même défaut partout en
  réglage 3).
- **Ce que dit le manuel** (VDP2 corrigé, tableau 3.3) : un bitmap 32768 couleurs non réduit
  demande 4 accès par cycle. Le réglage 5 (2 accès) est donc hors règle et son défaut est attendu.
  Le manuel ne dit pas que 6 accès NBG0 suivis de 2 créneaux CPU cassent l'image (le réglage 2,
  8 accès, est propre). Le paragraphe sur l'accès CPU pendant l'affichage prévient seulement que
  l'image peut être perturbée selon le moment de l'accès.
- **À reproduire** : dans le réglage 3, les données affichées sont décalées par groupes de 4 points
  (une lecture de bitmap = 4 points en 16 bits). Hypothèse à vérifier contre le cœur MiSTer : le
  VDP2 n'utilise pour le bitmap que 4 créneaux, et un créneau NBG0 surnuméraire placé après le 4e,
  suivi d'un créneau CPU, décale l'ordre des lectures d'un groupe. Le réglage 5 doit aussi casser
  l'image. Le portage utilise maintenant le réglage 4.

### Carte MPEG (Video CD Card MK-80310, PAL) : onze écarts relevés avec la démo des effets

- **Constaté** : console PAL de Francois avec la carte MK-80310, disque `tests/mpeg/disques/effets-pal`
  (programme `tests/mpeg/rom/effets.c`, diagnostic à l'écran), 17 au 19 décembre 2026. Détail, valeurs
  brutes et photos décrites : `docs/modernisation/MPEG_LOGICIELS.md`, « Relevés sur console PAL » ;
  historique des disques : `tests/mpeg/disques/LISEZMOI.md`. Kronos affichait la vidéo à chaque
  étape où la console échouait.

  | # | Point | Doc Sega (ou silence) | Console | Kronos |
  |---|---|---|---|---|
  | 1 | Balayage de `94H` | CDC MPEG part : bit 1 = PAL, bit 0 = non entrelacé, sans restriction | la MK-80310 (code SH-1 v2) **rejette un balayage NTSC** ; les cartes NTSC (v1) rejettent le PAL (RE `mpeg-firmware-revisions.md`) | accepte tout ; `KRONOS_MPEG_VERSION=1/2` (outil) applique le contrôle |
  | 2 | Réglages `40H`-`48H`, `30H` | réponse puis ESEL, sans plus | exécutés plus tard par des tâches ; un `48H` en retard défait les filtres et débranche le lecteur (31H = FFH, 43H/45H relus à 0) ; WAIT = non exécuté | appliqués immédiatement |
  | 3 | Multiplexage du flux | « taille du tampon STD : données à avoir reçu avant la lecture » ; transfert auto à STD + 16 Ko ; 2296 / 2279 octets par secteur (ST-129) | flux sans taille P-STD (ffmpeg) : vidéo en reprise, VDERR ; **charge vidéo impaire** dans un paquet : flux décalé d'un octet, refusé (transfert par mots de 16 bits) | pl_mpeg décode tout |
  | 4 | Écran externe et CHCTLA | VDP2 table 2.2 : réglages de NBG1 utilisés pour l'écran externe | NBG1 à 16 couleurs (CHCTLA = 0) : bruit coloré ; 32 768 couleurs (3000H) : image juste | image juste quel que soit CHCTLA |
  | 5 | DASEL (EXTEN bit 1) | écran externe dans toute la zone standard | bandes de la couleur de fond en haut et en bas en PAL, comme le lecteur de la MK-80310 (EXTEN = 0003H) | ignoré |
  | 6 | `A5H` et MPEGRGB (sortie hôte) | CDC MPEG part : nombre de mots à lire | la carte annonce en CR3 une **largeur double** (01E0H pour 240 points, compte F000H) et rend deux mots par point ; lire un mot sur deux (vérifié : copies vers le VDP1 justes) | largeur et hauteur de la fenêtre, un mot par point, CR3 = 0A00H |
  | 7 | Indicateurs de 91H | — | VDERR, ADERR, ASERR apparaissent même avec un flux réel qui joue | jamais |
  | 8 | `A8H` (écriture d'image) | CDC MPEG part : trois partitions Y, Cr, Cb vers le banc | **ne finit que si chaque partition contient au moins un secteur de plus que nécessaire** (sinon reste en cours, sans MPED, et fait rejeter les commandes suivantes, A7H-AAH : FFH) ; format Y de W × H octets, Cr et Cb séparés, identique à ce que relit `A7H` (motifs relus exacts) ; secteurs pris retirés de la partition, mode d'effacement 0 compris | corrigé (branche `mpeg-copies`) : un secteur n'est pris que si un autre le suit, et il est retiré |
  | 9 | `AAH` (tampon de secteurs) | partition, premier secteur, premier secteur MPEG, nombre | **n'aboutit qu'avec 1 secteur** : avec 2 ou 3, consomme tout puis reste en cours (A9H suivant rejeté) ; `AAH` puis `A9H` d'un secteur : données relues exactes | corrigé (branche `mpeg-copies`) : plusieurs secteurs pris puis travail resté en cours, comme la console |
  | 10 | `A7H` et place dans le tampon du bloc CD | — | `A7H` d'une image 352 × 240 (42 + 11 + 11 secteurs) **s'arrête à 34 secteurs de Y** quand la lecture de la vidéo continue de remplir les partitions 0 et 1 (plus de place) : pas de MPED, Cr et Cb jamais livrés ; disque mis en pause et tampon vidé, les quatre bancs se lisent en entier | attend une place libre dans le tampon (pas de MPED tant qu'il est plein) |
  | 11 | Transferts de données (`63H`, `64H`, `06H`) | — | une lecture `63H` lancée juste après un long transfert (42 secteurs) est **non exécutée** (WAIT) tant que la fin du précédent (`06H`, EHST) n'est pas close : la partition garde ses secteurs, lus à zéro ; renvoyer la commande et attendre EHST | corrigé (branche `mpeg-copies`) : 61H, 63H, 64H répondent WAIT tant que le transfert est ouvert puis jusqu'à EHST (fin par la tâche 12, RE `data-transfer.md`) |

- **Disque de test court** (points 10 et 11) : `tests/mpeg/disques/test-a7-pal` (`effets.c` compilé avec
  `-DTEST_A7`, `SOURCE=motif` : Y = 16 + numéro de ligne, Cb gauche/droite, Cr haut/bas) ; sur console,
  les quatre bancs reviennent justes une fois ces deux points réglés : Y en lignes successives (pas de
  trames séparées), Cr et Cb à demi-résolution.
- **Mesure des copies** (points 8 et 9) : disque `tests/mpeg/disques/formats-pal` (programme
  `tests/mpeg/rom/formats.c`, versions 1 à 3, photos de Francois du 19 décembre). Mesure 1 : A8H 64 × 32
  avec un secteur par plan, en cours (Cr consommé, Y et Cb non) ; mesure 2 : Y 1/2/4 secteurs, chrominance
  1/1/2 : seul Y 4, C 2 finit (consomme Y 2, Cr 1, Cb 1) ; mesure 3 : 2 secteurs par plan, finit, consomme 1
  par plan, relecture A7H exacte (Y, Cr A0-AF, Cb 50-5F), fenêtre 64 × 64 relue : 2e moitié nulle.
  La règle exacte de consommation reste à préciser (2 secteurs de Y consommés dans la mesure 2).
- **À reproduire dans Kronos** : la liste et les fichiers à toucher sont dans `MPEG_LOGICIELS.md`,
  « À corriger dans Kronos » (fil « Corriger l'émulation de la carte MPEG »).
- **Reproduit dans Kronos** (19 décembre, branche `mpeg-console`) : écarts 1, 2, 3, 4, 6 et 7 (tableau
  et emplacements dans `MPEG_LOGICIELS.md`, « À corriger dans Kronos ») ; l'écart 5 (DASEL) reste à
  faire, Kronos ne rendant pas la zone hors de l'affichage réglé.
  Écarts 8, 9 et 11 reproduits le 19 décembre (branche `mpeg-copies`), le 10 l'était déjà ; vérifiés par
  `tests/mpeg/lancer.sh` (section « CARTE MPEG : COPIES » et « CDB 06H »). Ce qu'un programme doit faire
  pour marcher sur console : `CARTE_MPEG_GUIDE.md`.

## Tranchés par le cœur MiSTer et Mednafen

Règle de Francois (5 décembre 2026) : quand le cœur MiSTer et Mednafen s'accordent contre le
manuel, ils l'emportent ; s'ils divergent, MiSTer prime. Chaque entrée porte un commentaire
« ÉCART À LA DOC » ou la source dans le code.

Règle de Francois (6 décembre 2026, 19 h 33 UTC), qui remplace la précédente là où le manuel corrigé
est clair : le manuel prime ; si MiSTer et Mednafen divergent, on suit le manuel. Écart MiSTer non
suivi à ce titre : réduction au quart des NBG en 16 couleurs (MiSTer donne à la 3e cellule de chaque
groupe de 8 points les attributs de la 2e, probablement une erreur de `VDP2.sv` ; voir
`tests/materiel/MISTER.md`).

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

### SMPC : valeur de OREG8 d'INTBACK

- **Manuel** : code de cartouche. **Implémenté** : 1, valeur du SMPC du cœur MiSTer simulé
  (Mednafen rend 0 avec un « TODO ») : MiSTer prime.

## SCSP : bus de la mémoire du son (branche `m68k-bus`, décembre 2026)

- **Fin des lectures du générateur** : le manuel (ST-077-R2, 3.2) dit que le générateur ne lit plus
  la mémoire quand l'enveloppe est à l'atténuation maximale (3FFH). MiSTer (SCSP.sv, `ALLOW`) et
  Mednafen (scsp.inc, `WFAllowAccess`) arrêtent dès 3C0H : d'accord entre eux contre le manuel,
  ils font foi. Code : `snd_occupation` (scsp.c).
- **Rafraîchissement** : le manuel demande deux cycles libres par échantillon (126 cycles laissés
  aux autres) ; MiSTer n'en réserve pas, Mednafen ne modélise pas la mémoire : le manuel fait foi.
  Leur place n'est pas documentée : les deux premiers cycles libres de chaque échantillon
  (PROVISOIRE). Code : `charge` (scspbus.c).
- **Lecture du 68000 reprise après un cycle du port des registres** : comportement de SCSP.sv
  seul (le manuel ne décrit pas les cycles du 68000) ; suivi. Code : `decide_memoire` (scspbus.c).
