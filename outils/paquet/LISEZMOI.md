# Paquet Debian/Ubuntu

`outils/paquet/deb.sh` compile l'arbre git courant (dans `~/.cache/kronos-paquet/build`) et écrit
`~/.cache/kronos-paquet/kronos_<version>_<arch>.deb`.

```bash
outils/paquet/deb.sh                       # compile au besoin et construit le paquet
outils/paquet/deb.sh --propre              # recompile tout
sudo apt install ~/.cache/kronos-paquet/kronos_*.deb
```

- **Contenu** : `/usr/lib/kronos/` (interface `kronos`, cœur `kronos_libretro.so`, `kronos-run`),
  liens dans `/usr/bin`, entrée de menu `kronos.desktop`, icône `kronos.svg` (dessin propre au projet).
  L'interface trouve le cœur à côté de son exécutable réel. Aucun BIOS ni jeu : le BIOS se choisit
  dans les Réglages, les réglages vont dans `~/.config/kronos`.
- **Version** : `git describe` sur la dernière étiquette `*_official_release`, par exemple
  `2.7.0+git748.ef2190746` ; suffixe `+sale<empreinte>` si `yabause/`, `frontend/` ou `CMakeLists.txt`
  ont des modifications non commitées. Le nombre de commits fait croître la version d'un paquet à l'autre.
- **Dépendances** : `dpkg-shlibdeps` pour les bibliothèques liées (libc, libstdc++, libvulkan1), plus un
  pilote Vulkan (`mesa-vulkan-drivers | vulkan-icd`). SDL3 est lié en statique et ouvre lui-même à
  l'exécution X11, Wayland, PipeWire/PulseAudio/ALSA, udev, D-Bus : ces bibliothèques sont en `Recommends`
  (présentes sur tout bureau Ubuntu). Les dorsaux de SDL retenus sont ceux dont les en-têtes de
  développement étaient installés au moment de la compilation.
- **Machine cible** : le paquet dépend de la version de la libc de la machine de compilation ; le
  construire sur la plus ancienne Ubuntu visée.
