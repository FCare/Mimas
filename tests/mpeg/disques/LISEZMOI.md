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
