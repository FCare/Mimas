# Paquet Debian/Ubuntu

`outils/paquet/deb.sh` compile l'arbre git courant (dans `~/.cache/mimas-paquet/build`) et écrit
`~/.cache/mimas-paquet/mimas_<version>_<arch>.deb`.

```bash
outils/paquet/deb.sh                       # compile au besoin et construit le paquet
outils/paquet/deb.sh --propre              # recompile tout
sudo apt install ~/.cache/mimas-paquet/mimas_*.deb
```

- **Contenu** : `/usr/lib/mimas/` (interface `mimas`, cœur `mimas_libretro.so`, `mimas-run`),
  liens dans `/usr/bin`, entrée de menu `mimas.desktop`, icône `mimas.svg` (dessin propre au projet).
  L'interface trouve le cœur à côté de son exécutable réel. Aucun BIOS ni jeu : le BIOS se choisit
  dans les Réglages, les réglages vont dans `~/.config/mimas`.
- **RetroArch** : le cœur est aussi posé pour le RetroArch d'Ubuntu (lien
  `/usr/lib/<multiarch>/libretro/mimas_libretro.so` et fiche `/usr/share/libretro/info/mimas_libretro.info`) :
  il apparaît dans « Charger un cœur » sans autre réglage (`docs/RETROARCH.md`). `Suggests: retroarch`.
- **Version** : `git describe` sur la dernière étiquette `*_official_release`, par exemple
  `2.7.0+git748.ef2190746` ; suffixe `+sale<empreinte>` si `yabause/`, `frontend/` ou `CMakeLists.txt`
  ont des modifications non commitées. Le nombre de commits fait croître la version d'un paquet à l'autre.
- **Dépendances** : `dpkg-shlibdeps` pour les bibliothèques liées (libc, libstdc++, libvulkan1), plus un
  pilote Vulkan (`mesa-vulkan-drivers | vulkan-icd`). SDL3 est lié en statique et ouvre lui-même à
  l'exécution X11, Wayland, PipeWire/PulseAudio/ALSA, udev, D-Bus : ces bibliothèques sont en `Recommends`
  (présentes sur tout bureau Ubuntu). Les dorsaux de SDL retenus sont ceux dont les en-têtes de
  développement étaient installés au moment de la compilation.
- **Machine cible** : le paquet exige la libc de l'Ubuntu qui l'a compilé (ou plus récente) ; la version
  porte donc son nom (`~ubuntu26.04`). Pour les Ubuntu plus anciennes, construire en conteneur :

```bash
outils/paquet/conteneur.sh                 # Ubuntu 22.04 et 24.04 (Docker), ou : outils/paquet/conteneur.sh 22.04
```

  Image `mimas-paquet:<version>` (`conteneur/Dockerfile` : outils, en-têtes des dorsaux de SDL3, et
  en-têtes Vulkan 1.4.304 car `libvulkan-dev` de ces Ubuntu est trop ancien pour le code ; la bibliothèque
  libvulkan1 reste celle du système). Compilations dans `~/.cache/mimas-paquet/build-ubuntu<version>`,
  paquets `mimas_<version>~ubuntu22.04_amd64.deb` (libc ≥ 2.34) et `~ubuntu24.04` (libc ≥ 2.38).
  Vérifié le 15 décembre 2026 : `apt install` réussit dans un conteneur nu de chaque version, et le
  mimas-run de chaque paquet donne la même empreinte que celui compilé sur 26.04 (Panzer Dragoon, 900 images).
