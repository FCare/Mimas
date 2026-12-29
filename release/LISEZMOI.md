# Binaires de Mimas

Compilés le 27 décembre 2026 depuis le commit `95c022ff7`, sauf `android/mimas.apk` : 29 décembre 2026, `6c419d113`.
Ils sont suivis par Git LFS : installer `git-lfs` avant de cloner, ou lancer `git lfs pull` ensuite.
Ni BIOS ni jeux : à fournir soi-même.

| Fichier | Usage |
|---|---|
| `linux/mimas_amd64.deb` | version autonome, paquet pour Ubuntu 22.04 et plus (x86-64) : `sudo apt install ./mimas_amd64.deb`, puis Mimas dans le menu ou `mimas` ; pose aussi le cœur pour le RetroArch d'Ubuntu |
| `android/mimas.apk` | application Android autonome (arm64, Android 10 et plus) ; voir `docs/ANDROID.md` |
| `retroarch/linux/mimas_libretro.so` | cœur RetroArch pour Linux x86-64 (Ubuntu 22.04 et plus) |
| `retroarch/android/mimas_libretro_android.so` | cœur RetroArch pour Android arm64 |
| `retroarch/mimas_libretro.info` | fiche du cœur, à mettre dans le dossier « Informations sur les cœurs » ; voir `docs/RETROARCH.md` |

## Mettre à jour

Depuis un arbre sans modification, au commit à publier (changer aussi le commit et la date ci-dessus) :

```bash
outils/paquet/conteneur.sh 22.04       # .deb, à copier sous le nom linux/mimas_amd64.deb ; son mimas_libretro.so (dpkg-deb -x) va dans retroarch/linux
outils/android/construire.sh           # cœur RetroArch Android
outils/android/construire-apk.sh       # APK (clé de signature hors du dépôt)
```
