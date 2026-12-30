# État de la modernisation

Dernière mise à jour : 17 décembre 2026.

## Fait

- Clone propre de FCare/Kronos (`extui-align`), branche `modernisation`, remotes `github`
  (lecture seule) et `caronboulme`.
- La branche ne compilait pas : `vidcs.c` ramené avant le commit 1d32cadb1, qui utilise des
  champs jamais déclarés (`Vdp1.userclipMode`, `vdp2draw_struct.bitmap_base`,
  `bitmap_wrap_size`). **À reprendre** quand le reste de ce travail sera retrouvé.
- Cœur libretro construit sous Linux (`make generate-files` d'abord : la génération du 68000
  n'est pas une dépendance du Makefile et une compilation parallèle échoue sans elle).

- **Frontal de test** `frontend/test/mimas_run.cpp` (`mimas-run`) : charge le cœur libretro,
  contexte OpenGL 4.3 hors écran (EGL sans surface), N images, Start pressé à intervalles,
  captures PPM, empreinte de la dernière image. Trois exécutions identiques donnent la même
  empreinte : le Mimas actuel est déterministe sur cet essai.
- **Tableau de référence** `frontend/test/reference.sh <sortie> [images]` : huit jeux en
  parallèle (environ 2 minutes pour 6000 images), planche et empreintes.

- **Hôte libretro commun** `frontend/host/libretro_host.{h,cpp}` : chargement du cœur, services,
  tampon d'image OpenGL hors écran, manettes, son, options. Il déclare la manette numérique sur
  les ports 1 et 2 (`retro_set_controller_port_device`) : sans cela le cœur ignorait les
  boutons. Start fait maintenant sortir des écrans titre.
- **Interface autonome** `frontend/app` (exécutable `mimas`) : SDL3 et Dear ImGui téléchargés
  et compilés par CMake. Menus Fichier (ouvrir, récents), Émulation (pause, réinitialiser,
  arrêter), Affichage (plein écran, échelle entière, images par seconde), Réglages (BIOS,
  cœur), Son (volume 0-100 %, Ctrl+M pour couper, mémorisés : clés `volume`, `mute` ; aussi dans la fenêtre des réglages), glisser-déposer
  d'un disque, clavier et manettes, son par flux SDL. Le volume est le gain du flux SDL
  (`SDL_SetAudioStreamGain`) : le SCSP et la copie `MIMAS_WAV`, prise avant, n'en voient rien. Réglages dans
  `~/.config/mimas/mimas.ini` ; le BIOS est lié (pas copié) dans `~/.config/mimas/system`.
  Latence d'entrée mesurée le 7 décembre 2026 (`docs/modernisation/LATENCE.md`, outil
  `MIMAS_LATENCE`) : 1,6 à 2,4 images de plus que la console en MAILBOX, machine calme (estimé).
  Sondage tardif des manettes (à chaque INTBACK) et réglage `presentation` (auto = FIFO sur écran
  au moins 1,5 fois plus rapide que l'émulation), branche `latence-manettes`.
  Vérifié sur Sega Rally (capture après 1500 images).
  - **Manettes** (`frontend/app/input.{h,cpp}`, fenêtre `input_ui.cpp`, 5 décembre 2026) :
    manettes reconnues par l'API gamepad de SDL, branchées et débranchées à chaud (message dans
    la barre de menus). Une manette en place garde son port quand l'autre est débranchée ; on
    peut choisir la manette de chaque joueur (retenue par son identifiant SDL) ou « aucune ».
    Réglages > Manettes et clavier : pour chaque bouton Saturn, deux commandes de manette
    (bouton ou demi-axe) et une touche, saisies en les actionnant ; le nom du bouton s'allume
    quand il est tenu. Périphérique par port : manette numérique, manette 3D (stick gauche et
    gâchettes analogiques, zone morte réglable) ou rien ; l'hôte sait maintenant servir
    `RETRO_DEVICE_ANALOG` et changer de périphérique en cours de jeu. Tout est dans
    `mimas.ini` (clés `input.*`) ; un `gamecontrollerdb.txt` posé dans `~/.config/mimas`
    est chargé au démarrage pour les manettes que SDL ne connaît pas. `mimas --manettes`
    ouvre la fenêtre au démarrage.
    Test sans fenêtre ni matériel : `test-manettes` (manettes virtuelles de SDL, 43
    vérifications). **Non vérifié** : aucune vraie manette n'était branchée sur la machine ;
    la manette 3D n'a pas été essayée dans un jeu qui s'en sert (Nights), seul le démarrage
    de VF2 avec ce périphérique a été lancé.
  - Pas de synchronisation verticale : sur ce bureau, une fenêtre non visible bloquait
    l'échange d'images plusieurs secondes. Le rythme vient de l'horloge (`SDL_DelayPrecise`).
  - Repli sur X11 quand la session Wayland n'annonce aucun écran à SDL.
  - `mimas --capture N fichier.ppm <disque>` : capture la fenêtre après N images et quitte.

- **Build unique** : `CMakeLists.txt` à la racine, qui construit le cœur
  (`yabause/src/libretro/CMakeLists.txt`, mêmes sources et options que le Makefile libretro) et
  les frontaux. Le cœur construit par CMake donne la même empreinte que celui du Makefile.
  Le Makefile et `jni/` restent pour RetroArch et le buildbot libretro : une source ajoutée
  d'un côté doit l'être de l'autre.
- **Supprimé (étape 3)** : ports Qt et Linux, traductions Qt (`l10n`), README des anciens ports,
  ancien build CMake (`yabause/CMakeLists.txt`, `src/CMakeLists.txt`, `CMake/`, `CMakeTests/`,
  `config.h.in`), pilotes son et manette propres aux ports (SDL, OpenAL, DirectX, Mac, WAV,
  joystick Linux), SH-2 « simple » qui n'était plus compilé, intégrations continues GitHub,
  Travis et AppVeyor (elles construisaient les ports Qt).

## Tableau de référence (6000 images, Start toutes les 300 images)

Planche de l'étape 3 : `/home/francois/workspace/mimas-deps/captures/reference-etape3.png`
(hors dépôt). Empreintes : `docs/modernisation/empreintes-reference.txt`. Une empreinte qui
change n'est pas forcément une régression : comparer les planches.

| Jeu | Résultat |
|---|---|
| NiGHTS into Dreams | menu de sauvegarde, niveau Spring Valley, démonstration en jeu |
| Daytona USA | titre, menu de sélection de mode |
| Guardian Heroes | logo puis **écran noir** : à examiner (sans pression de Start, l'introduction défilait) |
| Virtua Fighter 2 | titre, combats de démonstration |
| Sega Rally | menus, départ de course, course |
| Virtual Hydlide | écran titre, menu principal |
| Alone in the Dark | titre, menu de début de partie |
| 3D Baseball | titre, chargement, match |

- **Vulkan, infrastructure (étape 4, jalon 1)** :
  - Interface entre émulation et rendu isolée : la table `VIDCore` plus 8 fonctions appelées
    par `sys/vdp1` et `sys/vdp2` (`getVDP1WriteFramebuffer`, `syncVDP2ColorLine`, ...). Elles
    passent par `core/video/renderer.c`, qui aiguille vers `gl_*` (OpenGL) ou `vk_*` (Vulkan).
    L'émulation lit aussi directement des champs de `_Ygl` (`drawframe`, `FBDirty`,
    `colorRamIndex`...) : en Vulkan, la structure est allouée sans objets OpenGL (PROVISOIRE,
    à séparer en un état partagé propre).
  - Cœur : si le frontal préfère Vulkan (`RETRO_ENVIRONMENT_GET_PREFERRED_HW_RENDER`), contexte
    `RETRO_HW_CONTEXT_VULKAN` ; `core/video/vulkan/vk_core.c` (volk, outils, GLSL vers SPIR-V
    par glslang) ; `vidvk.c`, cœur vidéo Vulkan qui présente une mire calculée en compute.
    Le reste de l'émulation tourne normalement derrière.
  - `HAVE_VULKAN` : défini par le build CMake (volk et glslang téléchargés). Le Makefile
    libretro construit sans Vulkan (À FAIRE).
  - Hôte libretro et `mimas-run --vulkan` (instance sans fenêtre, relecture de l'image).
  - Vérifié : mire présentée en Vulkan ; en OpenGL, empreinte inchangée (cœur CMake et Makefile).

- **Interface autonome en Vulkan** : `mimas --vulkan` (ou `renderer=vulkan` dans
  `mimas.ini`) ouvre une fenêtre Vulkan (SDL3 + ImGui Vulkan, présentation MAILBOX ou
  IMMEDIATE pour ne pas bloquer) et partage son périphérique avec le cœur. Depuis le jalon 5,
  Vulkan est le rendu par défaut de l'interface (`renderer=opengl` dans `mimas.ini` ou `--gl`
  pour revenir à OpenGL). La texture de l'image du cœur est reconstruite quand la taille de
  l'image change (le cœur recrée alors son image et la nouvelle vue peut reprendre la valeur
  de l'ancienne : écran noir avant cette correction).
- Le cœur présente en Vulkan une image à la taille exacte de l'image Saturn (convention
  RetroArch : l'image est échantillonnée en entier).

- **Partie commune OpenGL/Vulkan** : `core/video/common/ygl_quads.c` reçoit, extraits de
  `commongl.c` sans changement de logique, l'allocation dans l'atlas du VDP2 et la construction
  des listes de quadrilatères (`YglQuad*`, `YglCachedQuad*`, `YglQuadRbg0`, `YglGetProgram`).
  Les deux seules opérations propres au rendu passent par `g_ygl_backend`
  (`core/video/common/ygl_backend.h`) : agrandir l'atlas, changer de programme de tracé.
- **(Résolu à l'étape 5, voir plus bas) Mimas n'était pas déterministe sous charge** : Virtua Fighter 2 et Guardian Heroes donnent
  des images différentes selon le nombre de jeux lancés en même temps (trois exécutions
  identiques en parallèle donnent la même empreinte, mais huit jeux en parallèle une autre).
  Guardian Heroes atteint le niveau 1 dans une exécution et reste sur un écran noir dans une
  autre : c'est l'écran noir noté à l'étape 3. Les fils d'exécution du cœur (son, VDP1,
  tracé des cellules) dépendent du temps réel. À traiter à l'étape de la chronologie ; d'ici
  là, pour ces deux jeux, comparer les planches et pas les empreintes.

- **Vulkan, jalon 2 : `vidcs.c` compilé une seconde fois** (`core/video/vulkan/vidcs_vk.c`).
  `vk_rename.h` renomme ses symboles globaux et ceux du socle en `vk_*` (`_Ygl` reste partagé) ;
  `MIMAS_VK_BUILD` garde les deux appels OpenGL de `vidcs.c`. Le socle Vulkan
  `core/video/vulkan/vk_backend.c` remplace commongl.c/yglcs.c : atlas en mémoire processeur
  transféré à chaque image (lignes utilisées), CRAM par ligne et table de lignes en tampons de
  stockage, un passage de rendu par plan NBG avec les mêmes quadrilatères et la même lecture de
  couleur (directe ou CRAM) que les shaders OpenGL. `vidvk.c` ne garde que la recopie de la CRAM ;
  la mire a disparu, `VIDVK` est la table `vk_VIDCS`.
  - Vérifié : les plans NBG s'affichent en Vulkan (logo SEGA, titres de Guardian Heroes, Virtual
    Hydlide, Daytona, menus de NiGHTS) ; empreinte OpenGL de VF2 inchangée.
- **Vulkan, jalon 3 : composition complète.** Le programme de composition est le même
  qu'en OpenGL : `getVDP2DrawCode` (common_glshader.c) donne ses morceaux GLSL, le Vulkan
  ne change que l'en-tête (uniformes en bloc std140, liaisons explicites ; `kComposeHeader`
  dans `vk_backend.c`). Un pipeline par variante, créé au premier usage. Mêmes données par
  ligne qu'OpenGL : registres VDP2 (`YglFillVdp2Reg`, extrait de `YglUpdateVdp2Reg`),
  fenêtres, CRAM et table de lignes, décalage de couleur, couleur de ligne, écran de fond.
  Ressources par image en vol (tampon de commandes, transferts, sommets, uniformes,
  descripteurs) selon l'index de synchronisation du frontal.
  - Vérifié : BIOS et écran de licence SEGA identiques au pixel près à OpenGL (Guardian
    Heroes, image 600) ; à l'image 300 seuls diffèrent les éclats du BIOS, tracés par le VDP1.
    Empreinte OpenGL de VF2 inchangée.
  - PROVISOIRE : pas d'agrandissement interne ni de filtre de sortie ; tampon de sommets de
    32 Mo par image ; toutes les données par ligne et l'atlas utilisé recopiés à chaque image
    (environ 4,5 Mo).
- **Vulkan, jalon 4 : VDP1.** `vdp1_compute.c` est compilé deux fois comme `vidcs.c`
  (`vulkan/vdp1_compute_vk.c`) : découpage des commandes en lignes et choix des programmes
  communs ; ses parties OpenGL sont isolées derrière cinq fonctions (`vdp1_backend_init`,
  `vdp1_prepare_program`, `vdp1_upload_ram`, `vdp1_dispatch_lines`, `vdp1_dispatch_cmd`) plus
  start/end, effacement, écriture, relecture. Le Vulkan (`vulkan/vk_vdp1.c`) reprend les mêmes
  programmes GLSL ; seuls les uniformes deviennent des constantes poussées
  (`vdp1_shader_uniforms.h`, macros par rendu, texte OpenGL inchangé). Le tracé est enregistré
  en lots soumis à la fin de l'image, à une relecture par le processeur ou quand la tranche
  d'anneau du lot est pleine.
  - Vérifié (3000 images, Start toutes les 300) : Daytona, Guardian Heroes, Virtual Hydlide,
    Alone in the Dark et 3D Baseball ont la même empreinte en Vulkan qu'en OpenGL ; NiGHTS,
    Virtua Fighter 2 et Sega Rally diffèrent par les plans de rotation (RBG), pas encore
    portés (fond du menu de Sega Rally absent). Empreinte OpenGL de VF2 inchangée ; le build
    Makefile compile toujours.
  - PROVISOIRE : un tracé VDP1 soumis après le rendu d'une image mais avant que le frontal
    soumette la composition passerait devant elle (sans effet tant que la composition lit le
    tampon d'affichage et le VDP1 le tampon de tracé).

- **Vulkan, jalon 5 : plans de rotation (RBG).** `rbg_compute.cpp` est compilé deux fois
  (`vulkan/rbg_compute_vk.cpp`, classe renommée `vk_RBGGenerator`) ; ses appels OpenGL sont
  isolés (`#ifdef MIMAS_VK_BUILD`), la partie Vulkan est `vulkan/vk_rbg.c` : mêmes programmes
  compute, créés au premier usage, données de chaque calcul dans l'anneau du VDP1 (décalages
  dynamiques), VRAM en mémoire de la carte. La partie commune appelle le générateur par
  `g_ygl_backend.rbg_update`. Les plans RBG sont tracés avec les mêmes quadrilatères en lisant
  l'image calculée ; les coefficients de couleur de ligne des RBG passent à la composition.
  - Vérifié : fond du menu de Sega Rally, sol de Virtua Fighter 2, NiGHTS. Hors images de
    transition, les seuls écarts avec OpenGL sont des décalages de moins d'un point dans le
    sol de VF2 et le fond de Sega Rally (arrondis flottants du calcul RBG, compilateur GLSL
    d'OpenGL contre SPIR-V) et 1/255 sur certaines images de fondu. OpenGL lui-même varie
    d'une exécution à l'autre sur ces images de transition (voir non-déterminisme).
  - PROVISOIRE : les programmes RBG gardent leurs numéros après une remise à zéro du contexte
    Vulkan (sources conservées, pipelines recréés) ; non essayé.

- **Vulkan, jalon 6 : agrandissement interne.** `YglChangeResolution` Vulkan reprend le calcul
  d'OpenGL (2X, 4X, natif d'après la fenêtre) ; plans NBG à la taille de l'image Saturn, plans
  RBG, VDP1 et composition à la taille agrandie (voie VDP1 « upscale »). Un point-virgule
  superflu dans `vdp1_prog_compute_upscale.h` (refusé par glslang, toléré par OpenGL) est retiré.
  Une compilation de shader ratée n'est plus retentée à chaque tracé.
  - Vérifié : en 2X, Guardian Heroes et Virtua Fighter 2 (1408x896) ont la même empreinte en
    Vulkan qu'en OpenGL après 2000 images ; en 4X, Guardian Heroes (1280x896) aussi. Sega Rally
    en 2X : l'empreinte Vulkan égale celle d'une des exécutions OpenGL (OpenGL varie d'une
    exécution à l'autre sur ce jeu).
  - `MIMAS_VK_TRACE=1` écrit les recréations de cibles et de tampons VDP1.

- **Vulkan, jalon 7 : filtres de sortie.** Les filtres de désentrelacement de
  `YglBlitFramebuffer` (option libretro « Deinterlace Filter » : adaptatif, bob) passent en
  Vulkan avec le même texte GLSL (`ogl_shader.c`, rendu visible) ; deux macros font lire la
  même ligne qu'OpenGL malgré l'origine en haut de Vulkan. Comme en OpenGL, le filtre ne
  s'applique qu'en mode entrelacé.
  - Vérifié : VF2 (704x448 entrelacé), filtres adaptatif et bob, même empreinte qu'OpenGL ;
    options maillage amélioré et bandes améliorées sur Sega Rally, même empreinte qu'OpenGL.
  - Lignes de balayage et agrandisseurs (hq4x, 4xBRZ, 6xBRZ) : faits ensuite (9faa781f6, voir
    « Filtres de l'ancienne interface » plus bas) ; bilinéaire et bicubique : faits le 6 décembre
    (branche `filtres-reductions`, voir le même paragraphe).

- **Étape 5, déterminisme.** Deux causes trouvées :
  - le 68000 et le SCSP tournaient dans leur propre fil (`ScspAsynMainCpu`), une image entière
    en parallèle des SH-2 avec un seul rendez-vous par image : les accès des SH-2 à la mémoire
    son et au SCSP faisaient la course avec le 68000. Mode synchrone par défaut
    (`g_scsp_sync`, `ScspSyncRun`) : même travail par échantillon (256 cycles du 68000 puis le
    SCSP, fin d'image après `framecnt` cycles), mais exécuté par la boucle principale, au
    prorata de chaque tranche (déciligne) des SH-2. L'ancien fil reste disponible pour
    comparaison avec `MIMAS_SCSP_THREAD=1`. PROVISOIRE : l'entrelacement à la déciligne
    n'est pas encore au cycle ; c'est l'objet de la suite de l'étape 5.
  - l'horloge de la Saturn démarrait à l'heure réelle (`time(NULL)`) : deux exécutions ne
    voyaient pas la même date. `MIMAS_RTC` (secondes depuis 1970) la fixe ; `reference.sh`
    la règle au 1er janvier 1999. L'horloge avance ensuite avec les images (déjà le cas).
  - Vérifié : `frontend/test/determinisme.sh` (référence lancée deux fois, huit jeux en même
    temps) donne les mêmes empreintes pour les huit jeux. Guardian Heroes atteint toujours le
    niveau 1, Sega Rally la course. En Vulkan, sept jeux ont la même empreinte qu'en OpenGL ;
    NiGHTS diffère de quelques points (arrondis d'un shader VDP1).
  - Le fil de tracé des cellules du VDP2 (`Vdp2DrawCell_in_async`) ne change rien au
    déroulement (il ne fait que préparer l'image) ; laissé tel quel.

- **Filtres de l'ancienne interface (demande de Francois) : hq4x, 4xBRZ, 6xBRZ, lignes de
  balayage**, en Vulkan, avec les mêmes shaders qu'OpenGL : leurs déclarations (uniformes,
  entrées et sorties) passent par `upscale_shader_decl.h`, une variante par rendu, texte
  OpenGL inchangé. Option du cœur `mimas_upscale_filter` (none, hq4x, 4xbrz, 6xbrz) et valeur
  « Scanlines » (6) de `mimas_video_filter_type` ; menu Affichage de l'interface
  (Agrandissement, Filtre de sortie), gardés dans `mimas.ini`. Le cœur présente alors une
  image agrandie (4x ou 6x ; 2x pour les lignes de balayage hors entrelacé, sinon elles ne se
  voient pas) et donne cette taille au frontal (`vk_output_size`). Les passes plein écran
  s'enchaînent avec des dépendances de sous-passe explicites.
  - Vérifié (sur llvmpipe, voir ci-dessous) : 4xBRZ et 6xBRZ lissent comme attendu, lignes de
    balayage visibles, interface autonome en 4xBRZ.
  - **Bilinéaire et bicubique** (6 décembre 2026, branche `filtres-reductions`) : valeurs 1 et 2
    de `mimas_video_filter_type` (anciens `AA_BILINEAR_FILTER`, `AA_BICUBIC_FILTER` d'OpenGL),
    menu Affichage > Filtre de sortie de l'interface. Interpolation faite dans le shader
    (`output_glsl.c` : 4 ou 16 points lus par texelFetch, l'échantillonneur reste au plus
    proche) ; bicubique = noyau de Mitchell-Netravali B = 0, C = 0,75 de l'ancien filtre
    OpenGL. Sortie de 4 fois l'image (2 fois au-delà de 300 lignes), 1 fois derrière un
    agrandisseur. Vérifié sur la carte : Guardian Heroes image 1500, 1280x896, lissage visible,
    orientation juste (écart moyen 1,6 au centre des points) ; sans filtre, empreinte inchangée.
    Captures : `~/workspace/kronos-claude-filtres-captures/filtres-bilineaire-bicubique-planche.png`.
  - À VÉRIFIER : hq4x donne des bords proches d'un simple agrandissement ; à comparer à
    OpenGL. En OpenGL (libretro), ces filtres restent sans effet visible : l'image est
    ramenée à la taille du jeu.
  - Le 4 décembre vers 11 h, le pilote NVIDIA a été mis à jour sans redémarrage (« Driver/library
    version mismatch ») : OpenGL ne démarre plus et Vulkan tombe sur llvmpipe. Les essais
    ci-dessus ont tourné sur llvmpipe ; à refaire sur la carte après redémarrage.

- **Déterminisme sur la carte (après redémarrage).** En Vulkan, les huit jeux sont stables
  sur 6000 images (deux exécutions, huit jeux à la fois) ; les empreintes de référence
  (`empreintes-reference.txt`) viennent de cette exécution (RTX 2060). En OpenGL, NiGHTS et VF2
  changent d'empreinte : les images intermédiaires sont identiques, seules diffèrent des images
  de transition et la dernière, parfois non présentée. Cause : `YglCheckFBSwitch` ne présente
  l'image que si la barrière du GPU est déjà passée, donc selon la vitesse de la carte. Ce
  n'est pas l'émulation. On ne corrige pas (OpenGL sera retiré) ; les tests de déterminisme se
  font en Vulkan (`RENDU=vulkan`).
- **Coût du SCSP synchrone.** VF2, 1500 images, une seule exécution : OpenGL 13,2 s (synchrone)
  contre 10,5 s (fil SCSP) ; Vulkan 13,5 s contre 14,1 s. Le cœur tourne sur environ un cœur
  du processeur dans tous les cas : les deux SH-2, le SCU et désormais le 68000 et le SCSP
  partagent le fil principal.

- **Étape 5 : fil son par horizons (mode par défaut).** Le 68000 et le SCSP retrouvent leur
  fil, mais avancent une ligne derrière les SH-2 avec un rendez-vous à chaque fin de ligne
  (`ScspHorizonLine`, `scsp.c`) ; Francois a validé la latence d'une à deux lignes.
  - Échanges par messages datés : écritures des SH-2 (mémoire son, registres SCSP) appliquées
    par le fil son au début de sa ligne ; écritures du côté son reportées dans la copie de la
    mémoire son vue par les SH-2 (`SoundRamSh2`), celles des SH-2, plus tardives, réappliquées
    par-dessus ; interruptions du son vers le SCU remises au rendez-vous.
  - Le fil son à l'arrêt (`ScspHorizonIdle`) pour : lectures des registres SCSP par les SH-2,
    reset, marche et arrêt du 68000, sauvegardes, son du CD, coupure du son. La sortie audio
    vers le frontal se fait dans le fil principal en fin d'image (règle libretro).
  - Journal des SH-2 borné à 65 536 écritures, appliqué tout de suite au-delà : VF2 écrit des
    millions de fois le registre 0x408 en une ligne (rafale de DMA) ; sans borne, un
    mimas-run est monté à 58 Go et le noyau a tué la session. `reference.sh` plafonne
    désormais chaque exécution à 6 Go de mémoire virtuelle.
  - Rendez-vous par attente active sur compteurs atomiques (un réveil par sémaphore coûtait
    autant qu'une ligne émulée). Le fil son attend en boucle la plupart du temps (le 68000
    et le SCSP ne prennent que ~6 % de son cœur). PROVISOIRE : le faire dormir après une
    courte attente si le cœur gaspillé gêne (Android).
  - Mesures, VF2, 1500 images, Vulkan : 11,0 s contre 13,3 s en mode synchrone.
    Déterminisme : huit jeux stables sur 6000 images ; sept ont la même empreinte qu'en mode
    synchrone ; VF2 voit le combat entre les deux joueurs de l'ordinateur tourner autrement
    à partir de l'image 3000 (même minuteur, l'IA réagit au rythme). Nouvelle référence.
  - Modes : `MIMAS_SCSP_SYNC=1` (tout dans la boucle principale), `MIMAS_SCSP_THREAD=1`
    (ancien fil, non déterministe).
- **Profil du fil principal** (`frontend/test/profil/profil.sh`, échantillonneur sans
  privilèges, `perf` étant interdit) sur VF2 : 26 % décompression du ZIP au chargement (piste
  entière en mémoire, ~1,1 Go), SH-2 interprétés ~15 %, invalidation du cache d'instructions
  pré-décodées à chaque écriture en RAM (`notify`) 6-7 %, attente du fil son 5 %, préparation
  des plans VDP2 quelques %.

- **Performances, mesures (VF2, 3000 images).** Invalidation du cache d'instructions
  pré-décodées (`notify`) : 568 millions d'appels, 35 144 entrées réellement effacées ; un
  filtre par bit d'instruction ne change rien au temps (3 × 3000 images sur un cœur, à 2 %
  près) : annulé, ce n'est pas un goulet malgré ce que suggérait l'échantillonneur.
  Attentes du GPU par le fil principal dues au VDP1 (`MIMAS_VK_TRACE=1`) : VF2 43 attentes
  (16 relectures) pour 0,03 s, Sega Rally et Daytona 10 à 11 attentes, 0,00 s. Le fil
  principal ne bloque donc pas sur le GPU : il calcule (SH-2 interprétés, SCU, préparation
  des plans), à part le rendez-vous avec le fil son (~5 %).

- **Hôte : deux images en vol** (demande de Francois de mieux charger CPU et GPU).
  Chronométrage VF2, 3000 images (`MIMAS_TIMING=1`) : SH-2+SCU 10,7 s, événements VDP 5,3 s,
  son 1,5 s, SMPC+CD 0,3 s, et 8,5 s d'attente du GPU par l'hôte, qui faisait
  `vkQueueWaitIdle` à chaque image. Désormais une barrière par index de synchronisation :
  29,0 s → 19,8 s, même image. Vaut pour `mimas-run` et l'interface autonome (même hôte).
  RetroArch gérait déjà ses images en vol.

- **VDP2 : préparation des plans dans son fil** (rendu Vulkan ; demande de Francois de sortir
  le VDP2 du fil des SH-2). `VIDCSVdp2DrawScreens` part à VBlankIN dans son fil
  (`vulkan/vk_vdp2_snap.c`) sur une copie figée de la VRAM, de la CRAM, des registres par
  ligne, de la table de défilement des cellules et de `Vdp2External` (cycles d'accès VRAM) : dans la seconde compilation de vidcs.c,
  `vk_rename.h` renvoie ces noms vers la copie ; les zones qui lisent l'état vivant (tracé
  VDP1, composition) annulent le renvoi (`vk_live_begin.h` / `vk_live_end.h`, et
  `vk_live_names.h` pour vk_backend.c, vk_vdp1.c, vdp1_compute_vk.c). Les calculs RBG
  demandés par la préparation sont mis en file et rejoués par le fil principal
  (`vkrbg_flush`). La composition se fait à une ligne fixe (MaxLineCount-2, avant VBlankOUT
  et l'échange des tampons VDP1) au lieu de « dès que les cellules sont prêtes » : moment
  indépendant de la vitesse des fils. `MIMAS_VDP2_SYNC=1` : préparation dans le fil
  principal.
  - Vérifié : huit jeux stables et identiques à la référence sur 6000 images ; OpenGL
    inchangé (VF2 1500 images) ; Makefile compile.
  - Gain modeste : VF2 3000 images 20,7 s contre 21,6 s ; la préparation (1,1 ms par image)
    dépasse la fenêtre des lignes de VBlank (0,5 ms) : le fil principal l'attend 1,9 s.
    Suite : préparer au fil des lignes avec un état mis à jour aux écritures de registres
    (étape 6), dans ce même fil.
- **VDP2 : messagerie des écritures VRAM/CRAM** (étape 1 de `RENDU_PAR_BANDES.md`). Les
  écritures des SH-2 en VRAM et CRAM (`vdp2.c`, crochet `g_vdp2_msg_write`) sont mises en
  file ; à VBlankIN la copie du fil VDP2 rejoue la file au lieu de recopier 1,5 Mo. Copie
  complète seulement au premier passage, après un chargement d'état, une remise à zéro de
  la CRAM ou un débordement de la file (2^20 messages). Les registres par ligne restent
  copiés (petits).
  - Vérifié : huit jeux stables et identiques à la référence sur 6000 images ; VF2 3000
    images même empreinte ; coût de la copie 0,22 s → 0,03 s sur 3000 images.

- **VDP2 : préparation par bandes de lignes** (rendu Vulkan, `RENDU_PAR_BANDES.md` ;
  demande de Francois : VDP2 dans son fil avec messagerie, VRAM/CRAM modifiées en cours
  d'image prises en compte). Le fil principal envoie au fil VDP2 une file sans verrou
  (`vk_vdp2_snap.c`) : écritures VRAM/CRAM, fin de chaque ligne visible (crochet
  `g_vdp2_line_hook` à HBlankIN, registres et défilement de la ligne), fin d'image. Dès la
  fin de la ligne 0, les quatre NBG sont préparés pour toute l'image avec l'état de ce
  moment ; un changement de registres à la ligne L, ou une écriture VRAM qui change une page
  encore lue pour une ligne >= L (suivi des pages lues par plan et par ligne, `vk_trk_*`),
  coupe la bande du plan : les programmes de quadrilatères déjà faits sont limités aux
  lignes < L (ciseau au tracé, `YglProgram.band_y0/y1`), la suite est refaite, en ne
  préparant que les motifs des lignes de la bande. Fond, couleur de ligne, fenêtres et RBG
  restent préparés en fin d'image. Si TVMD change en cours d'image, tout est refait en fin
  d'image. `MIMAS_VDP2_BANDES=0` : tout en fin d'image (référence) ; `MIMAS_VDP2_SYNC=1` :
  messages traités dans le fil principal. Les cellules ne passent plus par le fil
  `Vdp2DrawCell_in_async` en Vulkan.
  - Vérifié : huit jeux de référence identiques, avec et sans bandes (6000 images).
    Virtual Hydlide (copie progressive du framebuffer VDP1 vers le bitmap du NBG0 au-dessus
    du faisceau) a demandé le suivi par ligne : sans lui, une coupure par ligne et l'atlas
    débordait (fond noir).
  - Vérifié aussi : les 36 jeux de `JEUX_DE_TEST.md` donnent les mêmes empreintes avec et
    sans bandes (6000 images).
  - VF2 (3000 images, machine chargée) : attente de la composition 2,4 s → 0,2 s, retro_run
    19,0 s → 17,9 s ; 270 coupures. Quake : pas de gain (son travail est en fin d'image :
    RBG et bitmap).
  - Coupures limitées aux plans touchés : table registre → plans (`planes_changed`,
    vk_vdp2_snap.c, d'après les registres lus par chaque NBG dans vidcs.c) ; une écriture qui
    ne change pas la valeur ne coupe rien.
  - Garde-fou : un plan coupé plus de 16 fois dans l'image (`MIMAS_VDP2_MAX_CUTS`) ou un
    atlas au-delà de 8192 rangées est refait en entier en fin d'image.
  - RBG aussi par bandes (4 décembre) : préparés dès la ligne 0, coupés sur changement de
    leurs registres ou sur écriture VRAM dans une banque qui leur est réservée (RAMCTL ;
    toutes les banques si aucune ne l'est), la VRAM des banques écrites part avec chaque
    calcul (les travaux RBG copient la VRAM à l'appel, rejoués dans l'ordre au GPU).
  - Défaut trouvé (Virtual Mahjong, halo du titre absent) : l'atlas des motifs n'était
    remis à zéro qu'à la composition ; une image préparée sans composition laissait ses
    motifs et l'atlas grandissait sans fin (41 472 rangées, au-delà de la taille d'image
    maximale du GPU : le plan rangé en haut se lisait à zéro). Il repart de zéro à chaque
    image (`vk_band_prologue`). Les NBG bitmap sont donc aussi préparés par bandes.
  - Vérifié : huit jeux de référence et 36 jeux identiques avec et sans bandes ; OpenGL
    VF2 inchangé (80C48071ACD611AD). Attente de la composition sur 3000 images (machine
    chargée) : Quake 0,87 s → 0,01 s, Sega Rally 0,24 s → 0,03 s.
  - Corrigé au passage : `alpha_per_line` au-delà de la dernière ligne et les tableaux de
    fenêtres au-delà de `rheight` lisaient de la mémoire non initialisée.
  - CRAM (manuel VDP2 corrigé, « Color RAM ») : la préparation la lit pour le bit de poids
    fort en calcul de couleur spécial mode 3 (`Vdp2GetCCOn`), la table de coefficients des
    RBG en CRAM (CRKTE) et les couleurs des RBG résolues dans le calcul GPU (toute la CRAM).
    Suivi par plan et par ligne des blocs de 64 octets lus ; une écriture qui change un bloc
    encore lu coupe la bande. Les couleurs des NBG restent lues par ligne à la composition.
    Vérifié : huit jeux de référence et 36 jeux identiques.
  - PROVISOIRE : fond et couleur de ligne en fin d'image.
  - Jeux de test élargis : `JEUX_DE_TEST.md` (36 jeux tirés de l'historique de Mimas).
- **Banc de test du jeu d'instructions SH-2** (`tests/sh2`, voir son `LISEZMOI.md`) :
  l'interpréteur contre les manuels Hitachi, seule source de vérité (décision de Francois).
  Le modèle de référence est le listing C du manuel de programmation SH-1/SH-2, compilé tel
  quel (`manuel_listing.inc`, fautes d'impression listées), complété par le manuel matériel
  SH7604 pour les exceptions. Les 65 536 codes, seuls et en case de retard, tout l'état
  comparé (registres, SR, MACH/MACL, PR, PC, accès mémoire, cycles), plus des séquences
  exécutées par tranches. `tests/sh2/lancer.sh [copie des sources]` : 40 s, réussit si
  l'empreinte est celle de `tests/sh2/reference`.
- **Interpréteur SH-2 corrigé d'après le manuel** (`sh2_opcodes.c`, demande de Francois) : PC
  empilé par une instruction illégale ; exception de case de retard illégale (vecteur 6) ;
  LDS Rm,PR, LDS.L @Rm+,PR, LDS.L @Rm+,MACL et LDC Rm,VBR retiennent les interruptions.
  Au banc, il ne reste que TAS.B hors zones 0x0/0x2 (exotique) et le raccourci voulu de
  BRA sur place. MAC.W avec S = 1 : on suit le listing du manuel (bit 0 de MACH réservé au
  SH-1), décision de Francois. **À reporter** dans la branche `sh2-vitesse`, dont
  l'empreinte au banc doit redevenir celle de `tests/sh2/reference`.
- **Vitesse des SH-2** (plan `SH2_VITESSE.md`, branche `sh2-vitesse`, demande de Francois).
  Comportement émulé inchangé à chaque étape.
  - Étape 0, mesures : `MIMAS_TIMING=1` donne en plus le temps processeur du fil
    principal, le nombre de tranches, l'attente active du fil son et les compteurs de
    l'invalidation ; `MIMAS_TIMING=2` le temps processeur par famille (ralentit). Le fil
    principal calcule : il n'attend presque pas (VF2 : 17,8 s de processeur pour 19,7 s).
  - Étape 1, invalidation du code décodé à la page (`sh2int.c`, `codePages`, `cacheSet`) :
    un compte par page de 4 Ko, par processeur et par zone, des entrées de `cacheCode` qui
    ne valent pas `decode`. `-DSH2_CODE_PAGE_CHECK` recompte les pages.
  - Étape 2, fin de tranche (`SH2Exec`, `ScuExec`) : `FRTExec` donne le nombre de cycles
    avant son prochain événement (`frtWake`) et n'est rappelé qu'à ce moment ; WDT à l'arrêt
    et DMA sans canal actif ne sont plus appelés ; `SH2TimersCatchUp` ramène les compteurs
    à la fin de la dernière tranche avant tout accès aux registres internes, en fin d'image
    et à la sauvegarde d'état. La tranche reste à 32 cycles.
  - Étape 3, accès directs (`memory.c`, `DirectRead*`, `DirectWrite*`, `ABUS_ACCESS`).
  - Étape 4, interpréteur par blocs : quatre essais exacts, aucun gain net, rien n'est
    gardé dans le code (détail et mesures dans `SH2_VITESSE.md`, code dans l'historique).
  - Étape 5, fil son : après l'attente active, le fil son s'endort sur un futex s'il n'a
    rien reçu depuis 2 ms ; le fil principal ne dort pas (`scsp.c`, `hz_wait_until`).
    `MIMAS_SCSP_SPIN=1` : jamais de sommeil. Un sommeil sans délai ralentissait trois fois
    une machine surchargée (deux réveils du noyau par ligne). `mimas-run --pace` : 60
    images par seconde, pour mesurer le processeur au rythme réel.
  - Mesures (3000 images, Vulkan, machine calme), temps « SH-2 + SCU » avant → après :
    VF2 11,7 s → 8,3 s ; Sega Rally 14,8 s → 11,3 s ; Burning Rangers 13,7 s → 10,6 s
    (minimum de trois passes alternées, `frontend/test/vitesse.sh`).
    Au rythme réel (VF2, 1500 images) : 33,7 s → 17,8 s de temps utilisateur.
  - Vérifié sur l'état final, avant la reprise des corrections du jeu d'instructions :
    8 jeux de référence identiques sur 6000 images, 36 jeux de test identiques avant/après
    (6000 images), `determinisme.sh` stable (3000 images), banc `tests/sh2` à l'empreinte
    enregistrée. Empreintes identiques sur VF2, Sega Rally et Burning Rangers à chaque étape.
  - PROVISOIRE : avec 16 processus en boucle sur la machine, VF2 reste 25 % plus lent
    qu'en attente active pure (réveils du fil son) ; sans effet à 8 jeux en parallèle.
    Le sommeil n'existe que sous Linux et Android (ailleurs : cession en boucle).
  - À FAIRE si on veut aller plus loin : ne pas exécuter un SH-2 qui attend (avec
    l'ordonnanceur à horizons), chemin mémoire ; voir la fin de `SH2_VITESSE.md`.

- **Composition : attente du GPU et course dans le suivi des bandes** (4 décembre).
  - MIMAS_TIMING détaille la composition (`g_tm_render_ns`) : tracé VDP1 en attente,
    attente de l'image GPU (`wait_sync_index`), données par ligne, plans + composition.
    L'attente de l'image d'il y a deux images dominait.
  - Hôte (`frontend/host`) : trois images en vol au lieu de deux (`kVkFrames`) ; VF2 3000
    images : attente GPU 1,22 s → 0,01 s, retro_run 25,3 s → 19,1 s (machine chargée), même
    empreinte. RetroArch gère ses propres images en vol.
  - Course corrigée : le suivi des lectures VRAM/CRAM des bandes (`vk_trk_*`) était aussi
    alimenté par les zones vivantes de vidcs.c (VDP1) dans le fil principal ; les coupures
    pouvaient dépendre de l'ordre des fils (non-déterminisme vu sous charge sur NiGHTS et
    Sega Rally). Variables du suivi propres au fil (`_Thread_local`). determinisme.sh :
    huit jeux stables et identiques à la référence (6000 images).

- **VDP1 : le tracé dans son fil** (rendu Vulkan, demande de Francois : VDP1 et VDP2 chacun
  dans son fil avec une messagerie ; `vulkan/vk_vdp1_fil.c`). Le fil des SH-2 garde tout ce
  que voit l'émulation (lecture de la liste de commandes, cycles VDP1 par ligne, EDSR, COPR,
  découpage, interruption de fin de tracé). Il envoie au fil VDP1, par une file sans verrou :
  les écritures dans la VRAM du VDP1 (crochet `g_vdp1_ram_hook`, copie propre au fil), chaque
  commande à tracer avec les registres VDP1 et SPCTL du moment, début et fin de tracé. Dans
  vdp1_compute_vk.c et vk_vdp1.c, `Vdp1Regs`, `Vdp1Ram`, `Vdp2Regs` et la zone de VRAM à
  envoyer renvoient à l'état du fil (`vk_vdp1_fil.h`). Tout ce qui touche au framebuffer
  VDP1 ou au lot de commandes GPU depuis le fil principal (lecture/écriture du framebuffer
  par le CPU, effacement, échange, composition, calculs RBG) attend d'abord le fil VDP1
  (`vk_vdp1_sync`). Le fil n'est réveillé que s'il dort. `MIMAS_VDP1_FIL=0` : tracé dans le
  fil principal.
  - Vérifié : determinisme.sh (huit jeux stables, identiques à la référence) ; 36 jeux
    identiques avec et sans fil VDP1.
  - VF2 3000 images : VDP1 dans le fil des SH-2 0,67 s → 0,06 s ; attentes du fil principal
    0,02 s (12 000 synchronisations). Gain réel faible (le tracé ne coûtait que ~1,2 µs par
    commande), noyé dans le bruit de mesure de la machine partagée.
  - À intégrer plus tard : écarts VDP1 trouvés par le banc matériel (branche banc-materiel,
    tests/materiel/ECARTS.md).

- **VDP1 : écarts du banc matériel corrigés** (4 décembre, demande de Francois ; vérifié contre
  le manuel VDP1 corrigé « ST-013-R3 Fixed v1.0 » de SegaXtreme, qui confirme les attendus du
  banc). Shaders `vdp1_prog_compute.h` (communs OpenGL et Vulkan) et `vdp1_compute.c` :
  - maillage : seuls les points où X + Y est pair sont tracés (c'était l'inverse) ;
  - ombre : si le bit 15 du tampon est à 0, le tampon reste tel quel (la couleur était écrite) ;
  - codes de fin : la ligne s'arrête au second code (au troisième avant) ;
  - RVB : le code transparent est 0000H seulement (tout point au bit 15 à 0 était écarté ;
    7FFF avec ECD = 1 n'était pas tracé) ;
  - découpe système : les points sur la limite sont tracés, y compris pour une découpe en
    (0, 0) ; un tracé n'est écarté que s'il est entièrement au-delà ;
  - relecture du tampon de tracé à jour après un second tracé sans changement de tampon
    (correction de la branche banc-materiel, fusionnée).
  - Banc matériel : vérifications VDP1 toutes conformes (235 sur 313 au lieu de 224), OpenGL
    et Vulkan.
  - Images : VF2 change de déroulement (la démo diverge vers 3000 images) à cause du maillage
    seul ; le jeu relit donc le tampon VDP1. Nouvelle empreinte de référence 41EDC69165BF2095.
    Wing Arms, Panzer Dragoon Zwei, Burning Rangers, Sonic R : quelques points de sprites
    changent (maillage, codes de fin), sans défaut visible.

- **Effacement, ombre du fond et fenêtres : écarts du banc corrigés** (4 décembre, demande de
  Francois ; chaque attendu revérifié sur les manuels VDP1 et VDP2 corrigés) :
  - effacement (VDP1 §4.4) : si X1 ≥ X3 ou Y1 > Y3, un point est effacé en (X1, Y1) (8 en
    rotation 8 bits) ; Mimas n'effaçait rien, et EWRR = 0 était écarté (« valeur interdite,
    Quake »). Calcul de la zone mis en commun : `Vdp1EraseLimits` (sys/vdp1), utilisé par
    OpenGL, Vulkan et le minutage de l'effacement. **À vérifier sur Quake** (premiers écrans).
  - ombre sur l'écran de fond (VDP2 ch. 14, BKSDEN) : le fond était bien assombri mais la
    couleur affichée en avait été copiée avant (`colortop`) ; corrigé dans le shader de
    composition commun.
  - fenêtres (VDP2 §8.1) : l'éviction des motifs avant tracé (`Vdp2CheckWindowRange`) ne
    regardait que les quatre coins d'un motif et prenait une fenêtre d'un point en (0, 0)
    pour vide ; une fenêtre d'un point ou d'une ligne au milieu d'un motif faisait écarter
    tout le motif. Elle examine maintenant chaque ligne du motif (fenêtres par ligne
    comprises) et n'écarte rien en ET quand la fenêtre de sprites est utilisée.
  - logique ET (WCTL, xxLOG) : sans fenêtre utilisée, tout l'écran est zone active en ET
    (Mimas : rien) ; la fenêtre de sprites était inversée en ET.
  - Banc : 3 écarts restants sur 313, OpenGL et Vulkan. T1327 : le banc lit le tampon dès
    la fin du VBLANK (ligne 261) alors que l'échange des tampons se fait au HBlank suivant
    (ligne 262), comme dans Mednafen ; c'est la vérification qui est trop tôt (signalé au fil
    du banc). T643 et T908 : comportements observés sur console, absents du manuel
    (provisoires).
  - Correction du 5 décembre (Francois, sur le vrai jeu) : Sonic R montrait des reflets nets
    dans l'eau au lieu de reflets estompés. RBG0 y est en ET avec la seule fenêtre de sprites
    (R0SWE = 1) alors que SPWINEN = 0 ; Mimas la tenait pour absente, donc « aucune fenêtre »,
    donc tout RBG0 transparent. Elle compte maintenant comme utilisée mais vide. **Écart à la
    doc vérifié en jeu** : `docs/modernisation/ECARTS_A_LA_DOC.md`.
  - Images (8 jeux de référence et 36 jeux, 6000 images, après la correction du 5 décembre) :
    un seul changement, le reste identique (Sonic R compris). NiGHTS : une
    colonne de points en x = 0, lignes 128 à 223 : le jeu met une table de fenêtres par ligne
    à 0-0 sur NBG3 (W0 et W1 extérieur actif, ET) ; d'après le manuel (bords compris) et
    Mednafen (`x >= début && x <= fin`), c'est une fenêtre d'un point, donc NBG3 visible
    en x = 0. Avant, l'éviction des motifs le cachait par accident. **À confirmer sur
    console** (colonne d'ordinaire hors de l'écran visible d'un téléviseur). Nouvelle
    empreinte NiGHTS AEEFCB57CFEB2330.

- **OpenGL retiré** (5 décembre 2026, demande de Francois ; détail en tête de `VULKAN.md`).
  Le cœur ne demande plus qu'un contexte Vulkan (`RETRO_HW_CONTEXT_VULKAN`) ; sans lui il
  refuse de démarrer avec un message. `mimas-run` et l'interface n'ont plus d'option de
  rendu (`--vulkan` est accepté et sans effet). Le cœur et les frontaux ne sont plus liés à
  libGL ni à EGL.
  - Vérifié : huit jeux de référence identiques sur 6000 images avant et après ; banc
    matériel identique à sa référence (477 vérifications).
  - Build : `yabause/src/libretro/Makefile` ne fait plus qu'appeler CMake ; `Makefile.common`
    et `jni/` (Android.mk, qui ne compilait plus) sont supprimés. À FAIRE : build Android par
    CMake et le NDK ; recette du buildbot libretro si le cœur y retourne.
  - Perdu : la capture de l'interface sans fenêtre (`SDL_VIDEO_DRIVER=offscreen --gl`), le
    pilote offscreen de SDL ne faisant pas de Vulkan. `mimas-run` reste le test sans fenêtre.
  - Les notes plus haut qui comparent à OpenGL sont de l'historique.

- **Rendu par ligne sur GPU** (5 décembre 2026, demande de Francois : exploiter le GPU, éviter
  les synchronisations, rendre comme la console à chaque ligne ; détail dans `VULKAN.md`,
  « Rendu par ligne »).
  - Plans NBG0 à NBG3 calculés par un programme de fragment (`vulkan/vk_nbg.c`) qui lit les
    registres de sa ligne et la VRAM de ce moment (copie dans la carte, écritures suivies par
    blocs de 256 octets, une bande de lignes par fin de ligne où la VRAM a changé). Calcul
    d'après le manuel corrigé et MiSTer, comme le modèle du banc (`vdp2ref.c`) : troncature
    des coordonnées, fractions de défilement, tables par ligne et par colonne, mosaïque. Les
    règles de Mimas sur les cycles d'accès VRAM sont gardées. Le tracé des cellules par le
    processeur reste disponible (`MIMAS_VDP2_NBG=cpu`) comme référence de comparaison.
  - Fond, couleur de ligne et fenêtres relevés à la fin de chaque ligne (`vk_line_capture`,
    vidcs.c) ; composition tracée par bandes de lignes au même état (`compose_state`,
    vk_backend.c ; `MIMAS_VDP2_COMPOSE=image` pour une seule bande).
  - Convention : la rangée r de l'image prend l'état relevé à la ligne r + 1 de l'émulation
    (225 lignes relevées pour 224 affichées). Vérifié par les scènes « T ... LIGNE n » du banc.
  - Lot du VDP1 envoyé au GPU dès la fin de sa liste de commandes (`MIMAS_VDP1_FLUSH=0` pour
    l'envoyer à la composition). `MIMAS_TIMING=1` donne le temps GPU par tampon de
    commandes (horodatages Vulkan).
  - Vérifié : banc matériel complet (branche `banc-materiel` fusionnée dans un worktree
    d'essai) : 824 vérifications conformes sur 1139 avec l'ancien tracé, 945 avec le nouveau,
    aucune perdue. 8 jeux de référence : 6 identiques ; 36 jeux : 30 identiques. Les écarts
    (VF2, Guardian Heroes, Radiant Silvergun, Fighters Megamix, Sonic R, Golden Axe) sont d'un
    point au plus sur des plans zoomés ou à défilement par ligne : **à montrer à Francois**.
    True Pinball et Virtual Mahjong, qui s'arrêtaient avant 4000 images avec l'ancien tracé
    (mémoire), vont au bout.
  - Mesuré, VF2, 3000 images : préparation du VDP2 par le processeur 6,5 s → 0,7 s ; rendu
    dans le fil principal (données par ligne + plans + composition) 1,37 s → 0,39 s. GPU au
    rythme réel : 0,17 ms par image pour plans, composition et sortie ; 0,20 ms par lot VDP1.
  - PROVISOIRE : RBG0 et RBG1 toujours préparés par bandes par le processeur puis calculés en
    compute ; plus de 2 Mo de VRAM réécrits dans une image : le reste part avec l'image
    suivante ; première image après (re)création du contexte tracée avec la VRAM de fin
    d'image ; le programme NBG est compilé au premier usage (environ une seconde).
  - À FAIRE : SPIR-V mis en cache ; RBG sur le même principe ; retirer le tracé des cellules
    par le processeur quand Francois aura validé les images.

- **RBG par ligne sur GPU, tracé des cellules retiré** (6 décembre 2026, demandes de Francois).
  - RBG0 et RBG1 calculés par le même programme de fragment que les NBG (`vk_nbg.c`,
    `kRbgBody`), d'après l'arithmétique du cœur MiSTer : virgule fixe 16.16 sur 32 bits,
    chaque produit tronqué ; table de paramètres relue à chaque ligne par le fil VDP2
    (`vknbg_rot_line`), Xst, Yst et l'adresse des coefficients accumulés ligne après ligne ;
    coefficients par ligne ou par point, en VRAM ou en CRAM ; modes de paramètres 0 à 3 ;
    hors zone (répétition, motif de dépassement, transparent, zone 512) ; bitmap ; couleur
    de ligne tirée des coefficients. `MIMAS_VDP2_RBG=cpu` : ancien calcul (préparation par
    le processeur puis compute), gardé comme référence.
  - Le tracé des cellules des NBG par le processeur est retiré de `vidcs.c` (4900 → 2650
    lignes) avec ses quadrilatères et son cache de motifs ; `MIMAS_VDP2_NBG` n'existe plus.
  - Vérifié : banc matériel complet 945 → 1016 conformes sur 1139 (1019 sur 1148 en PAL),
    aucune perdue ; les 66 scènes de rotation et de coefficients, toutes en écart avant, sont
    conformes. Jeux : NiGHTS, VF2, Sega Rally, 3D Baseball changent d'un point au loin
    (l'ancien calcul perdait un point passé le milieu de l'écran) ; sur 3D Baseball le
    terrain montre maintenant une zone de terre à droite : **à montrer à Francois**.
  - Mode 3 des coefficients sur un mot : format 1.12.2 du manuel (le cœur MiSTer range
    autrement les deux bits de fraction) ; PROVISOIRE.
  - Restent en écart au banc côté plans : bitmaps en palette quand l'adresse de CRAM
    dépasse 3FFH en mode 0 (repli de la CRAM, corrigé par le fil du banc), 16 M de couleurs
    (bit bas du bleu pris par le calcul de couleur), réduction 1/4 de NBG0/NBG1.
  - À FAIRE : retirer l'ancien calcul RBG (rbg_compute.cpp, vk_rbg.c, atlas, quadrilatères,
    suivi des pages lues) quand Francois aura validé les images ; fraction verticale en
    agrandissement interne.

## Sauvegardes d'état (branche `savestate`, 6 décembre 2026)

Format MSS à sections (en-tête avec commit git, arbre sale et empreinte du diff, jeu, BIOS,
réglages ; zlib et CRC par section), toutes les unités en champs explicites, ancien format
YSS et code `MemState*` retirés. Le chargement est déterministe : la suite est bit à bit
celle de l'exécution qui a continué (état, son, image), sur le BIOS et 17 jeux, avec les deux
cœurs SH-2, première image affichée comprise. Convertisseur à part des anciens `.yss` :
`outils/yss2mss.py`. Détail, outils et résultats : `docs/SAVESTATE.md`.

## Sprites en double densité et double entrelacement du VDP1 (branche `sprites-double-densite`, 6 décembre 2026)

Écart relevé par le banc (`E ENTRELACE DOUBLE SPRITES` : aucun sprite en 448 lignes, alors que MiSTer montre
chaque ligne du tampon deux fois) : il venait de la recréation des tampons du VDP1 au changement de
résolution, qui perdait leur contenu ; déjà corrigé dans `modernisation` par 3920c9b43 (branche
`savestate`), que `banc-materiel` n'avait pas encore. Vérifié en remettant l'ancien code : l'écart revient
à l'identique (92 160 points).

Corrigé ensuite sur cette branche (sources : MiSTer `VDP1.sv` et `VDP2.sv`, Mednafen `vdp1_common.h` et
`vdp2.cpp`, d'accord entre eux) :
- double entrelacement du VDP1 (FBCR DIE) : au tracé à l'échelle 1, seules les lignes de la parité de DIL
  sont tracées, la ligne y du tracé rangée à la ligne y/2 du tampon de 512 x 256 ; découpage et maillage
  jugés sur les coordonnées du tracé (`vk_vdp1.c`, `vdp1_prog_compute.h`). Avant, toutes les lignes
  étaient tracées dans un tampon de double hauteur, que le processeur relisait faux. Le tampon garde
  donc sa disposition matérielle et l'image en double densité montre la ligne R/2 du tampon affiché,
  avec ou sans DIE. Le tracé agrandi (2X, 4X) garde l'ancien procédé (PROVISOIRE, non exact) ;
- DIE et DIL pris au départ du tracé, comme MiSTer (`Vdp1Regs->drawFBCR`, section VDP1 des sauvegardes
  MSS en version 4) ;
- composition entrelacée : la trame ODD = 1 va sur les rangées paires (MiSTer `WSCRNY = {SCRNY, ~ODD}`,
  Mednafen `InterlaceField = !Odd`). Mimas les avait inversées, sans effet visible tant que le VDP1
  traçait toutes les lignes ; avec le tracé exact, VF2 montrait ses rangées 2k et 2k + 1 échangées.

Résultats :
- banc matériel complet, NTSC et PAL : seules les 5 scènes `V1 ENTRELACE ...` changent, toutes en mieux
  (polygones 67 141 → 20 mots en écart, déformés 69 478 → 6241, lignes 69 444 → 382) ; ce qui reste est
  l'écart du tracé VDP1 hors entrelacement (mêmes ordres de grandeur que `V1 POLYGONES`, `V1 DEFORMES`,
  `V1 LIGNES`). Aucune autre vérification ne bouge ;
- 8 jeux de référence : 7 identiques ; VF2 (704 x 448) change sur les combattants, image équivalente à
  l'œil (planche `~/workspace/mimas-deps/captures/double-entrelacement-avant-apres.png`) ;
- 36 jeux : 34 identiques ; True Pinball (640 x 512) réparé (la table était coupée en deux et brouillée,
  elle est maintenant entière) ; Astra Superstars (640 x 448) : seul le fond animé change de phase ;
- sauvegardes d'état : VF2, True Pinball et Burning Rangers identiques sur 100 images après chargement.

## Rendu oracle (branche `rendu-oracle`, 6 décembre 2026)

Modèle logiciel de référence du VDP2 et de la composition (`core/video/oracle/vdp2_oracle.c`), qui
rejoue la même file de commandes par ligne que le rendu Vulkan et compare au point près
(`MIMAS_ORACLE=<dossier>`) ; points du VDP1 relus du rendu (mode A) ou tracés sur le processeur
par le code de vdp1-exact (mode B, actif à la fusion de vdp1-exact). Détail, sources et résultats :
`docs/RENDU_ORACLE.md`.

- Banc matériel : 20992 images identiques sur 21091 ; banc 1287 conformes sur 1384 (1281 avant).
- Écarts de Vulkan corrigés : composition exacte (MiSTer, entiers), DISP rétabli au retour vertical,
  fenêtres en haute résolution, accumulateurs de rotation, fenêtres sans aucune fenêtre en service en
  ET, RPRCTL (`vdp2.c` remet le registre à 0 après lecture, manuel).
- PROVISOIRE : dernière rangée en PAL 256 lignes (VBlankLineCount borné à 256 au lieu de 257 dans
  `vdp2.c` : le retour vertical tombe dans la ligne de la dernière rangée ; Golden Axe The Duel, un cran
  de couleur sur la dernière rangée pendant les fondus) ; tampon du VDP1 en mode rotation non lu par
  l'oracle ; Sonic R (« PRESS START ») à examiner.

## Son et 68000 exacts (branche `son-68k`, 6 décembre 2026)

Demande : SCSP au cycle, synchronisé avec l'ordonnanceur ; DSP du SCSP validé contre MiSTer ;
68000 avec erreurs d'adresse, interruptions et STOP exacts.

- **SCSP en mode exact** (par défaut ; `MIMAS_SCSP_MODE=horizons` : ancien fil son d'une
  ligne) : le 68000 et le SCSP avancent dans le fil principal et sont rattrapés à la date de
  l'accès avant tout accès d'un SH-2 ou de la SCU aux registres du SCSP ou à la mémoire son,
  et à la fin de chaque tranche ; les débordements de minuterie autorisés dans MCIEB bornent
  la tranche, l'interruption vers la SCU tombe donc à sa date ; celles que lève le 68000
  (MCIPD bit 5) ou la fin d'un DMA partent au plus tard à la fin de la tranche (128 cycles
  SH-2 au plus). Temps du son : cycles du 68000 depuis le début de l'image ; date d'un SH-2 :
  `SH2_struct.cycles`, au prorata des durées de l'image. Limite : sur une tranche, l'esclave
  passe après le maître ; un accès de l'esclave daté avant la fin de la tranche du maître voit
  le son à la date déjà atteinte (jamais de retour en arrière).
- **Points de contact avec l'ordonnanceur** (fil « bus et SH-2 exacts au cycle ») :
  `sh2RunSpan` borne la tranche par `ScspExactNextEvent(MSH2->cycles)` et appelle
  `ScspExactSyncTo(MSH2->cycles)` après `ScuExec` ; `YabauseEmulate` appelle
  `ScspExactFrameBegin` (somme de la table des décilignes sur l'image) au début et
  `ScspExactFrameEnd` à la fin (à la place du rendez-vous de ligne) ; les accès SH-2 dans
  `scsp.c` datent par `context->cycles` (par `MSH2->cycles` pour la SCU). `SyncSh2And68k`
  (50 cycles par accès à la mémoire son) n'est pas touché.
- **Minuteries et interruptions du SCSP** d'après `SCSP.sv` : compteur de cadence commun,
  interruption au passage de FF à 00 (MiSTer et Mednafen d'accord : un top de plus que la
  formule du manuel), remise à 0 ; niveau vers le 68000 recalculé et qui retombe, priorités de
  MiSTer (10, 8, 7, 6, 5, 4 ; puis 9, 3-0 : PROVISOIRE, sources que MiSTer n'émule pas) ;
  vers la SCU, front montant de MCIPD & MCIEB ; bit 5 de SCIPD et MCIPD écrit tel quel.
  Mimas ne faisait que monter le niveau du 68000 (Musashi l'effaçait à la prise).
- **68000** (`tests/m68k`) : erreurs d'adresse 178 112 / 178 112 tests identiques à FX68K ;
  interruptions et STOP 12 720 / 12 720 scénarios identiques à FX68K (prise au dernier cycle
  de bus, acquittement synchronisé sur E, STOP sans coût pour l'hôte).
- **DSP du SCSP** (`tests/scsp-dsp`) contre `SCSP.sv` simulé : décaleur sur 26 bits, accès à
  la mémoire seulement après les pas impairs, mot lu converti à IWT selon le NOFL d'il y a
  deux pas, écriture qui charge le mot lu (PROVISOIRE), lecture repliée au-delà de 40000H
  mots, instruction armée par son dernier mot (DSP_MPRO_SET). Mednafen diffère maintenant.
- **Arbitrage** (règle de Francois du 6 décembre 2026, soir : manuel d'abord ; s'il n'est pas
  clair, MiSTer ; s'il est clair et que MiSTer et Mednafen sont d'accord contre lui, eux) :

  | Choix | Manuel ST-077-R2 | MiSTer | Mednafen | Retenu |
  |---|---|---|---|---|
  | Durée des minuteries | formule (FFH - TIM) cycles, mais table 4.37 : 1 à 256 cycles, soit (100H - TIM) : pas clair | 100H - TIM | 100H - TIM | MiSTer et Mednafen |
  | Cadence des minuteries | 1 top tous les 2^TxCTL échantillons | compteur commun | compteur commun | MiSTer |
  | Bit 5 de SCIPD / MCIPD écrit à 0 | clair : « 0 est sans effet » (table 4.38) | recopie le bit | sans effet | **manuel** (changé) |
  | Priorités des interruptions vers le 68000 | muet | 10, 8, 7, 6, 5, 4 | OU des niveaux | MiSTer |
  | Niveau qui retombe à l'acquittement | implicite (SCIRE efface la demande) | oui | oui | MiSTer et Mednafen |
  | Front vers la SCU | muet (côté SCU) | front | niveau | MiSTer |
  | DSP : six corrections | muet sauf « au plus 64 accès mémoire par échantillon » | voir `tests/scsp-dsp/LISEZMOI.md` | | MiSTer (manuel pour les 64 accès) |
  | 68000 (erreurs d'adresse, interruptions, STOP) | manuels Sega muets ; référence : FX68K, tiré du microcode | | | FX68K |
- **Sauvegardes** : section SCSP version 2 (`docs/SAVESTATE.md`) ; `savestate.sh` : VF2 et
  Guardian Heroes identiques sur 300 images après chargement, aller-retour identique.
- **Non-régression** (6000 images, contre la base d75bd894e) : NiGHTS, Daytona, Guardian Heroes,
  Sega Rally, Virtual Hydlide, Alone in the Dark identiques ; VF2 (démo de combat, l'horloge du
  combat décalée d'une image à partir de l'image 2500, même scène : planche
  `~/workspace/mimas-deps/captures/son-68k-vf2-avant-apres.png`) et 3D Baseball (seule
  l'image 6000 diffère, un joueur à une image d'écart : `son-68k-3dbaseball-avant-apres.png`)
  décalés, dans les deux modes (exact et horizons) : l'effet vient des minuteries, des
  interruptions ou du 68000, pas du rattrapage. Le son change sur tous les jeux.
- **Banc matériel** (NTSC) : 1276 conformes sur 1384 contre 1278 pour la base ; seules
  différences : MINUTERIE A TIM FE CTL 3 et TIM F8 CTL 7 passent en écart (le manuel compte
  FFH - TIM cycles, MiSTer et Mednafen d'accord en comptent un de plus : écart à la doc
  justifié, à reporter dans l'attendu du banc par le fil qui le tient) et FRT TICS PAR IMAGE
  (relevé, 1 tic).

## Mode sans synchro et relecture rapide (branche `no-vsync`, 6 décembre 2026)

- Interface autonome : `--no-vsync` ou menu Affichage > « Sans synchro (vitesse maximale) »
  (`no_vsync=1` dans `mimas.ini`) : émulation non cadencée, présentation MAILBOX, sinon
  IMMEDIATE, repli FIFO ; images par seconde réelles dans le titre. Intro de Sega Rally avec
  affichage : 116 im/s (machine chargée). Le son n'est pas utilisable dans ce mode (mesure).
- Relecture de l'image par l'hôte (`read_rgb`) : 21,5 ms → 0,46 ms ; mimas-run avec relecture
  sur l'intro de Sega Rally 32,6 → 109 im/s. Cause : mémoire mappée non mise en cache. Détail
  dans `VULKAN.md`, « Mode sans synchro et relecture de l'image ».
- L'affichage de l'interface tient le verrou de la file Vulkan partagée avec le cœur.
- `mimas-run --fps-from N` et `--readback` pour mesurer.

## Tracé exact du VDP1 (branche `vdp1-exact`, 6 décembre 2026)

Demande de Francois : un tracé du VDP1 identique au VDP1 de MiSTer au point près, écritures
multiples comprises, sur GPU ; l'ancien tracé (`MIMAS_VDP1=ancien`) a été gardé jusqu'au 21 décembre
2026, puis retiré avec le rendu agrandi 2X/4X. Proposition et état :
`docs/modernisation/VDP1_EXACT.md` (section 9) ; banc : `tests/vdp1` (LISEZMOI.md).

- Port C de l'automate de MiSTer (`sys/vdp1/src/vdp1_exact.c`) : 10 000 états aléatoires sur
  10 000 identiques à MiSTer simulé, écriture par écriture. Le marcheur tourne dans le fil des
  SH-2 et envoie les lignes au fil VDP1 ; le GPU trace chaque ligne et applique les écritures de
  chaque mot du tampon dans l'ordre (`vdp1x_glsl.h`, `vk_vdp1x.inc`).
- Fusionné dans `modernisation` le 6 décembre 2026 sur accord de Francois. Banc matériel : 1323 conformes sur 1384 (1278 avec l'ancien tracé), aucun recul hors quatre
  relevés tirés du manuel que MiSTer contredit (arrondi de la demi-transparence, anticrénelage de
  la ligne à 45°) : attendus changés.
- PROVISOIRE : durées des commandes calées sur MiSTer simulé (écart médian 1 à 6 %), la simulation
  servant les mémoires sans attente ; coupure du lot à une écriture en VRAM sur une texture en lecture ; mémoire de la file
  de motifs estimée pour les rangées d'un motif.
- Section VDP1 des sauvegardes d'état en version 5.
- Règle de Francois du 6 décembre au soir (manuel corrigé d'abord) : demi-transparence en `(a + b) / 2` (manuel et Mednafen contre MiSTer), dans le tracé exact et dans la simulation de MiSTer du banc ; anticrénelage des lignes gardé (manuel muet, MiSTer). Banc : 1331 conformes sur 1384.
- 7 décembre : COPR posé quand la commande commence (il avançait avant que la précédente ait fini son temps ; correctif trouvé par le banc matériel) ; modèle de temps recalé (point écrit 2 cycles pour les polygones et les lignes, lu puis écrit 3 de plus : « D POLYGONES DEMI TRANSP » durait 17 % de trop peu). Les 9 scènes de durée du banc sont conformes ; banc 1343 conformes sur 1384. Le banc `tests/vdp1` ne comparait plus que le nombre d'écritures quand il lisait un journal complet (boucle perdue le 6 décembre) : rétablie, 1000 sur 1000.
- Restent en écart (comme avant) : tampon du VDP1 en 8 bits et en rotation, scènes de double
  entrelacement du banc.

- **Ancien calcul des RBG et tracé processeur retirés** (6 décembre 2026, accord de Francois
  après l'essai de 3D Baseball). Retirés : `rbg_compute.cpp`, `vk_rbg.c`, la partie RBG de
  `vidcs.c`, l'atlas des motifs, les quadrilatères (`ygl_quads.c`), le cache de motifs
  (`yglcache.c`), les pipelines de tracé des plans, les coupures de bandes et le suivi des
  pages lues du fil VDP2. Le processeur ne prépare plus aucun plan : il relève à chaque fin
  de ligne les registres, les blocs de VRAM écrits, les paramètres de rotation, le fond, la
  couleur de ligne et les fenêtres, et le GPU calcule tout le reste. `MIMAS_VDP2_RBG`,
  `MIMAS_VDP2_BANDES` et `MIMAS_VDP2_MAX_CUTS` n'existent plus.
  - Vérifié : images identiques avant/après sur les 8 jeux de référence (6000 images) et les
    36 jeux de `JEUX_DE_TEST.md` (4000 images) ; banc matériel identique (1323 conformes sur
    1384) ; déterminisme stable.

## Fin du drapeau HBLANK (branche `hblank-fin`, 7 décembre 2026)

Le drapeau HBLANK de TVSTAT retombait au début de la ligne suivante de Mimas (déciligne 1), une
trentaine de points trop tard (banc : 69 tics du FRT au lieu de 53). Il retombe maintenant 107 points
après HBLANK-IN en 320 points, 103 en 352 (VDP2.sv de MiSTer : HBLANK de HCT 144H/164H à HCT 4 de
la ligne suivante ; Mednafen en diffère de quelques points, le manuel ne date pas la fin), vu par le
SH-2 qui lit TVSTAT à partir de cet instant (`hblankEnd`, `vdp2.c`). Mode exact identique à la
référence à un cycle sur huit jeux ; la référence change sur Astal, Burning Rangers et Quake (traces
réenregistrées) ; mode par défaut : huit empreintes inchangées ; banc (tranches 4, 8, 2048) inchangé.

## Durée de la ligne selon l'horloge (branche `horloge-ligne`, 7 décembre 2026)

La table des décilignes (`yabause.c`, `cycles`) est choisie par l'horloge posée par le SMPC
(CKCHG320 / CKCHG352, `yabsys.CurSH2FreqType`) et non plus par la norme : 1708 cycles par ligne en
320 points (427 points de 4 cycles), 1820 en 352 (455 points), en NTSC comme en PAL (VDP2.sv de
MiSTer et Mednafen concordent). Avant : 1817 en NTSC et 1702 en PAL quelle que soit l'horloge ; le
FRT comptait 6,4 % de trop par image en NTSC 320 (banc : 56147 tics pour 56150 maintenant). Mode exact
identique à la référence à un cycle sur huit jeux (traces réenregistrées) ; mode par défaut : NiGHTS,
Virtua Fighter 2, Sega Rally et 3D Baseball décalés dans le temps (planche vue), empreintes
réenregistrées. La vérification « FRT TICS PAR IMAGE » du banc ne connaît que l'attendu NTSC : la
mesure PAL (66822 pour 313 × 1708 / 8 = 66826) est juste mais reste notée en écart.

## Cadencement des lignes du VDP2 (branche `vdp2-lignes`, 6 décembre 2026)

Sources : manuel du VDP2 (chapitre 2) et de la SCU (2.2), VDP2.sv de MiSTer, vdp2.cpp, vdp1.cpp et
scu.inc de Mednafen (règle des sources du 6 décembre). Une ligne de Mimas L montre la rangée L - 1 ;
la ligne du VDP2 commence à la déciligne 12 (`VLINE_STEP`, `yabause.c`), après HBLANK-IN.
- VBLANK-IN au début de la ligne 224, 240 ou 256 (avant : une ligne plus tard) ; VBLANK-OUT au début
  de la dernière ligne (avant : deux lignes plus tôt) ; drapeau VBLANK de TVSTAT jusqu'au début de la
  ligne 0 ; échange des tampons du VDP1 au premier HBLANK-IN après VBLANK-OUT (ligne 0 de Mimas).
- VCNT : numéro de ligne du VDP2, saut vers 1E6H... 1FFH au début de la synchronisation verticale
  (MiSTer et Mednafen, contre la table 2.4 du manuel) ; double densité : V << 1 plus la trame.
- HBLANK-IN vers la SCU à chaque ligne, retour vertical compris (minuterie 0 et 1 comprises).
- VRESO : NTSC 224/240 (bit 5 ignoré), PAL 256 avec 10 ou 11 ; VBlankLineCount = lignes + 1 (257 en
  PAL 256, borné à 256 avant).
- Vérifié : mode exact identique à la référence à un cycle sur les huit jeux de `tests/ordonnanceur`
  (traces réenregistrées : changement voulu de la référence) ; mode par défaut, six empreintes
  inchangées, Virtua Fighter 2 et 3D Baseball décalés dans le temps (mêmes scènes, planche vue),
  empreintes réenregistrées ; banc matériel : LIGNES AFFICHEES, VCNT ENTREE, SORTIE et MAX AFFICHAGE
  conformes en 224 et 240 lignes ; scènes T conformes.
- À FAIRE : trames de 262 et 263 lignes en entrelacé ; écran exclusif (HRESO 4 à 7) ; géométrie de la
  ligne (1817 cycles quel que soit le nombre de points).
- Rendu (branche `cram-ligne`, 7 décembre 2026) : la CRAM par ligne est relevée par le fil VDP2 avec
  les registres de la ligne, au HBLANK-IN (`vidcs.c`, `vk_cram_line`), et non plus au début de la ligne
  précédente par le fil principal (`Vdp2StartVisibleLine`). Avec le changement de ligne après
  HBLANK-IN, une écriture en CRAM tombait une rangée après les registres écrits au même moment (banc :
  T CRAM LIGNE 112 et T CRAM 8 LIGNES, de nouveau conformes). 8 jeux de référence et 36 jeux
  identiques au point près ; oracle sur 19 jeux : mêmes écarts qu'avant.
- Rendu (branche `cram-milieu`, 7 décembre 2026) :
  - CRAM changée pendant le tracé d'une rangée : coupée au point de l'écriture (`Vdp2WritePoint`,
    `vk_cram_midline`). PROVISOIRE : une coupure par rangée ; 352 et 704 points.
  - RBG0/RBG1 : noms et motifs lus seulement dans les banques que RDBS leur donne, 0 ailleurs (comme
    l'oracle et Mednafen ; banc R DEPASSEMENT 2X2 256C). NBG : banque sans accès aux motifs jugée à
    l'adresse de chaque point (banc P N0 16MC 2M0 2X2 PL0). Vulkan identique à l'oracle sur ces scènes.
  - RBG en 640/704 points : calculés sur 320/352 points et doublés (Mednafen, oracle). Athlete Kings
    (départ du 100 m) conforme à Mednafen, oracle 522/522 ; Virtua Fighter 2 et 3D Baseball changent
    (sol des RBG en haute résolution), empreintes à réenregistrer après validation de Francois.
  - Banc complet : aucune scène perdue (1653 conformes sur 1678 avec banc-materiel).

## Bus au cycle et étape D (branche `bus-cycle-exact`, 6 décembre 2026)

Détail, mesures et sources : `docs/BUS_CYCLE_ETAPE_D.md`. Mode exact de l'ordonnanceur
(`MIMAS_SCHED=exact`) : mêmes traces que la référence à un cycle, par fenêtres, recompilateur
compris ; bus partagé des deux SH-2 et du DMAC, créneaux de la VRAM du VDP2 (VDP2 de MiSTer
simulé) et de la mémoire du SCSP, en mode exact seulement. Lecture d'instruction en RAM basse et
mode indirect de la SCU mesurés (tous modes). Avance privée de l'esclave, active par défaut en mode
exact (`MIMAS_SCHED_AHEAD=0` l'éteint) : huit jeux identiques à la référence sur 1500 images, avec et
sans avance (traces dans `tests/ordonnanceur/references`, `frontend/test/sched-jeux.sh enr avance`).
- PROVISOIRE : esclave qui garde le bus sur des accès enchaînés (MiSTer) non reproduit ; DMA de la
  SCU vers la VRAM du VDP2 sans créneaux ; SCSP d'après lecture de `SCSP.sv` (voix et DSP non pris
  en compte) ; durée du DMA du DSP de la SCU (`scudsp.c`).

## Alone in the Dark, interface autonome (branche `manette-affichage`, 7 décembre 2026)

- **Manette « qui ne marche pas » dans Alone in the Dark** : le SMPC transmet bien les boutons,
  le jeu restait figé par le VDP1.
  - One-Eyed Jack's Revenge (USA) : le jeu relit EDSR et COPR après le changement de tampon et
    reprend une liste inachevée par un saut vers COPR. Mimas remettait COPR à 0 au changement de
    tampon : le saut visait la commande 0, réécrite par le jeu, et le VDP1 bouclait. COPR est
    maintenant gardé jusqu'au départ d'un tracé (manuel VDP1 corrigé 4.8, VDP1.sv de MiSTer).
  - Alone in the Dark 2 (Japon) : le menu s'affichait une image puis disparaissait. Le jeu lit
    EDSR depuis son traitement de VBLANK-OUT, environ une ligne plus tard ; Mimas changeait de
    tampon au HBLANK-IN de la fin de la ligne 262 du VDP2 (Mednafen), MiSTer 236 cycles plus tard,
    au début de la ligne 0 (VTIM retombe au point 3DFH de VCT = 0, FRAME_CHANGE 11 points après).
    Le manuel (4.2) ne date l'échange qu'à une ligne près : MiSTer fait foi. Nouveau point
    `Vdp1FrameChange` (yabause.c, ligne 0 de Mimas, déciligne `VDP1_FRAME_CHANGE_STEP` = 15).
  - Les deux jeux passent le menu et la partie démarre. Jeux de référence : seul Alone in the
    Dark change (il entre dans la partie). Banc matériel NTSC et PAL : verdicts identiques avant et
    après (1342 conformes sur 1384 et 1393).
- **Interface autonome** (fusionné dans `modernisation` le 7 décembre) : sauvegardes d'état par
  emplacement (F5, F7, F6, menu Émulation ; `~/.config/mimas/etats/<jeu>.<n>.mss`) ; hq4x n'écrivait
  pas l'alpha et sortait noir (l'interface mélange l'image) ; fenêtre bornée à l'écran et chaîne
  d'images refaite à chaque changement de taille (Wayland ne le signale pas toujours) : le jeu ne
  sort plus de la fenêtre. Test : `mimas --resize-at N LxH --capture M f.ppm`, avec un
  `XDG_CONFIG_HOME` à part.

## Bonnes pratiques Vulkan (branche `vulkan-pratiques`, 7 décembre 2026, fusionnée)

Cache des programmes sur disque (`<sauvegardes>/mimas/vulkan`, `MIMAS_VK_CACHE_DIR`,
`MIMAS_VK_CACHE=0`), horodatages GPU par passe (`MIMAS_TIMING`), barrières regroupées des données
par ligne, plans NBG et RBG tracés en une seule passe par image (VRAM versionnée). Images identiques :
36 jeux, huit jeux de référence, banc matériel NTSC et PAL. Plans GPU : −60 à −70 %, pics de 72 ms
ramenés à 1,4 ms (Sega Rally). Détail et pistes écartées : `VULKAN.md`, « Bonnes pratiques Vulkan ».

## Carte MPEG (Video CD) (branche `carte-mpeg`, 7 décembre 2026)

Carte émulée en haut niveau (choix de Francois : pas de SH-1, la carte n'a pas à être exacte) :
commandes 90H-AFH et E0H-E2H, décodeurs MPEG-1 (pl_mpeg), écran externe EXBG du VDP2 dans le rendu
Vulkan et dans l'oracle, son par l'entrée CD du SCSP, section `MPEG` des sauvegardes d'état, option
`mimas_mpeg_card` (`MIMAS_MPEG_CARTE=1`). Détail et PROVISOIRE : `docs/modernisation/CARTE_MPEG.md`.
- Lunar MPEG-ban, Gungriffon (Japon), Moon Cradle, Vatlva : vidéos jouées.
- Homebrew `tests/mpeg/lancer.sh` : 66 vérifications conformes (plus 32 relevés) ; oracle = Vulkan
  (démo, intro de Lunar). La mise en route suit la bibliothèque officielle (04H, 01H, SYS_CHKMPEG
  par 0x06000274), comme le lecteur de la ROM.
- Console, Video CD Card européenne Sega MK-80310 (17 décembre). Disque NTSC : 18 conformes,
  34 écarts. Disque PAL (`REGION=pal`, 352 × 288 à 25 images/s, `94H CR3 = 0200H`) : 52
  vérifications, 19 conformes, 33 écarts. Disque PAL v3 (relectures des filtres, réessais WAIT,
  31H/32H, 51H) : **62 vérifications, 22 conformes, 40 écarts**, relevé complet des sept photos
  dans `CARTE_MPEG.md`, « Relevé sur console du disque v3 ». Disque v5 : 63 vérifications,
  30 conformes, 33 écarts. **Aucune image ne s'affiche** dans les quatre cas.
  Ce qui marche : la carte répond **version 2** (l'émulation pose 1, PROVISOIRE) ; 93H avec MPED ;
  94H PAL accepté (état 0x2A : les deux parties en préparation 1, décodage arrêté) ; connexions,
  flux et tailles de données gardés (9BH/9EH relus) ; bloc CD : 30H accepté (état 1), 10H accepté
  (BUSY), CSCT pour chaque secteur et PEND en fin de plage dans HIRQ (0x1FD5, sans DRDY ni BFUL).
  Ce qui casse : aucun secteur dans les partitions 0 et 1 (0 aux images 60 et 120) ; la partie
  vidéo ne dépasse jamais la préparation 1 (état 2, jamais 4) ; aucun drapeau de 91H (VSRDY…),
  9FH à 0 et aucun code temporel. Le balayage de 94H était donc une condition nécessaire mais pas
  la cause de l'absence d'image.
- Filtres : relevé v3 sur console — 42H/44H/46H/48H répondent CMOK, mais les relectures 43H/45H
  rendent 0 et 47H rend l'état par défaut de 48H (filtre 0 : 0x00FF, filtre 1 : 0x01FF) ; aucun
  réessai WAIT, donc pas de commande refusée par un statut WAIT. 31H = FF (aucun filtre relié au
  lecteur) et 32H = FF (aucun secteur distribué) ; le bloc CD termine pourtant des secteurs (HIRQ
  0x1FD5 : CSCT, PEND, MPED). La carte et le lecteur tournent, mais les réglages ne prennent pas et
  les secteurs n'ont pas de route. Le lecteur officiel règle au contraire 44H mode 1 (égalité du
  canal), 42H à zéro et 46H sortie fausse déconnectée (0xFF), sans les extras de la démo
  (9AH/9DH, 95H, 96H, A0H-A3H).
- Copies manuelles A7H-AAH (PROVISOIRE) : ACK mais jamais de fin ; trois dépôts 64H ne rangent
  qu'un secteur, et le travail A8 resté en cours fait rejeter tous les travaux suivants. À revoir
  après la vidéo (protocole de transfert : attendre DRDY avant chaque mot, compter les mots).
- Disque de diagnostic v5 construit et vérifié en émulation (17 décembre) : écran condensé à une
  entrée par ligne, 24 entrées par page ; réglages dans l'ordre du lecteur officiel (48H, filtres,
  puis 30H) ; statuts de réponse des réglages relevés ; attente de l'ESEL de fin de tâche après
  chaque réglage (compteur des manques) ; résultat du contrôle du disque (E1 sous-code 0, CR2) ;
  31H vérifié à 0 juste après 30H.
- Disque v6 (17 décembre) : deux secteurs du flux (0, en-tête de pack, et 2, paquet son) étaient
  classés 0x60, sans bit vidéo ni son, et le filtre du lecteur les jetait ; chaque secteur prend
  maintenant le genre du prochain paquet de données. Émulation : 63 conformes sur 63.
- Disque v7 (17 décembre, 64 vérifications) : ajoute une phase témoin qui rejoue la configuration
  du lecteur officiel (un filtre sans condition, tout vers la partition 0, 30H, lecture) avant les
  vérifications détaillées ; la vidéo y est seule connectée (son débranché) et le transfert
  automatique de la vidéo est activé, pour que l'image soit propre. Émulation : 64 vérifications,
  64 conformes, 0 écart, 32 relevés ; mire visible dès le début du test. La phase témoin ne reprend
  pas le contrôle du numéro de fichier du lecteur (44H `4401`, fid 0), qui jetterait tous les
  secteurs (fichier 1 sur la piste 2) et ne peut donc pas être strict sur un vrai Video CD.
- Disque v8 (17 décembre) : le relevé console du v7 (30 conformes, 34 écarts, aucune image) a mené à
  l'image gravée. Elle est maintenant bâtie comme une image de jeu : piste 1 brute MODE1/2352
  (synchro, en-tête, EDC et ECC, identique octet pour octet à WipEout par `ode.py`), EDC des
  secteurs forme 2, et prégap de 2 s déclarée avant la piste 2, qui commence à la FAD 4396
  (`PISTE2`). Sans prégap déclarée, le graveur place de toute façon ses deux secondes et le
  programme lisait 150 secteurs trop tôt — cohérent avec l'absence de secteurs et de vidéo sur
  console. `lancer.sh` construit en PAL par défaut (zone des consoles de test) et la référence
  `tests/mpeg/reference/resultats.tsv` est PAL ; émulation : 64 conformes sur 64, mire à l'image
  900 (compteur 5). Disques prêts à graver : `~/.cache/mimas-mpeg/gravure-banc-pal/mpeg-pal.cue`
  et, comme témoin Video CD seul, `~/.cache/mimas-mpeg/vcd-pal/vcd-pal.cue` (un .bin vcdimager,
  cue sans `FLAGS DCP`). Détail : `CARTE_MPEG.md`, « Disques v6 à v8 » ; relevés attendus :
  `tests/mpeg/LISEZMOI.md`.
- Version de la carte (19 décembre, branche `mpeg-console`) : option `mimas_mpeg_card` = `enabled`
  (carte NTSC, code SH-1 version 1) ou `mk80310` (PAL, version 2) ; `MIMAS_MPEG_CARTE=1|2`,
  `MIMAS_MPEG_VERSION=1|2`. Le contrôle du balayage de 94H est toujours actif : la version 1 rejette
  le PAL, la version 2 le NTSC (relevé console). Avec la MK-80310, les jeux japonais passent leurs
  vidéos MPEG (`MPEG_LOGICIELS.md`).
- Corrections d'après les relevés sur console PAL du 19 décembre (`MPEG_LOGICIELS.md`, « À corriger
  dans Mimas ») : réglages du tampon de secteurs différés (tâches 4 et 5, ESEL, WAIT non exécuté,
  48H bit 5), écran externe en palette hors 32 768 couleurs, décodeur strict (VDERR, ADERR, audio
  illégal, ASERR, un paquet par secteur, reprise dès la partition vide, seuil sans P-STD, vidéo par
  mots de 16 bits), bits matériels de l'état vidéo de 90H, A5H en largeur double. Disque témoin
  « Crocodile Dundee II » : Mimas rend 90H 0344 / 03C1 / 0103 et 91H 2D0B1D, la console 3D0B1D
  (ADERR en plus). Sections MSS `CS2` v3 et `MPEG` v3.
- PROVISOIRE (19 décembre) : délais de prise des tâches 4 et 5 du bloc CD (50 et 20 µs, non mesurés ;
  `cs2.c`, `CS2_TACHE4_US`) ; critères d'erreur du décodeur vidéo (fautes de syntaxe et zéros au
  milieu d'une image, `mpeg_dec.c`) et du son (synchronisation, en-tête) ; indice de palette tiré du
  mot RVB de la carte quand NBG1 n'est pas en 32 768 couleurs ; image en pause pendant la reprise ;
  bit « image affichée » ; taille du tampon STD gardée à 0 sans P-STD ; CR4 et second mot de A5H.
- À FAIRE : DASEL (EXTEN bit 1) n'est pas émulé : sur console, bandes de la couleur de fond en haut et
  en bas de l'écran PAL, hors de la zone d'affichage réglée que Mimas rend.
- Séquence du lecteur officiel relevée sur la ROM de la carte (Hitachi v1.011, Video CD de
  `tests/mpeg`, 17 décembre) : 93H CR2 = 1, 94H (balayage seul, le reste par défaut), relectures
  90H/9BH/9EH à chaque image, et lancement par le bloc CD (30H puis 10H Play Disc) ; ni 9AH/9DH,
  ni 95H, ni 92H, ni A0H-A3H. Détail dans `CARTE_MPEG.md`, « Séquence du lecteur officiel ».
- Voie du BIOS vérifiée de bout en bout dans Mimas (17 décembre), BIOS multinorm v1.01 et EU v1.01a
  M6, ROM Hitachi v1.011, `vcd-pal.cue` : E0/E1, E2 pages 0-1 puis 2-3, module qui reconnaît le
  Video CD (type 5), `SYS_GETMPEGROM(4, 64, 0x00204000)`, lecteur de la carte (écran bleu Victor/
  Sega/Hitachi), puis lecture de la piste 2 après un appui sur **C** (94H, 96H, 95H, 9AH ; mires et
  décompte affichés). Le module ne peut pas être appelé au démarrage d'un jeu : c'est un greffon du
  lecteur CD du BIOS (sa fonction 0 appelle 0x0602603C), le banc se limite donc à `SYS_GETMPEGROM`
  (66 conformes). Détail dans `CARTE_MPEG.md`, « Voie du BIOS vérifiée de bout en bout ».
- Les cinq ROM de cartes disponibles jouent le VCD PAL de la même façon dans Mimas (17 décembre,
  BIOS EU v1.01a, appui sur C) : Hitachi one-dots v1.009, Hitachi two-dots v1.011, JVC RG-VC20 v3,
  Victor RG-VC2 v2.000 et v2.001 ; chacune émet 9AH ×1, 94H, 95H puis affiche les mires. La v3 a
  sa propre interface. Les v2 étant celles de la MK-80310, l'écart console est en amont (secteurs
  du bloc CD jamais déposés dans la carte), pas dans le lecteur ni dans le disque.
- Sauvegarde en pleine vidéo : aller-retour identique, 300 images identiques après chargement.
- Sans carte : 8 jeux de référence identiques (image et son).
- Lecteur Video CD de la ROM (E2H, `MIMAS_MPEG_ROM`) : joue le VCD de `tests/mpeg/vcd.py` seul
  (Play, compteur, vidéo, Stop à la fin). Il attendait faute d'un rapport périodique du bloc CD
  pendant les recherches : corrigé dans `cs2.c` (rapport et SCDQ toutes les 16,7 ms pendant une
  recherche, comme Mednafen ; section `CS2` version 2). Sans carte : 6 jeux de référence identiques,
  NiGHTS et Virtua Fighter 2 décalés dans le temps (temps des chargements), même niveau ; banc
  matériel sans écart nouveau ; sauvegarde prise pendant une recherche : 600 images identiques.
  Version d'INFO.VCD corrigée le 17 décembre : le lecteur n'accepte que 0200H ou 0101H en BCD ;
  `vcd.py` écrivait 0002H, d'où un disque refermé au menu (détail dans `CARTE_MPEG.md`).
  Le disque PAL fait main donnait « unrecognized CD-ROM header » sur console : il manquait la
  signature CD-XA001 du PVD, la disposition d'INFO.VCD et la classification des secteurs MPEG ;
  `vcd.py` est corrigé et un disque conforme (vcdimager) attend la gravure.
- Lecteur Video CD de Mimas (branche `lecteur-vcd`, 7 décembre) : ROM libre servie sans ROM de
  carte (`lecteur-vcd/`) ; le BIOS la lance sur un Video CD (lecture, pause, pistes, arrêt, liste)
  ou un Photo CD (photos une à une, diaporama ; Kodak Photo Sampler et un Portfolio vérifiés) ;
  menus des Video CD 2.0 (PSD : listes de lecture, de choix, de fin, segments, points d'entrée),
  chapitres. Vérifié aussi sur Flashdance et Crocodile Dundee II.
- Carte : Lunar MPEG-ban ne gèle plus quand on appuie sur START pendant une vidéo : registres du
  décodeur selon les sources de la bibliothèque MPEG de Sega (SBL 6.01) : 06H bit 14 = VBV vide,
  1AH bits 12 et 13 = remises à zéro du VBV et du décodage.
- Carte : flux d'une seule image (images fixes des menus) affiché ; transfert lancé dès qu'un
  secteur de fin est arrivé ; fin de flux aussi sur le bit EOF (PROVISOIRE).
  Sécurité et codes de zone recopiés du BIOS de l'utilisateur (BIOS v1.01 multinorme, États-Unis v1.00,
  Europe, Japon v1.00 et v1.01 vérifiés). PROVISOIRE : son arrêté pendant la pause de la carte.
- Fichiers .cue à un seul fichier pour plusieurs pistes (`cdbase.c`, `cd-libretro.c`) : les temps
  d'INDEX s'additionnaient d'une piste à l'autre (table des matières fausse après la piste 2) ;
  corrigé (temps comptés depuis le début du fichier, PREGAP ajoutés).
- À FAIRE : A7H-AAH (images fixes, tampon de secteurs), interpolation et flou, recherche d'image,
  son et listes de lecture des Photo CD Portfolio dans notre lecteur.

## Code mort (branche `nettoyage-code-mort`, 7 décembre 2026, non fusionnée)

Analyse reproductible `outils/code-mort/analyse.sh` (compilateur, gc-sections, cppcheck,
clang-tidy) et douze lots de retraits, un commit chacun : environ 18 000 lignes de Mimas et
549 600 lignes de bibliothèques tierces jamais compilées. Images, son, bancs, banc matériel et
sauvegardes d'état identiques. Détail, ce qui est gardé et pourquoi : `CODE_MORT.md`. À décider par
Francois : cdbase.c. Suite le même soir, sur décision de Francois : cartouches modem, ancien
moteur de voix du SCSP et includes inutilisés retirés (lots 10 à 12), même non-régression.

## Campagne de non-régression par parties rejouées (branche `campagne`, 8 décembre 2026)

`tests/campagne.sh` (une commande, sans surveillance) rejoue les parties de `tests/parties/` (voir son
`LISEZMOI.md`) : enregistreur F9 dans l'interface (appuis image par image, MSS de départ, disque,
options), rejeu `mimas-run --partie` sans fenêtre, empreintes image/son/état aux images clés,
comparaison aux attendus versionnés avec arrêt à la première image clé en écart (garde-fou en
images), recherche de la première image en écart contre les binaires de référence (reconstruits
depuis le commit des attendus), planche avant/après, extraits WAV, rapport HTML, code 1 en cas de
régression, `--accepter`. Première série : les 8 jeux de référence en parties programmées
(`programmer.py`, 6000 images ; en jeu pour NiGHTS, Guardian Heroes, VF2, Sega Rally, AITD,
Virtual Hydlide ; Daytona reste dans la démo, 3D Baseball au menu) et `nights-depart-mss`.
Vérifié : deux campagnes de suite identiques ; régression provoquée (mémoire de travail modifiée à
l'image 2500) trouvée à l'image 2500 dans les 8 parties concernées, la partie MSS restée identique.
Mémoire : 0,97 Go par mimas-run (MIMAS_MEM=2G), 8 parties en parallèle.

Akumajou Dracula X (8 décembre 2026, branche `akumajou`) : écran noir après le logo SEGA. Le jeu
envoie Seek 876DH, Seek pause, puis Play 876DH ; l'indicateur de fin de Seek (`cs2_recherche_pause`)
restait levé et la recherche du Play finissait en PAUSE sans livrer de secteur (le jeu attend
ensuite indéfiniment par Get Sector Number). Play l'abaisse maintenant. Ce n'était pas la
cartouche : le jeu n'est pas dans `db.c` et n'en exige pas (Mednafen : mémoire de sauvegarde).
La partie F9 de Francois partait d'un état déjà bloqué ; la campagne a `akumajou-demarrage`
(allumage jusqu'à la saisie du nom, 6000 images).

Die Hard Trilogy (8 décembre 2026, branche `die-hard`) : restait sur l'écran « SEGA ». Le maître
démarre l'esclave (SSHOFF, attente, SSHON), puis, dans son traitement du VBLANK-OUT, attend un MINIT
tant que le drapeau « esclave occupé » (2027C6F4H) est levé ; l'esclave, au démarrage, baisse ce
drapeau et s'endort sans écrire MINIT. Si le VBLANK-OUT tombe entre SSHON et la fin du démarrage de
l'esclave (fenêtre d'environ 8000 cycles), le maître attend pour toujours. L'endroit de SSHON dans
l'image dépend d'une boucle de remplissage du chargeur (C non optimisé, variables dans la pile,
4 x 128 Ko de VRAM du VDP2) : 16,5 cycles par tour dans Mimas, 18,2 sur le SH7604 de MiSTer simulé
(`outils/temps-sh7604/scu/prog_memset.S`), 18 dans Mednafen. Il manquait l'attente d'une lecture
mémoire (manuel de programmation SH-1/SH-2, 7.5) : l'instruction qui suit une lecture et lit le
registre chargé attend un cycle. Ajoutée dans l'interpréteur et le dynarec (`sh2LoadUse`,
`sh2int_mimas.h`), avec les essais MiSTer `prog_charge.S` : pas d'attente quand l'instruction
suivante est elle-même une lecture mémoire (MiSTer et Mednafen d'accord contre la lettre du manuel),
une écriture qui prend le registre attend (manuel et MiSTer). Le banc SH-2 compte l'attente dans sa
référence. Mednafen ne passe ce jeu qu'en cache d'instructions complet (sa base `db.cpp` : « Fixes
game hang »), même course. Partie `die-hard-demarrage` (allumage jusqu'à l'écran titre, sans
cartouche : Mednafen note que le jeu plante avec une extension de RAM). Toutes les durées des jeux
changent : attendus de campagne réacceptés. Non modélisé : le conflit IF/MA reste compté à un
demi-cycle par lecture en cache (MiSTer : moins quand des instructions sans accès suivent).

## Aquazone, image corrompue au démarrage (branche `aquazone`, 8 décembre 2026)

Écran de chargement et écran titre d'Aquazone - Desktop Life (Japon) : moitié basse de l'image en
bruit. NBG0 est un bitmap de 1024 x 256 en 32 768 couleurs (512 Ko : lignes 0-127 en banque A, 128-255
en banque B), VRAM non partagée, accès aux motifs en T0-T3 de A0 seulement. Le rendu Vulkan lisait le
bitmap dans toute la VRAM. Même cause que Konami Antiques : corrigée par le filtre des banques des
bitmaps (`gate_ok` de `vk_nbg.c`, commit 22ed82a55, branche `konami-cadre`), qui suffit aussi ici. Mednafen
(TileFetcher `cg_ok`), l'oracle et le VDP2 de MiSTer simulé sur l'état du jeu donnent le même noir ;
oracle = Vulkan sur toute la partie. Le manuel interdit ce réglage sans dire ce qui s'affiche : sur les
scènes du banc `CY BM 32K ACCES EN A/B`, MiSTer montre la sortie de la mémoire à la dernière adresse
présentée (écart connu, comme `P N0 16MC 2M0 2X2 PL0`). Partie `tests/parties/aquazone-chargement`
(enregistrée par Francois avec F9).

## Mimas dans RetroArch (branche `retroarch`, 20 décembre 2026)

Vérifié dans le RetroArch 1.22.2 d'Ubuntu (`tests/retroarch/lancer.sh`, 9 vérifications) ; guide
de l'utilisateur `docs/RETROARCH.md`. Corrigé :
- `vk_backend.c` : la `retro_vulkan_image` passée à `set_image` était sur la pile ; RetroArch
  garde le pointeur pour redessiner la dernière image (capture d'écran, images répétées) et
  plantait à la capture. Variable statique.
- `savestate.c` : une section incohérente découverte pendant l'application (cartouche d'un autre
  type) laissait la machine à moitié chargée ; RetroArch continue après un refus et le jeu
  partait en opcodes invalides. L'état courant est gardé avant d'appliquer et remis en cas d'échec.
- `mimas_language_id` : la valeur par défaut (EU) n'était pas une des valeurs proposées (English).
- Ajouts : `yabause/src/libretro/mimas_libretro.info` (fiche du cœur), et le paquet `.deb` pose le
  cœur et la fiche pour le RetroArch d'Ubuntu (`/usr/lib/<multiarch>/libretro`, `/usr/share/libretro/info`).
Pas essayés : rembobinage, run-ahead, netplay, succès (RetroAchievements), manettes physiques
(seul le clavier de Xvfb), Android.

Ancien tracé du VDP1 retiré (branche `sans-ancien-trace`, 21 décembre 2026), à la demande de
Francois : tracé des commandes par shaders compute hérité de Kronos (`VIDCSVdp1*Draw`,
programmes `DRAW_*`, maillage et aplats « améliorés », fil de fer), `MIMAS_VDP1=ancien` et le rendu
agrandi 2X/4X/8X qui l'utilisait, avec les options `mimas_resolution_mode` et
`mimas_force_downsampling`. Restent de `vdp1_compute.c` l'écriture, la relecture et l'effacement du
tampon d'image (`vdp1_prog_transfert.h`) et l'effet de bord des commandes de découpage (synchro des
écritures du processeur dans le tampon, `vdp1_clip_cmd`). Images identiques au point près
(référence, campagne partielle, banc matériel NTSC et PAL).

## Adresse de commande du VDP1 (branche `vdp1-adresse`, 22 décembre 2026)

Ogre Battle (partie `ogre-battle-premier-tableau`) ne se rejouait pas toujours pareil : environ un
lancement sur quatre, l'état du VDP1 différait à l'image 3420 (EDSR, LOPR, COPR, compte des
commandes), puis tout revenait identique. Cause : la liste de commandes du jeu court jusqu'au bout des
512 Ko de la VRAM ; l'adresse de commande de Mimas dépassait alors 7FFFFH et les commandes de découpe et
les liens suivants étaient lus hors de la mémoire du VDP1, dans ce que le tas contenait. Correctif
(`sys/vdp1/src/vdp1.c`, Vdp1DrawCommands) : l'adresse reboucle sur 512 Ko, comme le VDP1 de MiSTer
(VDP1.sv, CMD_ADDR) et Mednafen (CurCommandAddr). Attendus d'Ogre Battle réacceptés (image 3420,
état du VDP1 seulement).
- CMDLINK perd ses deux bits faibles, comme MiSTer et Mednafen (décision de Francois, 22 décembre
  2026 : « fais comme MiSTer et Mednafen »). Akumajou Dracula X (lien 0001H en A0H, images 2137 à
  2172) repartait de 08H au lieu de 00H ; seule différence d'image vue : un point parasite en (0,0),
  une image sur deux de 2325 à 2999, qui disparaît. Attendus d'Akumajou réacceptés.

## Code de Kronos jamais exécuté retiré (branche `cmdlink`, 22 décembre 2026)

Demande de Francois. Partis (2 100 lignes) : l'affichage à l'écran de Kronos (`core/osd`, compteur
d'images et messages dessinés sur l'image, police ; libretro forçait la version vide), les films
d'entrées de Yabause (`movie.c`, enregistrement des appuis ; rien ne permettait de les lancer, les
parties rejouées font ce travail) et `debug.c` (jamais compilé). Le compte des images par seconde
qui sert au rythme (`FPSDisplay`, `syncVideoMode`) reste.

## Mimas pour Android (branche `android`, 22 décembre 2026)

- `outils/android/construire.sh` : cœur arm64-v8a (Android 8 et plus) compilé par le NDK r27c depuis
  le CMake du cœur, sans changement du code ; ne dépend que de libc, libm et libdl.
- PROVISOIRE : pas encore lancé sur un téléphone ; envoyé à Francois pour un premier essai dans
  RetroArch pour Android. Dynarec ARM64 essayé sous qemu seulement. À FAIRE : interface autonome
  Android (SDL3, Gradle) si le cœur tient la vitesse.

## Mimas pour Windows (branche `windows`, 20 décembre 2026)

- `outils/windows/construire.sh` : `mimas_libretro.dll` compilée par MinGW-w64 dans Docker,
  liée en statique (seuls KERNEL32 et msvcrt importés). En-têtes Vulkan récupérés par CMake.
- PROVISOIRE : le dynarec SH-2 suit l'ABI System V, il est coupé sous `_WIN32`
  (interpréteur seul). À FAIRE : convention d'appel Win64 dans le dynarec.
- PROVISOIRE : `thr-linux.c` ne réveille pas un fil par SIGUSR1 sous Windows (sans effet).
- Vérifié sous Wine avec `mimas-run.exe` (même script) : images, son et état identiques au cœur
  Linux (Sega Rally, NiGHTS depuis un état, Rayman). À FAIRE : RetroArch pour Windows sur un vrai PC
  (sous Wine, son pilote Vulkan exige `VK_EXT_full_screen_exclusive`, absent de Wine).

## En cours

Étape 5 (chronologie) : déterminisme fait ; suite : instrumentation de la chronologie, puis ordonnanceur à horizons et SH-2 au cycle. Retrait d'OpenGL : question posée à Francois (ma recommandation : garder OpenGL en secours jusqu'à ce qu'il ait essayé Vulkan dans RetroArch et sur Android).

Lecteur de CD : le portage de Crash passe dans Mimas et échoue sur la console de Francois (30 décembre 2026). Drapeaux corrigés (branche `cd-drapeaux`) : 61H et 63H ne lèvent plus que DRDY, un peu après la réponse ; EHST vient après 06H, ou à la fin de 62H. Le port lu avant DRDY rend l'ancien contenu de sa FIFO (MiSTer) : l'ancien disque de Crash et l'image publiée de Wipeout plantent alors dans Mimas. Section MSS CS2 version 5. PROVISOIRE : durées de Mednafen (41 et 43 µs) et port lu avant DRDY ; relevés à faire avec le banc matériel sur console. Détail : `docs/modernisation/CRASH_LECTEUR_CD.md`.

## Processeurs hors SH-2 (branche `processeurs-annexes`, 5 décembre 2026)

Demande : valider de façon exhaustive, puis optimiser, les processeurs autres que les SH-2.
Références dans l'ordre : cœur MiSTer, Mednafen, documentation. La Saturn n'a pas de Z80 :
le processeur du son est un 68000.

- **DSP de la SCU** : réécrit dans `yabause/src/sys/scu/src/scudsp.c` d'après `DSP.sv` du
  cœur MiSTer (instruction lue d'avance, drapeau V, LOP sur 12 bits, LPS, BTM, conditions,
  attente pendant un DMA, pas à pas, pause). Banc `tests/scu-dsp` : un modèle de référence
  en C passe par les mêmes états que le DSP de MiSTer simulé (Verilator), cycle par cycle,
  sur 22,9 millions d'essais ; Mimas n'a aucun écart avec ce modèle (avant : 3,2 millions
  sur les seules commandes d'opération) ; boucle de calcul 32 % plus rapide. Sauvegardes de
  la SCU en version 6, les anciennes sont converties. En jeu : 24 jeux, 3 000 images, 23
  empreintes identiques (Sonic R et Quake se servent du DSP, le BIOS aussi au démarrage) ;
  Tomb Raider change d'une passe à l'autre avec ou sans le changement.
  - PROVISOIRE : adresses (RA0, WA0, pas, maintien) et durée du DMA du DSP, qui dépendent de
    la SCU et des bus ; chargement de programme par DMA non suivi d'un MVI vers PC.
- **68000** : Musashi corrigé d'après FX68K, le 68000 du cœur MiSTer, simulé sur le million
  de tests SingleStepTests/680x0 et 400 divisions par zéro (banc `tests/m68k`). Hors erreurs
  d'adresse : 822 348 tests conformes sur 822 348, durée comprise (773 454 avant). Corrigés :
  BCD, DIVU, DIVS, durée de MULU et MULS, CHK, TAS, BCHG, BCLR, BSET, LINK A7, Bcc à
  déplacement FFH, 37 durées fixes. Images des huit jeux de référence inchangées ; le son
  change (durées d'instructions), à faire écouter par Francois. `mimas-run --son` donne
  l'empreinte du son.
  - Non couvert : erreurs d'adresse (Musashi est compilé sans), interruptions, STOP, trace.
- **DSP du SCSP** : trois écarts corrigés (bit NOFL lu au bit 15 au lieu du bit 8, programme
  arrêté au dernier pas non nul au lieu des 128 pas, adresse mémoire sur 18 bits au lieu de
  19). Banc `tests/scsp-dsp` contre le DSP de Mednafen : aucun écart sur 100 000 programmes
  (2 994 essais sur 3 000 différaient avant). Images de Sega Rally identiques toutes les 250
  images sur 4 250 ; l'empreinte de fin de passe de ce jeu change (la dernière image n'est pas
  livrée au même instant, le fil son étant plus chargé).
  - PROVISOIRE : le cœur MiSTer n'est pas encore simulé pour ce DSP (seule la disposition des
    champs de l'instruction a été confrontée, identique à Mednafen).
- **SCU (registres, interruptions, minuteries, DMA)** : corrigée d'après la SCU du cœur MiSTer
  simulée avec son SH7604 (banc `tests/scu`, 1 944 scripts joués des deux côtés ; 799 en écart
  avant, aucun après). Interruptions : IST = en attente, une seule présentée à la fois, IMS à
  BFFFH à la prise. DMA : moteur repris de Mednafen avec ses tables dressées cas par cas
  (transferts non alignés, RUP, WUP, mode indirect, DMA illégal), bus comme MiSTer.
  Minuteries comme MiSTer. Sauvegardes de la SCU en version 7 (état du moteur de DMA).
  - **À confirmer par Francois** : hors des cas courants (source ou destination non alignée,
    pas d'écriture de 2 vers la RAM haute, adresse d'écriture finale, bus B vers bus A), la SCU
    de MiSTer ne finit pas le transfert ou diffère de Mednafen ; c'est Mednafen qui est retenu
    (376 scripts), contre l'ordre habituel des références. Détail dans `tests/scu/LISEZMOI.md`.
  - PROVISOIRE : durée des DMA et arrêt du SH-2 pendant un transfert (découpage par tranches
    d'origine) ; DMA du DSP à travers la SCU ; DSTP ; priorité entre niveaux de DMA.

## Banc de test matériel (branche `banc-materiel`, 4 décembre 2026)

Nouvelle démarche de validation demandée par Francois : un programme Saturn autonome qui
parcourt les capacités documentées et compare à la doc Sega, plutôt que des dizaines de jeux.
Tout est dans `tests/materiel` (`LISEZMOI.md`, plan dans `COUVERTURE.md`, écarts dans
`ECARTS.md`).

- Fait : socle (disque amorçable, bloc de résultats lu par `mimas-run --banc`, rapport,
  référence enregistrée par rendu) et tranche 1 du VDP1, 73 vérifications par relecture du
  tampon de tracé. `retro_get_memory_data` expose la mémoire de travail haute.
- Étendu le soir même aux cas d'usage des jeux : scènes capturées (`rom/scenes.c`) pour les
  fenêtres du VDP2 dans toutes leurs combinaisons, les sprites du VDP1 dans le VDP2 (types,
  priorités, RVB et palette, décalages, calcul de couleur), et valeurs limites du VDP1.
- Puis aux tickets GitHub de Mimas : règles énoncées dans les tickets et 91 réglages de
  fenêtres tirés de 432 sauvegardes d'état (`outils/tickets_yss.py`). Référence documentaire :
  VDP1 et VDP2 corrigés (Mimas Team Fixes v1.0).
- Les 338 tickets à pièces jointes sont classés dans `tests/materiel/TICKETS.md`.
- Objectif fixé par Francois : couverture complète du VDP1 et du VDP2. Feuille de route par
  tranches dans `tests/materiel/COUVERTURE.md` ; moyen : un modèle de référence du VDP2 sur
  l'hôte (`tests/materiel/modele/vdp2ref.c`). Deux tranches faites : 255 scènes de plans NBG à contenu aléatoire
  (cellules et bitmaps, de 16 à 16 M de couleurs, CRAM modes 0 à 2).
- Résultat après les corrections du fil VDP1/VDP2 (0722fb179, a1ee35c46) : 881 vérifications,
  704 conformes, 177 écarts (écarts confrontés au code du cœur MiSTer le 5 décembre :
  `tests/materiel/MISTER.md`) : plans en 2048 couleurs affichés noirs (45 scènes), couleurs 24 bits
  décalées (5), zoom et réduction (44 : Mimas échantillonne au centre du point d'écran au lieu de tronquer),
  mosaïque (16 : absente sur NBG1 à NBG3, dernière ligne du pavé au lieu de la première),
  défilement par colonne (7 : table décalée d'une entrée), zoom par ligne (8, même cause que le zoom),
  et 2 provisoires (tickets 643 et 908), identiques en OpenGL et en Vulkan. Historique dans `tests/materiel/ECARTS.md`.
- 5 décembre : RBG0 avec tables de coefficients et modes de paramètres 2 et 3 (15 scènes) puis
  sprites (tranche V2-7 : RVB et palette mêlés, types 8 à F, condition par le bit de la palette,
  15 scènes). 896 vérifications, 714 conformes. PROVISOIRE : types 8 à F lus sur l'octet bas d'un
  tampon 16 bits (attendu MiSTer) ; rapport avec SPCCCS = 3 (le bulletin SOA-7 et MiSTer divergent) ;
  point de couleur 0 avec d'autres bits à 1 (manuel muet).
- 5 décembre (suite) : RBG1, RBG0 en bitmap, écran de couleur de ligne, fond par ligne, gradation
  (62 scènes) : 958 vérifications, 727 conformes. Nouveaux écarts de Mimas : CRAM mode 0 sans recopie
  dans la moitié haute, pas de calcul étendu sous l'écran de ligne, RBG1 absent avec la mosaïque.
  PROVISOIRE : bord gauche de la gradation (attendu MiSTer). `lancer.sh` passe à 60 000 images.
- 5 décembre (suite) : modes d'écran (352, 640, 704 points, 240 lignes) et VDP1 en 8 bits haute
  résolution : 981 vérifications, 732 conformes en OpenGL, 737 en Vulkan (les cinq scènes en 240
  lignes ne sont en écart qu'en OpenGL : lignes 227 à 229). VDP1 en 8 bits : Mimas ne trace ni
  n'affiche le tampon où le manuel le place.
- 5 décembre (suite) : registres lus (TVSTAT, HCNT, VCNT) : 1001 vérifications, 739 conformes. Mimas :
  HCNT toujours à 0, pas de HBLANK pendant le retour vertical, compteur V différent de MiSTer.
- 5 décembre (suite) : entrelacés simple et double densité (6 scènes) : 1007 vérifications, 743
  conformes ; Mimas ne masque pas le bit 0 des coordonnées verticales des fenêtres en double densité.
- 5 décembre (suite) : changements en cours d'image (8 scènes, V2-12) : 1015 vérifications, 744 conformes.
  En OpenGL, Mimas ignore un changement de défilement en cours d'image et rend toute l'image avec la
  VRAM de fin d'image ; le rendu Vulkan (par bandes) est conforme sur ces trois scènes. Les deux rendus
  ignorent un changement de calcul de couleur en cours d'image.
- 5 décembre (suite) : VDP1 V1-4 (changement et effacement manuels, VBE, ENDR, LOPR, COPR) : 14
  vérifications conformes. 1029 vérifications, 758 conformes (OpenGL).
- 5 décembre (suite) : V1-2, tracé quelconque du VDP1 (35 scènes) avec pour attendu le VDP1 du cœur
  MiSTer simulé par Verilator (`tests/materiel/modele/vdp1_mister`, image Docker `mimas-verilator`) :
  1064 vérifications, 759 conformes. PROVISOIRE : tous ces attendus. Mimas n'a pas l'anticrénelage
  du VDP1 ni les points écrits deux fois (calculs de couleur redoublés).
- 5 décembre (après-midi) : règle de Francois « MiSTer, puis Mednafen, puis la doc » appliquée : attendus
  tirés de MiSTer plus provisoires (2 restent), SPCCCS = 3 et fenêtres hors écran selon MiSTer.
  1064 vérifications, 754 conformes (OpenGL).
- 5 décembre (soir) : VDP2 de MiSTer simulé (`tests/materiel/modele/vdp2_mister`), identique au modèle
  du manuel sur 463 scènes sur 552 ; 9 scènes de cycles VRAM (V2-10). 1073 vérifications, 762 conformes.
  À traiter : les 83 scènes où MiSTer et le modèle divergent (liste dans ECARTS.md).
- 5 décembre (nuit) : divergences MiSTer/modèle triées (calcul étendu, colonnes, accès T4 de NBG1, zoom au
  quart ; coefficients encore ouverts) ; V1-5 commencé : FRT de Mimas environ 6 fois trop rapide, tracés
  du VDP1 2 à 5 fois plus lents que le VDP1 de MiSTer simulé (provisoire). 1083 vérifications.
- 5 décembre (soir) : passe PAL (`lancer.sh --pal`, disque en zone E) avec 256 lignes ; VDP2 de MiSTer
  simulé aussi en haute résolution, entrelacé et PAL ; 520 scènes sur 561 identiques au modèle. Après la
  fusion de `processeurs-annexes` dans `modernisation`, réenregistrer les références du banc.
- Corrigé dans la branche, **à valider par la non-régression des jeux** : relecture du tampon
  de tracé périmée après un tracé sans changement de tampon (`sys/vdp1/src/vdp1.c`).
- PROVISOIRE : deux attendus (sprite agrandi et déformé à l'échelle 1) ; aucun attendu n'a
  encore été confirmé sur MiSTer ou console.
- Suite : enchaînement VDP1 vers VDP2 dans le temps (FBCR, effacement, EDSR/LOPR/COPR), ombres,
  fenêtre de calcul de couleur, RBG0, plans à contenu ; puis SCU, SMPC, SCSP, CD-block.

- **Recompilateur dynamique SH-2** (fusionné dans `modernisation` et cœur SH-2 par défaut
  sur décision de Francois, 4 décembre 2026 ; détail dans `SH2_DYNAREC.md`, skill `dynarec-sh2`).
  - Couche au-dessus de l'interpréteur : ne compile que ce que l'interpréteur a décodé,
    suspend ou tue ses blocs dès qu'une entrée de `cacheCode` change (`cacheSet`), appelle
    les mêmes fonctions mémoire, teste la fin de tranche après chaque instruction, relit le
    créneau de retard. Émetteurs x86-64 et ARM64 (`sh2dyn.c`, `sh2dyn_x64.h`,
    `sh2dyn_a64.h`). Cœur par défaut ; `MIMAS_SH2=interp` pour l'interpréteur.
  - Vérifié : banc `tests/sh2` à l'empreinte de référence pour le dynarec dans ses deux
    modes (x86-64 ; ARM64 sous qemu) ; les huit jeux de référence et Burning Rangers
    identiques à l'interpréteur à chacune des 6000 images (`MIMAS_SH2_TRACE`, `frontend/test/sh2-dynarec.sh`).
  - Mesuré (x86-64, 6000 images, SH-2+SCU) : 19 à 32 % de temps en moins selon le jeu
    (Virtua Fighter 2 18,8 s → 13,8 s ; Daytona 19,8 s → 13,4 s ; Burning Rangers 24,0 s →
    19,5 s ; tableau dans `SH2_DYNAREC.md`). À refaire machine calme.
  - PROVISOIRE : ARM64 jamais lancé sur un téléphone (qemu seulement), vitesse ARM64 non
    mesurée ; accès directs à la RAM haute couverts par les traces de jeux, pas par le
    banc. Le build Android `jni/` ne compile pas aujourd'hui (rendu OpenGL, `VERSION`),
    sans rapport avec le dynarec.
  - À FAIRE : essai sur un téléphone ; option libretro ; RAM basse en accès direct, sauts calculés sans répartiteur.

- **Étape 5, ordonnancement** (branche `ordonnanceur`, fusionnée dans modernisation le 5 décembre 2026 avec l'accord de Francois ; détail dans
  `ORDONNANCEUR.md`). Décisions de Francois du 4 décembre 2026 : l'ordonnancement peut
  changer s'il est plus efficace ; ordre : quantum, attentes, puis cache.
  - Quantum d'entrelacement maître/esclave/SCU : jusqu'au prochain événement de la ligne,
    128 cycles au plus (`sh2RunSpan`, `MIMAS_STEP=32` pour l'ancien). Le plafond vient de
    Mass Destruction, qui ne tolère pas 256 cycles d'écart entre les deux SH-2.
  - Le DSP du SCU garde son demi-cycle d'une tranche à l'autre (il en perdait à chaque
    tranche impaire). CHANGE LA CHRONOLOGIE, comme le quantum : les empreintes de référence
    sont à réenregistrer à la fusion (fait le 5 décembre 2026, fusion dans modernisation).
  - Dynarec : SLEEP en une opération ; boucles d'attente sur un sémaphore en mémoire ou sur
    le registre d'état du FRT sautées d'un coup, à l'identique de l'interpréteur.
  - Vérifié : banc matériel identique à la référence ; huit jeux de référence et 36 jeux de
    test aux mêmes écrans ; `determinisme.sh` stable ; traces dynarec = interpréteur.
  - Mesuré (SH-2+SCU, 3000 images) : Virtua Fighter 2 6,2 s → 4,8 s ; Sega Rally 10,4 s →
    7,9 s ; Guardian Heroes 8,2 s → 5,4 s ; Daytona 6,5 s → 5,3 s.
  - Astal ne démarre qu'avec le cache émulé (course maître/esclave sur le masque du SCU,
    décidée par la vitesse d'exécution). Le cache émulé coûte ×4 sur le temps SH-2 et le
    dynarec n'y gagne rien : prochain chantier.

- **Temps d'accès du SH-2 d'après MiSTer** (branche `ordonnanceur`, 5 décembre 2026, décision
  de Francois ; détail dans `CACHE_SH2.md`). Coûts de bus cache allumé et éteint suivant le
  bit CE, lecture d'instruction cache éteint, ancienne pénalité de rangée retirée. Banc SH-2
  identique, traces dynarec = interpréteur, huit jeux de référence aux mêmes écrans.
  Mass Destruction (introduction absente) : corrigé le 5 décembre 2026, ce n'était pas le bloc
  CD mais une course entre les deux SH-2 dans la file de commandes du jeu ; le quantum descend à
  16 cycles pendant 1024 cycles après chaque écriture d'un SH-2 en RAM de travail par la zone
  sans cache (`MIMAS_SIGNAL=0` pour s'en passer, détail dans `ORDONNANCEUR.md`).
  Mortal Kombat II (arrêt après le logo Probe avec le cache toujours émulé) : corrigé, une
  instruction rejouée après un bus suspendu relisait le port de données du CD
  (`SH2_BUS_STALLED`, `ORDONNANCEUR.md`).
  Temps des accès du SH-2 aux zones derrière le SCU (registres, bloc CD, cartouche, VDP1,
  VDP2, SCSP) mesurés sur le SH7604 et le SCU de MiSTer simulés (`outils/temps-sh7604/scu`) :
  lecture bloquante, écritures dans le tampon du SCU (`CACHE_SH2.md`). PROVISOIRE : cibles du
  bus B prêtes tout de suite, un tampon par processeur. Banc matériel réenregistré : la
  vérification « demi-transparence sur fond MSB 0 » du VDP1, sensible au temps, passe conforme.
  PROVISOIRE : BIOS, RAM basse et bus A/B sans attente externe ; instructions toujours en cache.

- **Cache du SH-2 réaligné sur le manuel SH7604** (branche `ordonnanceur`, 5 décembre 2026,
  détail dans `CACHE_SH2.md`) : structure conforme (bits V, quatre voies, tableau de données
  commun, par processeur), toute la partition 0x0, instructions dans le cache (code exécuté
  depuis la ligne en cache), temps d'accès de MiSTer y compris l'attente de DCC.sv sur BIOS et
  RAM basse, accès directs du dynarec avec ces coûts. 44 vérifications du cache dans le banc
  matériel, toutes conformes. Le cache est toujours émulé (option `mimas_usecache` sans
  effet, demande de Francois) et le dynarec lit ses instructions par le cache dans son code
  natif. PROVISOIRE : bus A et B sans attente, quelques coûts déduits par proportion (état du
  cache et du bus écrits dans les sauvegardes depuis la branche `savestate`). À FAIRE : le dynarec a perdu une partie de son avance
  (succès de cache des instructions et des données traités par appel de fonction).

- Écran éteint (6 décembre, demande de Francois) : le rendu Vulkan rend chaque image écran éteint (il figeait la
  dernière) et efface à la couleur de l'écran de fond si BDCLMD (noir sinon). Banc matériel : E ECRAN ETEINT
  BDCLMD 0 et 1 conformes ; jeux de référence identiques.
- Banc matériel (7 décembre, soir, Francois : « ajoute la carte MPEG et les durées de tracé du VDP1, et les
  petits restes du 7604 » puis « tout côté durées sur le VDP1 ») : 35 scènes de durée du VDP1 contre MiSTer
  simulé (tous modes de couleur, calculs de couleur, maillage, HSS, MSB, découpes et pré-découpe, 8 bits,
  rotation, HDTV, double entrelacement, commandes sautées, sauts, appels), comparées à la référence ;
  effacement pendant le retour vertical borné par la formule du manuel (VDP1 4.3) avec 140 points retirés par
  ligne au lieu de 200 : la table 4.5 laisse une ligne noire sur l'écran titre de Guardian Heroes, que la
  console efface (capture de Francois) ; 140 est le plus grand retrait qui l'efface, réparti sur chaque ligne
  (décision de Francois, PROVISOIRE) ; MiSTer, qui ne
  lit VBE qu'au début du retour vertical, n'efface pas du tout (paysage resté, rejeu
  tests/materiel/modele/vdp1_mister/vdp1rejeu.cpp) ;
  carte MPEG (`tests/mpeg`) dans `tests/console.sh` avec sa référence ; DMAC en priorité fixe et
  tournante, CMIE du BSC, MSTP4. Mimas corrigé : commande sautée du VDP1 à 50 cycles (16 avant),
  DMAC arrêté quand DME = 0 (il
  transférait), priorité tournante unité par unité, interruption CMIE, MSTP4.
- Banc matériel (7 décembre, fin d'après-midi, Francois : « couvre le 7604 et le SCU ») : `rom/sh7604.c`
  (exceptions 4, 6, 9, 10 et TRAPA avec PC et SR empilés, INTC par VCRWDT et VCRDMA, ICR, DMAC en toutes
  tailles et deux voies, BSC, SLEEP, MSTP1, veille profonde réveillée par la NMI) et attentes du bus A en
  CS1 (`rom/scu.c`). Mimas corrigé (`sh2core.c`, `sh2int.c`) : écriture des registres du BSC sans la clé
  A55AH ignorée, compteur de rafraîchissement RTCNT et CMF, SBYCR relu, MSTP1 (FRT remis à zéro et
  arrêté), sortie de veille profonde par la NMI (FRT et DMAC remis à zéro), AE du DMAC sur adresse non
  alignée. Exceptions d'erreur d'adresse faites le 7 décembre (branche `ecarts-restants`, voir plus bas,
  « Écarts restants du banc ») ; À FAIRE : interruption CMIE du BSC. PROVISOIRE :
  la veille profonde se quitte aussi par une autre interruption. Jeux de référence identiques sauf
  Virtua Fighter 2 : il passe par la veille profonde au changement d'horloge, la remise à zéro du FRT au
  réveil décale sa démo de quelques images (même déroulé, empreinte réenregistrée).
- Banc matériel (7 décembre, après-midi, demande de Francois : INTBACK en plusieurs paquets, bruit et
  vitesses d'enveloppe du SCSP) : INTBACK des périphériques lu paquet par paquet (deux adaptateurs de six
  manettes 3D : 86 octets en 3 paquets, SR PDL et NPE, suite par bit 7 d'IREG0 inversé, arrêt) ; le SMPC
  de Mimas ne signalait jamais de données restantes (NPE), recopiait mal la suite et n'acceptait que le
  bit 7 à 1 : corrigé d'après le manuel et Mednafen (`smpc.c`, flux des deux ports mis bout à bout).
  `mimas-run --manettes` pose jusqu'à 12 ports (adaptateurs). SCSP : les 124 vitesses d'enveloppe
  (AR, D1R, D2R, RR de 1 à 1FH) et le bruit (SSCTL 1) contre le modèle de Mednafen, conformes. NTSC 1792
  conformes sur 1817, PAL 1801 sur 1826 (mêmes 25 écarts qu'avant). PROVISOIRE : après un INTBACK d'état
  avec PEN interrompu par le retour vertical, une suite tardive est encore acceptée (Sega Rally répond une
  image plus tard et attend les données des périphériques ; l'ancien Mimas les lui donnait par accident,
  sans quoi il reste sur un écran gris). Jeux de référence identiques sauf Guardian Heroes (même scène, une
  ligne de texte décalée de quelques images), empreinte réenregistrée.
- Banc matériel (7 décembre, matin) : minuteries du SCSP attendues en fenêtre (chargement de TIM au premier
  coup d'horloge, Mednafen et MiSTer) ; durées au FRT rapportées à la norme et à l'horloge (DOTSEL) ; minuterie
  0 et V-Blank OUT selon MiSTer et Mednafen ; K CRAM contre l'oracle (décision de Francois) ; SCSP : LFORE
  appliqué et LFO de toutes les tranches. NTSC 1566 conformes sur 1597, PAL 1577 sur 1606. Restent surtout le
  tampon 8 bits du VDP1 en haute résolution, la durée de ligne selon l'horloge en NTSC (branche horloge-ligne),
  RBG0 2x2 256 couleurs hors zone, la gradation aux colonnes 0 et 1 et T812.
- Écarts corrigés ensuite (6 décembre au soir) : HCNT compté au point près (HCT de MiSTer ; drapeau
  HBLANK pendant le retour vertical : À FAIRE avec le cadencement des lignes, fil du bus au cycle) ;
  CKCHG du SMPC en 101,6 ms avec OREG31 et MSHNMI (NiGHTS, Virtua Fighter 2 et Sega Rally démarrent plus
  tard, empreintes réenregistrées) ; bloc CD : Get Sector Data lisible en 16 bits (régression de
  a6abe2eba) et numéro du filtre dans CR3. Banc : NTSC 1532 conformes sur 1597, PAL 1529 sur 1606.
  Restent surtout le rendu Vulkan (calcul de couleur, gradation, coefficients en CRAM, tampon 8 bits du
  VDP1), le cadencement des lignes et 9 scènes de changement en cours d'image décalées d'une ligne depuis
  la fusion 3e2d12d88 (signalées).
- SCSP (6 décembre au soir, Francois : « oui corrige ») : enveloppe reprise de Mednafen (RunEG ; rustines
  « Darius Gaiden » et « EGHOLD force AR » retirées : à vérifier dans Darius Gaiden), LFO, SBCTL, SSCTL,
  MDL 0 à 4, sortie MIDI, moniteur de tranche, DMA des registres vers la mémoire. Tranche SCSP du banc :
  71 conformes sur 72. Images des jeux de référence identiques avec et sans ces corrections.
  PROVISOIRE : registre de bruit et compteurs du MIDI hors des sauvegardes d'état.
- Banc matériel : scènes `T IT SCU` corrigées (le gestionnaire récrit IMS, remis à BFFFH à chaque prise) ;
  Mimas applique le défilement écrit dans l'interruption HBLANK-IN une ligne trop tôt (relevé des
  registres un pas après l'interruption) : PROVISOIRE. NTSC 1514 conformes sur 1597, PAL 1511 sur 1606 ;
  deux passes de suite identiques.
- Banc matériel, couverture (6 décembre au soir, demande de Francois : « un banc à 100 % ») : SH-2
  esclave (SSHON, SSHOFF, BCR1, diviseurs, MINIT et SINIT, caches indépendants), registres du bus A et
  version de la SCU, bit ID du cache, sortie des tranches du SCSP relue par le DSP (TL, enveloppe,
  hauteur, boucles, LFO, FM, SBCTL, SSCTL, PCM 8 bits) et MIDI, décalage de couleur en CRAM modes 1 et 2,
  fonctions spéciales des bitmaps. NTSC 1500 conformes sur 1595, PAL 1496 sur 1604. Nouveaux écarts de
  Mimas, dans `scsp.c` (SBCTL et SSCTL ignorés, ALFO trop profond, PLFO trop faible, MDL 1 à 4 actif,
  attaque lente trop rapide, sortie MIDI jamais vidée) : voir `tests/materiel/ECARTS.md`.
- CD (6 décembre, demande de Francois) : temps de recherche du bloc CD selon le modèle de Mednafen
  (`cs2_duree_recherche_us` dans `cs2.c`, pour Seek Disc par adresse et le départ de Play Disc ;
  Seek rend PAUSE à la fin, plus instantané). Banc matériel : `CD RECHERCHE` conformes (borne de
  500 ms du manuel respectée). Empreintes de référence changées et réenregistrées pour NiGHTS,
  Virtua Fighter 2 et 3D Baseball (chargements décalés, images vérifiées) ; après la fusion de
  `modernisation` (3e2d12d88) : NiGHTS 02342BE29D5E7676, Virtua Fighter 2 BAB42EF9804B149F,
  3D Baseball E9D10A27A29AE0C7, les cinq autres identiques à `modernisation`. Banc matériel sur la
  fusion : NTSC 1433 conformes sur 1522, PAL 1433 sur 1531.
- SMPC (6 décembre, demande de Francois) : SR après INTBACK reporte les modes des ports P2MD et P1MD
  d'IREG1 (Mimas les prenait d'IREG0, et pas du tout pour un INTBACK des périphériques seuls) ;
  vérifié par le banc matériel (`MANETTES 0 OCTET SR`).
- Reprise de `modernisation` (909c35ab9, 5 décembre au soir) : banc en Vulkan seul (OpenGL
  abandonné), références NTSC (1131 vérifications, 818 conformes) et PAL (1140, 824) ; banc des
  caches du SH7604 conforme. `lancer.sh --tout` fait les deux passes en parallèle (2 min 30) et
  les scènes sont comparées en parallèle. PROVISOIRE : onze scènes de réduction de NBG0/NBG1
  rendues différemment d'un lancement à l'autre par Mimas (marquées `~` dans les références,
  statut seul comparé) ; réglé depuis, voir « Réductions des NBG : déterminisme » ci-dessous.

- **Réductions des NBG : déterminisme** (6 décembre 2026, branche `filtres-reductions`).
  - Cause : l'ancien tracé des cellules par le processeur (retiré en 7cdae5e85) dessinait chaque
    cellule en quadrilatère texturé tiré d'un atlas et échantillonnait au centre du point d'écran,
    soit (compteur + 0,5) × incrément. En réduction exacte (×1/2, ×1/4, et certaines positions de
    X2AB avec fraction) chaque échantillon tombe pile sur la frontière de deux points de l'atlas : le
    point retenu dépend de l'arrondi flottant des coordonnées interpolées, donc de la position de la
    cellule dans l'atlas et du découpage en bandes, qui variaient d'un lancement à l'autre (atlas et
    cache des motifs remplis par le fil VDP2). D'où des points isolés différents le long des bords de
    cellules. Le déclencheur exact de la variation de la liste de quadrilatères n'a pas été isolé : ce
    code n'existe plus.
  - Correction : le calcul des NBG ligne par ligne sur le GPU (b6fd2a833, `vk_nbg.c`) prend la
    coordonnée du manuel en entiers, partie fractionnaire jetée, sans atlas ni cache ni dépendance au
    fil : déterministe par construction. Aucun nouvel état émulé (rien à ajouter aux MSS).
  - Preuve : tranche « plans » du banc (`BANC_TRANCHES=4`, 615 scènes) jouée 5 fois avec le cœur de
    la branche, une prise du verrou par passe : les 615 captures identiques octet pour octet entre les
    5 passes. Le cœur 7cc2e4720 avec `MIMAS_VDP2_NBG=cpu` (ancien tracé), 2 passes : 6 scènes de
    réduction diffèrent (`Z N0 016C X200 Y200 E/F`, `Z N0 016C X2AB Y7FF E/F`, `Z N1 016C X400 Y400 F`,
    `Z N1 256C X200 Y200 E`), toutes de la liste des onze ; aucune autre. Planche :
    `~/workspace/kronos-claude-filtres-captures/reductions-determinisme-avant-apres.png`.
  - Sources : réduction à la moitié (8 scènes `X200`) : Mimas = modèle du manuel = VDP2 de MiSTer
    simulé (`vdp2sim`, 0 point d'écart) ; Mednafen fait le même calcul (`T_DrawNBG` : `xc >> 8`,
    `xc += xcinc`). Réduction au quart (8 scènes `X400`, `X2AB`) : Mimas = manuel = Mednafen ; MiSTer
    diverge, la 3e cellule de chaque groupe de 8 points prend la palette et le retournement de la 2e
    (et sur NBG1 la 4e cellule n'est pas affichée). Règle retrouvée au point près sur les 8 scènes ;
    dans le code de MiSTer elle vient d'un indice de place partagé avec la réduction à la moitié en
    256 couleurs, ce qui ressemble à une erreur du cœur. Mimas a été aligné sur MiSTer (d9e029de9),
    puis ramené au manuel et à Mednafen (règle de Francois du 6 décembre 2026, 19 h 33 UTC : le manuel corrigé prime ; quand il est clair, MiSTer seul ne l'emporte pas) : écart MiSTer non suivi,
    les 8 scènes restent en écart dans les références (`tests/materiel/MISTER.md`). Planche :
    `~/workspace/kronos-claude-filtres-captures/reduction-quart-kronos-mister.png`.

## Écarts du banc matériel corrigés (branche `ecarts-banc`, 6 décembre 2026)

Branche partie de `modernisation` (b6fd2a833) avec `banc-materiel` (99621bd58) fusionnée, non
fusionnée dans `modernisation` (accord de Francois attendu). Détail des correctifs, de leurs sources
et des écarts restants : `tests/materiel/ECARTS.md`, section « Corrections de l'émulateur ».

- Banc matériel : 955 conformes sur 1194 avant (NTSC), 1016 sur 1226 après (section SMPC en plus).
- Corrigé : CRAM repliée (mode 0 écrit dans les deux moitiés, indice sur 11 bits) ; décalage de couleur
  exact (toute image sortait avec +1 par composante) ; code transparent RVB du VDP1 au bit 15 ; fenêtres
  aux coordonnées hors de l'écran ; SMPC (SETTIME, OREG31, octets d'état, durée des commandes) ; rapport
  du fond en deuxième image ; CEF du VDP1 à l'écriture de PTMR = 1.
- Conséquence pour la non-régression : toutes les empreintes d'image changent (une unité sur 8 bits),
  et la durée des commandes du SMPC décale d'une image ou plus trois jeux de la campagne (Batsugun,
  Konami Antiques MSX, Astra Superstars). Les campagnes se comparent donc point par point avec une
  tolérance, pas par empreinte ; les empreintes de référence sont à réenregistrer à la fusion.
- PROVISOIRE : durée d'INTBACK avec périphériques inchangée (hors du banc) ; `SNDON DUREE` en écart en
  PAL (la durée d'une commande est comptée par pas de ligne, 20 cycles du SMPC de jeu).
- Non traité ici : RBG (refaits par le fil « rendu Vulkan seul »), tracé exact du VDP1, tampon du VDP1
  en 8 bits, en rotation et en double entrelacement, compteurs H et V.
- Suite (6 décembre, matin), après refusion de `modernisation` (RBG par ligne) et du banc à jour :
  banc 1278 conformes sur 1384 (NTSC), 1282 sur 1393 (PAL), aucun recul. Corrigé : bloc CD (table
  des matières et informations de fichier en 32 bits, Get Hardware Info, PROVISOIRE d'après
  Mednafen ; un transfert de données ferme le transfert d'informations) ; registre TEMP du FRT
  (une retenue entre les deux octets faussait FRC de 256 : c'était le « FRT 16 fois trop vite ») ;
  SCSP qui perdait la part de ligne inférieure à un échantillon (2 échantillons par ligne au lieu de
  2,8, rattrapage en fin d'image) ; diviseur du SH-2 (SIGFPE sur 80000000H / FFFFFFFFH, dépassement
  comme le DIVU de MiSTer) ; WDT qui débordait à chaque image. Détail : `tests/materiel/ECARTS.md`.
- Campagne des 36 jeux (`frontend/test/jeux-vdp2.txt`, 6000 images) : les 36 vont au bout, 1499 s
  au total contre 2094 s avec les binaires de jeux-final (même machine, six jeux à la fois). Un jeu
  prend de 26 à 59 s. `jeux.sh` lance au plus six jeux (borné par la mémoire disponible, 3 Go par
  jeu ; un mimas-run prend 1,2 Go, stable), arrête un jeu au bout de 5 min (« DÉLAI DÉPASSÉ »),
  relève la durée de chaque jeu, et ne prend le verrou commun que par lot.
- Athlete Kings (Europe) : écran noir à partir de l'image 600, déjà avant ces correctifs (binaires
  de `modernisation` et d'avant la branche). Le SH-2 attend « OK » (4F4BH en 3C2AH de la mémoire du
  son) du pilote son chargé à l'image 622 ; le 68000 se perd une quarantaine d'images après SNDON.
  Le jeu marche avec l'ancien fil son (MIMAS_SCSP_THREAD=1), pas en mode synchrone ni en horizons :
  défaut du 68000 entrelacé avec les SH-2, À FAIRE (trace du 68000 comparée entre les deux modes).
- Fins de ligne : deux commits (CD, SMPC) avaient converti des fichiers CRLF en LF ; rétablis.

## Écarts restants du banc (branche `ecarts-restants`, 7 décembre 2026)

- Exceptions d'erreur d'adresse du SH7604 (manuel matériel SH7604, 4.3, 4.6, 4.7, 4.8.3 ; seule source) :
  - processeur (vecteur 9) : mot à une adresse impaire, mot long hors d'une limite de mot long, en lecture
    comme en écriture. Contrôle dans `SH2MappedMemoryRead/WriteWord/Long` (`memory.c`) : un test par accès,
    qui pose `aeVec` et fait rendre la main au recompilateur (`SH2CacheStateHook`) ; l'accès lui-même se fait
    comme avant (PROVISOIRE : le manuel ne dit pas ce que fait le cycle de bus fautif) ;
  - DMAC (vecteur 10) : posée avec AE de DMAOR (`sh2core.c`), une fois ;
  - prise : `SH2AddressErrorTake` (`sh2_opcodes.c`) en tête de chaque tour des boucles d'exécution
    (interpréteur, ExecSave, interpréteur de débogage, aiguillage du recompilateur), donc après la fin de
    l'instruction fautive et de sa case de retard ; SR puis PC de l'instruction suivante empilés, masque
    inchangé ; les erreurs d'adresse dues à cet empilement sont ignorées (4.8.3) ; sort du mode veille ;
  - recompilateur : lecture rapide en RAM haute non alignée envoyée au chemin lent (`be_ram_rcheck`, x86-64
    et ARM64), lecture rapide par le cache réservée aux adresses alignées, test du drapeau de sortie avant
    un saut lié vers un autre bloc quand l'instruction a appelé du C ;
  - instruction rejouée par ExecSave : `aeVec` rendu à sa valeur d'avant ;
  - sauvegardes d'état : sections `MSH2`/`SSH2` version 3 (`aeVec`).
  Non fait : lecture d'instruction à une adresse impaire ou dans l'espace des modules internes, accès par
  octet en FFFFFF00H-FFFFFFFFH, mot long en FFFFFE00H-FFFFFEFFH, adressage relatif au PC ou TAS.B dans les
  espaces du cache ou des modules (table 4.6) : sans scène au banc.
  Résultat : `EXC ADRESSE CPU` (vecteur, PC suivant) et `EXC ADRESSE DMAC` conformes avec l'interpréteur et
  le recompilateur ; banc SH-2 (`tests/sh2`) inchangé ; 8 jeux de référence identiques.

## Carte MPEG : copies A7H-AAH (branche `banc-materiel`, 7 décembre 2026)

- Francois : « ok vas y » (A7H-AAH après le tampon de secteurs). `mpeg_carte.c` : travaux de la tâche 9
  (lecture et écriture d'image, lecture et écriture du tampon de secteurs MPEG de 256 secteurs), un
  secteur par passage, MPED à la fin ; formats des registres pris dans les fonctions du SBL 6 désassemblées
  (`CDC_MpReadImg`, `CDC_MpWriteImg`, `CDC_MpReadSct`, `CDC_MpWriteSct`), déroulement d'après la
  rétro-ingénierie de la carte. Section `MPEG` des sauvegardes d'état en version 2.
- PROVISOIRE (détail dans `docs/modernisation/CARTE_MPEG.md`) : durée d'un passage, tampon de secteurs
  séparé des bancs d'images, plans Cr et Cb non vérifiés sur console.
- Banc `tests/mpeg` : 16 vérifications de plus (rejets, fins, secteurs retirés ou gardés, données relues,
  position et nombre FFFFH), toutes conformes ; référence mise à jour.
- Disque de démonstration (`tests/mpeg/rom/effets.c`, Francois : « mets à jour le bin de test pour montrer
  les capacités », légende de cinq mots par test) : parties 6 à 8 après la vidéo (bancs lus par A7H, image
  miroir écrite par A8H, tampon de secteurs par AAH puis A9H) ; BIN et CUE de `tests/mpeg/disques` refaits.

## Cartouches et sauvegardes dans l'interface autonome (8 décembre 2026)

- Francois : « A, B, C et D » (propositions du 8 décembre ; la sauvegarde est une priorité).
- **Écriture automatique** (cœur) : `YabAutoSaveBackups` (`yabause.c`), appelée par `retro_run`
  toutes les 60 images. Mémoire interne (`BackupAutoSave`, `memory.c`) et cartouche de sauvegarde
  (`CartAutoSave`, `cs0.c`) comparées à une copie du dernier contenu écrit ; un contenu changé et
  stable d'un contrôle au suivant (le jeu a fini d'écrire) est écrit aussitôt. Toutes les écritures
  de sauvegarde passent par `T123SaveAtomic` (fichier `.tmp` puis renommage) : un arrêt brutal
  ne laisse jamais un fichier à moitié écrit. Avant, avec le vrai BIOS, rien n'était écrit avant
  l'arrêt du jeu : un plantage perdait toute la session.
- **Cartouche partagée** : option `mimas_addon_cartridge_shared` (défaut `disabled` pour
  RetroArch) ; activée, la cartouche de sauvegarde est `mimas/saturn/shared-ext<taille>.ram`,
  commune à tous les jeux comme une vraie cartouche, au lieu de `<jeu>-ext<taille>.ram`.
- **Interface** : Réglages > « BIOS et cœur… » : choix de la cartouche (clé `cartridge` de
  `mimas.ini`, défaut `none` : inchangé, les parties enregistrées restent rejouables), case
  « une seule cartouche pour tous les jeux » (clé `shared_cartridge`, défaut 1), bouton « Réinitialiser
  avec cette cartouche » quand le jeu tourne avec une autre (relance du jeu jusqu'au 9 décembre), chemin des sauvegardes et bouton
  « Ouvrir le dossier des sauvegardes ». La base du cœur (`utils/src/db.c`) branche toujours d'office
  la RAM ou la ROM qu'exigent ses 31 jeux.

## Réinitialiser reprend la cartouche et les sauvegardes (9 décembre 2026, branche `reset-cartouche`)

- Demande de Francois : « Réinitialiser » (Ctrl+R) doit reprendre la cartouche choisie et ses données,
  sans éteindre et relancer l'émulateur. `retro_reset` (`libretro.c`) relit les options de cartouche
  (`check_cart_variables`, aussi appelée par `check_variables`), puis `YabauseReleaseBackups` écrit la
  mémoire interne et la cartouche de sauvegarde seulement si le jeu les a modifiées depuis la dernière
  écriture (`YabAutoSaveFlushChanged` : un fichier remplacé à la main n'est pas écrasé) et les libère ;
  `YabauseReloadBackups` relit la mémoire interne, rebranche la cartouche (base `db.c` comprise) et
  refait la carte mémoire. En deux temps parce que les noms de fichiers changent avec l'option partagée.
  Saturn seulement (rien en ST-V). Une extension RAM repart à zéro au reset, comme la RAM de travail.
- Interface : Réinitialiser pose d'abord les options de cartouche des réglages.
- `mimas-run` : `--reset-option clé=valeur` (posée juste avant `--reset-at`) et `--save-dir`.
  Vérifié sur 3D Baseball : sans cartouche puis reset avec 512 Ko, le fichier `-ext512K.ram` est lu
  (marqueur conservé) et l'état sauvé après le reset contient une cartouche 512 Ko ; reset vers la
  cartouche partagée : `shared-ext512K.ram` créé, celle du jeu intacte ; fichier remplacé pendant le
  jeu : relu au reset, non écrasé. Aucune partie de la campagne n'utilise le reset.

## Konami Antiques : menu des jeux décalé sous le cadre jaune (8 décembre 2026, branche `konami-cadre`)

- Constat de Francois : dans le menu de Konami Antiques MSX Collection Ultra Pack (Japon), les jeux du
  milieu ne sont pas alignés avec le cadre jaune. Le cadre (VDP1) était juste ; la grille (NBG0 et
  NBG1, bitmaps de 1024 x 512 en 256 couleurs, haute résolution entrelacée) avait 8 lignes de trop au
  milieu (« HYPER HYPER SPORTS »). Mednafen et l'oracle logiciel : grille régulière.
- Cause : chaque bitmap déborde dans la banque de l'autre (NBG0 en 0, défilement vertical -8 ; NBG1
  en 40000H, défilement 708H) et les cycles d'accès ne donnent à NBG0 que la banque A, à NBG1 que la
  banque B. Le rendu Vulkan ne filtrait les banques que pour les cellules : en bitmap, NBG0 lisait la
  banque B. Correctif (`vk_nbg.c`) : même filtre que les cellules (`gate_ok`, banque de l'adresse
  repliée à la taille de la VRAM), comme l'oracle (`lire_bitmap`) et Mednafen (banque sans accès :
  point à 0). Oracle et Vulkan identiques sur les 860 images de la partie (399 en écart avant).
- Partie `tests/parties/konami-antiques-menu` ; les dix autres parties restent identiques.

## DMA de la SCU relancé à chaque facteur : World Heroes Perfect (branche `world-heroes`, 8 décembre 2026)

Écran de sélection de World Heroes Perfect (Japon) sans aucun personnage. Le jeu règle une seule fois,
au démarrage, un DMA de niveau 0 (RAM haute 06004178H vers la VRAM du VDP1, 11000H octets, départ à
VBLANK-IN, D0EN = 100H) qui recopie sa liste de commandes VDP1 à chaque image. Mimas remettait DxEN
à 0 après le premier départ (`ScuChekIntrruptDMA`, `scu.c`) : la liste restait celle du démarrage
(découpes et coordonnée locale, puis des zéros). Le manuel est clair (ST-097 2.4 : « After DMA has
ended, DMA is activated each time the start factor ... occurs ») et la SCU de MiSTer (`DEN[i].EN`
jamais remis à 0) comme Mednafen (`d.Enable` gardé) font de même : DxEN reste à 1. L'oracle rendait
la même image que Vulkan (pas un défaut du rendu) ; Mednafen montrait les portraits.
Partie `tests/parties/world-heroes-selection` (allumage, A, A, écran de sélection) ; banc matériel :
3 vérifications « DMA 0 V-BLANK-IN » (trois fins, recopie à chaque image, arrêt par D0EN à 0).
Vu en passant, non corrigé : `Vdp1DrawCommands` s'arrête à 2048 commandes par tracé
(`CMD_QUEUE_SIZE`), sans fin de liste ni CEF ; le manuel ne fixe aucune limite. À FAIRE.

## Déchirement de l'intro de YU-NO : arrêt du tracé du VDP1 par les accès du processeur (branche `yuno-dechirement`, 8 décembre 2026, fusionnée)

Film de l'intro de YU-NO (Japon) déchiré : une bande de l'image suivante en haut. Émulation, pas
Vulkan. Le film est un sprite VDP1 320 x 224 (texture 16 bits en 2D5C0H) précédé d'un fond plein
écran (sprite 8 x 1 agrandi) ; le SH-2 réécrit la texture pendant le tracé. Mimas ne retirait que
1 à 4 cycles au VDP1 par écriture : le sprite du film partait vers la ligne 60, texture déjà en
partie réécrite. Manuel VDP1 corrigé (2.2) : le contrôleur système passe avant le tracé, qui attend ;
MiSTer : DRAW_WAIT tant que CPU_VRAM_BUSY ; Mednafen applique YU-NO dans sa liste
VDP1RWDRAWSLOWDOWN (« Reduces FMV tearing »).

- `Vdp1AccesProcesseur` (vdp1.c) : arrêt de 25/22 cycles par écriture en VRAM/tampon, 41/44 par
  lecture, borné par l'écart avec l'accès précédent. PROVISOIRE : durées de Mednafen.
- Tracé exact : une écriture pendant le tracé de la dernière commande ne clôt plus le lot pour elle
  (`vk1x_vram_lue(..., en_cours)`) : le VDP1 lit la texture au fil du tracé.
- Sauvegarde d'état VDP1 version 6. Partie `tests/parties/yuno-intro` (F9 de Francois) : images
  identiques à celles de Mednafen sur le vol au-dessus des montagnes.
- Campagne : image et son identiques pour 7 parties ; NiGHTS et Virtual Hydlide décalent une
  animation ; Die Hard : bas du film de l'intro à jour plus tôt (même mécanisme). Banc matériel :
  aucun écart VDP1.

## Trois régressions de démarrage (branche `regressions-demarrage`, 9 décembre 2026)

Issues #1159, #1111, #1503 : jeux devenus noirs après le BIOS pendant la modernisation (bissection du
rapport `tests/issues/RAPPORT.md`).

- **Jissen Mahjong** (cassé par 163a62727, INTBACK en plusieurs paquets). Le jeu lance l'INTBACK (état
  puis manettes) juste après V-BLANK-OUT et écrit la suite dès l'interruption d'état. Son interruption du
  SMPC lit les manettes si SR bit 7 = 1. Mimas faisait la collecte en 60 cycles du SMPC : l'interruption
  d'état, servie après la suite, voyait déjà SR = C0H et prenait les données ; l'interruption des
  manettes les relisait, l'analyse ne trouvait plus de port à traiter et bouclait, interruptions masquées.
  L'ancien Mimas s'en sortait par accident (l'arrêt remettait SR à 0 ; MiSTer et Mednafen laissent SR
  tel quel, 163a62727 avait raison sur ce point). Référence : le SMPC du cœur MiSTer simulé avec son
  programme, piloté comme le jeu (`tests/materiel/modele/smpc_mister/jeu.sh`, nouveau) : interruption
  d'état à la ligne 4, interruption des manettes à la ligne 10 (environ 1500 cycles du SMPC après la
  suite) ; SF retombe une dizaine de lignes après l'arrêt ; commandes simples 126 à 132 cycles. Correctif
  (`smpc.c`) : collecte de 1500 cycles du SMPC après une suite ; une collecte commencée n'est plus
  abandonnée au V-BLANK-IN (MiSTer : INTBACK des périphériques aux lignes 218 à 222, interruption 5 à 6
  lignes plus tard, dans le retour vertical). `MIMAS_SMPC_LOG=1` trace commandes, écritures et
  interruptions du SMPC. Partie `tests/parties/jissen-mahjong-demarrage`.
  Optimisation du temps de collecte (IREG1 bit 1 = 0), retirée un temps puis remise (branche
  `sgl-noirs`) : MiSTer, après une première collecte, finit la suivante 18 lignes avant V-BLANK-IN, même
  lancée pendant le retour vertical ou suivie aussitôt d'un arrêt (schéma de Rayman) ; Mednafen pareil.
  Rayman n'était pas cassé : il lit OREG à la ligne 1, juste après avoir lancé l'INTBACK, donc les
  données de l'image précédente, avec et sans optimisation (mêmes valeurs aux mêmes images, traces
  `MIMAS_SMPC_LOG=2`) ; le menu « CHOOSE A GAME » arrive simplement une vingtaine d'images plus tard
  (image 240 au lieu de 221, où s'arrêtait la partie). Partie `rayman-start` prolongée à 260 images.
  `MIMAS_SMPC_LOG=2` trace aussi les lectures. Banc : `INTBACK OPT ENSUITE TARD`, `INTBACK OPT VBL TARD`
  conformes.
- **Hyper 3D Pinball** (cassé par cd40a416b, rapport périodique pendant une recherche) : redémarre déjà
  à 5d89457e6 (vidéos, titre, menu, chargement d'une table) ; sans le rapport périodique pendant la
  recherche, les empreintes sont identiques : le rapport n'y est plus pour rien. Course de temps réglée
  en passant (probablement l'attente des lectures du SH-2, 81933c8a8). Partie
  `tests/parties/hyper-3d-pinball-demarrage` pour le garder.
- **Greatest Nine '97** (fusion 3e2d12d88) : NON RÉSOLU. Le jeu se fige dans sa fonction d'envoi d'une
  commande au SMPC (060050CCH) : si SF vaut 1, elle tombe dans `bt .` (060050E4H, 89FEH), boucle sans
  relecture (attente compilée sans `volatile`). Le jeu démarre sur console : SF y vaut toujours 0 à cet
  endroit ; c'est la chronologie de Mimas qui est fausse, pas le jeu. Elle est appelée (SNDOFF) juste après
  que le gestionnaire de V-BLANK-OUT a écrit RESENAB puis SSHON (il attend SF = 0 entre les deux, pas
  après) : le programme principal lit SF 390 cycles après l'écriture de SSHON, alors que le SMPC du cœur
  MiSTer met 126 à 132 cycles du SMPC (31 à 33 µs, environ 900 cycles du SH-2) à baisser SF (le reset
  de l'esclave est relâché au cycle 108). Sur la console, ces deux événements ne doivent donc pas se
  suivre ainsi ; dans Mimas ils se suivent parce que le programme principal reprend la main au même
  moment. À 5d89457e6, une décompression vers la VRAM du VDP2, interruptions masquées, commencée juste
  après V-BLANK-OUT, dure 3,24 images et finit à la ligne 64 : V-BLANK-IN et V-BLANK-OUT sont alors en
  attente ensemble (avec la collecte optimisée essayée puis retirée, il se figeait plus tôt, image 801,
  au même endroit). Essai sans effet, retiré : attente des créneaux de VRAM en écriture (affichage
  éteint pendant la décompression). Pistes : la durée réelle de cette décompression (SH-2 et VRAM du
  VDP2 en cache traversant), la synchronisation du programme principal sur V-BLANK-OUT ; Mednafen
  instrumenté pour comparer l'ordre SSHON / SNDOFF.

## Vérification en commun et quota de mimas-verrou (8-9 décembre 2026, branche `verif-commune`)

- Quota par projet dans `mimas-verrou` (4 places pour tous les fils de Mimas, 2 par autre projet),
  installé dans `~/.local/bin` le 8 décembre au soir ; rapport du banc matériel limité à 2 processus
  dans le verrou (il prenait tous les cœurs).
- Résultats gardés par empreinte des binaires (campagne et banc matériel), binaires canoniques par
  état des sources, file de fusion `outils/fusionner.sh` : `docs/modernisation/VERIFICATION.md`.
- Essais : deux parties, 3 min 30 puis 2 s reprises du cache ; banc NTSC et PAL, 9 min 24 puis
  0,2 s ; logique de la file (regroupement, dichotomie) sur un dépôt factice. La toute première passe
  du banc dans une copie diffère de la référence (`BUP PERSISTANCE : PREMIER LANCEMENT`), déjà avant :
  la file fait une passe d'amorçage.

## Opcode invalide après un chargement : Independence Day, Sol Divide, Yoshimoto Mahjong Club (branche `opcode-invalide`, 9 décembre 2026)

Issues #1445, #1222, #1241. Le maître partait à l'adresse 0 juste après un chargement (dernières commandes
10H, 63H, 06H). Independence Day boucle sur Get Sector Number (51H) puis Get Then Delete Sector Data (63H)
avec le nombre rendu par 51H, 0 tant que le secteur n'est pas arrivé, et relance tant que la réponse
est WAIT. Mimas rendait REJECT (avec EHST) pour une partition vide et, le secteur arrivé entre les deux
commandes, acceptait 63H avec 0 secteur (DRDY, transfert vide) : le jeu lisait des données absentes.
Correctif (`cs2.c`, `Cs2PlageSecteurs`, pour 61H, 62H, 63H) : plage résolue comme Mednafen (FFFFH pour le
dernier secteur et pour « jusqu'au dernier », indépendamment) ; nombre nul, partition vide ou plage qui
dépasse : WAIT (bit 7 de l'état) et CMOK seul (ST-038 4.1 ; Mednafen, cdb.cpp). Le bloc CD de MiSTer
(SH-1 et son programme) n'est pas simulé : référence manuel + Mednafen. Les trois jeux démarrent
(titre, intro, menu). Banc : `CD 63H VIDE : WAIT`, `CD 63H NOMBRE NUL : WAIT`, `CD 61H VIDE : WAIT`.
Partie `tests/parties/independence-day-demarrage`.

Garde-fou : un jeu qui exécute des données produisait des millions de messages (journal de 12,8 Go).
`error.c` compte les opcodes invalides (`yab_opcodes_invalides`) et n'écrit le message que pour les 8
premiers puis aux puissances de 2 ; `MIMAS_ARRET_OPCODE=N` fait demander l'arrêt par le cœur
(RETRO_ENVIRONMENT_SHUTDOWN) au-delà de N ; `mimas-run` le pose à 64 par défaut et s'arrête avec le code
5 (« le cœur a demandé l'arrêt à l'image ... »).

## Interruption prise à l'instruction suivante : gel du portage de Wipeout (branche `wipeout-gel-dma`, 9 décembre 2026)

Le portage Saturn de Wipeout (libyaul) se figeait vers l'écran titre (image 751) : `_vdp1_sync_put`
attendait `VDP1_FLAG_LIST_XFERRED` sans fin. Le DMA SCU niveau 0 de la liste VDP1 (96 octets vers
la VRAM du VDP1) finissait bien et son interruption était prise ; mais Mimas, en mode quantum (par
défaut), ne prenait une interruption présente qu'au début de la tranche suivante du SH-2 : ici une
centaine de cycles après la fin du DMA, alors que le maître était déjà dans
`vdp1_sync_interval_set`, au milieu d'une lecture-écriture non protégée du mot de `_state.vdp1`
(libyaul) : le gestionnaire posait le drapeau, le programme le réécrivait aussitôt avec l'ancienne
valeur. Sur la console, le maître est arrêté sur le bus jusqu'à la fin du DMA et l'interruption est
acceptée à la fin de l'instruction en cours (SH7604, 5.4) : bien avant cette écriture. Le mode exact
ne se figeait pas.

- `SH2_INTERRUPTION_EN_COURS` (sh2int.c, boucles de l'interpréteur et d'ExecSave) et la boucle du
  recompilateur (sh2dyn.c, avant la lecture du PC, sans lien vers le gestionnaire) : une interruption
  devenue présente pendant la tranche du processeur est prise à la frontière d'instruction suivante
  (sauf après une instruction qui l'interdit). `SH2EvaluateInterrupt` fait sortir le code natif.
  Mode exact inchangé (la fenêtre est déjà finie par `SH2ExactBreak`).
- Partie `tests/parties/wipeout-gel-dma` (3000 images ; disque hors des archives,
  `~/workspace/WipeoutSaturn/build-gel`). Banc matériel : « IT FIN DMA 0 TOUT DE SUITE » (PC empilé au
  plus 4 instructions après l'écriture sur le bus B qui attend la fin du DMA).
- Campagne : l'état de toutes les parties diverge (instant des interruptions), attendus réacceptés.
  Écrans (`tests/parties/comparer.py`, nouveau) : identiques pour Aquazone, Konami Antiques, Rayman,
  World Heroes ; décalés de quelques images ailleurs (VF2 : même combat de démonstration, coups
  décalés ; Sega Rally : même course, 3 centièmes d'écart ; Guardian Heroes, Daytona, Hydlide pareil).
  Banc SH-2 inchangé (interpréteur et recompilateur). Banc matériel : seuls écarts instables connus
  (CDOFF DUREE, D COMMANDES SAUTEES, taille du fichier du disque de test).
- La lecture-écriture non protégée reste un défaut latent de libyaul (signalé pour le portage).

## VDP1 : plus de plafond de 2048 commandes par tracé (9 décembre 2026, branche `vdp1-sans-plafond`)

- Relevé par le fil World Heroes : `Vdp1DrawCommands` s'arrêtait à 2048 commandes de tracé
  (`CMD_QUEUE_SIZE`) sans lire la commande de fin ; CEF restait à 0 et le tracé restait en suspens
  jusqu'au tracé suivant. Le manuel corrigé ne fixe aucune limite (3.1, 4.6 : CEF passe à 1 quand la
  commande de fin est lue ; sans commande de fin atteignable, CEF reste à 0, BEF aussi au changement de
  tampon) ; le VDP1 de MiSTer (`CMDS_END` → `CMDS_READ` jusqu'à `CMDCTRL.END`) et Mednafen (`DoDrawing`)
  n'en ont pas non plus.
- Correctif (`vdp1.c`) : la liste est suivie jusqu'à la commande de fin, bornée seulement par le temps.
  Le budget de cycles de la ligne est vérifié avant chaque commande, sautée ou non (avant, une table
  sautée ne le vérifiait pas : deux tables sautées qui se renvoient l'une à l'autre figeaient
  l'émulateur), et toute commande lue coûte au moins 16 cycles, sa lecture (Mednafen,
  `VDP1_EAT_CLOCKS(16)` ; l'ancien tracé ne comptait rien pour les lignes et polylignes). Une liste qui
  boucle tourne donc jusqu'au tracé suivant (PTMR = 1, ou changement de tampon avec PTMR = 2). Inchangé :
  la détection de Mimas d'un saut vers l'adresse 0 ou d'une table sautée qui saute sur elle-même
  (`CmdListInLoop`), qui ne fait que reporter la suite à la ligne suivante.
- Banc matériel, section « VDP1 CHANGEMENT ET ARRET » : 12 vérifications (liste de 3000 commandes : CEF,
  carré final et carré 2999 tracés ; boucle sur une commande de tracé : CEF à 0, suite jamais atteinte,
  COPR ; boucle de deux tables sautées : CEF et BEF à 0, COPR ; tracé normal après chaque boucle). Toutes
  conformes en NTSC et en PAL, le reste du banc inchangé (références enregistrées complétées de ces 12 lignes).

## Durées du multiplieur et du diviseur du SH-2 (9 décembre 2026, branche `sh2-durees-mul`)

- Demande venue du portage Wipeout : micro-mesures à ~960 cycles par `fix16_mul` et ~1000 par
  `fix16_div` dans Mimas. Ce n'était pas Mimas : la boucle mesurée (`banc_micro_mesures`,
  WipeoutSaturn 9e4e927) écrit `fix16_mul(FIX16(i), FIX16(3))` ; `FIX16()` de libyaul est une macro
  en flottant, réservée aux constantes, et avec `i` variable chaque tour appelle `__floatsisf`,
  `__mulsf3`, `__addsf3` et `__fixsfsi` (désassemblage du binaire). Signalé au portage.
- Vérifié quand même dans Mimas : banc matériel, section « SH7604 DUREES MULT DIVU »
  (`tests/materiel/rom/sh2_durees.c`, suites dans `sh2_durees.inc`, 19 vérifications, cache allumé,
  au FRT), attendus du SH7604 de MiSTer simulé sur les mêmes suites (`outils/temps-sh7604/lancer.sh`
  avec `PROG=prog_durees.S RESUME=resume_durees.py`). `tests/materiel/durees.sh` joue la section dans
  les quatre réglages (interpréteur ou recompilateur, ordonnancement par défaut ou exact).
- Avant : mêmes durées dans les quatre réglages, toujours plus courtes que le matériel. Aucune
  attente du multiplieur (STS MACL juste après une multiplication, multiplications enchaînées) ;
  accès au diviseur comptés comme un registre : `fix16_mul` (dmuls.l, sts, sts, xtrct) 6 cycles contre
  12 sur MiSTer, `fix16_div` de libyaul 43 contre 47, 16 DMULS.L enchaînés 32 contre 79.
- Correctif (`sh2core.h` `SH2MultUse`, `sh2_opcodes.c`, `sh2dyn.c`) : le multiplieur calcule encore
  mm cycles après la multiplication (4 pour MUL.L, DMULx.L, MAC.L ; 2 pour MAC.W ; 1 pour MULx.W,
  valeurs de MULT.sv) ; une instruction qui y accède pendant ce temps (multiplication, MAC, STS, STS.L,
  LDS, LDS.L de MACH/MACL, CLRMAC) attend la fin et un cycle (manuel de programmation 7.4 : « the MA is
  extended until the mm ends »). Recompilateur : appel de `SH2MultUse` avant ces instructions.
  Diviseur (`sh2core.c` `SH2DivuAccess`) : tout accès attend la division en cours (y compris
  l'écriture qui en lance une, DVCR et VCRDIV) et coûte un cycle de plus (bus interne, manuel du
  SH7604 7.11.2 et 10.4.1). La fin de division et celle du multiplieur passent d'une image à l'autre
  (le diviseur repartait de zéro à chaque image). MSS : sections MSH2/SSH2 en version 4 (`multUntil`).
- Règle des sources : MiSTer ne fait pas attendre une multiplication qui en suit une autre de près
  (`MULT.sv` remet `MM_DONE` à 1 dès le premier opérande) ; le manuel et Mednafen (`MM_until`) la font
  attendre. Le banc de MiSTer retire cette ligne (`MULT_MISTER=1` la garde) ; attendus alignés sur le
  manuel pour 16 DMULS.L, MUL.L, DMULU.L, MAC.L, MAC.W.
- Après : `fix16_mul` 10 cycles (MiSTer 12), `fix16_div` 47 (47), 16 DMULS.L 77 (79), DIVU puis
  lecture 42 (43). Écarts restants (`tests/materiel/ECARTS.md`) : le recouvrement des étages MA et IF
  n'est pas compté (Mimas en est à 1 à 2 cycles de moins par multiplication suivie de STS), MAC.W
  enchaînés 4,1 cycles contre 3,2 (coût des lectures du MAC.W, d'avant), lectures du diviseur 2 cycles
  contre 2,5. À FAIRE : le cycle ajouté aux lectures vaut pour tous les modules internes (manuel
  7.11.2), seul le diviseur l'a.
- Vérifié : banc SH-2 (comportement inchangé, interpréteur et recompilateur à la même empreinte ;
  référence réenregistrée : cycles des séquences), banc matériel NTSC (rien d'autre ne bouge que la
  nouvelle section et la taille du disque) et PAL (trois durées SMPC/SCSP sensibles à l'instant,
  `ECARTS.md`). Parties visées seulement (règle du 9 décembre, 8 h 30) : `die-hard-demarrage` (écran
  titre atteint, animation décalée) et `wipeout-gel-dma` (plus de gel, mêmes écrans finaux), attendus
  réacceptés. Puis, sur accord de Francois, toutes les parties réacceptées (elles divergent dès
  l'image 1 : sections MSH2/SSH2 en version 4). Écrans (`tests/parties/comparer.py`) : identiques
  pour Aquazone, Konami Antiques, Rayman ; ailleurs mêmes scènes décalées de quelques images
  (VF2 : même combat, 47"06 au lieu de 47"10 ; Sega Rally : 0'50"50 au lieu de 0'50"53 ; NiGHTS,
  Burning Rangers, Hydlide pareil).

## Dix jeux noirs après 06H / 75H / 04H : enquête (branche `cd-reinit`, 9 décembre 2026, EN COURS)

Issues #1042, #1179, #1180, #1227, #1229, #1242, #1243, #1374, #1501, #1322. Ce n'est pas le bloc CD :
la réinitialisation logicielle (04H, CR1 = 0401H) est bien traitée (les bits de fin MPED, EFLS, ECPY, EHST
que Mednafen lève après SWReset sont déjà levés dans HIRQ). Neuf des dix jeux suivent le même schéma
(bibliothèque SGL) : une centaine d'images après 04H, SSHOFF puis SSHON (l'esclave redémarre sur son
attente de SINIT), puis trois SINIT envoyés en 1500 cycles ; le troisième trouve encore ICF levé dans le
FTCSR de l'esclave (`MIMAS_SINIT_LOG=1`, nouveau : chaque MINIT/SINIT avec l'image, la ligne, le PC et
le FTCSR de la cible). Bedlam (prototype) n'a pas ce schéma.
Device Reign, suivi pas à pas : le premier `slSynch` (image 765) aboutit ; au suivant (766) le travail de
l'esclave passe par la branche qui ne lève pas le drapeau de fin d'image (GBR + A8H = 060FFCA8H, lu par le
gestionnaire de V-BLANK-IN en 0606A994H ; la branche dépend du bit 20H de GBR + A9H) et le maître attend
pour toujours dans `slSynch` (0605E86EH), écran noir. À poursuivre : qui pose le bit 20H de 060FFCA9H et
quand, comparé à l'ordre attendu des SINIT ; l'arbitrage du bus entre les deux SH-2 (écart connu de
`sh2core.c` : MiSTer laisse le bus à l'esclave qui enchaîne des accès) est un suspect.
Suite (9 décembre, soir, `MIMAS_WATCH`, `MIMAS_PC_GUET` étendu à l'esclave et à R0-R3) : à l'image 765
le maître met dans la file de travaux de l'esclave (début 060F05A0H, lu par l'esclave en 260F05A0H)
le travail 8 (initialisation, ligne 188, SINIT n° 1), puis `slSynch` y ajoute 30H, 4 (liaison des listes
VDP1, 0606B114H) et 2CH (SINIT n° 3, environ 1260 cycles plus tard). L'esclave n'exécute le travail 8
qu'à la ligne 190 : après 4 effacements de 512 octets, il construit en 0606A48EH une table de 32 x 32
octets sur trois plans espacés de 400H à partir de 060F01A0H ; le deuxième plan commence en 060F05A0H et
écrase la file, travaux de `slSynch` compris. L'esclave lit ensuite des octets de table comme codes de
travail (4 tombe par hasard sur la liaison à l'image 765, plus à la 766) et le drapeau de fin d'image
n'est plus jamais levé. Sur console, l'ordre doit être inverse (le plan 2 écrit avant les travaux de
`slSynch`), ou le travail 8 ne doit pas être relu : question de chronologie entre les deux SH-2 au
redémarrage de l'esclave, à départager (banc à deux SH7604 de MiSTer, `outils/temps-sh7604/scu`).
Chiffres (image 765, cycles) : SINIT n° 1 à 321215, l'esclave prend le travail 8 à 321289, 4 effacements
de 512 octets en 0606A47CH (3150 cycles, 6,2 cycles par écriture, proche des 5,88 de l'esclave seul sur
MiSTer), table à partir de 324987 ; le maître écrit les travaux de `slSynch` à 322859 sans attendre
l'esclave (aucune boucle d'attente entre SINIT n° 2 et `slSynch`). À l'image 766, le maître remet la file
à zéro ; l'esclave traite d'abord l'entrée de son ancien pointeur (260F05B8H), qui contient un octet de
table (08090A0BH -> travail 8) : il refait la table et efface encore la file, à chaque image. Ce qui
départage la console reste à trouver. Les adresses viennent de la table de configuration de SGL compilée
dans le jeu (0606D04CH à 0606D05CH : 060E1560H, 060E1D60H, 060E9DA0H, table 060F01A0H, file 060F05A0H) :
la table de 3 x 400H recouvre la file par construction, sur console aussi. Avec les durées de Mimas
(proches de MiSTer pour les écritures de l'esclave), l'esclave ne peut pas finir le travail 8 avant que
le maître écrive les travaux de `slSynch` (1640 cycles) ; il faudrait que le maître soit plus lent de
plusieurs milliers de cycles entre l'initialisation et le premier `slSynch` (400 instructions, une
interruption, l'attente de TVSTAT bit 1 en 0605E822H passée du premier coup ; ODD vaut toujours 1 hors
entrelacement, manuel VDP2). Banc à deux SH7604 de MiSTer (`outils/temps-sh7604/scu/prog_sgl.S`,
`PROG=prog_sgl.S RESUME=resume_sgl.py lancer_2sh.sh`) : l'effacement de 512 octets de l'esclave prend 775
cycles (Mimas : 787), la table 25590 cycles. Les durées de l'esclave sont donc justes ; reste à mesurer
le maître sur cette fenêtre, ou un écart ailleurs (contenu de la file à l'image 766). Essai (non gardé) :
écritures de l'esclave gratuites, mode exact : l'esclave reste derrière (le travail 8 commence 220 cycles
après le SINIT n° 1, ses quatre effacements demandent encore 1625 cycles d'instructions, la table commence
2070 cycles après ; le maître écrit les travaux de `slSynch` 2020 cycles après le SINIT n° 1). Même avec
un esclave infiniment rapide en écriture, la file est écrasée : il faudrait un maître plus lent d'au
moins 2000 cycles (sur 490 instructions) pour que la console s'en sorte.
Reprise sur le banc à deux SH7604 de MiSTer (nouveau : `MIMAS_DUMP_PC` relève RAM et registres au
passage du maître sur une adresse ; `outils/temps-sh7604/scu/lancer_jeu.sh` rejoue ce relevé sur les
SH7604 et la SCU de MiSTer, avec MINIT/SINIT comme DCC.sv) : depuis l'état de l'image 765 (0606AECCH),
MiSTer fait exactement comme Mimas (travaux de `slSynch` écrits au cycle 5159, table de l'esclave sur la
file à partir de 7800, pointeur de l'esclave a8, ac, b0, b4, drapeau levé par chance au cycle 41814) ;
depuis l'image 766 (0605E8A4H), MiSTer refait le travail 8 sur l'entrée périmée et ne lève plus le
drapeau, comme Mimas. À partir du même état, Mimas et MiSTer s'accordent : l'écart avec la console est
donc antérieur (état de la RAM ou des registres déjà différent avant l'image 765 : par exemple ce qui
place la file et la table au même endroit, ou le chemin qui relance l'esclave après la remise à zéro du
bloc CD).

Comparaison avec Mednafen (9 décembre, fin d'après-midi ; Mednafen compilé en version de développement,
`outils/mednafen-ak/construire.sh --dev`, avec un relevé de la RAM haute et des registres au n-ième
MINIT/SINIT, retouche locale non gardée) : Mednafen démarre Device Reign (logos MEDIAWORKS, CRI, intro).
Au premier SINIT, la RAM haute et les registres des deux SH-2 sont identiques dans Mimas et dans Mednafen
(12 octets de copie de l'état du CD près) : l'écart n'est donc pas dans l'état, mais dans l'instant. Chez
Mednafen ce SINIT tombe à la ligne 224 de l'image du SSHON, juste avant V-BLANK-IN : le gestionnaire de
V-BLANK-IN du maître retarde les travaux de `slSynch` et l'esclave écrit la première rangée du plan 2
de sa table avant eux (file intacte). Chez Mimas il tombait à la ligne 188 trois images plus tard, sans
interruption entre les deux. Entre SSHON et ce SINIT, le maître efface la VRAM du VDP2 par le DMAC du
SH-2 : 262 144 mots, source fixe en RAM haute (CHCR 4601H), et attend TE. Durée sur le SH7604 de MiSTer
simulé (`prog_dma.S`, essai 58, 1024 mots) : 12,3 cycles par mot, soit 6,7 images ; Mimas allait deux
fois plus vite (tranche du DMAC doublée en adressage double, reprise de Yabause : retirée, banc matériel
`DMAC DUREE 256 LONGS`), Mednafen bien plus vite encore (moins d'une image). Avec la durée de MiSTer, le
SINIT tombe à la ligne 0 de l'image 770 : toujours pas d'interruption dans la fenêtre, le jeu reste noir.
À poursuivre : ce qui, sur console, retarde le maître ou place ce SINIT avant V-BLANK-IN (attentes de la
VRAM du VDP2 pendant l'affichage, vol de cycle par les gestionnaires d'interruption pendant le DMA).

## Jeux qui bouclent sur 00H / 48H / 51H : relevé (9 décembre 2026)

Relevé sur `modernisation` après la fusion des chantiers SMPC et bloc CD (4204de65a), 3000 images :
- **Ginga Eiyuu Densetsu Plus** démarre désormais (logos, intro) : réglé par le WAIT de 61H-63H.
- **Discworld (Japon)** : le maître boucle en 06013F2CH sur `tst r0,r0 ; bt` sans relire IST : le jeu
  masque VBLANK-OUT (fonction du BIOS 06000344H, IMS |= 83H) puis lit deux fois IST bit 1 et compte
  qu'il soit déjà levé (attente compilée sans `volatile`). Course entre la prise de l'interruption
  VBLANK-OUT (le bit retombe quand la SCU la présente, MiSTer SCU.sv et Mednafen) et ce masquage ; sur
  console le bit est donc levé à cet endroit. Même famille que Greatest Nine '97 : chronologie de Mimas.
- **Shichuu Suimei Pitagraph** et **Fully Cowled Mini Yonku** : réglés. Après Reset Selector, Seek pause
  (11H, FFFFFFH) et Reset Selector, le jeu attend que l'état quitte PAUSE. En pause, `_periodictiming`
  restait à 0 dans `Cs2Exec_unit` (les cas PAUSE et BUSY ne le reposaient pas) : le rapport périodique et
  SCDQ partaient à chaque pas de `Cs2Exec` et l'état BUSY du Seek pause ne durait rien. Il part maintenant
  toutes les 16,7 ms (Mednafen : PeriodicIdleCounter ; trace CDB d'un Mednafen compilé en version de
  développement, `-ss.dbg_mask cdb` : BUSY tenu jusqu'au rapport suivant). Banc matériel : CD PAUSE SCDQ,
  CD SEEK PAUSE (BUSY : PROVISOIRE, Mednafen). Partie `pitagraph-demarrage`.
- **Tunnel B1** : réglé. Le jeu écrit COEF et MADRS du DSP du SCSP par mots longs (25B00700H...) et relit
  chaque mot jusqu'à le retrouver. `scsp_w_d` rangeait les mots longs de 700H-EE3H dans un tableau à part
  et `scsp_r_d` les relisait à 0 ; `scsp_r_w` lisait MADRS 10H-1FH (7A0H-7BEH) comme un miroir de 00H-0FH.
  Bus du SCSP sur 16 bits : un mot long au-delà de 600H fait deux accès mot (Mednafen, scsp.inc) ; 32 MADRS
  (MASA sur 5 bits) ; lecture d'octet de COEF, MADRS et MPRO. Banc matériel : DSP COEF / MADRS. Partie
  `tunnel-b1-demarrage`.
- **GunBlaze-S** : réglé. À l'image 1094, un DMA de la SCU de 1 Mo (D0C = 0) vers la VRAM du VDP1 en
  05C20620H déborde sur les registres du VDP1 ; PTMR et FBCR repassaient à 0 et le gestionnaire de
  V-BLANK attendait CEF sans fin. Mednafen (scu.inc, `SCU_DMA_VDP1WriteIgnoreKludge`, « pour approcher ce
  que fait une Saturn », ChangeLog : corrige GunBlaze-S) ne garde que la première écriture d'une suite qui
  commence en 05D00000H ; le manuel interdit les accès mot long aux registres du VDP1 (ST-210, n° 03 et 04)
  sans dire ce qu'il advient ; MiSTer (VDP1.sv) écrit tous les registres, cas non vérifié sur lui.
  PROVISOIRE : règle de Mednafen (`ScuDmaWriteWordB`, scu.c ; compteur dans la section SCU, version 3).
  Partie `gunblaze-s-demarrage`.

Partie `hyper-3d-pinball-demarrage` raccourcie à 5400 images : vers l'image 5524 (menu, après Start), la
mémoire diffère de quelques octets d'une passe à l'autre avec les mêmes binaires (vu par la file de
fusion le 9 décembre, puis deux passes de 4204de65a). Non-déterminisme de Mimas, cause non établie : À FAIRE.

## Ogre Battle : code recopié sous les pieds de l'esclave (branche `trois-jeux`, 9 décembre 2026)

- **Densetsu no Ogre Battle** (#1039) : depuis 48f0323f9 (rapport périodique du bloc CD en pause toutes les
  16,7 ms), le premier tableau (Warren devant son feu, texte) ne montrait plus que le dégradé bleu. Bissection
  sur les fusions puis sur les commits de `sgl-noirs`, puis interrupteurs : la partie bloc CD seule. Ce n'est
  pas le bloc CD : les commandes sont les mêmes, seule la réponse de l'image 3086 arrive 7 lignes plus tard.
  À l'image 3100, le maître recopie (copie par mots longs en 06012D28H) un module par-dessus la boucle
  d'attente de l'esclave (06041FD6H-06042006H : attente de ICF, travail lu en 26053E98H). Mednafen (version
  de développement, `-ss.dbg_mask sh2_except`) : l'esclave exécute l'instruction illégale 0B91H en 06041FDAH,
  saute au piège du BIOS (0600094EH : SR = F0H, `bf .`) et y reste ; le jeu continue sans lui. Mimas coupait
  le temps en tranches de 128 cycles : la copie de la boucle passait entière dans une tranche du maître, et
  l'esclave reprenait là où il s'était arrêté ; selon cet endroit il tombait sur 0B91H (avant 48f0323f9) ou
  repartait dans le module neuf (après), et le tableau perdait son personnage. Avec `MIMAS_STEP=4` ou `16`,
  l'esclave plante comme dans Mednafen. Règle (sh2core.c, `SH2CodeOfOther`) : une écriture d'un SH-2 à moins
  de 64 octets du PC de l'autre arrête sa tranche après l'instruction et ouvre la fenêtre de quantum fin des
  échanges entre SH-2 (`g_sh2_signal`, 16 cycles pendant 1024) ; hors mode exact. Partie
  `ogre-battle-premier-tableau` (allumage, Start toutes les 300 images, image 3900 : Warren et son texte).
  Parties `pitagraph-demarrage`, `tunnel-b1-demarrage`, `gunblaze-s-demarrage`, `die-hard-demarrage`
  identiques. PROVISOIRE : la fenêtre de 64 octets est un choix (boucle d'attente et sa réserve de
  constantes), pas une mesure.

## Greatest Nine '97 : bits 7-1 de SF (branche `trois-jeux`, 9 décembre 2026)

- **Pro Yakyuu Greatest Nine '97** (#1503) : RÉSOLU. L'analyse précédente (attente « compilée sans
  `volatile` », chronologie SSHON / SNDOFF) était à côté. La fonction d'envoi (060050CCH) lit SF
  (20100063H), compare l'**octet entier** à 1, relit une fois, puis tombe dans `bt .` si c'est encore 1.
  Elle est appelée (SNDOFF) pendant qu'un INTBACK optimisé est encore en cours (SF = 1), juste après
  l'écriture de 10H dans COMREG. MiSTer (SMPC.sv : `DBO <= {IO_BUF[7:1],SF}`) et Mednafen (smpc.cpp :
  `BusBuffer | SF`) rendent dans les bits 7-1 le dernier octet écrit sur le bus du SMPC, quel que soit le
  registre : 11H, le jeu n'attend pas (Mednafen : « Command port written with 0x07 while command 0x10 is
  still executing ») ; Mimas rendait les bits 7-1 de la dernière écriture dans SF (01H). Manuel : seul le
  bit 0 est défini. Corrigé dans `SmpcReadByte` (`bustmp`, déjà tenu à jour à chaque écriture). Banc
  matériel : `SF BITS 7-1 DERNIER OCTET ECRIT`, `SF BITS 7-1 APRES 00H`. Partie `greatest-nine-titre`
  (écran titre puis écran des licences, comme Mednafen). À FAIRE : `bustmp` n'est pas sauvé dans l'état
  (une nouvelle version de la section SMPC change l'empreinte d'état de toutes les parties) ; il repart à 0
  après un chargement, jusqu'à la première écriture dans le SMPC.
- Discworld (Japon) et TNN Motor Sports HardCore 4X4 (USA) : inchangés par ces deux corrections (Discworld
  noir, TNN figé sur sa première image) ; pas la même cause.
- Banc matériel : en PAL, `DMAC DUREE 256 LONGS` passe à 2800 cycles (AF0H, hors des 3 %) et `SSHON DUREE`
  redevient conforme. Même sensibilité à la phase que celle notée le 9 décembre (`ECARTS.md`) : le
  programme de test a grandi ; avec la règle d'Ogre Battle coupée (essai), même résultat. Références NTSC et
  PAL réenregistrées.

## Dix jeux SGL noirs après 06H / 75H / 04H : suite (branche `trois-jeux`, 9 décembre 2026, NON RÉSOLU)

- `slSynch` (Device Reign, 0605E820H) commence par attendre TVSTAT bit 1 (ODD) = 1, puis met ses travaux
  dans la file et envoie le SINIT. Hors entrelacement, ODD vaut toujours 1 pour le manuel, Mednafen et Ymir ;
  le VDP2 de MiSTer le fait tomber à 0 de la ligne de saut (236 en NTSC 224) à l'avant-dernière ligne.
  Essai (non gardé, `ESSAI_ODD`) : ODD = 0 sur ces lignes, aucun des dix jeux ne démarre. Règle : manuel,
  Mednafen et Ymir l'emportent ; rien de changé.
- Mednafen (version de développement, `-ss.dbg_mask smpc,sh2`) sur Device Reign : SSHOFF ligne 3AH, SSHON
  ligne 42H, puis les trois SINIT à la ligne E0H-E2H de la même image ; le troisième trouve ICF encore levé
  (« FTI Input capture interrupt while software not ready »), comme dans Mimas. L'écart reste l'instant du
  premier SINIT (fin de l'effacement de la VRAM du VDP2 par le DMAC : Mednafen moins d'une image, MiSTer
  6,7 images).
- Sans effet sur les dix jeux : quantum de 4 ou 16 cycles (`MIMAS_STEP`), mode exact
  (`MIMAS_SCHED=exact`), règle d'Ogre Battle, lecture de SF corrigée.

## 68000 exact au cycle de bus et bus du son (branche `m68k-bus`, 11 décembre 2026)

Demande de Francois : la meilleure émulation possible du 68000, au cycle de bus, cohérente avec
le bus partagé du SCSP ; pas de dynarec. Référence 68000 : FX68K (MiSTer) ; référence SCSP :
manuel ST-077-R2, puis SCSP.sv (MiSTer).

- **Choix : Moira remplace Musashi.** Musashi compte une durée par instruction et n'a pas de
  préchargement : pas réparable au cycle de bus. Mednafen fait les accès dans un autre ordre
  (le préchargement en tête de l'instruction suivante, après le calcul d'un MULU). Moira (Dirk W.
  Hoffmann, licence MIT) en mode « précis » date chaque cycle de bus et rendait d'emblée 999 987
  tests sur 1 000 460 au cycle près contre FX68K ; cinq corrections (`core/m68k/MOIRA.txt`)
  et le reste passe : état, durée et chaque cycle de bus des 1 000 460 tests, avec et sans
  états d'attente (DTACK retardé au hasard), erreurs d'adresse comprises ; 12 720 scénarios
  d'interruption et de STOP (IPL vu 4 cycles après son apparition, acquittement calé sur
  l'horloge E). Banc `tests/m68k`. Musashi, son générateur et ses tables sont retirés.
- **Horloge du son = horloge du 68000** (`m68kbus`, `scsp.c`) : les échantillons tombent à leur
  date au milieu d'une instruction (événement de `m68kbus`), le niveau IPL est daté ; le
  68000 ne dépasse plus une date qu'au sein d'une instruction, sans rien perdre (horloge
  absolue). Fin du DMA du SCSP : même mécanisme.
- **Arbitre de la mémoire du son** (`sys/scsp/src/scspbus.c`), portage de l'arbitrage de
  SCSP.sv : générateur (2 cycles par voix qui lit), DSP (pas impairs qui lisent ou écrivent),
  rafraîchissement (manuel : 2 cycles par échantillon, les deux premiers libres ; MiSTer ne les
  réserve pas ; PROVISOIRE : leur place), DMA, SCU, 68000 ; port des registres à part. Validé
  contre SCSP.sv et FX68K simulés ensemble (`tests/scsp-bus`, 30 scénarios avec accès de la SCU
  injectés : chaque DTACK, chaque cycle de la mémoire, chaque fin d'accès de la SCU identiques).
  Ce qu'on y a appris : au repos, une lecture de la mémoire par le 68000 coûte 2 états
  d'attente (3 selon l'alignement), une lecture de registre 0 ou 1, une écriture 0 (postée) ;
  le DSP n'accède à la mémoire qu'aux pas impairs ; SCSP.sv efface la lecture en attente du
  68000 à la fin d'un cycle du port des registres qui lui est servi (MiSTer seul, manuel muet).
- **Branché partout** : chaque accès du 68000 prend ses états d'attente (crochet de `m68kbus`) ;
  en mode exact, un accès d'un SH-2 au SCSP par la SCU prend le créneau que l'arbitre lui
  laisse (`scspAttente` remplace `scspSlotWait`, dont le commentaire notait À FAIRE « voix et
  DSP qui prennent des créneaux ») ; le DMA du SCSP dure ce qu'il dure (transfert d'un coup à
  la fin : PROVISOIRE, SCSP.sv le fait mot à mot). `MIMAS_SCSP_BUS=0` : sans attente ;
  `MIMAS_SCSP_REFRESH=0` : sans la réserve du manuel (comme MiSTer).
- **Correction en passant** : `scsp_set_b`/`scsp_set_w` rangeaient les registres communs
  (100400H-10043FH) hors de `scsp_ccr` : DEXE, RBL/RBP, DMEA... ne se relisaient pas.
- **Banc matériel** : section « SCSP 68000 DUREES », 8 débits du 68000 (lectures, écritures,
  registres ; avec 16 à 32 voix et le DSP) comparés à MiSTer plus le rafraîchissement du manuel
  (`tests/scsp-bus/debit.py`) ; section SCSP 212 / 212 conforme. Musashi donnait 94 cycles là
  où MiSTer en compte 136.
- **Coût** : chemins directs exacts dans l'arbitre (sauts des cycles sans effet, accès courants
  calculés sur les masques d'occupation ; rejeu en deux passes) ; dans le bruit de mesure sur
  NiGHTS (voir la mesure de fin de fil).
- **Sauvegardes** : section SCSP version 3 ; les sauvegardes Musashi (v1, v2) se chargent.
- **Limites** : un accès de la SCU arrivé pendant qu'un accès du 68000 attend n'est vu qu'après
  lui (ordre des rattrapages) ; occupation par les voix et le DSP prise à l'échantillon.

## Sauvegardes des jeux vérifiées de bout en bout (branche `sauvegardes`, 12 décembre 2026)

- **Vérifié** (`tests/sauvegardes/lancer.sh`, Yu-No disques A et B, 2 min) : le jeu crée ses
  fichiers et l'écriture automatique les porte sur disque avant un arrêt brutal (mimas-run
  `--sortie-brutale`) ; relancé, il les retrouve ; couvercle ouvert, le BIOS montre son menu et
  son gestionnaire de mémoire, qui liste les fichiers et les copie vers la cartouche de 512 Ko ;
  changer de disque garde la mémoire du jeu lancé (aucun fichier pour le disque B). Vu aussi à la
  main : Rayman retrouve la sauvegarde de Francois (« CHOOSE A GAME », la partie se charge).
- **Ajouté** : contrôle du lecteur dans l'hôte libretro (`set_tray_open`, `change_disc`), menu
  Émulation de l'interface « Couvercle ouvert (menu du BIOS, sauvegardes) » et « Changer de
  disque... » (l'interface ne pouvait ni changer de disque ni atteindre le gestionnaire de mémoire,
  le cœur refusant de démarrer sans disque) ; mimas-run `--couvercle ouvrir|fermer:N`,
  `--changer-disque <image>:N`, `--sortie-brutale` ; `outils/bup.py` (liste, extrait, compare les
  fichiers d'une mémoire de sauvegarde de Mimas ou de Beetle).
- **Corrigé** : le relevé de l'écriture automatique se faisait au premier contrôle (image 60) : une
  sauvegarde écrite par le jeu avant n'était portée sur disque qu'à l'arrêt ; relevé fait à la
  lecture du fichier (mémoire interne et cartouche). Charger un état (F7) reprend la mémoire de
  sauvegarde de l'état (décision du 6 décembre) et l'écrit sur disque : les sauvegardes faites
  depuis, et avec la cartouche partagée celles des autres jeux, étaient perdues. La mémoire d'avant
  est désormais copiée dans `<fichier>.avant-etat` quand le contenu change.
- **Reste à décider** : une mémoire interne par disque (`<disque>.ram`) : un jeu sur plusieurs
  disques lancé directement sur le disque 2 ne voit pas la sauvegarde faite sur le disque 1 (passer
  par « Changer de disque » ou un `.m3u`). Pas de démarrage du BIOS seul (sans disque).

## Filtre du bloc CD à sortie « vrai » débranchée (branche `filtre-cd-ffh`, 13 décembre 2026)

Un filtre dont la sortie « vrai » vaut FFH (Set Filter Connection 46H) faisait écrire Mimas dans
`partition[0xFF]`, hors du tableau (Cs2FilterData, aussi Cs2GetPartition) : plantage selon la mémoire
voisine, ou blocs perdus (le banc, avec le binaire d'avant, finit à C0H blocs libres au lieu de C8H).

Comportement retenu (manuel ST-038 : CSCT = un secteur lu « rangé dans une partition ou effacé » ;
micrologiciel du bloc CD que MiSTer exécute, d'après la rétro-ingénierie `sector_route`/`sector_complete` ;
Mednafen `FilterBuf` : les trois d'accord) : le secteur qui sort par une sortie débranchée, vraie ou
fausse, est jeté sans erreur, la dernière destination (32H) vaut FFH, CSCT est levé quand même (aussi
pour un secteur rejeté par la fin d'une chaîne de sorties « faux » : Mimas ne le levait pas).
Autour : 46H, 47H, 30H, 70H, 71H et 74H rejettent un filtre ou une partition hors des 24 (Mednafen ;
30H, 70H et 71H acceptaient jusqu'à 23H) ; brancher une sortie « faux » ou le lecteur sur un filtre
débranche l'entrée qu'il avait (une seule entrée par filtre : micrologiciel, Mednafen), ce qui interdit
les boucles ; les lectures du système de fichiers (70H, 71H, 74H) remettent la sortie « vrai » du filtre f
sur la partition f et débranchent sa sortie « faux » (micrologiciel, Mednafen). Aucun état nouveau :
rien à ajouter au MSS.

Banc matériel : 15 vérifications (`rom/cd.c`, « CD VRAI FFH »), conformes en NTSC et PAL. Le disque du
banc a grandi : avec le binaire d'avant comme avec le nouveau, quelques relevés de durée bougent
(HCNT, INTBACK, SLEEP) et, en PAL, `BRUIT TRANCHE 1 DECALEE` passe en écart et `NMIREQ DUREE` en
conforme : sensibles à la place du programme, pas au bloc CD. Références réenregistrées.
La vérification commune, avec les mêmes sources, a rendu l'autre valeur sur INTBACK SANS OPT LIGNE,
INTBACK OPT LIGNE 1, SLEEP FRC AU REVEIL (relevés), DMAC DUREE 256 LONGS, BRUIT TRANCHE 1 DECALEE et
NMIREQ DUREE (verdicts) : instables d'un lancement à l'autre depuis que le disque a grandi (DMAC
bascule aussi avec le binaire d'avant). Marquées `~` (relevés) et `~*` (verdicts) dans les deux
références. À FAIRE : trouver ce qui les rend instables (persistance BUP au premier lancement ou non,
fils d'exécution) et leur rendre un attendu fixe.

À FAIRE : lecteur débranché (30H FFH) pendant une lecture : Mimas s'arrête sur le secteur (retour -1
de Cs2ReadFilteredSector) alors que le micrologiciel et Mednafen le lisent, le jettent et lèvent CSCT.

## Logiciels de la carte MPEG : étude (branche `etude-mpeg-jeux`, 19 décembre 2026)

- Demande de Francois : quels logiciels utilisent la carte, lesquels sont dans les archives, comment
  ils la pilotent, et ce qui change en PAL. Synthèse : `docs/modernisation/MPEG_LOGICIELS.md` ;
  outils : `outils/mpeg-logiciels/` (recensement des archives, traces avec pile, chaînes d'appels).
- Résultat : tous les logiciels relevés (8 jeux et logiciels, 5 lecteurs Video CD NTSC) posent un
  balayage NTSC à `94H` ; la MK-80310 (code SH-1 version 2) le rejette. Avec ce rejet simulé, Lunar
  MPEG-ban refuse de démarrer et les autres jeux se passent de la carte.
- Outils d'étude ajoutés au cœur, sans effet par défaut : `MIMAS_CD_LOG=1` note PC et PR,
  `MIMAS_CD_LOG=2` la pile ; `MIMAS_MPEG_VERSION=1|2` (version rendue par `01H` et contrôle du
  balayage de `94H` de cette version, PROVISOIRE : ordre rejet / autres champs non mesuré).
- À décider par Francois : option « version de la carte » (NTSC / MK-80310) avec le contrôle du
  balayage toujours actif.

## Carte MPEG : copies A8H et AAH comme sur console (branche `mpeg-copies`, 19 décembre 2026)

- Mesures sur la console PAL de Francois (`tests/mpeg/rom/formats.c`, disque `formats-pal`) :
  `A8H` ne prend un secteur que si la partition en contient encore un après lui, et le retire ;
  `AAH` de plusieurs secteurs les prend tous puis reste en cours (A9H suivant rejeté). Reproduit dans
  `mpeg_carte.c` (`passe_a8`, `passe_aa`). Le disque de mesure rend dans Mimas les mêmes valeurs que sur
  la console, sauf les octets jamais écrits d'un banc (Mimas 80H en chrominance, console 00H).
- PROVISOIRE : lecture anticipée d'A8H (deux secteurs de Y retirés pour un utile quand quatre étaient
  présents) non modélisée ; cause du blocage d'AAH à plusieurs secteurs inconnue.
- Porte des commandes de données du bloc CD (`cs2.c`, `cs2_porte_donnees`) : 61H, 63H et 64H ouvrent un
  transfert ; tant qu'il est ouvert, puis après 06H jusqu'à la fin par la « tâche 12 » (EHST différé),
  ces commandes répondent WAIT et ne sont pas exécutées (RE `data-transfer.md`, console : écart 11 de
  `ECARTS_A_LA_DOC.md`). 04H ferme la porte. Section MSS CS2 version 4. PROVISOIRE : durée de la tâche 12
  (20 µs + 2 µs par secteur) ; À FAIRE : 02H, 20H et 73H passent aussi par la porte sur la console.
- Banc MPEG (`tests/mpeg/lancer.sh`) aligné sur les mesures console : 80 conformes sur 80, référence
  réécrite. Démo et mesure : WAIT reconnu au bit 7 du statut (le WAIT porte l'état du lecteur).
- Guide du développeur : `docs/modernisation/CARTE_MPEG_GUIDE.md` (ce qu'un programme doit faire pour que
  la carte marche sur console, et ce que Mimas en reproduit).

## Batman Forever : « NO PAD IN PORT 1 » (branche `batman`, 22 décembre 2026)

Le jeu écrit la suite de son INTBACK pendant le retour vertical. Mimas rendait les manettes aussitôt
V-BLANK-OUT (ligne 262) ; la collecte dure maintenant environ 1500 cycles du SMPC, interruption à la ligne 5
(SMPC de MiSTer simulé, `jeu.sh <sortie> 235 0x0A` : ligne 4, ports vides). Même règle pour un INTBACK des
manettes seules. Le jeu va jusqu'au premier combat (partie `batman-forever-manette`).

Attendus remplacés : 3D Baseball et Yuno (état interne seul, image et son identiques), Alone in the Dark
(image et son : manettes reçues à la ligne 5 au lieu de 262, personnage du menu à un autre angle).

## RetroArch pour Android sans accès aux fichiers (branche `android-saf`, 22 décembre 2026)

« Échec de chargement du contenu » sur le Pixel 10 de Francois : BIOS invisible (reproduit dans un émulateur
Android) et chemins `saf://` illisibles par le cœur. Fichiers ouverts par RetroArch (`vfs_fopen.c`), BIOS
cherché aussi à côté du jeu, raison d'un refus à l'écran. `tests/retroarch/saf.sh`.

Ensuite, plantage au chargement du jeu sur ce téléphone (GPU PowerVR DXT-48-1536), pas reproduit : le même
cœur arm64 démarre Batman dans l'émulateur, et ses limites Vulkan publiées suffisent. Les couches de
validation de Khronos ont montré deux fautes, corrigées : plans jamais tracés liés à la composition sans
disposition définie (`vk_backend.c`), copies successives des mêmes blocs de VRAM sans barrière (`vk_nbg.c`).
Rien ne dit qu'elles causent le plantage. Le cœur garde maintenant un rapport de plantage
(`journal_plantage.c`, docs/RETROARCH.md). `MIMAS_VK_SANS_CAPACITES=1` donne à mimas-run un périphérique sans
capacité facultative, comme RetroArch. Batman Forever : points blancs dans la vidéo d'introduction (images 2800 à 3100), aussi sous
Linux, cause à chercher.

Rapport du téléphone lu le 24 décembre : `vulkan.powervr.so+0x19c680`, soit `vkMapMemory` (symboles du pilote
tiré de l'image d'usine du Pixel 10), qui appelle un pointeur nul. La relecture du VDP1 demandait une mémoire en
cache **et** cohérente, que PowerVR n'a pas ; `kvk_memory_type` rendait alors le type 0, réservé au GPU. Il rend
maintenant `KVK_NO_MEMORY_TYPE`, et la relecture prend une mémoire en cache invalidée avant lecture.
`MIMAS_VK_MEMOIRE_POWERVR=1` imite ces types de mémoire. **À FAIRE** : confirmer sur le Pixel 10.

Burning Rangers a planté une fois dans le pilote NVIDIA pendant la vérification de cette fusion (image 13440) : le
fil principal et le fil VDP1 fautaient au même instant à la même adresse. Ils enregistraient leurs commandes dans
un même `VkCommandPool`, interdit par Vulkan, depuis que le VDP1 a son fil. Le VDP1 a maintenant le sien (`vk_vdp1.c`).

## Application Android (branche `android-saf`, 24 décembre 2026)

`mimas.apk`, autonome : choix du BIOS et du jeu, manette tactile, pause, états, rapport de plantage à l'écran
(`frontend/android`, docs/ANDROID.md, `outils/android/construire-apk.sh`). Essayée dans l'émulateur Android 15.
PROVISOIRE : jamais lancée sur un vrai téléphone, vitesse et retard du son à mesurer.

## Options et carte MPEG de l'application Android (branche `android-options`, 24 décembre 2026)

- Écran d'options (cadrage, lissage, agrandissement, filtre, saut d'images, compteur, norme, carte MPEG et sa
  ROM) : `Options.java`, docs/ANDROID.md. Essayé dans l'émulateur Android : Video CD Flashdance lu,
  options changées en cours de lecture.
- **Plantage du décodeur MPEG corrigé** : `pl_mpeg` lisait jusqu'à une ligne après le dernier plan quand un
  vecteur de mouvement vise le bord bas ; une ligne nulle suit maintenant les trois images
  (`PLM_VIDEO_FRAMES_PADDING`).
- Les blocs abîmés de l'ancien disque `effets-ntsc.cue` se voient aussi sur PC : ses paquets commencent à une
  adresse impaire (découpage de ffmpeg), et la carte reproduit la lecture par mots de 16 bits de la console.
- Choix de la cartouche ajouté (branche `android-cartouche`) : le portage de Wipeout veut la RAM de 4 Mo.
  Essayés dans l'émulateur Android : `effets-pal` et Wipeout avec la carte MK-80310.
- **Plantage à la fermeture d'un zip à plusieurs pistes corrigé** (rapport du Pixel 10, branche `zip-pistes`) :
  les pistes d'un même fichier partagent son entrée du zip, `ISOCDDeInit` la libérait une fois par piste.
- Pixel 10 : Wipeout (carte MK-80310, 4xBRZ) à 60 images par seconde.
- **Plantage du Pixel 10 dans Burning Rangers corrigé** (rapport du 25 décembre, branche `vdp1-attente`) :
  SIGSEGV dans `vkCmdFillBuffer` (tampon de commandes déjà clos) pendant une relecture du tampon d'image du VDP1.
  Le fil VDP1 répondait à une demande de synchro sans revoir sa file : un message rangé entre la fin de `drain` et la
  lecture de la demande était tracé pendant que le fil principal enregistrait aussi. Reproduit sur PC en
  ajoutant 30 us à cet endroit (partie burning-rangers : 8 réveils prématurés ou plus et images fausses ;
  corrigé : aucun, images attendues). `YabSemWait` reprend aussi après un signal.
- **Blocage de batman-forever-manette, vu une fois** (25 décembre, PC, NVIDIA 595.112.07, 16c68c101, donc sans
  `vdp1-attente`) : la barrière de la relecture (`read_rgb_vulkan`) n'a jamais été signalée. Cause non trouvée : la course du
  fil VDP1 arrive aussi dans cette partie (images fausses avec 30 us de retard), mais elle n'a donné ni blocage ni envoi
  refusé, et l'état des lots VDP1 dans le core était cohérent. Les envois refusés sont maintenant écrits dans le
  journal et les attentes du GPU s'arrêtent au bout d'une minute (`kvk_envoyer`, `kvk_attendre`, `envoyer`, `attendre`).
  **À FAIRE** : lire ce message si le blocage revient.
- **Démarrages ratés sur Pixel 10** (26 et 27 décembre, branche `envoi-android`) : Full Throttle ne démarrait plus, d'autres
  jeux par intermittence, avec l'APK ac0e875bf ; Francois voit le jeu se charger avec le même code sans 3f8b759df. Seul écart : les
  protections ci-dessus. Elles ne servent donc plus que sur PC (`PROTEGER`, `kProteger`) ; sur Android, un envoi refusé est
  seulement écrit dans le journal. Pas reproduit dans l'émulateur. **PROVISOIRE** : lequel des appels gêne PowerVR n'est pas établi.
- `.cue` lu d'un zip : fini par un zéro (`sscanf` lisait au-delà du tampon).
- **Coupures de son de l'application** (branche `android-son`) : une image de plus de 50 ms vidait la réserve, refaite
  à 1 % près seulement. Réserve adaptative (120 ms au départ, jusqu'à 400 ms si la vitesse tient ; pas d'option, choix de
  Francois), reprise à 60 ms après un trou, images suivantes enchaînées jusqu'au niveau visé. Intro de Full
  Throttle dans l'émulateur Android : 25 trous avant, 3 après (démarrage). À FAIRE : mesure sur téléphone (journal).
- **Durée des commandes du VDP1** (27 décembre, branche `vdp1-cout-commande`) : la part fixe d'une commande (72 cycles du
  VDP1 par sprite, 48 par polygone, 22 par ligne) et le Gouraud étaient calculés puis perdus ; corrigé. Quadrilatère avec
  Gouraud, texturé ou non (branche `gouraud-quads`) : un tiers de la durée du polygone sans texture de même forme en plus
  (mesure de Sega, avril 1996, décisions de Francois), **PROVISOIRE** sur sa répartition ; lignes et polylignes : MiSTer.
  Détail : `docs/modernisation/VDP1_EXACT.md`, « Coût du Gouraud ». **À FAIRE** : relevé sur console du disque
  `tests/vdp1/disques/vdp1-gouraud-pal.cue`.
