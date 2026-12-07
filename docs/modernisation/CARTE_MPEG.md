# Carte MPEG (Video CD / Movie Card)

Étude préalable : `docs/ETUDE_CARTE_MPEG.md`. Ce document décrit ce qui est fait (branche
`carte-mpeg`) et comment le vérifier.

## Choix de Francois (7 décembre 2026)

- Tout émuler, mais la carte n'a pas besoin d'être exacte, et pas de SH-1 : la carte est émulée
  en haut niveau, dans le bloc CD de Kronos (lui-même en haut niveau).
- Pas d'authentification simulée : la carte est présente ou non (option), comme sur la console.
- La ROM de la carte (512 Ko) ne sert qu'au lecteur Video CD intégré, que la commande E2H copie
  dans le tampon du bloc CD. Si elle est fournie, c'est le vrai lecteur Sega qui tourne ; sinon,
  notre propre lecteur (`lecteur-vcd/`, libre : Francois veut pouvoir le distribuer avec Kronos).
  Les jeux n'en ont pas besoin.

## Ce qui est fait

| Partie | Fichier | Détail |
|---|---|---|
| Commandes du bloc CD | `yabause/src/sys/memory/src/mpeg_carte.c` | 90H à A6H, AB-AFH ; E0H, E1H (sous-code 1) et E2H ; états des parties (arrêt, préparation 1 et 2, transfert, bascule, reprise), drapeaux d'interruption sur 24 bits, MPST/MPCM/MPED, connexions courantes et suivantes, flux et canaux, fenêtres, bord, fondu, effets, pause, gel, ralenti |
| Alimentation des décodeurs | idem | Lecture des secteurs des partitions connectées (couche système : paquets 0C0H-0EFH, PTS, taille STD ; couche élémentaire), mode effacement, fin de flux (bit EOR, code de fin), reprise sur partition vide |
| Décodeurs | `mpeg_dec.c`, `yabause/src/tools/pl_mpeg/pl_mpeg.h` | pl_mpeg (MIT) recopié avec un compteur d'images décodées ; découpage du flux pour les infos que la carte rapporte (type, référence temporelle, code temporel du GOP) ; quatre bancs d'images |
| Écran externe (EXBG) | `yabause/src/core/video/vulkan/vk_nbg.c`, `vk_vdp2_snap.c` | Copie de la sortie de la carte à chaque fin d'image (quatre emplacements, indice passé avec le message de fin d'image) ; plans Y, Cb, Cr à la suite de la VRAM dans le tampon de l'image ; le programme des plans calcule NBG1 depuis l'image de la carte quand EXBGEN est mis |
| Son | `scsp.c` (`ScspReceiveMpeg`) | Échantillons 44,1 kHz dans la file du son CD, comme la liaison série de la carte |
| Sauvegardes d'état | section `MPEG` version 1 | La carte, puis les décodeurs entiers (structures de pl_mpeg sans pointeurs, images de référence, tampons, bancs) |
| Option | `kronos_mpeg_card` | Désactivée par défaut ; `KRONOS_MPEG_CARTE=1` (ou `--option kronos_mpeg_card=enabled`) pour kronos-run ; ROM : `mpeg_card.bin` dans le dossier système ou `KRONOS_MPEG_ROM`. Interface autonome : Réglages, case « Carte Video CD (MPEG) » et choix de la ROM (lien `mpeg_card.bin` dans son dossier système), pris en compte au lancement d'un disque |

Outils : `KRONOS_MPEG_LOG=1` (commandes et état toutes les 60 images sur la sortie d'erreur),
`KRONOS_MPEG_DUMP=<dossier>` (une image affichée sur `KRONOS_MPEG_DUMP_PAS`, 30 par défaut, en PPM).

## Lecteur Video CD de Kronos (sans ROM de carte)

ROM libre servie par `mpeg_carte.c` quand aucune ROM n'est fournie (`lecteur-vcd/`, voir son
`LISEZMOI.md`) : en-tête, module appelé par le lecteur CD du BIOS (reconnaît le Video CD, charge le
lecteur) et lecteur (Video CD : liste des pistes, lecture, pause, pistes suivante et précédente,
arrêt ; Photo CD : photos une à une et diaporama). Le bloc
de sécurité et les codes de zone sont recopiés du BIOS de l'utilisateur : rien de Sega dans Kronos.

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
- Pause (96H) en lecture synchronisée : le son s'arrête avec l'image sans rien consommer.
- Fin de flux sur le bit EOF du sous-mode comme sur EOR ; transfert démarré dès qu'un secteur de fin
  est dans la partition (images fixes de vcdimager : quelques secteurs, le dernier marqué EOF) ;
  une seule image décodée suffit quand le flux est fini.
- Lecteur de Kronos : interface du lecteur CD du BIOS (appels du module, octet de GBR) relevée sur
  le BIOS v1.01 ; le lecteur démarre aussi avec les BIOS États-Unis v1.00, Europe, Japon v1.00 et v1.01.
- Fondu : octet bas du gain = luminance, octet haut = chrominance (ordre des octets de CR2 non
  vérifié).

- Copies A7H-AAH (tâche 9 de la carte) : un secteur par passage de `MpegCarteExec`, sans durée ;
  tampon de secteurs MPEG (512 Ko) séparé des bancs d'images (sur la carte, la même mémoire) ; bancs
  réduits à l'image décodée (hors d'elle, A7H lit 0 et A8H n'écrit rien ; banc jamais décodé : 352 × 240) ;
  plans Cr et Cb pris en (x / 2, y / 2) de la fenêtre, à demi-taille, sans vérification sur console.

## Copies d'images et de secteurs (A7H-AAH)

Formats des registres : ceux que remplissent `CDC_MpReadImg`, `CDC_MpWriteImg`, `CDC_MpReadSct` et
`CDC_MpWriteSct` (`cdc_mfb.o`, `cdc_mbu.o` de `SEGA_CDC.A`, SBL 6) :
- A7H : CR1 bas = filtre Y, CR2 = filtres Cr (haut) et Cb (bas), CR3 haut = banc ;
- A8H : CR1 bas = partition Y, CR2 = partitions Cr et Cb, CR3 = banc (haut) et mode d'effacement (bas) ;
- A9H : CR1 bas = filtre, CR3 = premier secteur MPEG, CR4 = nombre ;
- AAH : CR1 bas = partition, CR2 = position (FFFFH : la dernière), CR3 = premier secteur MPEG,
  CR4 = nombre (FFFFH : jusqu'à vider la partition).
Conditions et déroulement d'après la rétro-ingénierie (`mpeg-card/commands.md` « Image and sector jobs »,
`task-9.md` « Jobs ») : rejet si un travail est en cours ou un paramètre hors limites (filtres et
partitions 0-23, bancs 0-3, A9H/AAH : premier + nombre ≤ 256, position < 199), A7H/A8H seulement en image
fixe hors tampon de secteurs et fenêtre dans 352 × 240, A9H/AAH seulement en tampon de secteurs ; réponse
d'état puis MPED à la fin ; un travail attend (tampon plein, partition vide) sans finir ; 93H l'arrête
sans MPED. Secteurs rangés comme E2H (24 octets d'en-tête à 0, données de 2048 octets), plans Y puis Cr
puis Cb rangée par rangée, dernier secteur d'un plan complété de zéros. Sauvegardes d'état : section
`MPEG` version 2 (travail en cours et tampon de secteurs).

## Registres du décodeur (AEH, AFH)

Sens tirés des sources de la bibliothèque MPEG de Sega (SBL 6.01, `SEGALIB/MPG/MPG_SYS.C` et
`MPG_MVE2.C`, archive `SBL601.zip` d'antime.kapsi.fi ; fonctions non publiques `CDC_MpGetLsi` et
`CDC_MpSetLsi` de `SEGA_CDC.H`) :
- registre 06H, bit 14 : tampon VBV (vidéo) vide (`MPSYS_IsVbvEmpty`) ;
- registre 1AH, bit 12 à 0 : remise à zéro du VBV, bit 13 à 0 : remise à zéro du décodage (VLD)
  (`resetVbv` écrit le mot lu & CFFFH à l'arrêt d'une vidéo, `resetVld` & DFFFH sur une fin de
  séquence avant la première image).
Lunar MPEG-ban fait `resetVbv` puis attend le bit 14 quand on appuie sur START pendant une vidéo.
Les autres registres ne sont pas émulés (lecture : 0, écriture : ignorée).

## À FAIRE

- Interpolation et flou (A4H) ; recherche d'image (« picture search »).
- Lecteur de Kronos : son des Photo CD Portfolio ; limites dans `lecteur-vcd/LISEZMOI.md`.

## Vérifications

- Lunar - Silver Star Story (Japan) (MPEG-ban) : intro vidéo et son.
- Sauvegarde d'état en pleine vidéo (Lunar, image 2200) : aller-retour identique, 300 images
  identiques après chargement (toutes les sections, image et son).
- Sans carte : jeux de référence (`frontend/test/reference.sh`) identiques (image et son).
- Gungriffon (Japon), Moon Cradle, Vatlva : vidéos jouées.
- Homebrew `tests/mpeg/lancer.sh` (voir son LISEZMOI) : 19 vérifications conformes.
- Lecteur Video CD de la ROM (Hitachi v1.011) sur le VCD de `tests/mpeg/vcd.py` : le bouton Play
  (manette, C) lance la lecture ; vidéo et compteur jusqu'à la fin, puis Stop. Il fallait que le bloc
  CD fasse son rapport périodique (et lève SCDQ) pendant une recherche : sans cela, la lecture de
  fichier du GFS (bibliothèque Sega) abandonne en gardant le lecteur réservé, et le serveur de flux
  (STM) refuse ensuite de lancer la lecture.
- Oracle (`KRONOS_ORACLE`) : l'écran externe y est, calculé en entiers comme le programme des plans ;
  identique au rendu Vulkan sur la démo (1296 images) et l'intro de Lunar (1048 images).
