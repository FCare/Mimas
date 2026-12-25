# Binaires de Mimas

Tous compilés le 25 décembre 2026 depuis le même commit de `master` : `ac0e875bf`.
Ils sont suivis par Git LFS : installer `git-lfs` avant de cloner, ou lancer `git lfs pull` ensuite.
Ni BIOS ni jeux : à fournir soi-même.

| Fichier | Usage |
|---|---|
| `linux/mimas`, `linux/mimas_libretro.so` | version autonome Linux x86-64 (Ubuntu 22.04 et plus). Garder les deux fichiers côte à côte, puis lancer `./mimas` |
| `android/mimas.apk` | application Android autonome (arm64, Android 10 et plus) ; voir `docs/ANDROID.md` |
| `retroarch/linux/mimas_libretro.so` | cœur RetroArch pour Linux x86-64 (Ubuntu 22.04 et plus) |
| `retroarch/android/mimas_libretro_android.so` | cœur RetroArch pour Android arm64 |
| `retroarch/mimas_libretro.info` | fiche du cœur, à mettre dans le dossier « Informations sur les cœurs » ; voir `docs/RETROARCH.md` |

## Mettre à jour

Depuis un arbre sans modification, au commit à publier (changer aussi le commit et la date ci-dessus) :

```bash
outils/paquet/conteneur.sh 22.04       # .deb : en extraire usr/lib/mimas/{mimas,mimas_libretro.so} (dpkg-deb -x)
outils/android/construire.sh           # cœur RetroArch Android
outils/android/construire-apk.sh       # APK (clé de signature hors du dépôt)
```
