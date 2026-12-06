---
name: dynarec-sh2
description: Reprendre ou modifier le recompilateur dynamique SH-2 de Kronos (x86-64 et ARM64) : où lire, comment il reste exact par rapport à l'interpréteur, comment le vérifier (banc, traces de jeux, ARM64 sous qemu) et le mesurer.
---

# Lire d'abord

1. `docs/modernisation/SH2_DYNAREC.md` : principe (couche au-dessus de l'interpréteur),
   règles d'exactitude, organisation du code, résultats, limites et suite.
   `docs/modernisation/ORDONNANCEUR.md` : quantum d'entrelacement (jusqu'au prochain
   événement, 128 cycles au plus), boucles d'attente, analyses d'Astal et de Mass
   Destruction, outils de trace (`KRONOS_WATCH`, `KRONOS_DUMP_HWRAM`, `KRONOS_STEP`).
2. `docs/modernisation/SH2_INTERPRETEUR.md` : table du code décodé, crochets, tranches.
3. `tests/sh2/LISEZMOI.md` : le banc (la référence est le manuel Hitachi SH7604, lui seul).

Le dynarec est le cœur SH-2 par défaut depuis le 4 décembre 2026 (décision de Francois) ;
`KRONOS_SH2=interp` choisit l'interpréteur, qui reste la référence de comparaison.

# Règle

Le dynarec doit laisser la machine dans l'état exact que l'interpréteur laisserait :
registres, cycles, ordre et arguments des accès mémoire, crochets de `cacheCode`. Toute
différence d'empreinte ou de trace est un défaut du dynarec, jamais une « amélioration ».
On ne compare qu'à l'interpréteur (lui-même vérifié contre le manuel), pas à un autre
émulateur.

Pour traduire une instruction de plus : suivre son gestionnaire de `sh2_opcodes.c` ligne à
ligne (ordre des lectures et écritures, moment où les cycles sont ajoutés, `SH2next`),
l'ajouter dans `body()` de `sh2dyn.c` avec les primitives `be_*`, et si une primitive
manque, l'écrire dans les deux émetteurs (`sh2dyn_x64.h`, `sh2dyn_a64.h`). Dans le doute,
laisser l'instruction à son gestionnaire (`K_SEQ` ou `K_END` dans `kindOf`).

# Vérifier (du plus rapide au plus long)

```bash
tests/sh2/lancer.sh .                                   # 1 min 30 : interpréteur + dynarec (deux modes), trois empreintes identiques à la référence
frontend/test/sh2-dynarec.sh "Virtua Fighter 2 (USA)" 3000   # traces par image interpréteur / dynarec identiques, et temps SH-2+SCU
tests/sh2/arm64.sh                                      # banc sur ARM64 sous qemu (Docker), NDK=~/Android/android-ndk-r27c pour le clang d'Android
```

- Jeux à passer : Virtua Fighter 2, Sega Rally Championship, Burning Rangers (les deux
  derniers chargent l'esclave), puis les huit jeux de `frontend/test/reference.sh` sur
  6000 images (boucle sur `sh2-dynarec.sh`).
- Les scripts de jeux prennent un emplacement de campagne par kronos-run (`kronos-verrou`,
  source `outils/kronos-verrou`, 16 emplacements partagés entre les fils) ; tout lancement à
  la main de `kronos-run` doit en prendre un aussi (`kronos-verrou kronos-run ...`).
- Après un changement du traducteur, glisser exprès une erreur (un cycle, un opérande) et
  vérifier que le banc ou les traces la voient, puis la retirer.
- `KRONOS_SH2DYN_STATS=1` : compteurs à l'arrêt. Beaucoup de blocs « tués » ou de purges =
  code auto-modifié ou zone de code pleine, à regarder.
- Compilation avec `-DSH2DYN_PROFILE` (x86-64) : temps passé en code natif et dans les
  accès mémoire, `KRONOS_SH2DYN_NUL=1` pour le coût de la boucle hors SH-2. L'instrument
  coûte plus cher que ce qu'il mesure : ne lire que les ordres de grandeur.

- Beaucoup d'« instructions interprétées » avec le cache émulé : regarder si le code décodé
  est oublié trop souvent (`SH2KronosCodeLineChanged`). Il ne doit l'être que pour une voie
  qui peut différer de la mémoire (`cacheKept`, `CACHE_SH2.md`) ; vérifier toute
  optimisation de ce côté par l'égalité des traces de l'interpréteur avant et après.
- Le raccourci des boucles d'attente (`SH2DynWait`) compare tout l'état qui change le temps
  d'un tour : registres, ratés de cache, quart de cycle, écriture en cours sur le bus et dans
  le tampon du SCU (`busUntil`, `scuUntil`). Un nouvel état de temps s'ajoute là.

# Mesurer

Temps « SH-2+SCU » de `KRONOS_TIMING=1` (donné par `sh2-dynarec.sh`), machine calme
(`uptime`), minimum de trois passes. `perf` est interdit sur cette machine et
l'échantillonneur `frontend/test/profil` ne voit pas le code produit.

# Finir

Mettre à jour `SH2_DYNAREC.md` (résultats, limites) et `ETAT.md`. Commit local, jamais de push sans demande.
