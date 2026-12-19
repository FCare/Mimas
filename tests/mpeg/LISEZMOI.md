# Démonstration de la carte MPEG

Un programme Saturn autonome qui joue une vidéo MPEG dans un « jeu » avec la carte Video CD, et
vérifie ce que la carte rapporte. Voir `docs/modernisation/CARTE_MPEG.md`.

```bash
tests/mpeg/lancer.sh [dossier] [--video]   # disque PAL, construit, joue, rapport (et demo.mp4 avec --video)
tests/mpeg/construire.sh [dossier] [durée] # disque seul (NTSC) : <dossier>/mpeg.cue
REGION=pal tests/mpeg/construire.sh [dossier]   # disque PAL (zone E, 352 x 288) : mpeg-pal.cue
```

- Piste 1 : `rom/mpeg.c`, lié au socle du banc matériel (`tests/materiel/rom/banc.c` : console de
  texte, bloc de résultats lu par `kronos-run --banc` et `tests/materiel/outils/rapport.py`).
- Piste 2 : flux libre fait par ffmpeg (mire « testsrc » avec compteur, 440 Hz), au format Video CD
  (paquets de 2324 octets, `-target ntsc-vcd` ; `pal-vcd`, 352 x 288 à 25 images/s, avec
  `REGION=pal`), en secteurs mode 2 forme 2, sous-mode vidéo (62H) ou son (64H) ; derniers secteurs
  vidéo et son marqués EOR.
- Le programme : reconnaît la carte (Get Hardware Info, E0H, E1H), la met en route (93H), puis joue
  deux phases. Phase témoin d'abord : la configuration relevée dans la ROM du lecteur officiel (un
  seul filtre, sans condition, tout vers la partition 0, vidéo seule sur cette partition) ; elle
  sert à voir la vidéo dès le début du test et à distinguer un problème de carte ou de disque d'un
  problème de configuration des filtres. Puis la phase détaillée : règle le mode et les fenêtres,
  branche les secteurs vidéo et son sur les partitions 0 et 1, les connecte (9AH), affiche la vidéo
  par l'écran externe du VDP2 sous le texte de NBG0, fait glisser la fenêtre, la réduit, puis fait
  un fondu ; enfin elle vérifie les drapeaux d'interruption, les états, la taille de l'image et
  l'arrêt en fin de flux, et relève compteur, code temporel et PTS.
- La phase témoin ne reprend pas le 44H `4401` du lecteur (contrôle du numéro de fichier, fid 0) :
  ce contrôle compare au numéro du secteur (fichier 1 sur la piste 2), donc il jetterait tous les
  secteurs ; sur un vrai Video CD le lecteur ne peut pas être strict non plus. Elle pose 44H mode 0
  (aucune condition), tout vers la partition 0, et le son débranché (9AH partition FF) pour que
  deux décodeurs ne se volent pas les secteurs d'une même partition.
- Attendus : guide Sega « CD communication I/F (MPEG part) ». Non mesuré sur console : marqué
  PROVISOIRE ou relevé.
- Sur console : graver `mpeg-pal.cue` (carte branchée) ; le programme affiche ses verdicts à l'écran,
  puis `bm_ecarts()` commence par une page « INDICES DES ECARTS » qui donne sur une seule photo les
  indices de tous les écarts, puis fait défiler le détail, une entrée par ligne et 24 par page
  (écart en rouge : nom abrégé, attendu puis obtenu ; relevé en jaune : valeur), page tournée toutes
  les 300 images. La MK-80310 (PAL, firmware SH-1 version 2) n'accepte à la commande 94H que le
  balayage PAL : il faut donc graver le disque `REGION=pal` (`mpeg-pal.cue`), sans quoi la carte
  refuse le mode. Relevé du 17 décembre (v2, PAL) : 52 vérifications, 19 conformes, 33 écarts, et
  **aucune image** ; la carte accepte 94H PAL et le bloc CD lit, mais aucun secteur n'arrive dans la
  partition 0 et la carte reste en préparation 1. Relevé du disque v3 (PAL, 62 vérifications) :
  22 conformes, 40 écarts ; les réglages 42H/44H/46H/48H sont acceptés mais sans effet (relectures
  43H/45H à 0, 47H aux valeurs par défaut), aucun réessai WAIT, 31H = FF et 32H = FF (aucun secteur
  distribué). Relevé du disque v5 (PAL, 63 vérifications) : 30 conformes, 33 écarts, aucune image.
- Disque v6 (17 décembre) : les secteurs 0 (en-tête de pack) et 2 (paquet son) du flux étaient
  classés 0x60, sans bit vidéo ni son : le filtre du lecteur les jetait et le flux commençait au
  milieu. Chaque secteur prend maintenant le genre du prochain paquet de données. En émulation :
  63 conformes sur 63. Le disque garde les mécanismes du v5 : `commande()` réessaie les commandes
  répondues WAIT (non exécutées sur la vraie carte) ; `reglage()` attend ESEL après chaque réglage
  du bloc CD (tâche 4, tâche 5 pour 30H) et relève le statut de la réponse ; l'ordre suit le
  lecteur officiel (48H, filtres, puis 30H) ; le contrôle du disque est relu (E1 sous-code 0) et
  31H vérifié juste après 30H. Le banc relit aussi les filtres (43H/45H/47H), la partition du
  dernier secteur (32H) et le maximum de secteurs dans les partitions 0 et 1 (51H à chaque image).
- Disque v7 (64 vérifications) : ajoute la phase témoin (configuration du lecteur officiel) avant
  les vérifications détaillées. En émulation : 64 conformes sur 64, en PAL et en NTSC ; référence
  `reference/resultats.tsv` réécrite.
- Disque v10 (17 décembre, 66 vérifications) : ajoute la lecture des quatre premières pages de la
  ROM de la carte par `SYS_GETMPEGROM` (0x06000298, signature première page / nombre de pages /
  destination) et le contrôle de l'en-tête « SEGA SEGASATURN » en 0x06002000 ; c'est la première
  étape de la voie du BIOS, celle que prend le Video CD sur console. Le module (pages 2-3 en
  0x00200000) n'est **pas** appelé : sa fonction 0 appelle 0x0602603C, routine du lecteur CD du BIOS
  chargée en 0x06002000+ ; au démarrage d'un jeu elle est vide et le module plante (opcode invalide
  au PC 0x0602603C). La voie complète se vérifie avec le Video CD lui-même (voir plus bas). En
  émulation : 66 conformes sur 66. Disque prêt à graver :
  `~/.cache/kronos-mpeg/gravure-banc-v10/mpeg-pal.{bin,cue}`.
- Disque v8 (17 décembre) : image brute comme un jeu (`ode.py`, vérifié octet pour octet contre
  WipEout : piste 1 MODE1/2352 avec synchro, en-tête, EDC et ECC), EDC des secteurs forme 2 de la
  piste 2 comme sur un vrai Video CD, et prégap de 2 s déclarée (INDEX 00/INDEX 01) avant la piste
  2, qui commence donc à la FAD 4396 (`PISTE2` dans `rom/mpeg.c`). Sans prégap déclarée, un graveur
  place de toute façon deux secondes avant la piste : les FAD lues par le programme tombaient 150
  secteurs trop tôt, ce qui expliquait l'absence de secteurs et de vidéo sur console alors que
  l'émulation, qui suit le cue à la lettre, donnait 64 conformes. `lancer.sh` construit désormais le
  disque PAL par défaut et la référence est PAL. Disque prêt à graver :
  `~/.cache/kronos-mpeg/gravure-banc-pal/mpeg-pal.{bin,cue}`.
- Disque v11 (19 décembre, 80 vérifications) : copies alignées sur les mesures console de
  `rom/formats.c` (`docs/modernisation/ECARTS_A_LA_DOC.md`, carte MPEG, points 8, 9 et 11). A8H sans
  secteur de marge reste en cours et fait rejeter A7H, puis la carte est relancée (93H 0, 93H 1, MPED,
  balayage) ; avec un secteur de marge par plan, A8H finit et retire un secteur par plan ; AAH et A9H un
  secteur à la fois, AAH de deux secteurs reste en cours ; 64H juste après 06H répond WAIT, accepté après
  EHST. WAIT reconnu au bit 7 du statut ; chaque 06H suivi d'EHST. En émulation : 80 conformes sur 80.

## Video CD seul (lecteur officiel)

`python3 tests/mpeg/vcd.py <flux.mpg> <sortie>` fait un Video CD 2.0 minimal (piste 1 ISO avec
VCD/INFO.VCD et VCD/ENTRIES.VCD, piste 2 MPEG) jouable par le lecteur de la carte sans programme
Saturn. Disque PAL prêt : `~/.cache/kronos-mpeg/vcd-pal/vcd-pal.cue` (un seul .bin vcdimager, cue
sans `FLAGS DCP`, piste 2 avec INDEX 00 00:04:00 et INDEX 01 00:06:00 comme un vrai Video CD) ;
autres formes gardées : `~/.cache/kronos-mpeg/vcd-pal-split/vcd-pal.cue` (même .bin découpé en
deux fichiers), `~/.cache/kronos-mpeg/vcd-pal-v2/vcd.cue` (vcd.py, deux fichiers) et
`~/.cache/kronos-mpeg/vcd-pal-vcdimager/vcd-pal.cue` (le cue d'origine, `FLAGS DCP` refusé par le
graveur). `vcd.py` écrit maintenant l'EDC et, en forme 1, les ECC P et Q comme un vrai Video CD
(`ode.py`). Mire 352 × 288, 25 images/s, 10 s. Sur console, le lecteur affiche son menu puis
attend le bouton Play (manette, **C**) ; la vidéo et le compteur défilent jusqu'à Stop.

Voie du BIOS vérifiée dans Kronos le 17 décembre, avec ce disque (`vcd-pal.cue`), la ROM Hitachi
v1.011 et **les deux BIOS** (multinorm v1.01 et EU v1.01a M6) : E0H/E1H, E2H pages 0-1 puis 2-3,
module de la carte qui rend 5 (Video CD), `SYS_GETMPEGROM(4, 64, 0x00204000)`, écran bleu
Victor/Sega/Hitachi, puis lecture de la piste 2 après l'appui sur C (94H, 96H, 95H, 9AH ; mires et
décompte). Le lecteur officiel de la ROM appelle donc bien la carte par le BIOS ; le module n'est
pas un programme autonome mais un greffon du lecteur CD du BIOS.

Trois écarts relevés le 17 décembre en comparant à un vrai Video CD et à vcdimager, tous corrigés
dans `vcd.py` : INFO.VCD porte la version 0200H en BCD (0002H : disque refermé, lecteur au menu) ;
le PVD porte la signature `CD-XA001` à l'offset 1024 (absente du disque fait main, que la console a
refusé avec « unrecognized CD-ROM header ») ; INFO.VCD suit la disposition du White Book (album sur
10-25, volumes 26-29, drapeaux 30-31, bit 0100H = PAL).
