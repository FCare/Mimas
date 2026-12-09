# Mednafen piloté (appuis programmés, captures)

Mednafen 1.32.1 (cœur Saturn) avec un petit correctif (`kak.patch`, dans `src/ss/ss.cpp`) pour obtenir
une image de référence d'une scène de jeu sans manette : des boutons appuyés à des images fixées et des
captures PPM à des images fixées. Sert à trancher un écart de rendu entre Kronos, l'oracle et le VDP2 de
MiSTer simulé (premier usage : sol d'Athlete Kings au départ du 100 m, 7 décembre 2026).

## Construire

```bash
outils/mednafen-ak/construire.sh            # dans ~/.cache/mednafen-ak (clonage, correctif, compilation)
outils/mednafen-ak/construire.sh --dev      # version de développement dans build-dev : traces -ss.dbg_mask
```

Traces de la version de développement : `-ss.dbg_mask cdb` écrit chaque commande du bloc CD et sa réponse
(`[CDB] Command: ...`, `Results: ...`), à comparer à `KRONOS_CD_LOG=1` de Kronos (premier usage :
Shichuu Suimei Pitagraph et Tunnel B1, 9 décembre 2026). Autres masques : `scu`, `smpc`, `vdp1`... (liste
`DBGMask_List` de `src/ss/ss.cpp`).

## Lancer

```bash
M=~/.cache/mednafen-ak
mkdir -p $M/home $M/captures       # MEDNAFEN_HOME : mednafen.cfg avec ss.bios_na_eu / ss.bios_jp vers le BIOS
MEDNAFEN_HOME=$M/home KAK_TAPS="start:700:150:1500,a:1500:100:2000" KAK_SNAP="$M/captures/m:2300:20:3300" \
  SDL_VIDEODRIVER=offscreen $M/build/src/mednafen -sound 0 -video.driver softfb -fps.autoenable 0 \
  -ss.cart none "<jeu>.cue"
```

- `KAK_TAPS` : appuis, séparés par des virgules, `bouton:début:période[:fin]` (numéros d'image comptés depuis
  le démarrage) ; le bouton reste appuyé 4 images à chaque période. Boutons : `start`, `a`, `b`, `c`.
- `KAK_SNAP` : `préfixe:début:pas:fin` ; écrit `<préfixe>.<image>.ppm` toutes les `pas` images de `début` à
  `fin`, puis quitte Mednafen.
- `-ss.cart none` : sans cartouche de sauvegarde (sinon certains jeux demandent où sauvegarder).
- Le disque doit être au format `.cue` + `.bin` (pas de `.zip`).
- En entrelacé, une capture sur deux peut être noire : prendre la voisine.
- Les numéros d'image ne correspondent pas à ceux de Kronos : repérer la scène sur une planche de captures.

Pour Kronos, la même navigation : `kronos-run ... --tap start:700:150 --tap a:1500:100 --screenshot <préfixe>
--screenshot-every 50 --state-out <préfixe> --state-every 250`.
