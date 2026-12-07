# Disques de la démonstration des effets MPEG

Images prêtes à graver ou à copier sur un émulateur de lecteur (ODE) : un BIN en secteurs de 2352 octets
et sa CUE, par norme. `effets-pal` : zone E, flux Video CD PAL ; `effets-ntsc` : zones J, T, U, E, flux
Video CD NTSC. Faites par `tests/mpeg/effets.sh` (programme `tests/mpeg/rom/effets.c`, image par
`tests/mpeg/ode.py`). Il faut la carte Video CD (MPEG) branchée.

Huit parties, chacune légendée en bas de l'image en cinq mots : 0 la vidéo sur l'écran externe, 1 la
planète (fenêtre de sprite puis morceaux texturés), 2 la vidéo transparente sur RBG0, 3 la fenêtre par
ligne, 4 le cube, 5 le drapeau (sortie hôte, Gouraud), puis après la vidéo les copies de la carte :
6 les quatre bancs d'images lus par A7H, 7 une image retournée écrite par A8H dans un banc et relue,
8 le plan Y écrit dans le tampon de secteurs MPEG (AAH) et relu (A9H). Les parties 6 à 8 ne sont pas
encore vérifiées sur console (formats PROVISOIRES, `docs/modernisation/CARTE_MPEG.md`).

Contenu : les blocs de démarrage de Sega (mis dans le dépôt avec l'accord de Francois, 7 décembre 2026,
pour ces seules images) et un extrait de *Big Buck Bunny*, (c) Blender Foundation, licence Creative
Commons Attribution 3.0 (https://www.bigbuckbunny.org), crédité à l'écran.
