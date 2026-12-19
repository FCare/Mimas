# Carte MPEG de la Saturn : guide du développeur

Ce qu'un programme Saturn doit faire pour que la carte MPEG (Video CD Card, Movie Card) joue une
vidéo et copie des images **sur une vraie console**, et pas seulement dans un émulateur. Chaque
règle vient d'une mesure sur la console PAL de Francois avec la carte **MK-80310** (17 au 19
décembre 2026), de la rétro-ingénierie du bloc CD, ou du code des jeux qui se servent de la carte.
La documentation Sega (« CD communication I/F (MPEG part) », ST-129) ne dit pas tout : là où elle se
tait ou se trompe, la règle donne la mesure.

Exemples complets qui marchent sur console : `tests/mpeg/rom/effets.c` (vidéo dans un jeu,
écran externe, copies vers le VDP1), `tests/mpeg/rom/formats.c` (mesure des copies A7H-AAH).
Détail des mesures : `MPEG_LOGICIELS.md` et `ECARTS_A_LA_DOC.md` (« Carte MPEG »). Kronos reproduit
ces règles : un programme qui les enfreint échoue aussi dans Kronos (voir « Dans Kronos », à la fin).

## Comment marche la carte, en bref

- La carte est branchée sur le **bloc CD**. Le SH-2 lui parle par les registres de commande du bloc CD
  (CR1 à CR4, HIRQ) : commandes 90H à AFH pour la carte, E0H à E2H pour la reconnaître.
- Les secteurs du disque passent par les **filtres** du bloc CD (40H à 48H) et arrivent dans des
  **partitions** (24 au plus, 200 secteurs en tout). La carte prend la vidéo et le son dans les
  partitions qu'on lui connecte (9AH).
- Le décodeur (HD814102) rend l'image soit au **VDP2** comme écran externe (EXBG, par-dessus ou à la
  place de NBG1), soit à l'**hôte** par le port MPEGRGB (A5H). Le son part directement vers le SCSP.
- La carte a quatre **bancs d'images**. En mode image fixe, A7H les lit vers des partitions du bloc CD
  et A8H les écrit depuis des partitions ; en mode tampon de secteurs, A9H et AAH copient des
  secteurs entre le bloc CD et la mémoire de la carte.
- Le bloc CD est un processeur (SH-1) avec ses tâches : beaucoup de commandes répondent tout de suite
  et **agissent plus tard**. Le programme doit attendre le signal de fin (ESEL, MPED, EHST) avant la
  commande suivante qui en dépend.

## Règle générale : la réponse d'une commande

Le statut est l'octet haut de CR1 dans la réponse :

| Statut | Sens | Que faire |
|---|---|---|
| `FFH` | REJECT : commande refusée | ne pas réessayer tel quel ; corriger les paramètres ou l'état |
| bit 7 posé (`80H` plus l'état du lecteur, souvent `81H`, `82H`…) | **WAIT : commande reçue mais pas exécutée** | la renvoyer (une image plus tard), jusqu'à ce que le bit 7 tombe |
| autre | exécutée (ou confiée à une tâche, voir ESEL et MPED) | — |

Erreur fréquente : tester `statut == 0x80`. Le WAIT porte l'état du lecteur dans ses bits bas ; il
faut tester le bit 7 (et exclure `FFH`).

```c
static int commande(u16 c1, u16 c2, u16 c3, u16 c4) {
  int essai;
  for (essai = 0; essai < 60; essai++) {
    HIRQ = ~CMOK;
    CR1 = c1; CR2 = c2; CR3 = c3; CR4 = c4;
    while (!(HIRQ & CMOK)) ;
    r[0] = CR1; r[1] = CR2; r[2] = CR3; r[3] = CR4;
    if ((r[0] >> 8) == 0xFF || !(r[0] & 0x8000)) return 1;   // exécutée ou rejetée
    attente_vblank();                                          // WAIT : renvoyer
  }
  return 0;
}
```

## 1. Reconnaître et mettre en route la carte

Ordre des jeux (`MPG_Init` de la bibliothèque Sega) et du lecteur de la MK-80310 :

1. `04H` `0401 FFFF 0000 FFFF` : remise à zéro logicielle du bloc CD ; attendre **ESEL**.
2. `01H` : bit MPEG du drapeau matériel.
3. Service BIOS `SYS_CHKMPEG` (pointeur en `06000274H`, appeler `(*p)(0)`) : il envoie E0H/E1H et
   valide la carte. **L'appeler deux fois** s'il échoue, comme la bibliothèque Sega.
4. `93H` `9300 0001` : mise en route ; attendre **MPED**, puis **au moins trois VSYNC** avant la
   commande suivante (la bibliothèque attend environ deux VSYNC ; les traces montrent 6 à 8 images).
5. `94H` `94FF FFFF ss00 0000` : **le balayage seul**, les autres champs à FFH (inchangé).
   - `ss` = 03H en PAL non entrelacé (lecteur de la MK-80310), 02H en PAL entrelacé ;
   - `ss` = 01H en NTSC non entrelacé, 00H en NTSC entrelacé.
   - La MK-80310 (carte européenne, firmware version 2) **rejette tout balayage NTSC** ; les cartes
     NTSC (version 1) rejettent le PAL. Lire `TVSTAT` bit 0 pour choisir. Un 94H rejeté ne change rien,
     et la suite ne joue pas.

## 2. Régler les filtres du bloc CD

Les commandes 30H et 40H à 48H (et 52H, 55H) répondent tout de suite, mais le bloc CD les **exécute
plus tard** (tâche 4, tâche 5 pour 30H) et lève **ESEL** quand c'est fait. Règles :

- **attendre ESEL après chaque réglage** avant le suivant ;
- un réglage envoyé pendant qu'un autre attend reçoit **WAIT** : il n'est pas exécuté, le renvoyer ;
- `48H` (Reset Selector) avec le bit 5 **débranche le lecteur** du filtre ; un 48H qui s'exécute après
  30H défait la connexion (31H relu FFH, aucun secteur n'arrive). Faire les 48H d'abord, 30H en
  dernier.

Ordre qui marche (lecteur de la MK-80310 ; vidéo au filtre 0 → partition 0, son au filtre 1 →
partition 1, piste du film de `fad` à `fad + n`) :

```c
reglage(0x48FC, 0, 0, 0);                         // filtres et partitions remis à zéro
reglage(0x4401, 0, 0x0000, 0);   reglage(0x4200, 0, 0x00FF, 0);
reglage(0x4603, 0x00FF, 0x0000, 0);
reglage(0x4446, 0, 0x0000, 0);                    // filtre 0 : FAD + sous-mode + canal
reglage(0x4201, 0x02FF, 0x00FF, 0x02FF);          // sous-mode 02H : vidéo, canal 1
reglage(0x4000 | fad >> 16, fad, n >> 16, n);
reglage(0x4603, 0x00FF, 0x0000, 0);               // vrai → partition 0
/* même chose pour le filtre 1 : sous-mode 04H (son), partition 1 */
reglage(0x4603, 0x0001, 0x0000, 0);               // faux du filtre 0 → filtre 1
reglage(0x3000, 0, 0x0000, 0);                    // lecteur → filtre 0, en dernier
```

`reglage()` = efface ESEL, `commande()`, attend ESEL (30 images au plus). Relire `31H` (CR3 haut = 0)
pour vérifier que le lecteur est bien branché.

Puis lancer la lecture (`10H` Play sur la plage du film) et **laisser arriver une vingtaine d'images**
de secteurs avant de régler le décodage.

## 3. Lancer la vidéo

```c
commande(0xA100, 1, 0, 0);       commande(0xA101, 1, 1, 1);          // fenêtres (A1H)
commande(0xA102, 1, 16, 8);      commande(0xA103, 1, 352, 288);      // taille d'affichage (PAL)
commande(0xA200, 0, 0, 0);                                           // bord
commande(0x9400, 0x0000, 0xFF00, 0);   // film, décodage sur VSYNC, sortie VDP2, balayage inchangé
commande(0x9604, 0x0001, 0, 0x0001);   // son coupé relâché, pause et gel relâchés
commande(0x9500, 0xFFFF, 0, 0x00FF);   // lecture synchronisée
commande(0x9A06, 0x0001, 0x0026, 0xC000);   // son : partition 1 ; vidéo : partition 0
commande(0xA000, 0x0100, 0, 0);        // affichage allumé
```

Suivre ensuite `90H` à chaque image : CR1 bas = état (son en haut, vidéo en bas : 1 arrêt, 2-3
préparation, 4 transfert, 6 reprise). Une vidéo qui reste en 6 (reprise) signale un flux que le
décodeur refuse (voir 4). Les indicateurs VDERR, ADERR et ASERR de `91H` apparaissent aussi avec un
flux réel qui joue : ils ne suffisent pas à conclure.

## 4. Préparer le flux (le multiplexage décide de tout)

Le décodeur de la carte est strict. Un flux qui joue partout ailleurs peut rester en reprise sur la
console. Mesuré : le multiplexage de **ffmpeg (`-target pal-vcd`) est refusé**, même avec le flux vidéo
d'un vrai Video CD. Il faut multiplexer comme un Video CD réel ; `tests/mpeg/vcdmux.py` le fait :

- **taille du tampon P-STD** dans le premier paquet de chaque flux (vidéo 46 Ko, son 4 Ko) : sans elle,
  le transfert automatique part sur 16 Ko seulement (seuil = taille STD + 16 Ko) et le décodeur se vide ;
- deux paquets d'en-tête système au début (vidéo, puis son) ;
- **charge utile vidéo paire** dans chaque paquet (2296 octets avec PTS/DTS, 2304 sans ; un octet de
  bourrage FFH sinon) : la carte transfère la vidéo par mots de 16 bits, une charge impaire décale tout
  le flux d'un octet ;
- paquets de son de 2304 octets, 75 paquets par seconde, SCR de départ 0,4 s, première image vers 0,8 s ;
- secteurs vides (sous-mode 60H, canal 0) quand le tampon du décodeur est plein, comme un vrai disque ;
- secteurs mode 2 forme 2, sous-mode 62H (vidéo) ou 64H (son), le genre de chaque secteur pris sur le
  paquet qu'il porte.

Vidéo : MPEG-1 à paramètres contraints, aspect 4/3, GOP 12 avec images B (`-bf 2 -g 12 -me_range 63`),
352 × 288 à 25 images/s en PAL, 352 × 240 à 29,97 en NTSC. Son : MPEG-1 couche II, 44,1 kHz.
`tests/mpeg/construire.sh` enchaîne ffmpeg (flux élémentaires seuls) puis `vcdmux.py`.

## 5. Afficher par l'écran externe du VDP2

- `EXTEN` (25F80002H) bit 0 = EXBGEN : l'image de la carte remplace NBG1.
- **`CHCTLA` : NBG1 en 32 768 couleurs (N1CHCN = 3, soit 3000H)**. Le VDP2 applique les réglages de NBG1
  à l'écran externe : avec 16 couleurs (CHCTLA à 0), la console affiche un bruit coloré.
- `EXTEN` bit 1 = DASEL : écran externe dans toute la zone d'affichage standard. Le lecteur de la
  MK-80310 met `EXTEN = 0003H` en PAL (bandes de la couleur de fond en haut et en bas). Le bit 8
  (EXSYEN) n'est posé par personne.
- NBG1 doit être allumé dans BGON et avoir une priorité.

## 6. Lire l'image depuis le SH-2 (A5H et MPEGRGB)

`A5H` donne le nombre de mots à lire. En résolution normale, la carte annonce en CR3 une **largeur
double** (01E0H pour une fenêtre de 240 points) et MPEGRGB rend **deux mots par point** : comparer CR3
à la largeur demandée et, si elle est double, **lire un mot sur deux**.

```c
pas = (r[2] == 2 * largeur) ? 2 : 1;
w = MPEGRGB; if (pas == 2) (void)MPEGRGB;
```

## 7. Copier des images et des secteurs (A7H-AAH)

Formats (vérifiés sur console, relus exacts) : un banc d'image = plan **Y de W × H octets** (lignes
successives, pas de trames séparées), puis **Cr et Cb séparés, à demi-résolution** ((W/2) × (H/2)
octets chacun). Chaque plan occupe des secteurs de 2048 octets entiers. Fenêtre du banc : `A6H`
(`A600 banc x y`, `A601 banc w h`).

Commandes (registres d'après les fonctions CDC_Mp* de la bibliothèque Sega) :

| Commande | Mode (94H) | Paramètres | Effet |
|---|---|---|---|
| `A7H` `A7yy ccdd bb00` | image fixe (01H) | filtres Y = yy, Cr = cc, Cb = dd ; banc bb | lit le banc vers trois filtres du bloc CD |
| `A8H` `A8yy ccdd bbmm` | image fixe | partitions Y, Cr, Cb ; banc ; mm = 1 retire les secteurs lus | écrit le banc depuis trois partitions |
| `A9H` `A9ff 0000 ssss nnnn` | tampon de secteurs (04H) | filtre ; premier secteur MPEG ; nombre | lit des secteurs de la carte vers le bloc CD |
| `AAH` `AApp oooo ssss nnnn` | tampon de secteurs | partition pp ; position oooo (FFFFH = le dernier) ; premier secteur MPEG ; nombre | écrit des secteurs dans la carte |

Chaque copie finit par **MPED**. Règles mesurées sur console :

1. **Arrêter le disque et vider le tampon du bloc CD avant A7H.** A7H d'une image 352 × 240 (42 + 11 + 11
   secteurs) s'arrête à 34 secteurs de Y si la lecture du film remplit encore les partitions 0 et 1 : il
   n'y a plus de place, pas de MPED, Cr et Cb jamais livrés.
   ```c
   reglage(0x3000, 0, 0xFF00, 0);                 // lecteur débranché des filtres
   commande(0x11FF, 0xFFFF, 0, 0);                // pause
   for (i = 0; i < 16; i++) reglage(0x4800, 0, i << 8, 0);   // partitions vidées
   ```
2. **Lire ce que la partition contient vraiment** (`51H`) avant de reprendre les secteurs : demander plus
   de secteurs qu'il n'y en a fait mettre la lecture en attente, et le plan reste à zéro.
3. **A8H : un secteur de marge par plan.** A8H ne finit que si chaque partition contient au moins un
   secteur de plus que le plan n'en occupe ; il retire alors un secteur par plan, même en mode 0
   (mesuré ; le mode 1 n'a pas été mesuré à part). Vider ensuite les partitions (48H). Avec le compte
   exact, il reste en cours, sans MPED.
4. **AAH : un secteur à la fois.** AAH de deux secteurs ou plus consomme tout puis reste en cours. Faire
   une commande par secteur (et A9H de même).
5. **Un travail resté en cours bloque la carte** : toutes les commandes A7H-AAH suivantes sont rejetées
   (FFH). Pour en sortir : `9300 0000`, `9300 0001`, MPED, trois VSYNC, balayage, mode (comme à la mise
   en route).

## 8. Transferts de données entre le SH-2 et le bloc CD (61H, 63H, 64H, 06H)

Le bloc CD n'a qu'un transfert ouvert à la fois. 61H, 63H et 64H l'ouvrent, **06H le ferme**, puis le bloc
CD finit le transfert (rend les secteurs lus, range ceux écrits) et lève **EHST**. Jusque-là, un nouveau
61H, 63H ou 64H reçoit **WAIT** et n'est pas exécuté. Mesuré sur console : un 63H envoyé juste après le
06H d'un transfert de 42 secteurs n'était pas exécuté ; le programme lisait alors des zéros et le plan Cr
restait dans sa partition.

```c
static void ouvre_transfert(u16 c1, u8 part, u32 n) {   // 63H ou 64H, renvoyé sur WAIT
  HIRQ = ~(DRDY | EHST);
  commande(c1, 0, part << 8, n);
  while (!(HIRQ & DRDY)) ;
}
static void ferme_transfert(void) {                    // 06H, puis attendre EHST
  HIRQ = ~EHST;
  commande(0x0600, 0, 0, 0);
  while (!(HIRQ & EHST)) ;
}
```

## Liste de contrôle

- [ ] WAIT testé sur le bit 7, commande renvoyée ; REJECT (FFH) traité à part.
- [ ] `04H` + ESEL, `SYS_CHKMPEG` deux fois, `93H` + MPED + trois VSYNC.
- [ ] `94H` balayage seul, PAL (03H/02H) sur la MK-80310, NTSC (01H/00H) sur les cartes NTSC.
- [ ] Chaque réglage 30H, 40H-48H attend ESEL ; 48H avant 30H ; `31H` relu.
- [ ] Lecture lancée une vingtaine d'images avant 94H/96H/95H/9AH.
- [ ] Flux multiplexé comme un Video CD (`vcdmux.py`), pas par ffmpeg : P-STD, charges vidéo paires.
- [ ] `CHCTLA` = 3000H (NBG1 en 32 768 couleurs) pour l'écran externe ; DASEL en PAL si on veut l'image
      du lecteur officiel.
- [ ] `A5H` : un mot sur deux quand la largeur annoncée est double.
- [ ] Avant A7H : disque en pause, lecteur débranché, partitions vidées ; secteurs comptés par `51H`.
- [ ] A8H avec un secteur de marge par plan ; AAH et A9H un secteur à la fois.
- [ ] Après chaque 06H, attendre EHST avant le transfert suivant.

## Dans Kronos

Kronos reproduit ces règles pour qu'un programme faux échoue aussi en émulation :

| Règle | Où | Vérifié par |
|---|---|---|
| Balayage de 94H selon la carte (option `kronos_mpeg_card` : `enabled` NTSC, `mk80310` PAL) | `mpeg_carte.c` | `tests/mpeg/lancer.sh` |
| Réglages 30H, 40H-48H, 52H, 55H exécutés plus tard, ESEL, WAIT | `cs2.c` (`cs2_reglage_recu`) | banc matériel, « CD RE SECTOR-BUFFER TASK 4 » |
| Décodeur strict (P-STD, charge vidéo paire, VDERR, ADERR, ASERR, reprise) | `mpeg_carte.c`, `mpeg_dec.c` | disques `tests/mpeg/disques` |
| Écran externe lu en palette si NBG1 n'est pas en 32 768 couleurs | `vk_nbg.c` | banc matériel |
| A5H : largeur double, deux mots par point | `mpeg_carte.c` (`cmd_a5`) | `tests/mpeg/lancer.sh` |
| A8H sans marge : reste en cours ; AAH de plusieurs secteurs : reste en cours ; commandes suivantes rejetées ; 93H efface | `mpeg_carte.c` (`passe_a8`, `passe_aa`) | `tests/mpeg/lancer.sh`, section « CARTE MPEG : COPIES » |
| 61H, 63H, 64H : WAIT tant que le transfert précédent est ouvert ou que sa fin (EHST) n'est pas venue | `cs2.c` (`cs2_porte_donnees`) | `tests/mpeg/lancer.sh`, « 64H JUSTE APRES 06H : WAIT » |
| A7H arrêté quand le tampon du bloc CD est plein | `mpeg_carte.c` (attend une place libre) | — |

Pas encore reproduit : DASEL (zone de l'écran externe), et la chrominance d'un banc jamais écrit (00H
sur console, 80H dans Kronos). Durées des tâches du bloc CD non mesurées (PROVISOIRE dans `cs2.c`).

Pour diagnostiquer dans Kronos : `KRONOS_CD_LOG=1` (commandes du bloc CD, réglages différés, WAIT de la
porte des transferts), `KRONOS_MPEG_LOG=1` (commandes et état de la carte), `KRONOS_MPEG_CARTE=2` (carte
MK-80310) avec `KRONOS_REGION=12` (console européenne) pour un disque PAL.
