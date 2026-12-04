# Préparation du VDP2 au fil des lignes (proposition, 4 décembre 2026)

Demande de Francois : le VDP2 dans son fil, avec une messagerie, et un état dérivé mis à jour
aux écritures de registres au lieu d'être réévalué à chaque passage.

## Où on en est

- La préparation des plans (`VIDCSVdp2DrawScreens`, vidcs.c) tourne dans son fil depuis
  VBlankIN, sur une copie figée de l'état (`vulkan/vk_vdp2_snap.c`). Elle prend environ
  1,1 ms par image sur VF2 (704x448) ; la composition l'attend à la ligne MaxLineCount-2 ;
  les lignes de VBlank ne durent que 0,5 ms en temps réel : le fil principal attend encore
  ~0,6 ms par image.
- Le modèle de vidcs.c est « par image » : chaque plan est décrit une fois (`Vdp2Ctrl`
  construit depuis `Vdp2Lines[0]`), plus des tableaux par ligne pour quelques paramètres
  (affichage, transparence, défilement par ligne dans `Vdp2DrawMapPerLine`, fenêtres,
  décalage de couleur). Tout est recalculé à chaque image, même si aucun registre n'a
  changé.

## Proposition : des bandes de lignes

1. **Messages datés vers le fil VDP2.** Les écritures des SH-2 dans les registres VDP2 (et
   la VRAM/CRAM) sont envoyées au fil VDP2 avec leur ligne, comme pour le fil son. Le fil VDP2
   tient son propre état (registres, VRAM, CRAM) : plus de copie de 1,3 Mo par image, plus
   de lecture de l'état des SH-2.
2. **État dérivé par plan, mis à jour aux écritures.** À l'application d'un message, seuls
   les plans concernés par le registre écrit sont marqués « à revoir » ; leur description
   (`Vdp2Ctrl` : mode de couleur, taille des plans, données de motifs, priorité, pointeurs de
   fonction de lecture des cellules et des points) est recalculée une fois, au moment où
   elle sert. Une table « registre → plans touchés » remplace la réévaluation générale.
3. **Bandes.** Une bande = des lignes consécutives où la description d'un plan ne change pas.
   Le fil VDP2 prépare chaque bande dès que sa dernière ligne est connue (fin de ligne
   émulée), pendant que les SH-2 émulent la suite : en VBlankIN, il ne reste que la dernière
   bande à préparer. Un jeu qui ne touche pas aux registres en cours d'image n'a qu'une bande
   par plan, comme aujourd'hui.
4. **Rendu.** Les quadrilatères d'une bande portent ses lignes de début et de fin (ciseau ou
   coordonnées) ; la composition reste celle d'aujourd'hui. C'est aussi la base du rendu
   logiciel de référence prévu à l'étape 6 (même découpage en bandes).

## Décisions de Francois (4 décembre 2026)

- Granularité : des bandes (changements de registres), pas de préparation ligne par ligne
  systématique.
- VRAM **et CRAM** modifiées en cours d'image : à prendre en compte (des jeux programment le
  VDP2 puis font varier la VRAM ou la CRAM pendant l'affichage). Mise en œuvre retenue
  (précisée à Francois) : le VDP2 lit la mémoire au moment de chaque ligne, donc une écriture
  qui touche ce qu'un plan lit **coupe la bande à cette ligne** ; les lignes passées gardent
  l'ancien contenu. Plus juste que la préparation actuelle (mémoire de fin d'image).

## Mesures (4 décembre 2026, huit jeux, 3000 images, `KRONOS_COUNT_BANDS=1`)

- Registres changés en cours d'image : moins de 2 % des images (NiGHTS 54, Rally 35, les
  autres moins de 12). Préparer une bande « dès sa fin » ne gagne donc rien.
- Écritures VRAM pendant l'affichage dans une page de 4 Ko lue par la préparation :
  Daytona 49 % des images, NiGHTS 19 %, VF2 10 %, Rally 5 %, les quatre autres moins de 0,2 %.
  (Pages lues par image : 11 à 43 ; les lectures RBG faites sur GPU ne sont pas comptées.)

Ces huit jeux sont trompeurs (remarque de Francois). Liste élargie à 36 jeux tirés des
commits et des issues de Kronos (rendu par ligne, CRAM/VRAM, fenêtres, priorités) :
`frontend/test/jeux-vdp2.txt`. Mesure sur 6000 images chacun (démarrage, écran titre et
démo) :

| Jeu | images où les registres changent | changements par image touchée | images où la VRAM lue change |
|---|---|---|---|
| Quake (USA) | 88.9 % | 30.9 | 0.0 % |
| Grandia (Japan) (Disc 1) (1M) | 0.1 % | 1.2 | 79.7 % |
| X-Men vs. Street Fighter (Japan) (1M) | 0.4 % | 1.1 | 74.1 % |
| Golden Axe - The Duel (Europe) | 18.0 % | 1.0 | 59.5 % |
| True Pinball (Europe) | 59.1 % | 6.8 | 57.0 % |
| Mega Man X4 (USA) | 0.1 % | 1.2 | 46.7 % |
| Radiant Silvergun (Japan) | 0.1 % | 1.4 | 41.2 % |
| Virtual Mahjong (Japan) | 18.0 % | 1.0 | 6.7 % |
| Burning Rangers (Europe) | 17.9 % | 1.1 | 0.0 % |
| Panzer Dragoon II Zwei (Europe) | 2.8 % | 1.0 | 15.3 % |
| Doom (Europe) | 0.1 % | 1.2 | 12.9 % |
| Albert Odyssey - Legend of Eldean (USA) | 9.9 % | 48.2 | 0.0 % |
| Sonic R (Europe) | 8.9 % | 1.0 | 0.1 % |
| Daytona USA - Championship Circuit Edition (USA) | 8.6 % | 1.0 | 3.4 % |
| Sega Ages - Space Harrier (Japan) (1M) | 0.2 % | 1.2 | 6.0 % |
| Thunder Force V (Japan) | 1.7 % | 1.5 | 6.0 % |
| Sonic Jam (Europe) | 0.4 % | 1.1 | 4.3 % |
| Wing Arms (USA) | 3.0 % | 1.0 | 2.5 % |
| Panzer Dragoon Saga (Europe) (Disc 1) | 2.5 % | 1.0 | 2.4 % |
| Hudson Soft - New Soft Line Up for Sega Saturn (Japan) | 1.8 % | 1.0 | 2.1 % |
| Sakura Taisen (Japan) (Disc 1) (8M) | 1.9 % | 1.0 | 1.9 % |
| Shellshock (Europe) | 1.5 % | 1.9 | 0.0 % |
| Elevator Action^2 - Returns (Japan) | 1.4 % | 46.4 | 0.3 % |
| Konami Antiques - MSX Collection Ultra Pack (Japan) (2M) | 0.5 % | 1.1 | 1.1 % |
| Road & Track Presents - The Need for Speed (USA) | 0.5 % | 1.3 | 0.4 % |
| Street Racer (Europe) | 0.2 % | 1.4 | 0.2 % |
| Mortal Kombat II (USA) | 0.2 % | 1.6 | 0.0 % |
| Fighters Megamix (Europe) | 0.2 % | 1.4 | 0.0 % |
| Mass Destruction (USA) | 0.2 % | 1.1 | 0.0 % |
| Batsugun (Japan) | 0.1 % | 1.3 | 0.2 % |
| Akumajou Dracula X - Gekka no Yasoukyoku (Japan) (2M) | 0.1 % | 1.4 | 0.2 % |
| Astra Superstars (Japan) | 0.1 % | 1.2 | 0.0 % |
| Steep Slope Sliders (Europe) | 0.1 % | 1.4 | 0.1 % |
| HatTrick Hero S (Japan) | 0.1 % | 1.2 | 0.0 % |
| Chaos Control (Europe) (En,Fr,De) | 0.1 % | 1.2 | 0.0 % |
| Athlete Kings (Europe) | 0.1 % | 1.4 | 0.0 % |

Il faut donc les deux sortes de coupure (registres, VRAM/CRAM), et des bandes d'une seule
ligne arrivent (Quake, Albert Odyssey, Elevator Action²) : chaque bande ne prépare que les
cellules de ses lignes et que les plans touchés. Le commit 1d32cadb1 (Siskoo, avril 2026,
rendu NBG segmenté, retiré parce que la branche ne compilait plus) a déjà les fonctions
`sameVDP2RegNBGx` et le tri des cellules par bande : à reprendre.

Conséquence : la préparation part **dès la ligne 0** avec l'état de ce moment ; une écriture
VRAM/CRAM qui touche ce qu'un plan lit, ou un changement de registre, coupe sa bande et la
suite est refaite. Les étapes 2 et 3 ci-dessous sont donc réalisées ensemble.

## Ordre de réalisation

1. Messagerie datée SH-2 → fil VDP2 (registres, VRAM, CRAM), état propre au fil VDP2 ;
   remplace la copie figée. Vérification : images identiques à la référence.
2. Bandes : découpage par plan d'après les registres qui le concernent ; préparation de
   chaque bande dès sa fin ; quadrilatères limités aux lignes de la bande.
3. Suivi des pages de VRAM et des entrées de CRAM lues par chaque plan ; une écriture qui
   les touche coupe la bande du plan à la ligne de l'écriture.
4. Table registre → plans et état dérivé recalculé seulement pour les plans touchés.

## Points tranchés (questions posées)

- Granularité : bandes (changement de registre) plutôt que ligne par ligne systématique ?
- Écritures VRAM pendant l'affichage : une bande déjà préparée doit-elle être refaite si
  la VRAM qu'elle lit change plus tard dans l'image (le matériel lit la VRAM au moment de la
  ligne) ? Proposition : oui pour les cellules touchées, en suivant les pages modifiées.
- OpenGL : rien de tout cela (OpenGL sera retiré).

## Réalisé (4 décembre 2026)

Voir ETAT.md. Étapes 1 à 4 faites : file sans verrou SH-2 → fil VDP2, préparation des NBG dès
la ligne 0, coupures sur registres (table registre → plans) et sur écritures VRAM dans une
page encore lue pour une ligne à venir (suivi des pages lues par plan et par ligne),
motifs hors bande non préparés, garde-fou de 16 coupures par plan.

Restent ouverts :
- NBG en mode bitmap préparés en fin d'image. Sur Virtual Mahjong, préparer les deux bitmaps
  (NBG0 et NBG1) dès la ligne 0 fausse le halo de l'écran titre, même quand tout est masqué
  puis refait en fin d'image (un seul des deux : correct). Les quadrilatères et leurs bandes
  sont les mêmes qu'avant ; la cause est un état laissé par la préparation, non trouvé.
- CRAM : ne coupe rien.
- RBG, fond, couleur de ligne : en fin d'image.
