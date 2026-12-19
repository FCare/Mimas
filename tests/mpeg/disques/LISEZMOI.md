# Disques de la démonstration des effets MPEG

Images prêtes à graver ou à copier sur un émulateur de lecteur (ODE) : un BIN en secteurs de 2352 octets
et sa CUE, par norme. `effets-pal` : zone E, flux Video CD PAL ; `effets-ntsc` : zones J, T, U, E, flux
Video CD NTSC. Faites par `tests/mpeg/effets.sh` (programme `tests/mpeg/rom/effets.c`, image par
`tests/mpeg/ode.py`, prégap de 2 s avant la piste 2). Il faut la carte Video CD (MPEG) branchée :
`effets-pal` pour la carte PAL MK-80310, `effets-ntsc` pour une carte NTSC.

Mise en route de la carte (19 décembre 2026) : celle des jeux et du lecteur Video CD de la MK-80310
(`docs/modernisation/MPEG_LOGICIELS.md`) : `04H` remise à zéro logicielle, `01H`, contrôle par le BIOS
(`SYS_CHKMPEG`), `93H`, attente de MPED et de trois VSYNC, puis `94H` avec le **balayage seul** :
03H (PAL non entrelacé) sur le disque PAL, 01H sur le disque NTSC. La MK-80310 rejette un balayage
NTSC, les cartes NTSC rejettent le PAL. Commandes renvoyées tant que la réponse est WAIT (80H).

Filtres et lecture (19 décembre, après l'échec du disque PAL sur console) : ordre et valeurs du lecteur de
la MK-80310 (48H FCH, filtre 0 vidéo canal 1 vers la partition 0, son vers la partition 1, plage de FAD,
30H, 10H, puis une vingtaine d'images avant 94H/96H/95H/9AH), chaque réglage 40H-48H et 30H attendant
ESEL : la tâche du firmware qui les exécute répond tout de suite et agit plus tard, et un 48H en retard
peut défaire les réglages suivants ou débrancher le lecteur (ce que montraient les relevés du 17 décembre :
43H/45H à 0, 31H à FFH).

Lignes 2 et 3 de l'écran (jaune), à photographier si la vidéo ne démarre pas : statut de 93H et de 94H
(01 accepté, FF rejeté), 31H (filtre relié au lecteur, FF = aucun), secteurs des partitions 0 et 1 vingt
images après le lancement de la lecture, statut de 9AH, puis l'état de la carte par 90H (octet bas de
CR1 et CR3) dix images plus tard. Dans Kronos (carte PAL simulée) : 93 01, 94 01, 31 00, P0 0028,
P1 0005, 9A 03, 90 44 / 02C1.
Vérifié dans Kronos : disque PAL avec la carte PAL simulée (`KRONOS_MPEG_VERSION=2`, BIOS européen),
disque NTSC avec une carte NTSC (`KRONOS_MPEG_VERSION=1`) : vidéo et effets, aucun rejet.

Huit parties, chacune légendée en bas de l'image en cinq mots : 0 la vidéo sur l'écran externe, 1 la
planète (fenêtre de sprite puis morceaux texturés), 2 la vidéo transparente sur RBG0, 3 la fenêtre par
ligne, 4 le cube, 5 le drapeau (sortie hôte, Gouraud), puis après la vidéo les copies de la carte :
6 les quatre bancs d'images lus par A7H, 7 une image retournée écrite par A8H dans un banc et relue,
8 le plan Y écrit dans le tampon de secteurs MPEG (AAH) et relu (A9H). Les parties 6 à 8 ne sont pas
encore vérifiées sur console (formats PROVISOIRES, `docs/modernisation/CARTE_MPEG.md`).

Contenu : les blocs de démarrage de Sega (mis dans le dépôt avec l'accord de Francois, 7 décembre 2026,
pour ces seules images) et un extrait de *Big Buck Bunny*, (c) Blender Foundation, licence Creative
Commons Attribution 3.0 (https://www.bigbuckbunny.org), crédité à l'écran.

Écran externe en PAL (19 décembre) : le lecteur Video CD de la MK-80310 met EXTEN = 0003H (EXBGEN et
DASEL, bit 1 : écran externe dans toute la zone d'affichage standard ; EXSYEN est le bit 8, que personne
ne pose) avec un écran 640 × 512 entrelacé ; les jeux NTSC (Lunar) n'allument que EXBGEN (0001H) en
320 × 224. Le disque PAL pose DASEL comme ce lecteur ; la variante `effets-pal-sans-exsync` (sans DASEL) se fait par `CFLAGS_EXTRA=-DEXSYNC_PAL=0 PROGRAMME=effets REGION=pal SOURCE=film tests/mpeg/construire.sh`.

Suivi en continu (lignes 26 et 27, parties 0 à 3, toutes les 4 images) : réponse brute de 90H (CR1 : statut,
puis état son en haut et vidéo en bas : 1 arrêt, 2-3 préparation, 4 transfert, 6 reprise), drapeaux de 91H
cumulés, nombre de relevés avec la vidéo en transfert (V4) et en reprise (V6). Premier relevé console
(19 décembre, DASEL) : secteurs bien arrivés (31H = 00, P0 = 26H), mais 90H à 36H : vidéo en reprise.

Registres du VDP2 relevés (Kronos) pendant la vidéo : lecteur MK-80310 RAMCTL 22B0H, CYCA0 4444H FFFFH, autres
cycles FFFFH, CHCTLA 0012H ; Lunar RAMCTL 1300H, CYCA0 0C23H FF66H, CYCA1 7FFFH FF66H, CHCTLA 3011H ; la démo
RAMCTL 0300H, CYCA0 04FFH FFFFH. Aucun ne réserve d'accès VRAM à NBG1 : l'écran externe ne lit pas la VRAM.

Relevé console du disque de suivi (19 décembre) : 90H = 0336H (vidéo en reprise la plupart du temps,
quelques relevés en transfert), 91H cumulé = 010B15H : séquence, GOP et images détectés, mais **VDERR**
(erreur de décodage vidéo, bit 15 de l'état du décodeur HD814102), jamais VOSTRT ni sortie du son. Le flux
de ffmpeg avait constrained_parameters_flag = 0 (ffmpeg ne le met à 1 que si -me_range borne les vecteurs)
et un rapport d'aspect carré ; les vrais Video CD ont 1 et le code 8 (PAL) ou 12 (NTSC). Flux refait avec
`-aspect 4:3 -me_range 63 -bf 2` (construire.sh) : drapeau à 1, codes 8 et 12, images B comme un Video CD.

Disque témoin (19 décembre, hors dépôt : `temoin-croco-pal`, même programme avec les 62 premières secondes
du Video CD PAL « Crocodile Dundee II » de Francois en piste 2, `FLUX=` de construire.sh) : sur console la
vidéo est décodée et affichée (90H = 44H, son et vidéo en transfert, aucune reprise ; 91H = 3D0B1DH). La
console, la carte et le pilotage fonctionnent ; notre flux ffmpeg ne passe pas (vidéo en reprise). Les
couleurs étaient fausses : CHCTLA laissé à 0 (16 couleurs) ; NBG1 en 32 768 couleurs pour l'écran externe,
comme Lunar. `temoin-croco-remux-ffmpeg-pal` : même flux réel remultiplexé par ffmpeg (`-target pal-vcd
-c copy`), pour séparer le codeur et le multiplexeur de ffmpeg.

Multiplexage (19 décembre) : le même flux réel remultiplexé par ffmpeg ne joue pas sur console ; c'est le
multiplexage de ffmpeg qui est refusé. Différences avec le disque réel : pas de taille de tampon P-STD dans
les premiers paquets de son et de vidéo, ordre et SCR irréguliers, paquets de son de 2324 octets (2304 sur un
vrai VCD), pas de secteurs vides. `tests/mpeg/vcdmux.py` multiplexe désormais les flux élémentaires de
ffmpeg comme le disque réel (deux paquets d'en-tête système, P-STD 46 Ko et 4 Ko, 75 paquets/s depuis SCR
0,4 s, modèle des tampons, secteurs vides en sous-mode 60H canal 0). `temoin-croco-kmux-pal` (hors dépôt) :
le flux de Crocodile Dundee passé par vcdmux.py, pour valider le multiplexeur sur console.

Résultat (19 décembre, console PAL de Francois, carte MK-80310) : avec les charges vidéo paires de vcdmux.py,
la vidéo Big Buck Bunny joue ; avec la lecture d'un mot sur deux de MPEGRGB quand A5H annonce une largeur
double (CR3 = 01E0H pour 240 points), les copies vers le VDP1 (parties 1, 4 et 5) sont justes. Parties 0 à 6
justes sur console. Restent fausses : la partie 7 (image miroir écrite par A8H puis relue : teinte verte,
image dédoublée) et la partie 8 (tampon de secteurs AAH puis A9H : cadre noir) ; leurs formats viennent de
la rétro-ingénierie et de l'émulation, pas encore de la console.
