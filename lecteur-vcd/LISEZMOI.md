# Lecteur Video CD et Photo CD de Kronos

ROM libre pour la carte MPEG (Video CD) émulée : quand aucune ROM de carte Sega n'est fournie,
Kronos sert celle-ci, et le BIOS lance notre lecteur quand on met un Video CD. Programme écrit pour
Kronos (GPL v2 ou plus, comme le reste du dépôt), sans code ni données de Sega.

## Utilisation

Carte cochée (option `kronos_mpeg_card`, ou « Carte Video CD (MPEG) » dans les réglages de
l'interface autonome), aucune ROM de carte choisie, Video CD ou Photo CD dans le lecteur : le BIOS
reconnaît le disque et lance le lecteur. Un Video CD avec contrôle de lecture (PSD, Video CD 2.0)
démarre sur ses menus ; sinon la première piste se joue toute seule.

Interface dessinée par le lecteur (`gui.c`) : écran d'accueil avec les pistes en cartes, panneau
d'informations (piste, chapitre, temps en grands chiffres) et barre de boutons translucides par-dessus
la vidéo ou la photo. Pendant la lecture, la barre apparaît à chaque touche et s'efface au bout de 4 s.

| Touche | Lecture (piste par piste ou listes du disque) | Menu du disque (liste de choix) | Accueil | Photo CD |
|---|---|---|---|---|
| gauche, droite | curseur de la barre | curseur de la barre | carte précédente, suivante | curseur de la barre |
| haut, bas | | numéro choisi | rangée de cartes | |
| A | bouton choisi | bouton choisi | lit la piste | bouton choisi |
| START | pause, reprise | choix par défaut | lit la piste | diaporama (5 s par photo) |
| L, R | chapitre (ou liste) précédent, suivant | liste précédente, suivante | première, dernière carte | photo précédente, suivante |
| B | arrêt (retour dans les listes du disque) | retour | | |
| X | liste des pistes | liste des pistes | | |
| Y | menus du disque | | menus du disque | |
| C | informations toujours affichées ou non | idem | | idem |

Boutons de la barre : chapitre précédent, lecture/pause, arrêt (retour), chapitre suivant, liste des
pistes, menus du disque ; dans un menu : choix précédent, valider, choix suivant, retour, liste des
pistes ; Photo CD : photo précédente, diaporama, photo suivante, masquer les informations.

Un Video CD avec contrôle de lecture (PSD, Video CD 2.0) démarre sur ses menus ; les délais d'un menu,
les attentes après une liste, les boucles d'un élément et l'enchaînement des listes suivent le disque.
Sans menus, la première piste se joue toute seule ; les chapitres sont les points d'entrée du disque
(`ENTRIES.VCD`). Les pistes s'enchaînent, puis le lecteur revient à l'accueil. Numérotation du Video
CD : la piste 2 du disque est la piste 1.

Photo CD (Kodak, Portfolio compris) : les photos de `/PHOTO_CD/IMAGES` s'affichent une à une, en
384 x 256 (Base/4) ramené à l'écran, tournées selon leur attribut de rotation.

## Construction

```bash
lecteur-vcd/construire.sh        # compilateur sh-elf (SH_ELF), voir tests/materiel/LISEZMOI.md
```

Produit `yabause/src/sys/memory/src/lecteur_vcd_rom.h` (suivi dans le dépôt : le cœur se construit
sans compilateur SH) et `lecteur-vcd-build/lecteur-vcd.bin`. À relancer après tout changement de
`lecteur-vcd/`.

## Comment ça marche

Disposition de la ROM de la carte, relevée sur la ROM Sega (Hitachi v1.011) et les appels du BIOS
v1.01 ; la commande E2H de la carte lit la page n à l'octet 5000H + 2048 n.

| Pages | Contenu | Qui le charge |
|---|---|---|
| 0-1 | en-tête comme celui d'un disque (`SEGA SEGASATURN`, taille de zone 1000H, adresse 00200000H en F0H), bloc de sécurité (100H-DFFH), codes de zone (E00H-E7FH) | le BIOS, qui le vérifie |
| 2-3 | module (`module.c`), en 00200000H | le BIOS |
| 4- | lecteur (`lecteur.c`), en 06040000H | le module |

Le lecteur CD du BIOS appelle le module à son début : `module(0, 0)` pour reconnaître le disque
(rend 5 pour un Video CD, d'après `INFO.VCD` au FAD 300, ou 4 pour un Photo CD, d'après la
signature `PPPPHHHHOOOOTTTTOOOO____CCCCDDDD` à l'octet 64 du secteur 0 ; met 45H ou 44H à l'octet 2
de sa zone, GBR), puis `module(1, type)` pour lancer le lecteur, qui regarde lui-même le disque. Le module charge le lecteur par E2H et y saute,
interruptions masquées ; le lecteur prend alors toute la console.

Le bloc de sécurité et les codes de zone sont des octets de Sega que le BIOS exige : ils ne sont
pas dans le dépôt. `mpeg_carte.c` les recopie, au premier E2H, du BIOS de l'utilisateur, qui les
contient tels quels (v1.01 : sécurité en 6200H, codes de zone en 6F00H ; repérés par leurs
textes). Le reste de la ROM n'est que notre code.

## Limites

- Contrôle de lecture : pas de listes de commandes (20H, rares), pas de zones de choix des listes
  étendues (choix par numéro seulement), pas de durée de lecture limitée (ptime) ni de pause
  automatique (atime, bit de déclenchement des secteurs), pas de changement de disque (liste de fin).
- Video CD et Photo CD : la carte ne décode que le MPEG-1 (pas de Super Video CD) ; pas de CD-i.
- Photo CD : ni le son ni les listes de lecture des Portfolio, ni les résolutions au-delà de Base/4,
  ni les disques à plusieurs sessions (images ajoutées après la première). À FAIRE.
- BIOS vérifiés : v1.01 multinorme, États-Unis v1.00, Europe, Japon v1.00 et v1.01 (bloc de sécurité
  au même endroit dans tous).
- Vérifié sur Flashdance (France, 9 chapitres), Crocodile Dundee II (UK, 10 chapitres), Les
  Incorruptibles (France, 14 chapitres), Atlantic Video CD Demo (3 pistes), COOL (4 pistes), SpyFamily
  (Video CD 2.0, listes de lecture), des disques faits par vcdimager (menus avec image fixe), le Kodak
  Photo Sampler et un Photo CD Portfolio.
- Fin d'une piste : retour de la carte à l'arrêt, ou disque en pause en fin de piste et image fixe
  depuis 2 s (flux sans bit EOR ni code de fin dans les secteurs vidéo, comme ceux de vcdimager).
