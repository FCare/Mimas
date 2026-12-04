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
