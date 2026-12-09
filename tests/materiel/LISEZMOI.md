# Banc de test matériel

Un programme Saturn autonome (`rom/`), lancé dans Kronos depuis un disque de test, qui exerce
une à une les capacités documentées de la machine et compare chaque résultat à ce que la
documentation de Sega annonce. On ne cherche plus les défauts en lançant des jeux : on
parcourt la doc. Le plan complet est dans `COUVERTURE.md`.

Le SH-2 a son propre banc (`tests/sh2`), qui n'a pas besoin de l'émulateur entier.

## Lancer

```bash
tests/materiel/lancer.sh                 # construit le disque, le lance (2 min 30), compare à la référence
tests/materiel/lancer.sh --enregistrer   # après une correction voulue de l'émulateur
tests/materiel/lancer.sh --tout [--enregistrer]   # passes NTSC et PAL en parallèle (2 min 30), deux emplacements de kronos-verrou
tests/materiel/lancer.sh <copie>         # sur une autre copie des sources (elle doit avoir kronos-run --banc)
BANC_SANS_CACHE=1 tests/materiel/lancer.sh   # rejouer même si ces binaires ont déjà passé ce banc
tests/materiel/durees.sh [copie]         # durées du multiplieur et du diviseur seules, dans les quatre réglages du SH-2 (passe partielle)
```

Comme pour le banc SH-2, `lancer.sh` ne réussit pas sur « zéro écart » mais sur « rien n'a
changé » : les résultats doivent être ceux de `reference/resultats-<rendu>.tsv`, où figurent
les écarts connus de Kronos. Le rapport complet est écrit dans
`banc-materiel-build/<copie>/rapport-<rendu>.txt` ; pour chaque écart sur le tampon d'image il
montre la zone attendue et la zone obtenue côte à côte.

Il faut :

- un compilateur croisé `sh-elf-gcc`. Aucun n'est installé par le système ; celui du poste de
  Francois est dans `~/workspace/kronos-deps/sh-elf/install` et se reconstruit par
  `~/workspace/kronos-deps/sh-elf/construire.sh` (binutils 2.43.1 et gcc 14.2, C seul, 10 min,
  sans sudo). Variable `SH_ELF` pour un autre préfixe ;
- `xorriso` ;
- les blocs de démarrage de Sega (code de sécurité et codes de zone, exigés par le BIOS dans
  la zone système du disque). Ils ne sont pas dans le dépôt : `construire.sh` les prend dans
  une copie locale de libyaul (`~/workspace/libyaul/libyaul/ip/blobs`, variable `BLOBS`) ;
- le BIOS (variable `BIOS`).

Le disque obtenu (`banc-materiel-build/<copie>/banc.iso`) est un disque Saturn ordinaire : il
démarre aussi sur une vraie console ou sur MiSTer, et affiche à l'écran les sections, les
écarts en rouge et le décompte. C'est le moyen prévu pour confirmer les attendus sur le
matériel.

## Comment un test rend son verdict

Le programme tient un bloc de résultats en mémoire de travail (0x06080000, format dans
`rom/banc.h`) : une entrée par vérification, avec son nom, la section du manuel, la valeur
attendue et la valeur obtenue. `kronos-run --banc <préfixe>` surveille ce bloc, s'arrête
quand le programme a fini et écrit `<préfixe>.bin` ; `outils/rapport.py` le met en forme.
Pour cela le cœur expose la mémoire de travail haute par `retro_get_memory_data`.

Trois sortes de vérification :

1. **Valeur** : un registre ou une case mémoire relue par le programme (`bm_verifie`).
2. **Zone du tampon d'image du VDP1** : le programme trace, relit le tampon de tracé et le
   compare point par point à un modèle calculé d'après le manuel (`vdp1.c`). Le résultat est
   le nombre de points en écart.
3. **Scène** (sortie du VDP2, non relisible par le programme) : `rom/scenes.c` affiche une
   scène, calcule lui-même l'image attendue point par point d'après le manuel et la range par
   plages en mémoire, puis signale la scène (`bm_scene`). `kronos-run` écrit la capture
   (`.scene-N.ppm`) et l'image attendue (`.scene-N.att`) ; `outils/rapport.py --scenes` les
   compare sur les 5 bits de chaque composante et écrit l'image des écarts
   (`.scene-N.ecarts.ppm`). Le modèle reste ainsi dans le test, à côté de la référence au
   manuel ; l'hôte ne sait rien de la Saturn.

4. **Scène à modèle** (plans à contenu, `rom/plans.c`) : le programme ne calcule plus l'image.
   Il range en mémoire de travail basse l'état complet de la scène : les registres du VDP2
   tels qu'il les a écrits, la CRAM et la VRAM relues, le tampon de sprites présenté.
   `kronos-run` l'écrit (`.scene-N.etat`) et `modele/vdp2ref.c`, modèle de référence écrit
   d'après le manuel, rend l'image attendue (`.scene-N.modele.ppm`). Le modèle refuse tout
   réglage qu'il ne connaît pas plutôt que de rendre une image fausse. Le contenu des scènes
   est tiré au hasard, pour qu'une erreur d'adressage ne passe pas inaperçue.

## Règles d'écriture d'un test

- La doc de Sega fait foi, **dans sa version corrigée** pour le VDP1 et le VDP2 (« Kronos Team
  Fixes » v1.0 de Fafling et Benjamin Siskoo, fil segaxtreme 25072) :
  `~/workspace/saturnVulkan-refs/sega-docs/corrigee`. Les autres manuels (SCU, SMPC, SCSP,
  CD) n'ont pas de version corrigée : traductions d'origine de techdocs.exodusemulator.com,
  dans `~/workspace/saturnVulkan-refs/sega-docs`. Les numéros de section sont les mêmes dans
  les deux versions. `outils/doc_pages_diff.py` montre ce que la version corrigée change sur
  une page : à consulter avant d'écrire un attendu sur une page marquée KTF.
  Chaque vérification porte la section du manuel (`bm_ref`).
- Décision de Francois (5 décembre 2026) : les sources de vérité sont la doc Sega (corrigée),
  Mednafen (`src/ss`) et le code du cœur MiSTer Saturn. Les mesures sur console sont réservées,
  bien plus tard, aux bugs les plus difficiles. Ordre quand elles divergent (Francois, 5 décembre,
  07 h 21) : le cœur MiSTer d'abord, puis Mednafen, puis la doc ; si MiSTer et Mednafen sont
  d'accord, ils l'emportent sur la doc. Ce que dit
  chaque source est noté dans `MISTER.md`.
- Les tickets de FCare/Kronos sont une source de cas, pas de vérité : une règle tirée d'un
  ticket est vérifiée dans le manuel, et la vérification porte le numéro du ticket.
- Ne vérifier que ce que le manuel fixe sans ambiguïté. Quand il ne décrit pas un détail
  (échantillonnage d'une texture agrandie, tracé d'une oblique quelconque), choisir une figure
  qui ne dépend pas de ce détail (texture unie, figure alignée sur les axes).
- Un attendu qui reste une lecture personnelle porte `bm_provisoire()` : il est rapporté
  « provisoire » jusqu'à confirmation sur MiSTer ou sur console.
- Quand le manuel ne dit rien, `bm_releve` enregistre la valeur sans verdict.
- Le programme ne dépend d'aucune bibliothèque : il initialise lui-même ce dont il se sert.

## Fichiers

| Fichier | Rôle |
|---|---|
| `COUVERTURE.md` | plan de couverture : ce qui est testé, ce qui reste, par quelle méthode |
| `ECARTS.md` | écarts de Kronos relevés par le banc |
| `MISTER.md` | ce que le code du cœur MiSTer dit sur chaque point en écart |
| `TICKETS.md` | suivi des tickets de FCare/Kronos : couverts, à écrire, hors de portée |
| `rom/banc.h`, `rom/banc.c` | socle : affichage de texte, bloc de résultats, enchaînement des tranches |
| `rom/vdp1.c` | tranche VDP1 : tampon de tracé relu, valeurs limites |
| `rom/plans.c` | scènes à modèle : plans NBG à contenu aléatoire, tous formats |
| `modele/vdp2ref.c` | modèle de référence du VDP2 sur l'hôte (rend l'image attendue à partir de l'état d'une scène) |
| `rom/scenes.c` | scènes : fenêtres du VDP2, sprites du VDP1 dans le VDP2, priorités, décalages, calcul de couleur |
| `rom/sh2_durees.c`, `.S`, `.inc` | durées du multiplieur et du diviseur, cache allumé, au FRT ; suites partagées avec `outils/temps-sh7604/prog_durees.S` (attendus du SH7604 de MiSTer) ; section jouée en dernier |
| `rom/crt0.s`, `rom/lien.ld` | démarrage et édition de liens (chargement en 0x06004000) |
| `ip/ip.s` | zone système du disque |
| `construire.sh`, `lancer.sh` | construction du disque, lancement et comparaison |
| `outils/rapport.py` | lecture du bloc de résultats, comparaison des scènes |
| `outils/tickets_yss.py` | tire les réglages de fenêtres des sauvegardes d'état jointes aux tickets et écrit `rom/tickets.h` |
| `outils/lignes_sources.py` | tri d'un écart de scène à modèle : lignes et colonnes du plan réellement affichées |
| `outils/doc_pages_diff.py` | différences entre la doc d'origine et la doc corrigée, page par page |
| `rom/tickets.h` | réglages de fenêtres relevés dans les tickets (fichier produit) |
| `reference/` | résultats enregistrés, par rendu |

## Modèle du tracé du VDP1

Les scènes `V1 ...` (tracé quelconque) ont pour attendu le VDP1 du cœur MiSTer Saturn simulé par
Verilator : `modele/vdp1_mister/construire.sh` (appelé par `construire.sh`) adapte une copie de
`rtl/Saturn/VDP1` (variable `MISTER`, par défaut `~/workspace/saturnVulkan-refs/Saturn_MiSTer/...`,
non commitée) et la compile dans l'image Docker `kronos-verilator` (Debian, paquet verilator),
construite au besoin. Le binaire `vdp1ref` tourne ensuite sur l'hôte. Sans Docker ou sans la copie du
cœur, ces scènes sont rapportées « modèle du VDP1 absent ».

## Simulation du VDP2 de MiSTer

`modele/vdp2_mister/construire.sh` (appelé par `construire.sh`) construit `vdp2sim` : le VDP2 et le VDP1
du cœur MiSTer simulés ensemble par Verilator, à partir d'un état de scène « KBE1 ». Une scène marquée
« SIM2 » (`sc_modele_sim`) prend son attendu de cette simulation au lieu de `vdp2ref`. Variable
`MISTER_SATURN` : copie de `rtl/Saturn` du cœur.

## Passe PAL

`construire.sh` produit aussi `banc-pal.iso`, même programme en zone E : Kronos et le BIOS démarrent en PAL.
`lancer.sh --pal` le fait tourner (référence `reference/resultats-vulkan-pal.tsv`) ; les scènes
en 256 lignes et les comptes de lignes PAL ne s'y exécutent que si TVSTAT dit PAL.

Une ligne de référence terminée par `~` est une scène instable (Kronos n'y rend pas deux fois la même
image, voir `ECARTS.md`) : seul son statut est comparé, et `--enregistrer` garde ce marqueur. Avec
`~*`, même le statut est ignoré (minuteries du SCSP, dont le verdict change d'un lancement à l'autre).

## SMPC

`rom/smpc.c` joue les scripts de `rom/smpc_scripts.h` sur le SMPC. Leurs attendus viennent du SMPC du
cœur MiSTer simulé (`modele/smpc_mister/construire.sh`, Docker et copie du cœur, variable MISTER) : le
microcontrôleur HMCS400 y exécute le vrai programme du SMPC, et la simulation écrit `smpc_attendus.h`
dans le dossier de sortie avant la compilation du disque. Sans Docker, la section SMPC est sautée.

## Cache des attendus

Les attendus des modèles (vdp2ref, simulations du VDP1 et du VDP2 de MiSTer) sont rangés dans
`~/.cache/kronos-banc-attendus` (variable BANC_CACHE), commun à toutes les copies du dépôt, sous l'empreinte du modèle et de l'état de la scène : ils
ne se recalculent que si la scène ou le modèle changent. Une passe ne fait alors plus tourner que
l'émulateur et la comparaison. Le dossier peut être effacé sans risque.

Le disque de test est une image CUE (`banc.cue`, `banc-pal.cue`) : piste 1 = l'ISO portée à 4096
secteurs, piste 2 = 8 secteurs en mode 2 aux sous-en-têtes connus (`piste2.bin`), pour le bloc CD.
