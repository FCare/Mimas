# Lecteur Video CD et Photo CD de Kronos

ROM libre pour la carte MPEG (Video CD) émulée : quand aucune ROM de carte Sega n'est fournie,
Kronos sert celle-ci, et le BIOS lance notre lecteur quand on met un Video CD. Programme écrit pour
Kronos (GPL v2 ou plus, comme le reste du dépôt), sans code ni données de Sega.

## Utilisation

Carte cochée (option `kronos_mpeg_card`, ou « Carte Video CD (MPEG) » dans les réglages de
l'interface autonome), aucune ROM de carte choisie, Video CD dans le lecteur : le BIOS reconnaît le
disque et lance le lecteur, qui joue la première piste tout seul.

| Touche | Lecture | Arrêt (liste des pistes) |
|---|---|---|
| START ou A | pause, reprise | lit la piste choisie |
| B | arrêt, retour à la liste | |
| R ou droite | piste suivante | piste suivante dans la liste |
| L ou gauche | début de la piste, ou piste précédente dans les 3 premières secondes | piste précédente dans la liste |
| haut, bas | | choix dans la liste |
| C | affiche ou cache les informations | |

Les pistes s'enchaînent ; après la dernière, le lecteur revient à la liste. Numérotation du Video
CD : la piste 2 du disque est la piste 1.

Photo CD (Kodak, Portfolio compris) : les photos de `/PHOTO_CD/IMAGES` s'affichent une à une, en
384 x 256 (Base/4) ramené à l'écran, tournées selon leur attribut de rotation.

| Touche | Photo CD |
|---|---|
| R ou droite, L ou gauche | photo suivante, précédente (en boucle) |
| START ou A | diaporama (5 s par photo), marche ou arrêt |
| C | affiche ou cache les informations |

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

- Pas de contrôle de lecture (PSD : menus des Video CD 2.0), pas de saut par point d'entrée
  (`ENTRIES.VCD`) : lecture piste par piste. À FAIRE.
- Video CD et Photo CD : la carte ne décode que le MPEG-1 (pas de Super Video CD) ; pas de CD-i.
- Photo CD : ni le son ni les listes de lecture des Portfolio, ni les résolutions au-delà de Base/4,
  ni les disques à plusieurs sessions (images ajoutées après la première). À FAIRE.
- PROVISOIRE : vérifié sur le BIOS v1.01 seulement (adresses de la zone du lecteur du BIOS, place
  des blocs de sécurité dans les autres versions).
- Fin d'une piste : retour de la carte à l'arrêt, ou disque en pause en fin de piste et image fixe
  depuis 2 s (flux sans bit EOR ni code de fin dans les secteurs vidéo, comme ceux de vcdimager).
