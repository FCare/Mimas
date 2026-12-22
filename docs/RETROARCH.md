# Mimas dans RetroArch : installation et réglages

Mimas est un cœur libretro (`mimas_libretro.so`) : l'interface autonome `mimas` l'utilise, et
RetroArch aussi. Ce document dit comment installer le cœur dans RetroArch, où mettre le BIOS,
comment régler le cœur, et ce qui a été vérifié.

Vérifié le 20 décembre 2026 avec le RetroArch 1.22.2 d'Ubuntu 26.04 (paquet `retroarch`) par
`tests/retroarch/lancer.sh` : fiche `.info` lue, démarrage avec le BIOS, rendu Vulkan, capture
d'écran, son, manette au clavier, sauvegardes des jeux, sauvegarde et chargement d'états,
options du cœur, changement de disque par `.m3u`.

## 1. Installer le cœur

Il faut deux fichiers :

| Fichier | Rôle | D'où il vient |
|---|---|---|
| `mimas_libretro.so` | le cœur | `build/yabause/src/libretro/mimas_libretro.so` après `cmake --build build`, ou le paquet `.deb` (`/usr/lib/mimas/`) |
| `mimas_libretro.info` | la fiche du cœur : nom affiché, extensions, BIOS, API Vulkan | `yabause/src/libretro/mimas_libretro.info` |

Sans la fiche, RetroArch charge quand même le cœur, mais il l'affiche sous le nom du fichier,
ne liste pas ses BIOS dans « Informations sur le cœur » et ne sait pas qu'il demande Vulkan.

### Avec le paquet .deb (Ubuntu)

`outils/paquet/deb.sh` construit un paquet qui pose aussi le cœur pour le RetroArch d'Ubuntu :
un lien `/usr/lib/x86_64-linux-gnu/libretro/mimas_libretro.so` et la fiche
`/usr/share/libretro/info/mimas_libretro.info`, les dossiers où ce RetroArch cherche ses cœurs.
Après `sudo apt install ./mimas_<version>.deb retroarch`, Mimas apparaît dans
« Charger un cœur », rien d'autre à faire.

### À la main

Copier les deux fichiers dans les dossiers que RetroArch indique dans
Réglages → Dossiers (« Cœurs » et « Informations sur les cœurs ») :

| RetroArch | Cœurs | Fiches .info |
|---|---|---|
| paquet Ubuntu ou Debian | `/usr/lib/x86_64-linux-gnu/libretro` (ou `~/.config/retroarch/cores` si `libretro_directory` y pointe) | `/usr/share/libretro/info` |
| compilé ou AppImage | `~/.config/retroarch/cores` | `~/.config/retroarch/cores` (ou `info`) |
| Flatpak | `~/.var/app/org.libretro.RetroArch/config/retroarch/cores` | même dossier |

```bash
cp build/yabause/src/libretro/mimas_libretro.so ~/.config/retroarch/cores/
cp yabause/src/libretro/mimas_libretro.info ~/.config/retroarch/cores/
```

En ligne de commande, sans rien installer :

```bash
retroarch -L build/yabause/src/libretro/mimas_libretro.so "<jeu>.cue"
```

### Windows 10 et 11 (64 bits)

Le cœur se compile depuis Linux en `mimas_libretro.dll` :

```bash
outils/windows/construire.sh          # MinGW-w64 dans Docker ; résultat ~/.cache/mimas-windows/mimas_libretro.dll
```

La DLL ne dépend que de Windows (KERNEL32, msvcrt) : rien d'autre à installer. Dans le dossier de
RetroArch (par défaut `C:\RetroArch-Win64`, ou celui indiqué dans Réglages → Dossiers) :

- `mimas_libretro.dll` dans `cores\` ;
- `mimas_libretro.info` dans `info\` ;
- le BIOS dans `system\` (mêmes noms qu'au chapitre 2) ;
- les sauvegardes des jeux arrivent dans `saves\mimas\saturn\`.

Il faut le pilote vidéo Vulkan, comme sous Linux, et un pilote de carte graphique récent (les
pilotes NVIDIA, AMD et Intel de Windows 10 et 11 fournissent Vulkan).

Limite actuelle : sous Windows, le recompilateur dynamique des SH-2 est coupé (il suit la
convention d'appel de Linux), les SH-2 passent par l'interpréteur : plus lent que sous Linux sur
la même machine.

Ce qui est vérifié (21 décembre 2026) : la DLL tourne sous Wine avec `mimas-run.exe` (construit
par le même script) et donne les mêmes images, le même son et le même état de la machine que le
cœur Linux, image par image (Sega Rally, NiGHTS depuis une sauvegarde d'état, Rayman). RetroArch
pour Windows, lui, ne s'essaie pas sous Wine : son pilote Vulkan exige l'extension
`VK_EXT_full_screen_exclusive`, propre aux pilotes Windows, que Wine ne fournit pas (RetroArch
s'arrête avant de charger le jeu). Sur un vrai Windows 10 ou 11 la question ne se pose pas, mais
l'essai dans RetroArch reste à faire sur un PC.

Pour essayer la DLL sans RetroArch, sous Windows ou sous Wine :

```
mimas-run.exe --core mimas_libretro.dll --bios saturn_bios.bin --disc jeu.cue --frames 1800 --screenshot capture --screenshot-every 600
```

### Android (arm64, Android 8 et plus)

Le cœur se compile depuis Linux avec le NDK, sans changement du code :

```bash
outils/android/construire.sh          # NDK r27c ; résultat ~/.cache/mimas-android/mimas_libretro_android.so (et .zip)
```

Le `.so` ne dépend que du système (libc, libm, libdl ; libc++ liée en statique, Vulkan chargé par
volk). Le recompilateur dynamique des SH-2 a un émetteur ARM64. Dans RetroArch pour Android :

1. Menu principal → Charger un cœur → Installer ou restaurer un cœur → `mimas_libretro_android.so` ;
2. le jeu (`.zip` tel quel, ou `.cue` avec ses `.bin`) et le BIOS `saturn_bios.bin` **dans le même
   dossier**, par exemple `Download/Jeux` (Android refuse `Download` lui-même) ;
3. Charger du contenu → « Open… » (sélecteur d'Android) → ce dossier → « Utiliser ce dossier »,
   Autoriser, puis le jeu → « Charger l'archive ».

Le pilote vidéo de départ (`gl`) convient : RetroArch passe seul en Vulkan au chargement.

La version du Play Store n'a pas l'autorisation d'accès à tous les fichiers : elle donne au cœur des
chemins `saf://…` que seul RetroArch sait ouvrir, et ne voit pas un BIOS copié à la main dans
`RetroArch/system`. Mimas lit donc le disque, le BIOS et les sauvegardes par les fichiers de RetroArch
(`yabause/src/libretro/vfs_fopen.c`) et cherche aussi le BIOS à côté du jeu. S'il refuse un jeu, la raison
s'affiche au-dessus d'« échec de chargement du contenu » (« Mimas: BIOS not found… »).
Test sans téléphone : `tests/retroarch/saf.sh`.

Rapport de plantage (`yabause/src/libretro/journal_plantage.c`) : le cœur note chaque étape du démarrage dans
`mimas_journal.txt`, à côté de lui. S'il plante ou se fige avant la 300e image, le chargement suivant montre
la raison à l'écran (« Mimas crashed last time: SIGSEGV in … »), copie le journal à côté du jeu sous le nom
`mimas-journal.txt` et s'arrête là ; le chargement d'après réessaie. Sous Linux : `MIMAS_JOURNAL=<fichier>`.

Essayé le 22 décembre 2026 dans un émulateur Android 15 (x86_64, RetroArch 1.22.2 sans accès aux
fichiers, GPU NVIDIA) : Batman Forever démarre. PROVISOIRE : pas encore confirmé sur un téléphone
(Pixel 10 de Francois, GPU PowerVR : plantage au chargement, cause inconnue) ; le cœur arm64 a démarré Batman
par la traduction ARM de l'émulateur, jamais sur un vrai processeur ARM ; la vitesse et le coût
du tracé exact du VDP1 sur un GPU mobile sont inconnus.

### Vulkan obligatoire

Mimas ne rend qu'en Vulkan (OpenGL a été retiré le 5 décembre 2026). Il faut une carte et un
pilote Vulkan 1.1. Le plus simple : Réglages → Pilotes → Vidéo = `vulkan`. Si RetroArch est
réglé sur `gl`, il passe tout seul en Vulkan au lancement de Mimas (« vulkan driver forced »
dans le journal) tant que « Autoriser le changement de pilote » (`driver_switch_enable`) est
activé, ce qui est le réglage par défaut. Avec plusieurs cartes graphiques, Réglages → Vidéo →
« Carte graphique » (`vulkan_gpu_index`) choisit celle qui rend.

Le cache des programmes Vulkan est rangé dans `<sauvegardes>/mimas/vulkan` : le premier
lancement d'un jeu est un peu plus lent, les suivants non.

## 2. BIOS

Le BIOS va dans le dossier système de RetroArch (Réglages → Dossiers → Système/BIOS,
`system_directory`). Le cœur cherche, dans cet ordre, et prend le premier trouvé :

1. `mimas/saturn_bios.bin`
2. `saturn_bios.bin`
3. `sega_101.bin` (BIOS japonais, nom de Beetle Saturn)
4. `mpr-17933.bin` (BIOS américain et européen, nom de Beetle Saturn)
5. les trois derniers noms dans le dossier du jeu

N'importe quel BIOS Saturn convient sous le nom `saturn_bios.bin` ; un dossier système partagé
avec Beetle Saturn marche tel quel. La console émulée prend la région du jeu, pas celle du BIOS.

Fichiers facultatifs, dans le même dossier :

| Fichier | Pour |
|---|---|
| `stvbios.zip` (ou `mimas/stvbios.zip`) | les jeux ST-V (BIOS du ST-V de MAME) |
| `mpeg_card.bin` | le lecteur Video CD intégré de la carte MPEG (option « Video CD card ») |
| `mpeg_card_mk-80310.bin` | idem pour la carte PAL MK-80310, cherché avant `mpeg_card.bin` |

Sans BIOS, l'option « Force HLE BIOS » permet de démarrer quelques jeux, sans garantie (pas de
gestionnaire de mémoire, pas de changement de disque).

## 3. Jeux

Formats : `.cue` (avec ses `.bin`), `.chd`, `.iso`, `.mds`, `.ccd`, `.zip`, `.m3u`.

- Un `.zip` peut contenir une image de disque Saturn ; c'est aussi le format des jeux ST-V
  (romset MAME). RetroArch ne décompresse pas lui-même : le cœur lit l'archive.
- Plusieurs disques : un `.m3u` qui liste les images, une par ligne (chemin relatif au `.m3u`
  ou absolu). Le changement se fait par le menu rapide → « Contrôle du disque » : éjecter,
  choisir le disque, refermer. Il faut le vrai BIOS (le cœur l'impose pour un `.m3u`).

## 4. Manettes

Menu rapide → Contrôles → Port N : « Saturn Pad » (défaut), « Saturn 3D Pad », « Saturn Wheel »,
« Saturn Mouse » ou « None ». Deux ports, douze avec les options d'adaptateur 6 joueurs.

Correspondance de la manette RetroArch (RetroPad) vers la manette Saturn, choisie pour que les
deux rangées de boutons tombent au même endroit :

| RetroPad | Saturn |
|---|---|
| B (bas) / A (droite) / R | A / B / C |
| Y (gauche) / X (haut) / L | X / Y / Z |
| L2 / R2 | gâchettes L / R |
| Start | Start |
| Croix | Croix |

« Saturn 3D Pad » : stick gauche analogique, L2 et R2 analogiques si la manette en a.
« Saturn Wheel » : stick gauche horizontal. « Saturn Mouse » : souris de l'hôte.
Les jeux ST-V : Select = pièce, L2 = test, R2 = service (avec l'option « ST-V Service/Test
Buttons »), L3 = pause.

Au clavier, sans réglage, RetroArch met Start sur Entrée, la croix sur les flèches, B sur Z,
A sur X, Y sur A, X sur S. Les réaffectations se font comme pour tout cœur (menu rapide →
Contrôles), elles sont rangées par RetroArch dans `config/remaps/Mimas/`.

## 5. Sauvegardes

Le cœur écrit lui-même la mémoire de sauvegarde des jeux, peu après chaque écriture du jeu (une
vérification par seconde environ) : un arrêt brutal ne la perd pas. RetroArch n'écrit donc pas
de `.srm` pour Mimas. Les fichiers, dans le dossier des sauvegardes de RetroArch
(`savefile_directory`) :

| Fichier | Contenu |
|---|---|
| `mimas/saturn/<jeu>.ram` | mémoire interne de la console (32 Ko) |
| `mimas/saturn/<jeu>-ext512K.ram` (ou `-ext1M`, `-ext2M`, `-ext4M`) | cartouche de sauvegarde, une par jeu |
| `mimas/saturn/<cartouche>-ext512K.ram` | la cartouche unique, avec l'option « Shared backup cartridge » |
| `mimas/saturn/<jeu>.ram.avant-etat` | la mémoire telle qu'elle était avant le dernier chargement d'état |
| `<jeu>.bkr`, `<jeu>.bcr` | avec l'option « Share saves with beetle » : mémoire et cartouche aux noms de Beetle Saturn |

`<jeu>` est le nom du fichier chargé sans extension (celui du `.m3u` pour un jeu à plusieurs
disques). Si « Trier les sauvegardes par cœur » est activé dans RetroArch, tout cela se trouve
sous `<sauvegardes>/Mimas/`. `outils/bup.py liste <fichier>.ram` affiche les fichiers d'une mémoire.

## 6. États (sauvegardes instantanées)

Sauvegarder et charger un état marchent depuis le menu rapide ou les touches de RetroArch (F2,
F4 par défaut). Un état contient toute la machine, y compris la mémoire de sauvegarde : le
charger remplace la mémoire de sauvegarde du jeu (l'ancienne est gardée dans
`<jeu>.ram.avant-etat`).

Un état n'est rechargé que dans les mêmes conditions :

- même jeu (le cœur refuse l'état d'un autre disque) ;
- même cartouche (option « Addon Cartridge ») : un état pris avec la cartouche de 512 Ko ne se
  charge pas sans cartouche. Le cœur refuse alors l'état, garde la partie en cours telle
  qu'elle était, et le dit dans le journal (« cartouche de type … dans le fichier ») ;
- un état écrit par une autre version de Mimas se charge, avec un avertissement dans le journal
  (la suite peut différer).

Les états de RetroArch (`.state`) et ceux de l'interface autonome (`.mss`) contiennent les mêmes
données, mais RetroArch les enveloppe et les compresse : ils ne s'échangent pas tels quels.

Rembobinage et avance sur image (« run-ahead ») reposent sur un état par image ; ils n'ont pas
été essayés avec Mimas, dont l'état fait environ 1 Mo compressé : à éviter.

## 7. Options du cœur

Menu rapide → Options. « Redémarrage » : l'option ne prend effet qu'au prochain lancement du jeu
(fermer le contenu et le relancer). RetroArch les range dans `config/Mimas/Mimas.opt` (ou par jeu).

| Option (clé) | Valeurs | Défaut | Conseil |
|---|---|---|---|
| Force HLE BIOS (`mimas_force_hle_bios`) | disabled, enabled | disabled | laisser désactivé : seul le vrai BIOS est suivi. Redémarrage. |
| Video format (`mimas_videoformattype`) | auto, NTSC, PAL | auto | auto suit la région du jeu (50 Hz pour un jeu européen). Forcer NTSC fait tourner un jeu PAL à 60 Hz, comme une console modifiée. Redémarrage. |
| Video CD card (`mimas_mpeg_card`) | disabled, enabled (carte NTSC v1), mk80310 (carte PAL v2) | disabled | `enabled` pour les jeux à vidéos MPEG et les Video CD ; la MK-80310 refuse le balayage NTSC que posent presque tous les jeux, qui sautent alors leurs vidéos (comme sur une console PAL). Redémarrage. |
| Frameskip (`mimas_skipframe`) | 0 à 5 | 0 | ne saute que le rendu, pas l'émulation ; à garder à 0 sauf machine trop lente. |
| Share saves with beetle (`mimas_use_beetle_saves`) | disabled, enabled | disabled | pour reprendre des sauvegardes de Beetle Saturn. Redémarrage. |
| Addon Cartridge (`mimas_addon_cartridge`) | none, 1M/4M/16M_extended_ram, 512K/1M/2M/4M_backup_ram | 512K_backup_ram | cartouche de sauvegarde par défaut ; `4M_extended_ram` (ou 1M) pour les jeux qui demandent l'extension de mémoire (X-Men vs Street Fighter, Marvel Super Heroes vs Street Fighter, King of Fighters '96 et '97, Metal Slug…). Changer de cartouche rend les états d'avant inutilisables. Redémarrage. |
| Shared backup cartridge (`mimas_addon_cartridge_shared`) | disabled, enabled | disabled | une seule cartouche pour tous les jeux, comme une vraie. Redémarrage. |
| 6Player Adaptor on Port 1 / 2 (`mimas_multitap_port1`, `mimas_multitap_port2`) | disabled, enabled | disabled | pour les jeux à plus de deux joueurs (Saturn Bomberman). |
| Output Filter (`mimas_video_filter_type`) | None, Bilinear, Bicubic, Adaptative, Bob, Scanlines | None | Adaptative et Bob ne servent qu'en entrelacé ; pour un rendu net, laisser None et régler le lissage dans RetroArch (filtre bilinéaire, shaders). |
| Upscale Filter (`mimas_upscale_filter`) | none, hq4x, 4xbrz, 6xbrz | none | agrandisseurs de jeux 2D ; l'image sortie est 4 ou 6 fois plus grande. |
| ST-V Service/Test Buttons (`mimas_service_enabled`) | disabled, enabled | disabled | pour entrer dans les réglages d'une borne ST-V. |
| ST-V Favorite Region (`mimas_stv_favorite_region`) | EU, US, JP, TW | EU | région du BIOS ST-V. |
| Bios Language (`mimas_language_id`) | English, German, French, Spanish, Italian, Japanese | English | langue du BIOS, que certains jeux reprennent. Redémarrage. |

Options retirées le 21 décembre 2026, sans effet visible mesuré sur Sega Rally, NiGHTS et
Virtua Fighter 2 : « Improved mesh », « Improved banding », « Wireframe mode » (héritées de
l'ancien rendu OpenGL) et « SH-2 cache support » (le cache est toujours émulé). Un fichier
`Mimas.opt` qui les contient encore est accepté : RetroArch les ignore. Le même jour sont
parties « Resolution » (rendu agrandi 2X, 4X, 8X) et « Output to original resolution » : le
rendu agrandi repassait par l'ancien tracé du VDP1, moins fidèle que le tracé exact, et celui-ci
a été retiré. Pour une image plus grande, prendre « Upscale Filter » (hq4x, xBRZ) ou les
filtres et shaders de RetroArch.

## 8. Réglages de RetroArch conseillés

- Pilote vidéo `vulkan` (voir plus haut), synchronisation verticale activée.
- Rapport d'aspect : « Cœur fourni » (4/3). Mise à l'échelle en nombres entiers si l'on veut
  des points carrés et nets.
- Son : le cœur sort du 44,1 kHz ; « Synchronisation audio » activée (réglage par défaut).
- Le menu rapide (F1) met le jeu en pause et redessine la dernière image : rien de particulier.
- Les messages du cœur (BIOS introuvable, état refusé…) sont dans le journal de RetroArch :
  Réglages → Journalisation → « Journalisation détaillée », niveau du cœur sur « Info ».

## 9. Problèmes connus et pistes

- « Mimas demande un contexte Vulkan » dans le journal, écran noir : RetroArch n'a pas pu passer
  en Vulkan (pilote absent ou « Autoriser le changement de pilote » désactivé).
- `saturn_bios.bin NOT FOUND` dans le journal est normal tant qu'un des noms suivants est trouvé :
  le cœur essaie les quatre noms dans l'ordre et note chaque absence.
- Corrigé le 20 décembre 2026 : RetroArch plantait à la capture d'écran (et pouvait planter en
  redessinant la dernière image) parce que le cœur lui passait une description d'image sur la
  pile ; un état refusé en cours de chargement laissait la machine à moitié chargée (le jeu
  partait en opcodes invalides).

## 10. Vérifier

```bash
tests/retroarch/lancer.sh [sources] [sortie]   # 9 vérifications, ~6 min, voir tests/retroarch/LISEZMOI.md
```
