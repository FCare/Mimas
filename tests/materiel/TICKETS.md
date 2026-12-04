# Suivi des tickets de FCare/Kronos

État au 4 décembre 2026. Les 338 tickets qui portent une pièce jointe (sur 1306) ont été lus un par un.
Le classement ci-dessous est fait à la lecture, par ce que le ticket décrit ; un ticket peut mériter
mieux que sa case quand on creuse. Les sauvegardes d'état jointes servent en plus à relever les réglages
de fenêtres rejoués par le banc (`outils/tickets_yss.py`).

| Classe | Tickets |
|---|---|
| A. Règle couverte par une vérification du banc | 44 |
| B. Règle identifiée, vérification à écrire | 29 |
| C. Dépend du temps : changements en cours d'image, durées du VDP1, du SCU ou du CD, synchronisation | 55 |
| D. Demande des plans à contenu : motifs, bitmaps, RBG0, cycles VRAM, tracé de polygones quelconques | 73 |
| E. Hors de portée d'un test matériel : vitesse, interface, options propres à l'émulateur, OpenGL abandonné, sauvegardes d'état, son, manettes, blocages sans cause établie, doublons, faux bugs | 137 |

## A. Couverts

| Ticket | Titre | Vérification |
|---|---|---|
| 463 | [Krazy Ivan] Taille des sprites du HUD | tailles exactes des sprites |
| 474 | [Sonic Z-treme] Gouraud shading en mode palette incorrect en extui-align | T474 GOURAUD SUR PALETTE |
| 477 | Problème sur les commandes VDP1 de line et polyline | lignes et polyligne (LIGNE ..., POLYLIGNE RECTANGLE) |
| 479 | [Bug too] Problème sur le menu pause (écran agrandie)... | bornes de fenêtre |
| 485 | [Jikkyou Oshaberi Parodius - Forever With Me] Transparence incorrecte au menu de l'écran t | T902 (ombre normale) |
| 557 | [Sokko seitokai - Sonic council] Gouraud shading en mode palette incorrect en extui-align | T557 DEMI LUM SUR PALETTE |
| 568 | [Doukoku soshite] Semi-transparence incorrecte pendant l'intro | T568 FEN CALCUL ... |
| 598 | Bordures de polygones incorrectes en noyau compute shader | bords de polygone inclus (POLYGONE RECTANGLE, SOMMETS INVERSES) |
| 614 | [The Need For Speed] MSB shadow incorrecte sur le menu principal en noyau OpenGL | T614 OMBRE MSB ... |
| 628 | [Digital Ange - Dennou Tenshi SS] La fenêtre de dialogue reste affiché... | T568 FEN CALCUL ... et fenêtres |
| 643 | [Fire Pro Gaiden Blazing Tornado] Portraits en noir... | T643 8000 MELE ... |
| 665 | [Doom] Fenêtre incorrecte pour les sprites | bords de la fenêtre des sprites (SPRI W0...) |
| 667 | [M (emu) Kimo wo Tsutaete (J)] Régression avec le VDP1... | T643 8000 MELE ... |
| 678 | [Decathlete] Fenêtre incorrecte sur les sprites | SPRI W0... |
| 684 | [Quake] Trait au-dessus du fusil | bornes verticales de W0 |
| 690 | Le color offset doit être appliqué au résultat de la color calculation | T690 DECALAGE APRES CALCUL |
| 691 | Superposition de half-transparency VDP1 incorrecte en noyau OpenGL | T691 DEMI TRANSP CUMULEE |
| 701 | [Ponut64 demo] MSB shadow noire sur le back screen (ouvert) | T701 OMBRE ... SUR FOND |
| 704 |  [Nights] Vortex incorrect pendant les boucles (NBG3) | T0704 FENETRES (deux fenêtres par ligne) |
| 717 | [Mass Destruction] Lignes autour du radar in game... | bornes de fenêtre, première et dernière ligne |
| 720 | [Shining Force 3] Ecart entre user clipping des sprites et window sur le RBG0 en noyau com | bords inclus des découpes VDP1 et des fenêtres VDP2 |
| 722 | [Sega rally] NBG2 en grande partie manquant | T0722 FENETRES |
| 764 | [Sakura wars] Fenêtre incorrecte pendant la video | T0764 FENETRES |
| 770 | Lines et polylines trop épaisses en noyau compute shader | idem |
| 779 | [Quake] Color offset incorrect pour le Quad damage | DECALAGE DE COULEUR ... |
| 835 | [Shining Force 3] Scaling incorrect du niveau de sort en noyau compute shader (ouvert) | T0835 FENETRES ; DEFORME ECHELLE 1 |
| 861 | [Hang on GP] Fenêtres incorrectes à la sélection de la moto | T0861 FENETRES |
| 886 | [NBA jam extreme] Ombre des joueurs trop sombres | CALCUL SPRITE PAR RAPPORT |
| 902 | Normal shadow incorrecte en OpenGL | T902 OMBRE NORMALE SUR NBG0 |
| 908 | [Kunoichi Torimonochou (J)] Problème d'affichae VDP1... | T908 TYPE F TAMPON 16 BITS |
| 955 | [Powerslave] Régressions graphiques depuis le 02/09 | T0955 FENETRES |
| 957 | [J. League Go Go Goal!] Ombres des joueurs incorrectes | T957 MSB ON AVEC MAILLAGE |
| 986 | [Batsugun] combinaison de fenêtres incorrecte | combinaisons de fenêtres, T0986 |
| 1002 | [AIR MANAGEMENT '96] Problème de transparence sur le menu... | T568 FEN CALCUL ... |
| 1027 | Wachenröder - Dailouge window during battle bug | T1027 FENETRES |
| 1036 | [Darklight Conflict] Affichage sur 3/4 de l'écran... (ouvert) | T1036 ORIGINE CONSERVEE |
| 1126 | Sprites sans scaling incorrect en CS | AGRANDI ECHELLE 1, DEFORME ECHELLE 1 |
| 1294 | [Burning rangers] Disparition des sprites à l'activation d'une fenêtre VDP2 | SPRI W0... |
| 1304 | [Normal et Distorted sprite] Problème restant suite au commit du 13.01.2022 | sprites normaux et déformés à l'échelle 1 |
| 1308 | [Airs Adventure (Japan)] Transparence trop sombre et décalage de la fenêtre de sélection.. | fenêtres |
| 1327 | [ReyeMe framebuffer demo] Effacement incorrect du framebuffer en-dehors de la zone de l'er | T1327 HORS ZONE NON EFFACE |
| 1351 | [Decathlete] Effet de rémanence du framebuffer manquant | T1351 ZONE PARTIELLE |
| 1363 | [Fighters megamix] Effet de rémanence du framebuffer manquant | T1363 EWLR EWRR A 0 |
| 1466 | [Virtual on] Sprites et RBG0 manquants | T1466 EDSR ... |

## B. Règle identifiée, vérification à écrire

| Ticket | Titre | Règle |
|---|---|---|
| 14 | [Fire Pro Gaiden Blazing Tornado] Problème graphique avec les spots... | sprites, projecteurs |
| 18 | [Capcom Generation Vol.4] Problème Porte Hélico... | sprites tournés |
| 87 | [Street Fighter - The Movie (Europe)] Problèmes d'ombres sous les perso en OpenGL... | ombres |
| 462 | [Sonic 3D Blast] Problèmes de priorité sprite/NBG0 | priorité sprites et NBG0 |
| 468 | [Burning rangers] Problèmes sur les graphisme semi-transparents (NBG1) en extui-align | calcul de couleur du NBG1 |
| 469 | [Sonic 3D Blast] RBG1 non visible par transparence dans les special stages en noyau comput | RBG1 en addition sans rapport |
| 502 | [Off-World Interceptor Extreme] Ecran noir dans le jeu | calcul de couleur |
| 569 | [Doukoku soshite] Rectangle de sélection semi-transparent manquant | idem |
| 622 | [Sonic R] Line color screen incorrect en extended color calculation | l'écran de ligne ne peut pas être la 3e image |
| 626 | [Transport Tycoon] Menu n'est pas affiché correctement.. | coordonnées dont les bits d'extension ne répètent pas le signe |
| 635 | [After burner II] Sprites du sol non rendus | sprites agrandis |
| 638 | [Tomb raider] Triangles noirs affichés sur Lara en accurate_vdp1 | codes de fin sur des sprites déformés |
| 642 | [Linkle liver story] Sprite en travers de l'écran en accurate_vdp1 | idem (quatre observations sur console) |
| 696 | Special priority incorrecte avec le line scrolling | priorité spéciale par motif avec défilement par ligne |
| 700 | [Doukoku soshite] Ratio de semi transparence trop faible sur dialogues et sélections | rapports de calcul de couleur |
| 707 | [Fighters megamix] Zoom incorrect des sprites pendant la demo et la pose de victoire | zoom des sprites |
| 771 | [Project Z-treme] Extended color calculation non désactivée si la gradation est activée | EXCCEN ignoré quand BOKEN = 1 |
| 812 | Prise en compte incorrecte de la color calculation condition des sprites par l'extended co | calcul de couleur étendu : la condition des sprites ne joue pas en 2e image |
| 893 | [Dark savior] Affichage incorrect du sound test (ouvert) | calcul de couleur sprites et NBG0 |
| 916 | [Doom] Color calculation incorrecte en OpenGL | calcul de couleur |
| 949 | [Criticom] Manque les ombres sous les persos... | ombres |
| 1041 | [Derby Analyst (Japan)] Problème avec la transparence sur le menu... | MSB ON sur un tampon de 8 bits |
| 1135 | Emulation de la zone de bordure manquante | zone de bordure et BDCLMD |
| 1262 | [Independence day (PAL)] Affichage du radar et du cockpit incorrect | calcul de couleur, cockpit |
| 1293 | [Virtual Mahjong (Japan)] Semi-transparence manquante sur les sprites | apparition progressive des sprites (rapports) |
| 1295 | [Asuka 120% Limited (Japan)] Les ombres sont le miroir des personnages au lieu d'être noir | ombres |
| 1305 | [Elevator Action^2 - Returns (Japan)] Gradient manquant sur le logo Ving (ouvert) | rapport variable par ligne |
| 1330 | [World Advanced Daisenryaku - Sakusen File] Line window incorrecte (ouvert) | fenêtre par ligne aux coordonnées hors écran : non tranché par le manuel, à mesurer sur console |
| 1410 | [Batman Forever - The Arcade Game (Europe)] L'ombre de Batman n'est pas noir... | ombres |

## C. Dépend du temps

Il faut la tranche « temps » du banc : interruptions de ligne, mesures par les compteurs H/V et le FRT,
enchaînement des images. Rien de cela n'est encore écrit.

| Ticket | Titre | |
|---|---|---|
| 415 | [Night Warriors - Darkstalkers' Revenge] Persos affichés en noir... |  |
| 417 | [Nissan Presents - Over Drivin' GT-R] Problème d'affichage in game (RBG0) |  |
| 461 | [Quake] Dégradé vers le noir manquant sur le ciel |  |
| 562 | [Sonic jam] NBG0 et NBG1 incorrects dans les jeux cartouches |  |
| 595 | [Gex] - Rasterizer - Problème d'affichage sur la pause... |  |
| 674 | [Die hard arcade] Semi-transparence manquante sur le NBG3 (ouvert) |  |
| 695 | [Sonic Jam] Interrupt non émulé dans Sonic 3 |  |
| 698 | [Scorcher] Sprites manquants |  |
| 732 | [Metal slug] Sprites incorrects intermittents lors de l'affichage du score |  |
| 747 | [Courier crisis] Le menu pause disparaît |  |
| 759 | [Dungeons and dragons collection - Tower of doom] Corruption périodique des sprites en noy |  |
| 786 | [Fuusui Sensei - Feng-Shui Master] Affichage cassé in game et dans le menu... |  |
| 787 | [Fuusui Sensei - Feng-Shui Master] Curseur qui ne s'efface pas... (ouvert) |  |
| 788 | [Fuusui Sensei - Feng-Shui Master] Ligne en trop (VDP1)... |  |
| 789 | [Athlete Kings] Problème de FB similaire à Fuusei... |  |
| 794 | [Panzer dragoon (Jap/Us)] Clignotement du texte pendant l'intro |  |
| 799 | [SEGA Touring Car Championship] Scintillement (OpenGL et CS)... |  |
| 803 | [Gex] Clignotement dans le décor |  |
| 810 | [Road Rash] Régression avec des artefacts in game.. |  |
| 914 | [Black Matrix (Japan) (Rerelease)] Problème de timing... ? |  |
| 974 | [X-Men vs. Street Fighter] Décor manquant dans le niveau Manhattan |  |
| 977 | [Decathlete] Régression sur le press start screen... |  |
| 983 | [Shinobi X] Désynchronisation de l'arrière-plan entre NBG2 et sprites (ouvert) |  |
| 990 | [Ponut64 demo] Tremblements de la caméra |  |
| 991 | [Pro pinball] Tremblements de l'image (ouvert) |  |
| 997 | [Sonic jam] Mode 2 joueurs incorrect dans Sonic 2 (ouvert) |  |
| 1033 | [Daisuki (Japan)] Sorte de rafraichissement vertical bizarre.... (ouvert) |  |
| 1072 | [Akumajou Dracula X] Bande jaune en haut de l'écran (CS/OpenGL)... |  |
| 1114 | [Akumajou Dracula X] Comportement incorrecte des chandeliers sur le mur in game (CS unique |  |
| 1134 | [Burning Rangers] Régression Ralentissement et bug graphique... |  |
| 1158 | [Burning rangers] Artefacts in game and flickering... |  |
| 1203 | [NHL '98 (Europe)] Scintillements dans les gradins... (ouvert) |  |
| 1233 | [Virtual Mahjong (Japan)] Le line scroll est incorrect sur le NBG1 en mode bitmap en singl (ouvert) |  |
| 1244 | [Kekkon - Marriage (Japan)] Artefacts sur la scène du pager... (ouvert) |  |
| 1256 | [Sonic 3D blast] Corruptions de sprites intermittentes en CS |  |
| 1280 | [Golden Axe The Duel (Europe)] Problème de timing sur les sprites... (ouvert) |  |
| 1282 | [Maximum Force (Europe)] Artefacts sur les sprites (Timing ?)... |  |
| 1288 | [Megaman X3 (Europe)] Sprites du perso cassés quand il se déplace... |  |
| 1298 | [Manx TT SuperBike (Europe)] Transition non fonctionnel (Timing ?)... (ouvert) |  |
| 1310 | [Mortal Kombat 2 (Europe)] Scintillements sur les portraits... |  |
| 1312 | [Rockman 8] Disparition des sprites du "ready" |  |
| 1324 | [My Dream - On Air ga Matenakute (Japan)] Clignotements en haut de l'écran... |  |
| 1350 | [Grandia [Jap] Problème d'affichage sur les batailles... |  |
| 1375 | [Actua Golf (E)] Scintillements de certaines parties de l'écran in game... |  |
| 1399 | [Samurai Spirits - Amakusa Kourin (Japan) (En,Ja,Es,Pt)] Traits verticaux sur les personna |  |
| 1400 | [Sega Ages - After Burner II (Japan)] Scintillements sur le porte avion... |  |
| 1408 | [Multi jeux] Régression (Musique) suite au commit some clean up ... |  |
| 1423 | [vdp1-mic3d Yaul demo] Les sprites ne s'affichent pas |  |
| 1427 | [test screen sync] Régression... (ouvert) |  |
| 1432 | [Grandia (Jap)] Ecran noir avant d'entrer in game... |  |
| 1438 | Panzer Dragoon Saga - Not work anymore with the last core update |  |
| 1447 | [Space Jame (Europe)] Artefacts sur les personnages (timing ?)... (ouvert) |  |
| 1472 | [Daytona USA (Japan)] freezes aléatoires |  |
| 1526 | [Sonic Jam] Underwater Palette Bug |  |
| 1558 | [Sega Rally Championship Plus Netlink Edition (USA)] Clignotements et ralentissement au na |  |

## D. Plans à contenu

Les scènes actuelles n'utilisent que des plans unis. Ces tickets demandent des motifs, des bitmaps,
le RBG0 ou des polygones quelconques, donc un modèle de rendu plus complet.

| Ticket | Titre | |
|---|---|---|
| 128 | [Doukoku Soshite (J)] Artefact sur le bus... |  |
| 253 | [J. League Victory Goal '97] Le menu des joueurs est complètement cassé...  (ouvert) |  |
| 378 | [Shining Force 3] Various graphical issues |  |
| 456 | [Power drift] Problèmes sur sprites et RBG0 |  |
| 470 | [Doom] Artefacts dans le jeu au sol... |  |
| 481 | Corruption de textures avec tesselation "Triangles using perspective correction" |  |
| 484 | Shining Force III graphical bugs (ouvert) |  |
| 490 | [Shining Force 3] Trous entre polygones  |  |
| 511 | [Krazy Ivan] Gouraud shading incorrect avec tesselation CPU en noyau OpenGL |  |
| 537 | [Compute shader] Corruption RBG0 en mode bitmap |  |
| 583 | [Quake] Polygones triangulaires manquants en compute shader |  |
| 599 | [Sonic 3D] Gouraud shading incorrect en noyau compute shader |  |
| 601 | [Virtual Hydlide] Corruption de texture en noyau compute shader (ouvert) |  |
| 615 | [Mystaria] Toit du château incorrect dans l'intro en noyau compute shader |  |
| 616 | [Tomb raider] Lignes noires verticales intermittentes en noyau compute shader |  |
| 617 | [J. League Victory Goal '96] Corruption sur l'écran de fin de match (ouvert) |  |
| 630 | [Shellshock - Jus' Keepin' Da Peace] Affichage manquant ingame... (ouvert) |  |
| 639 | [Fire Pro Gaiden Blazing Tornado] Menu de sélection des personnages cassés (Read/write FB  |  |
| 659 | [Mass Destruction] Régression sur la carte in game... |  |
| 660 | [Neon Genesis - Digital Card Library] Décalage de l'arrière plan.. |  |
| 670 | [Daikoukai Jidai Gaiden] RBG0 incorrect |  |
| 686 | [Sonic R] Gouraud shading incorrect en noyau compute shader |  |
| 713 | [Ponut64 demo] Trous entre les polygones en compute shader |  |
| 742 | [Aquazone - Desktop Life] Problème graphique sur le press start screen(NBG0)... |  |
| 743 | [Defcon 5] CS - Problème graphique... |  |
| 746 | [Grandia] RBG0 incorrect en noyau OpenGL |  |
| 754 | [Capcom Gen 5] Décalage de quelques pixels vers la droite... (ouvert) |  |
| 780 | [Steeldom] ligne (RGB0)... |  |
| 795 | [Highway 2000] Décalage de l'image en CS... |  |
| 797 | [Highway 2000] Affichage qui saute pendant la rotation de la caméra... |  |
| 888 | Akumajō Dracula X: Gekka no Yasōkyoku text alignment |  |
| 905 | [Bishoujo Hanafuda Kikou - Michinoku Hitou Koi Monogatari Special] Problème d'affichage. |  |
| 910 | [Jo engine VDP2 plane demo] RBG0 incorrect |  |
| 912 | [Shining Force 3 Scénario 2] Affichage de l'eau incorrecte... |  |
| 933 | Shining Force 3 S2 Missing Water Effects and Bad Cursor |  |
| 956 | Shining Force III - Scenario 2 - Hell Dragon Spell Corrupt Graphics (ouvert) |  |
| 978 | [Street racer extra] Le RBG0 disparaît derrière le RBG1 |  |
| 1006 | [Arcade Gears Vol - 2 - Gun Frontier (Japan)] Push start button est coupé et trait noir... |  |
| 1031 | [Daikoukai Jidai Gaiden (Japan)] Freeze aléatoire et problème RGB0... |  |
| 1037 | Liste de jeu possible pour le Cycle pattern... (ouvert) |  |
| 1040 | [Densha de Go! EX (Japan)] Artefacts sur les rails et freeze... (ouvert) |  |
| 1045 | [Last Bronx] Missing background layers and no music |  |
| 1046 | [Doukyuusei - if (Japan)] Artefacts dans les dialogues... |  |
| 1050 | [Elevator Action^2 - Returns (Japan)] Trait verticaux sur les menus (VDP1 ?)... |  |
| 1088 | [Scorcher] Affichage du ciel corrompue en 720p et GPU RBG... |  |
| 1099 | [Highway 2000 (Europe)] Les voitures sur la mini map sont décalées (Resolution 480, 720 ,1 |  |
| 1161 | [Panzer Dragoon Saga] missing texts in in-game documents |  |
| 1167 | [Daytona USA Circuit Edition (Japan)] Invisible letters while entering a name |  |
| 1253 | [Koutetsu Reiiki - Steeldom (Japan) (2M)] Affichage press start screen manquant...  |  |
| 1267 | [Blue skies v0.001.000] Artifact sur le NBG1 |  |
| 1272 | [Hellslave 20211207] Affichage de 2 bitmaps incorrect sur le RBG0 (ouvert) |  |
| 1279 | [Daikoukai Jidai Gaiden (Japan)] ligne de texte qui "double" !!! |  |
| 1281 | [Gungriffon] RBG0 incorrect en OpenGL |  |
| 1313 | [Feng Shui Master (Japan)] Problème de sprite ou NBG1... |  |
| 1315 | [Virtua Fighter Kids (Japan)] Régression : Lettre coupé qui se retrouve à gauche de l'écra |  |
| 1318 | [Assault Suit Leynos 2 (Japan)] Artefacts avec la résolution en 720p... (ouvert) |  |
| 1328 | [Bishoujo Senshi Sailor Moon SuperS - Various Emotion (Japan)] Artefact en haut de l'écran |  |
| 1345 | [Virtua fighter] Angle de caméra et positions incorrects dans la boucle de demo |  |
| 1348 | [Judgement Force (Nov 26, 1996 prototype)] RBG0 incorrect (ouvert) |  |
| 1361 | [Panzer dragoon saga] RBG0 incorrect à la saisie du nom (ouvert) |  |
| 1389 | [Greatest Nine '96 (Japan) (2M)] Ligne sur les drapeaux... |  |
| 1391 | [International Victory Goal (Europe)] Lignes sur les drapeaux... |  |
| 1392 | [J. League Pro Soccer Club o Tsukurou! 2 (Japan) (1M)] Ligne sur les drapeaux... |  |
| 1393 | [J.League Victory Goal '96 (Japan) (1M, 3M)] Lignes sur les drapeaux... |  |
| 1394 | [Koutetsu Reiiki - Steeldom (Japan) (2M)] Characters are not displayed in game... |  |
| 1402 | [Solo Crisis (Japan) (1M)] Ecran incorrect sur l'écran du logo... |  |
| 1404 | [Shining wisdom] Corruption des couleurs à l'écran titre |  |
| 1411 | [3D Baseball - The Majors (Japan)] Artefacts sur l'herbe... (ouvert) |  |
| 1412 | [Rapyulus Panic (Japan)] Trait blanc in game et GPU RGB (RGB0)... |  |
| 1453 | [FBA] Affichage incorrect du NBG0 dans les jeux SMS (ouvert) |  |
| 1485 | [Firestorm - Thunderhawk 2 (Europe) (En,Fr)] La map est tronquée... |  |
| 1496 | [High Velocity - Mountain Racing Challenge (USA)] Problème d'affichage de l'arrière plan.. (ouvert) |  |
| 1507 | [3D Baseball - The Majors (Japan)] Artefacts sur le bandeau des villes...  (ouvert) |  |

## E. Hors de portée d'un test matériel

| Ticket | Titre | |
|---|---|---|
| 190 | [Bug Too] Problème d'affichage avec l'écran Pause... |  |
| 226 | [Fantastep] Problème avec les FMVS, le menu, et plantage... (ouvert) |  |
| 235 | [HatTrick Hero S] FMV n'est pas affiché correctement (OpenGL)... |  |
| 300 | [Mr Bones] Plante à la fin du premier niveau sur un Master SH2 invalide opcode... |  |
| 338 | Kronos 1.5.0 Bicubic Upscale filter is broken |  |
| 339 | Kronos 1.5.0 All Embellishment filters are broken |  |
| 341 | Kronos 1.5.0 Upscaling Issues  |  |
| 345 | [ST-V] Problème des bios spécifiques |  |
| 358 | [The Legend of Oasis] Impossible de charger sauvegarde |  |
| 371 | Megaman 8 specific issue |  |
| 376 | Megaman 8 ending issue (ouvert) |  |
| 419 | Crash on windows 10 with intel gpu HD 615 and 630 |  |
| 427 | [Tomb Raider] Transparence manquante sur le menu pause... |  |
| 467 | [Decathlete] Chutes de frame rate et problèmes graphiques |  |
| 473 | [Earthworm Jim 2] Sprite glitches (ouvert) |  |
| 497 | [Decathlete / Athlete Kings] Barre noire à l'écran titre et variation du haut de l'écran |  |
| 500 | [Shining The Holy Ark] bugs graphiques |  |
| 501 | [Shining The Holy Ark] bug chargement de state après relance de kronos |  |
| 621 | [Tama] Freeze au début de l'intro |  |
| 625 | Branch accurate VDP1 régression... |  |
| 627 | [Digital Dance Mix Vol. 1 - Namie Amuro] Baisse de FPS sur la vidéo... |  |
| 629 | [Peeble Beach Golf] Chute de FPS... |  |
| 632 | [Three Dirty Dwarves] Problème faisceau du lampadaire... |  |
| 633 | Le mesh mode improved ne fonctionne pas en accurate_vdp1 |  |
| 640 | [Firestorm - Thunderhawk 2] Les boutons ne répondent plus... |  |
| 644 | [Digital Ange - Dennou Tenshi SS] Sorte de voile gris... |  |
| 645 | [BlamMachinehead] Les montagnes ne sont plus affichés en arrière plan... |  |
| 646 | [Virtual Hydlide] Texte dégradé dans les menus, plus d'arrière plan sur les menus in game. |  |
| 647 | [Blammachine Head] Ecran assombrie sur tout le jeu... |  |
| 649 | [Breakpoint Tennis] Régression avec les lignes sur le terrain... |  |
| 650 | [Fire Pro Gaiden Blazing Tornado] Fort ralentissement en début de combat (ouvert) |  |
| 656 | [J. League Victory Goal '96] Ralentissement dans le menu d'option (ouvert) |  |
| 661 | [Kuro no Danshou - The Literary Fragment] Le titre passe sous l'écran... |  |
| 662 | [Burning rangers] Transparence incorrecte des sprites vers le NBG0 en noyau compute shader |  |
| 663 | [Kuro no Danshou - The Literary Fragment] Freeze aléatoire sur le vidéo... (ouvert) |  |
| 668 | [Scorcher] Ecran noir in game... |  |
| 669 | [Taito Chase HQ SCI] Problème de VDP1... |  |
| 682 | [Panzer dragoon] Semi-transparence VDP1 absente sur le radar en noyau compute shader |  |
| 688 | Testing various issues with latest build of Kronos |  |
| 697 | [All-Star Baseball '97 featuring Frank Thomas] Régression mais amélioration |  |
| 714 | [Zap Snowboarding 98] Baisse des FPS sur certains jeux... |  |
| 724 | [Code R] Missing Character and transparencie is not correct... |  |
| 768 | [VDP1_line branch] régression |  |
| 774 | Shienryuu / Shienryu |  |
| 784 | [Dark savior] Ecran noir pendant l'intro |  |
| 792 | [Hangon 95] Artefacts in game... |  |
| 793 | [Princess Maker 2] Le jeu se lance plus... |  |
| 796 | [Advanced World War Sennetoku] Problème de transparence... (ouvert) |  |
| 809 | [Bug] Ecran noir in game... |  |
| 816 | [Skeleton warriors] Priorité de l'ombre incorrecte en mesh improved  (ouvert) |  |
| 836 | [Akumajou Dracula X] Textes manquants en noyau CS upscalé |  |
| 837 | [Akumajou Dracula X] Lignes grises verticales en noyau OpenGL |  |
| 856 | [Save State] Shining Force III musique manquante... |  |
| 882 | [Stand Alone / Libretro] Artefacts (point blanc) sur les écrans noirs... (ouvert) |  |
| 883 | [Dark Savior] Title screen and character shadow glitch |  |
| 897 | SF3 Crash during spellcasting battle animations (ouvert) |  |
| 903 | [Grandia] Problème pendant les combats sur Grandia Saturn |  |
| 906 | [Dark Seed II] Chute de FPS en CS... |  |
| 909 | [Waku^2 Monster] Freeze avec l'interpreteur SH2 Kronos... |  |
| 922 | [Sentimental Graffiti - First Window] Différence de couleur entre VDP1 et VDP2 |  |
| 936 | Rémanence du mesh mode improved en noyau compute shader |  |
| 943 | [Régression Kronos 2.1.3] ManxxTT Superbike cassé en CS... |  |
| 944 | [Régression] Rayman n'est plus jouable (CS)... |  |
| 945 | [Black Fire] Artefacts avec les polygones... (ouvert) |  |
| 946 | [Return Fire] Artefacts in game... |  |
| 947 | [Régression] Dragon Ball Z - Idainaru Dragon Ball Densetsu (Japan) ne va plus in game... |  |
| 948 | [Régression] Die Hard Arcade (E) problème de texture... |  |
| 954 | [Hat Trick] Vidéo intro cassé... |  |
| 959 | [ThunderForce 5] L'écran d'alerte sur le boss reste (NBG3 ?)... |  |
| 965 | [Mujintou Monogatari R] Freeze au début de la présentation des persos |  |
| 975 | [World Heroes Perfect] Personnage manquant in game... |  |
| 981 | [Dungeon Master Nexus] Artefacts pendant la rotation... |  |
| 984 | [Robot Pit] Texture incorrecte sur le mot Ready in game... (ouvert) |  |
| 987 | [Régression] Avec les commits du 14 Janvier 2021 |  |
| 995 | [Wolf3D] Freeze du jeu in game... (ouvert) |  |
| 1000 | [Garou Densetsu 3] Blocage à l'écran de chargement avant le combat |  |
| 1018 | [Black Dawn (Europe)] Bug très étrange... |  |
| 1021 | [Can Can Bunny Premiere 2 (Japan)] Freeze dans le jeu... |  |
| 1022 | [Center Ring Boxing (USA] Artefacts sur le replay... (ouvert) |  |
| 1023 | [Choro Q Park (Japan)] Ecran brouillé... (ouvert) |  |
| 1032 | [Daikoukai Jidai Gaiden (Japan)] Paramètres non géré par la savestate ? |  |
| 1035 | [Bishoujo Senshi Sailor Moon SuperS - Various Emotion (Japan)] Artefacts sur les personnag |  |
| 1044 | [Die Hard Arcade (Europe)] Petits points sombre... |  |
| 1068 | [Goiken Muyou - Anarchy in the Nippon (Japan)] Freeze a la fin d'un round |  |
| 1078 | [Gussun Oyoyo S (Japan)] Problème d'affichage du VDP1... |  |
| 1079 | [Gyuwambler Jiko Chuushinha - Tokyo Mahjongland (Japan)] La pieuvre clignote... |  |
| 1080 | [Hardcore 4x4 (Europe) (En,Fr,De)] Le jeu freeze... |  |
| 1101 | [Hop Step Idol] Freeze avant d'entrer in game - Erreur Decode instructions from unexpected (ouvert) |  |
| 1113 | [Akumajou Dracula X] La voix du narrateur a des micro lags... (ouvert) |  |
| 1118 | [Virtual On] Ecran noir après la démo... |  |
| 1173 | [st-niccc demo] Freeze à la 1ère frame |  |
| 1182 | [Corpse Killer - Graveyard Edition (USA)] Les tirs ne tuent pas les zombies... (ouvert) |  |
| 1209 | [Race Driving (Japan)] Ecran noir avant d'entrer in game... |  |
| 1245 | [Kidou Senshi Gundam - Gihren no Yabou - Kouryaku Shireisho (Japan)] Micro freeze et gros  |  |
| 1248 | [King of Boxing, The (Japan)] Ecran gris lors des transitions... |  |
| 1251 | [Kiss yori... (Japan)] Baisse de FPS in game de 20 %... |  |
| 1252 | [Koden Koureijutsu - Hyaku Monogatari - Honto ni Atta Kowai Hanashi (Japan)] Artefacts en  |  |
| 1266 | [Kuro no Danshou - The Literary Fragment (Japan) (2M)] Freeze sur la vidéo in game... |  |
| 1270 | [Lost Vikings 2 - Norse by Norsewest (Europe) (En,Fr,De)] Changement de couleur sur les pe |  |
| 1273 | Dragon Force 2 english translated reproduction disc  (ouvert) |  |
| 1283 | [Master of Monsters - Neo Generations (Japan)] Ecran rouge pendant les transitions d'écran |  |
| 1286 | [Burning Rangers] Le jeu freeze avant d'entrer in game... |  |
| 1287 | [Sonic 3D] Mesh mode improved opaque en OpenGL |  |
| 1297 | [Burning Rangers (Europe)] Gros ralentissement in game... |  |
| 1299 | [Manx TT SuperBike (Europe)] Artefacts sur le côté gauche de l'écran in game (NBG1)... |  |
| 1306 | [Shienryu] Sprite incorrecte in game... |  |
| 1307 | [Advanced Variable Geo (Japan)] Freeze sur l'écran de sélection des personnages... |  |
| 1311 | [Dungeons & Dragons - Shadow Over Mystara (Japan)] Régression du 10 Janvier 2022... |  |
| 1314 | [Neon Genesis - Evangelion - Koutetsu no Girlfriend (Japan)] Traits sur le logo.. |  |
| 1319 | [Régression] Entre le 17 et le 18 Janvier 2022... |  |
| 1321 | [Jung Rythm (Japan)] Décalage avec la chanson... (ouvert) |  |
| 1329 | [Koden Koureijutsu - Hyaku Monogatari - Honto ni Atta Kowai Hanashi (Japan)] Texte manquan |  |
| 1352 | Sonic 3D Blast freezes if using savestate/loadstate with SH2 Kronos Interpreter (ouvert) |  |
| 1370 | [Densetsu no Ogre Battle - English Translation v1.0] Les boutons ne répondent pas sur les  (ouvert) |  |
| 1371 | [Interface QT] L'outil transfer lance le bios au lieu du binaire en upload (ouvert) |  |
| 1373 | [Sonic R (US)] Freezes after the Prepare for challenge screen. Standalone Kronos. (ouvert) |  |
| 1379 | [Arcade's Greatest Hits (USA)] Ecran noir après avoir sélectionné un jeu dans le menu... |  |
| 1380 | [Arthur to Astaroth no Nazo Makaimura - Incredible Toons (Japan)]  Les mots press start sc |  |
| 1382 | [Big Ichigeki! Pachi-Slot Daikouryaku - Universal Museum (Japan) (1M)] Graphisme cassé in  |  |
| 1383 | [Blast Wind (Japan)] Sprites manquant... |  |
| 1384 | [Blue Seed - Kushinada Hirokuden (Japan)] Régression depuis la 2.2.0 sur les textes in gam |  |
| 1390 | [Hideo Nomo World Series Baseball (Japan)] Freeze avant d'entrer in game... |  |
| 1395 | [Kunoichi Torimonochou (Japan)] Problème d'affichage sur certains écrans (VDP1 ?)... (ouvert) |  |
| 1401 | [Senken Kigyouden (Japan)] Ecran noir avant d'entrer in game + Decode instructions from un |  |
| 1421 | Shining Force 3 annoying sounds in all the disks |  |
| 1422 | [X-Men vs. Street Fighter] Freezes aléatoires (ouvert) |  |
| 1430 | Shining force 3 Scenario 1 - Ground texture shake (ouvert) |  |
| 1437 | [Virtua Fighter (Europe) (Made in EU)] Ralentissement et artefacts sur la boucle de démo.. (ouvert) |  |
| 1441 | Contenu des framebuffers non restauré au chargement des save states (ouvert) |  |
| 1473 | [Dragon Force 2 (Japan) ] Failure to load battles + Graphic Issues + Audio Issues (ouvert) |  |
| 1495 | [Pro Yakyuu Greatest Nine '97 - Make Miracle (Japan)]  Le jeu ne se lance plus... |  |
| 1534 | [VDP2 Debug] Kronos se ferme avec l'option Save As Bitmap... |  |
| 1541 | [X-Men vs. Street Fighter (Japan) (1M)]Le son boucle de manière aléatoire... (ouvert) |  |
| 1543 | Random number generator, working on real hw, but exit at startup (back to bios) on kronos  |  |
| 1544 | Kronos 2.6.1 become very unstable with the attached test application (ouvert) |  |
| 1556 | [Akumajou Dracula X (JAP) Ecran noir avec le personnage Alucard... (ouvert) |  |
| 1557 | Gun (first) support does not work (ouvert) |  |
