# Carte MPEG (Video CD / Movie Card)

Étude préalable : `docs/ETUDE_CARTE_MPEG.md`. Ce document décrit ce qui est fait (branche
`carte-mpeg`) et comment le vérifier.

## Choix de Francois (7 décembre 2026)

- Tout émuler, mais la carte n'a pas besoin d'être exacte, et pas de SH-1 : la carte est émulée
  en haut niveau, dans le bloc CD de Kronos (lui-même en haut niveau).
- Pas d'authentification simulée : la carte est présente ou non (option), comme sur la console.
- La ROM de la carte (512 Ko) ne sert qu'au lecteur Video CD intégré, que la commande E2H copie
  dans le tampon du bloc CD. Si elle est fournie, c'est le vrai lecteur Sega qui tourne ; sinon,
  notre propre lecteur (à écrire). Les jeux n'en ont pas besoin.

## Ce qui est fait

| Partie | Fichier | Détail |
|---|---|---|
| Commandes du bloc CD | `yabause/src/sys/memory/src/mpeg_carte.c` | 90H à A6H, AB-AFH ; E0H, E1H (sous-code 1) et E2H ; états des parties (arrêt, préparation 1 et 2, transfert, bascule, reprise), drapeaux d'interruption sur 24 bits, MPST/MPCM/MPED, connexions courantes et suivantes, flux et canaux, fenêtres, bord, fondu, effets, pause, gel, ralenti |
| Alimentation des décodeurs | idem | Lecture des secteurs des partitions connectées (couche système : paquets 0C0H-0EFH, PTS, taille STD ; couche élémentaire), mode effacement, fin de flux (bit EOR, code de fin), reprise sur partition vide |
| Décodeurs | `mpeg_dec.c`, `yabause/src/tools/pl_mpeg/pl_mpeg.h` | pl_mpeg (MIT) recopié avec un compteur d'images décodées ; découpage du flux pour les infos que la carte rapporte (type, référence temporelle, code temporel du GOP) ; quatre bancs d'images |
| Écran externe (EXBG) | `yabause/src/core/video/vulkan/vk_nbg.c`, `vk_vdp2_snap.c` | Copie de la sortie de la carte à chaque fin d'image (quatre emplacements, indice passé avec le message de fin d'image) ; plans Y, Cb, Cr à la suite de la VRAM dans le tampon de l'image ; le programme des plans calcule NBG1 depuis l'image de la carte quand EXBGEN est mis |
| Son | `scsp.c` (`ScspReceiveMpeg`) | Échantillons 44,1 kHz dans la file du son CD, comme la liaison série de la carte |
| Sauvegardes d'état | section `MPEG` version 1 | La carte, puis les décodeurs entiers (structures de pl_mpeg sans pointeurs, images de référence, tampons, bancs) |
| Option | `kronos_mpeg_card` | Désactivée par défaut ; `KRONOS_MPEG_CARTE=1` pour kronos-run ; ROM : `mpeg_card.bin` dans le dossier système ou `KRONOS_MPEG_ROM` |

Outils : `KRONOS_MPEG_LOG=1` (commandes et état toutes les 60 images sur la sortie d'erreur),
`KRONOS_MPEG_DUMP=<dossier>` (une image affichée sur `KRONOS_MPEG_DUMP_PAS`, 30 par défaut, en PPM).

## PROVISOIRE (non mesuré sur console)

- Intervalle de la carte : un par VSYNC, juste après la fin d'image du VDP2 (VBLANK-IN).
- Délais : réponses et MPED immédiats (contrôles de la carte, activation, lecture de la ROM).
- Capacités des tampons de flux de la carte : 48 Ko pour la vidéo, 4 Ko pour le son.
- Cadence d'affichage : horloge à 90 kHz avancée d'un champ par intervalle (1501,5 tics en NTSC,
  1800 en PAL), une image par durée d'image de la séquence ; deux images décodées d'avance.
- Correspondance des fenêtres de la carte avec les points du VDP2 : x = x VDP2 + dox - 150 ;
  y = y VDP2 + doy - 38 + (240 ou 288 - lignes du VDP2) / 2 ; agrandissement d'après le format
  du guide (CDC_MpSetWinFrat). Sur Lunar MPEG-ban, la vidéo (320 x 224, bords noirs) remplit
  l'écran avec les réglages du jeu.
- Conversion YCbCr vers RVB : BT.601, plage réduite, en entiers (298, 409, 100, 208, 516).
- Version renvoyée par Get Hardware Info après E0H : 1 (code de la carte version 1, toutes les
  cartes connues sauf MK-80310).
- Fondu : octet bas du gain = luminance, octet haut = chrominance (ordre des octets de CR2 non
  vérifié).

## À FAIRE

- A7H-AAH (copies d'images et de secteurs, mode tampon de secteurs), image fixe : rejetées.
- Interpolation et flou (A4H) ; recherche d'image (« picture search »).
- Lecteur Video CD maison (quand pas de ROM).
- Lecteur Video CD de la ROM : il démarre (menu, puis lecteur chargé par E2H) et reconnaît le VCD de
  `tests/mpeg/vcd.py`, mais après sa connexion (9AH, recherche d'image) il ne lance pas la lecture
  du disque : cause à trouver (état attendu de la carte, ou VCD incomplet).

## Vérifications

- Lunar - Silver Star Story (Japan) (MPEG-ban) : intro vidéo et son.
- Sauvegarde d'état en pleine vidéo (Lunar, image 2200) : aller-retour identique, 300 images
  identiques après chargement (toutes les sections, image et son).
- Sans carte : jeux de référence (`frontend/test/reference.sh`) identiques (image et son).
- Gungriffon (Japon), Moon Cradle, Vatlva : vidéos jouées.
- Homebrew `tests/mpeg/lancer.sh` (voir son LISEZMOI) : 19 vérifications conformes.
- Oracle (`KRONOS_ORACLE`) : l'écran externe y est, calculé en entiers comme le programme des plans ;
  identique au rendu Vulkan sur la démo (1296 images) et l'intro de Lunar (1048 images).
