# Démonstration de la carte MPEG

Un programme Saturn autonome qui joue une vidéo MPEG dans un « jeu » avec la carte Video CD, et
vérifie ce que la carte rapporte. Voir `docs/modernisation/CARTE_MPEG.md`.

```bash
tests/mpeg/lancer.sh [dossier] [--video]   # construit, joue, rapport (et demo.mp4 avec --video)
tests/mpeg/construire.sh [dossier] [durée] # disque seul : <dossier>/mpeg.cue
```

- Piste 1 : `rom/mpeg.c`, lié au socle du banc matériel (`tests/materiel/rom/banc.c` : console de
  texte, bloc de résultats lu par `kronos-run --banc` et `tests/materiel/outils/rapport.py`).
- Piste 2 : flux libre fait par ffmpeg (mire « testsrc » avec compteur, 440 Hz), au format Video CD
  (paquets de 2324 octets, `-target ntsc-vcd`), en secteurs mode 2 forme 2, sous-mode vidéo (62H)
  ou son (64H) ; derniers secteurs vidéo et son marqués EOR.
- Le programme : reconnaît la carte (Get Hardware Info, E0H, E1H), la met en route (93H), règle le
  mode et les fenêtres, branche les secteurs vidéo et son sur les partitions 0 et 1, les connecte
  (9AH), affiche la vidéo par l'écran externe du VDP2 sous le texte de NBG0, fait glisser la fenêtre,
  la réduit, puis fait un fondu ; enfin il vérifie les drapeaux d'interruption, les états, la taille
  de l'image et l'arrêt en fin de flux, et relève compteur, code temporel et PTS.
- Attendus : guide Sega « CD communication I/F (MPEG part) ». Non mesuré sur console : marqué
  PROVISOIRE ou relevé.
- Sur console : graver `mpeg.cue` (carte branchée) ; le programme affiche ses verdicts à l'écran.
