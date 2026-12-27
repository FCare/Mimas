# Disque de mesure du Gouraud (VDP1)

`vdp1-gouraud-pal.bin` et `.cue` : disque de zone E (PAL), une piste, à graver ou à copier sur un émulateur de
lecteur. Fait par `tests/vdp1/disque.sh` (programme `tests/vdp1/rom/gouraud.c`). L'image n'est pas dans git (elle
contient les blocs de démarrage de Sega) ; elle reste dans la copie principale du dépôt, à cette place.

Un seul écran, prêt en une vingtaine de secondes : la première ligne passe de « MESURE EN COURS » à « FINI :
PHOTOGRAPHIER ». Une photo de l'écran entier suffit.

- Lignes 4 à 19 : durée d'une figure en cycles de l'horloge du système, sans puis avec Gouraud, et l'écart, pour
  le polygone sans texture, le sprite normal, agrandi et déformé (texture en couleurs directes), en quatre tailles.
- Puis un polygone demi-transparent, une polyligne et une ligne.
- En bas : le coût du Gouraud décomposé par figure, par ligne tracée et pour 100 points, et sa part de la durée du
  polygone 64 x 64 sans texture.
- Ligne 2 : tics par image (66 825 attendus en PAL, 71 208 si l'horloge est celle de 352 points) et plus grand écart
  entre quatre passes d'une même liste (rouge au-dessus de 2 % ; Mimas donne 3 %, la console devrait être plus régulière).

| Coût du Gouraud | par figure | par ligne | pour 100 points | part |
|---|---|---|---|---|
| Règle actuelle de Mimas (un tiers du polygone, PROVISOIRE) | 16 | 4,6 | 33 | 33 % |
| MiSTer simulé, polygone / sprites | 7 / -6 | 0 | 0 | 0 % |
| Relevé sur console | à faire | | | |
