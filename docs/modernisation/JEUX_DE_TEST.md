# Jeux de test du VDP2 (rendu par ligne, VRAM et registres en cours d'image)

Liste établie le 4 décembre 2026 à la demande de Francois : les huit jeux de référence
(`reference.sh`) changent rarement le VDP2 pendant l'affichage et ne suffisent pas à juger
le rendu par bandes. Ces 36 jeux viennent de l'historique de Kronos : commits de correction
du rendu VDP2 (`git log` sur `sys/vdp2`, `core/video`, et les anciens `vidogl.c`, `ygl*`)
et issues de FCare/Kronos (recherches « par ligne », « line scroll », « color ram », « VRAM »,
« registres », « moitié de l'écran », « dégradé »…). Tous sont dans
`/run/media/francois/Archives/Saturn/Sega - Saturn - redump` (lecture seule).

- Liste lue par le script : `frontend/test/jeux-vdp2.txt` (un nom de fichier sans `.zip` par ligne).
- Lancer : `frontend/test/jeux.sh frontend/test/jeux-vdp2.txt <dossier> [images]`
  (six jeux à la fois, captures toutes les 2000 images, empreintes, planche).
- Mesure des changements en cours d'image : `KRONOS_COUNT_BANDS=1` (retirée du code le
  4 décembre ; les chiffres ci-dessous restent la référence, voir RENDU_PAR_BANDES.md).

**Limite** : avec `--tap-start 300` seul, la plupart des jeux ne dépassent pas le démarrage,
l'écran titre et la démo. Les scènes signalées dans les issues (niveau, menu, vidéo) ne sont
pas forcément atteintes : pour juger un défaut précis, il faut une sauvegarde d'état ou une
suite de touches propre au jeu (à faire).

## Mesures (6000 images, rendu Vulkan, 4 décembre 2026)

Colonnes : part des images où les registres changent en cours d'image ; changements par
image concernée ; part des images où une écriture VRAM pendant l'affichage touche une page
de 4 Ko lue par la préparation des NBG.

| Jeu | Ce qu'il faut regarder | Sources | Registres | Chang./image | VRAM lue | Note |
|---|---|---|---|---|---|---|
| Quake (USA) | Registres par ligne (alpha/dégradé du ciel RBG0, écran de chargement) | #461, #498 ; commits beddb6cf0 (alpha RBG0 par ligne), d98b0bc84 | 88.9 % | 30.9 | 0.0 % | ~31 changements de registres par image : bandes d'une ligne. |
| Albert Odyssey - Legend of Eldean (USA) | Décalage de couleur par ligne, fond de la carte | commits 6bcb8f2cc / 7fbe8a6be (décalage de couleur par ligne), e8b4831f2, c751732e6 | 9.9 % | 48.2 | 0.0 % | ~48 changements par image quand ils arrivent. |
| Elevator Action^2 - Returns (Japan) | Dégradé du logo Ving (alpha par ligne des NBG) | #1305 ; commits 67da93cc6, f35613efd | 1.4 % | 46.4 | 0.3 % | ~46 changements par image sur l'écran Ving. |
| True Pinball (Europe) | Tables des flippers : VRAM et registres changés pendant l'affichage | #520 ; commits 100dbe854, 7df83a8f2, 01be77e82 | 59.1 % | 6.8 | 57.0 % | Le cas le plus dur : 93 000 écritures VRAM par image pendant l'affichage. |
| Grandia (Japan) (Disc 1) (1M) | NBG0 sur la moitié de l'écran, batailles | #233, #1350 ; commit 421c59348 (fenêtres) | 0.1 % | 1.2 | 79.7 % | VRAM lue modifiée pendant l'affichage sur 80 % des images. |
| X-Men vs. Street Fighter (Japan) (1M) | Décor du niveau Manhattan : priorité des NBG par ligne | #974 ; commit 8c37fe24a (priorité par ligne dans DrawMapPerLine) | 0.4 % | 1.1 | 74.1 % | VRAM lue modifiée sur 74 % des images. |
| Golden Axe - The Duel (Europe) | Animation de démarrage, scintillements | commits 607dc9cf4 (TVSTAT), 0c2b1c1ae, 4c8ed33fe | 18.0 % | 1.0 | 59.5 % | Registres (18 %) et VRAM (60 %). |
| Mega Man X4 (USA) | Plans manquants, fenêtres, calcul de couleur spécial | commits a26c58368, 15f99dee6, 5c04d9678, b7025ca86 | 0.1 % | 1.2 | 46.7 % |  |
| Radiant Silvergun (Japan) | Démarrage, fonds | #307 ; commit ea5843e09 | 0.1 % | 1.4 | 41.2 % |  |
| Virtual Mahjong (Japan) | Défilement par ligne du NBG1 en mode bitmap, entrelacé | #1233 | 18.0 % | 1.0 | 6.7 % |  |
| Burning Rangers (Europe) | Semi-transparence du NBG1, décalage de couleur des lignes doublées | #468 ; commit 3f868cc0b | 17.9 % | 1.1 | 0.0 % |  |
| Panzer Dragoon II Zwei (Europe) | Insertion de couleur de ligne sur le RBG | #515 ; commit 8796c7725 | 2.8 % | 1.0 | 15.3 % |  |
| Doom (Europe) | Sol, fond, fenêtre de sprites, flammes (PTMR plusieurs fois par image) | #470 ; commits cf9aafe5a, f0d586953, d51acd938, c6dba0867 | 0.1 % | 1.2 | 12.9 % |  |
| Sonic R (Europe) | Ombrage de Gouraud, calcul de couleur spécial | #686 ; commits 5c04d9678, 94e85abe4 | 8.9 % | 1.0 | 0.1 % |  |
| Daytona USA - Championship Circuit Edition (USA) | Ligne d'allumage du VDP1, fond | #1167 ; commits 7249faccd, a3b52aa66 | 8.6 % | 1.0 | 3.4 % |  |
| Sega Ages - Space Harrier (Japan) (1M) | Écran de fond en couleur par ligne | commit a07d7eb15 ; #516 | 0.2 % | 1.2 | 6.0 % |  |
| Thunder Force V (Japan) | Insertion de couleur de ligne RBG inutile, déchirure de la vidéo | #524, #960, #222 | 1.7 % | 1.5 | 6.0 % |  |
| Sonic Jam (Europe) | Mode 2 joueurs de Sonic 2, Blue Sphere, priorité spéciale par ligne | #997, #1525, #562, #695 ; commit c49b21b5a | 0.4 % | 1.1 | 4.3 % |  |
| Wing Arms (USA) | Clignotement de la vidéo d'intro, mer (RBG), CRAM | #1488 ; commits 517504dc0, fd1093933 | 3.0 % | 1.0 | 2.5 % |  |
| Panzer Dragoon Saga (Europe) (Disc 1) | RBG0 à la saisie du nom | #1361 | 2.5 % | 1.0 | 2.4 % |  |
| Hudson Soft - New Soft Line Up for Sega Saturn (Japan) | Moitié basse de l'écran décalée | #1110 | 1.8 % | 1.0 | 2.1 % |  |
| Sakura Taisen (Japan) (Disc 1) (8M) | Fenêtres, vidéo, réglages par ligne | #764, #628 ; commits bd4de0f58, 73985f389 | 1.9 % | 1.0 | 1.9 % |  |
| Shellshock (Europe) | Affichage manquant en jeu | #630 | 1.5 % | 1.9 | 0.0 % |  |
| Konami Antiques - MSX Collection Ultra Pack (Japan) (2M) | Problème ligne par ligne (RBG1 ?) | #260 | 0.5 % | 1.1 | 1.1 % |  |
| Road & Track Presents - The Need for Speed (USA) | Couleurs corrompues pendant la vidéo | #699 ; commits 7107a5098, 049451076 | 0.5 % | 1.3 | 0.4 % |  |
| Street Racer (Europe) | RBG1 par ligne, RBG0 derrière RBG1 | #978 ; commits 66ca62f69, 2db04c1bf | 0.2 % | 1.4 | 0.2 % |  |
| Mortal Kombat II (USA) | Codes de fin par ligne (VDP1) | commit 04361d668 | 0.2 % | 1.6 | 0.0 % |  |
| Fighters Megamix (Europe) | Rémanence du tampon VDP1, double densité | #1363 ; commits 341106d27, 4a20fa650 | 0.2 % | 1.4 | 0.0 % |  |
| Mass Destruction (USA) | Défilement par ligne, alpha RBG par ligne, fenêtres | commits e8b6c1cff, aca5d6951, 2144e966e | 0.2 % | 1.1 | 0.0 % |  |
| Batsugun (Japan) | Logo Banpresto (NBG0), changement de programme | #1011 ; commits dcaf73912, f6bb5bd02 | 0.1 % | 1.3 | 0.2 % |  |
| Akumajou Dracula X - Gekka no Yasoukyoku (Japan) (2M) | Bande jaune en haut de l'écran, couleur VDP2 | #1072, #1115 ; commit 0587edef1 | 0.1 % | 1.4 | 0.2 % |  |
| Astra Superstars (Japan) | Fond (DrawMapPerLine) | commit 72931bf02 | 0.1 % | 1.2 | 0.0 % |  |
| Steep Slope Sliders (Europe) | Insertion de couleur de ligne | commits 304b63eed, 6b4c6ce16 | 0.1 % | 1.4 | 0.1 % |  |
| HatTrick Hero S (Japan) | Joueurs tronqués pendant l'intro, vidéo | #952, #235 ; commit 822575da2 | 0.1 % | 1.2 | 0.0 % |  |
| Chaos Control (Europe) (En,Fr,De) | Viseur affiché à moitié | #1512 | 0.1 % | 1.2 | 0.0 % |  |
| Athlete Kings (Europe) | Barre noire à l'écran titre, éclairs (décalage de couleur) | #497 ; commits 3c257efb5, 412900f26 | 0.1 % | 1.4 | 0.0 % |  |

Les numéros `#n` sont des issues de https://github.com/FCare/Kronos ; les commits sont dans
l'historique de ce dépôt.

## Comment s'en servir

- **Rendu par bandes** (RENDU_PAR_BANDES.md) : comparer `KRONOS_VDP2_BANDES=0` (préparation en
  fin d'image, comportement d'avant) et `=1`. Les jeux du haut du tableau sont ceux où les
  images doivent changer ; ceux du bas doivent rester identiques.
- **Non-régression** : les empreintes ne sont pas encore figées pour cette liste (le rendu par
  bandes change volontairement l'image des premiers jeux). À figer quand les bandes seront
  validées à l'œil par Francois.

