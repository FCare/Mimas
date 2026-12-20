# Mimas dans RetroArch

`tests/retroarch/lancer.sh [sources] [sortie]` fait tourner le cœur dans le vrai RetroArch
d'Ubuntu, sans fenêtre visible et sans toucher la configuration de l'utilisateur, et rend neuf
verdicts (`conforme` / `ÉCART`, code 1 s'il y a un écart). Environ 6 min, un RetroArch à la fois
(`mimas-verrou`). Guide de l'utilisateur : `docs/RETROARCH.md`.

## Comment

- RetroArch, `xdotool` et `libxdo3` sont pris dans les paquets d'Ubuntu (`apt-get download`,
  extraits par `dpkg -x` dans `~/.cache/mimas-retroarch/ra`, sans root) la première fois.
- Écran virtuel Xvfb (`:78`, ou `MIMAS_RA_ECRAN`) ; `WAYLAND_DISPLAY` est mis à une valeur
  absente pour que RetroArch ne s'ouvre pas dans la session Wayland du bureau (il y plantait).
  Le rendu Vulkan passe par la carte NVIDIA, même sur Xvfb.
- `XDG_CONFIG_HOME` pointe dans le dossier de l'essai : `~/.config/retroarch` n'est jamais écrit
  (historique, options, enregistrements).
- Le son sort dans un fichier par un périphérique ALSA `file` (`son.raw`, flottants stéréo
  48 kHz) : rien sur les haut-parleurs.
- Les commandes réseau de RetroArch (port UDP 55355 : `SAVE_STATE`, `LOAD_STATE`,
  `DISK_EJECT_TOGGLE`, `DISK_NEXT`) pilotent états et disques ; `--max-frames` et
  `--max-frames-ss` arrêtent RetroArch et prennent la capture. La commande `QUIT` n'est pas
  fiable (parfois ignorée) : ne pas s'en servir.
- La manette est le clavier de Xvfb (pilote d'entrée `x`), appuis envoyés par `xdotool`.

## Les vérifications

1. la fiche `mimas_libretro.info` est lue (nom, Vulkan, BIOS) ;
2. Rayman démarre (BIOS, rendu Vulkan) et la capture d'écran de RetroArch marche ;
3. le son n'est pas du silence ;
4. Entrée (START) répétée mène au menu de Rayman, l'écran diffère d'un essai sans appui ;
5. Yu-No écrit ses fichiers dans `<sauvegardes>/mimas/saturn/<jeu>.ram` ;
6. un état sauvé à 15 s est rechargé à 20 s et la partie va jusqu'à l'image 2000 sans opcode invalide ;
7. cet état (cartouche de 512 Ko) rechargé sans cartouche est refusé, l'état d'avant est remis
   et la partie continue ;
8. options du cœur par `Mimas.opt` : résolution 2X (géométrie 640x448), NTSC forcé ;
9. `.m3u` de deux disques : plateau ouvert, disque 2, plateau fermé.

Journaux (`journal.txt`), captures et son de chaque essai : `~/.cache/mimas-retroarch/banc/`.
