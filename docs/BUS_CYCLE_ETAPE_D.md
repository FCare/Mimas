# Bus au cycle et étape D de l'ordonnanceur (branche `bus-cycle-exact`)

Demande (6 décembre 2026) : étape 5 « bus au cycle » (attentes des bus A et B, latence des
cibles du bus B, durée des DMA de la SCU et du DMAC, arrêt du SH-2 pendant un DMA), arbitrage du
bus entre les deux SH-2, la SCU et le DMAC, étape D de l'ordonnanceur (deux SH-2 exacts avec une
référence à un cycle comme oracle), boucles d'attente non reconnues et vitesse du recompilateur
avec le cache émulé. Sources : MiSTer (cœur simulé par Verilator) d'abord, Mednafen ensuite, la
documentation Sega corrigée ; chaque valeur porte sa source en commentaire dans le code.

Rien n'est fusionné dans `modernisation` ni poussé.

## Ce qui est fait

### Mode exact de l'ordonnanceur (`KRONOS_SCHED=exact`)

- **Référence** : `KRONOS_STEP=1 KRONOS_SIGNAL=0`, entrelacement à un cycle : à chaque tour, le
  maître puis l'esclave exécutent l'instruction qui commence à cet instant, puis la SCU avance d'un
  cycle. Les instructions sont donc exécutées dans l'ordre de leur instant de départ (maître
  d'abord à égalité), la SCU avancée jusqu'à cet instant.
- **Mode exact** (`sh2RunSpanExact`, `yabause.c`) : le SH-2 dont l'instruction suivante commence le
  plus tôt exécute d'un coup toutes ses instructions qui commencent avant l'instant de l'autre
  (« rendez-vous » : fenêtre bornée par l'autre processeur, `+1` pour le maître) et avant le
  prochain changement de la SCU qu'il pourrait voir (`ScuNextEvent`, `scu.c` : fin de DMA,
  minuterie 1, DSP en marche). Une fenêtre s'arrête aussi après l'instruction qui rend une
  interruption présente, écrit un registre interne du SH-2 ou écrit derrière la SCU (DMA lancé,
  masque d'interruption, périphérique) : `g_exact_break`, `SH2ExactBreak`.
- La première version laissée par la session précédente divergeait à l'image 139 de Virtua
  Fighter 2 : une écriture de `DxEN` lançait un DMA dont la fin n'était pas dans la borne calculée
  avant. Correction : toute écriture derrière la SCU ferme la fenêtre (`SH2BusWrite`).
- Avec le bus partagé, les minuteries internes (FRT, WDT) lues en cours d'instruction sont amenées
  à l'instant de l'accès (`SH2TimersCatchUp`), dans la référence comme dans le mode exact : la
  fenêtre peut alors passer par le recompilateur, qui ne tient pas `timersEnd` instruction par
  instruction. Le recompilateur s'arrête comme l'interpréteur sur `g_exact_break`
  (`SH2ExactBreak` lève son `exitFlag`) ; ses lectures directes de la RAM haute sont coupées
  (`SH2DynMem.hwKey`), pour que chaque accès passe par le bus partagé. `KRONOS_SCHED_INTERP=1`
  garde l'interpréteur.

Choix motivé (rendez-vous plutôt que spéculation) : avec l'arbitrage du bus modélisé, deux accès
externes des deux processeurs se gênent ; une fenêtre spéculative serait défaite dès que les deux
sortent sur le bus, ce qui arrive toutes les quelques instructions (défauts de cache, écritures,
qui traversent toujours le cache). Une avance « privée » (succès de cache seulement) au-delà de
l'instant de l'autre demanderait encore un retour arrière quand l'autre processeur lève une
interruption chez le premier (capture d'entrée du FRT, registres de la SCU). Mesure : voir
« Longueur des fenêtres » plus bas.

### Bus partagé (`g_bus_arb`, mode exact et référence)

Banc `outils/temps-sh7604/scu/banc_2sh.sv` (`lancer_2sh.sh`, `prog_2sh.S`) : les deux SH7604 et la
SCU de MiSTer câblés comme dans `Saturn.sv`, arbitrage de `DCC.sv` (le maître tient le bus,
l'esclave le demande par BREQ, la SCU passe après l'esclave). 256 accès en RAM haute sans cache,
code en cache :

| Essai | maître | esclave |
|---|---|---|
| maître seul, lectures | 9,12 cycles par accès | – |
| esclave seul, lectures | – | 10,73 |
| maître seul, écritures | 4,20 | – |
| esclave seul, écritures | – | 5,88 |
| les deux, lectures enchaînées | 21,3 | 13,1 |
| les deux, écritures | 9,76 | 9,18 |
| lectures du maître, écritures de l'esclave | 19,31 | 8,06 |
| lectures, l'esclave avec 1 à 6 NOP entre deux lectures | 17,0 à 18,0 | 18,7 à 20,4 |

Modèle (`SH2BusClaim`, `sh2core.c`) : un accès de l'esclave coûte 1,6 cycle de plus (6 quarts en
lecture, 7 en écriture), le bus est servi dans l'ordre des demandes, sans coût de passage (les
alternances valent la somme des deux accès à 0,5 cycle près). Le DMAC du SH-2 prend le bus pour
chaque unité (`dmacReserve`). **Écart connu** : quand l'esclave enchaîne des accès sans instruction
entre eux, MiSTer lui laisse le bus (lignes 5 et 7 du tableau) ; ici les deux alternent. Le
reproduire demanderait de savoir, quand le maître demande le bus, si l'instruction suivante de
l'esclave y accède aussitôt.

Le mode par défaut (quantum) n'exécute pas les accès dans l'ordre du temps et garde le modèle par
processeur : aucun changement pour lui.

### VRAM du VDP2 vue du bus B (mode exact)

Banc `outils/temps-sh7604/bbus` (`lancer_bbus.sh`) : le VDP2 de MiSTer seul, son bus B piloté comme
la SCU le pilote (`SCU.sv`, états `BBUS_*`), VRAM servie comme `sdram1.sv`. Mesure : cycles entre
la demande (REQ) et le prêt (RDY) d'une lecture lancée à chaque position de la ligne, pour neuf
réglages (`bbus.cpp`). Résultats :

- VRAM libre : `10 - p` cycles (p : phase de la demande dans le point) ;
- pendant la lecture des plans, chaque créneau pris coûte 4 cycles ; tous pris : jusqu'à 1306 ;
- banc séparé (RAMCTL) : un code F interdit le créneau, il faut deux créneaux libres de suite.

Le modèle (`Vdp2VramReadWait`, `vdp2.c` ; même calcul en Python dans `bbus/modele.py`) redonne
les 1980 mesures. Mednafen n'ajoute qu'une pénalité moyenne au DMA : MiSTer est retenu.
Repère de temps : l'interruption de début de retour de ligne de Kronos (1164 cycles après le début
de la ligne) tombe au point 323 de MiSTer.

### SCSP vu du bus B (mode exact)

D'après `SCSP.sv` (lu, pas simulé) : un accès mémoire par créneau de quatre fronts de l'horloge du
SCSP, RDY six fronts après le début du créneau ; écriture faite au créneau suivant
(`scspSlotWait`, `sh2core.c`). Mednafen : durées fixes (lecture 24, écriture 13 à 17).

### VDP1

`VDP1.sv` sert le processeur avant le tracé (`VS_IDLE`) ; Mednafen fait de même (c'est le tracé
qui ralentit). Pas d'attente ajoutée.

### Autres valeurs mesurées

- Lecture d'instruction en RAM basse, cache éteint : 34 quarts (`prog.S`, troisième tour : 16 NOP
  en 151 cycles).
- Mode indirect de la SCU (`prog_dma.S`, essais 60 à 62) : table lue en 11 cycles sur le bus C, 13
  de remise en route entre deux entrées.

## Tests

(à compléter)

## Vitesse

(à compléter)

## Reste à faire

- Esclave qui garde le bus sur des accès enchaînés (écart au banc à deux SH-2).
- Créneaux de la VRAM du VDP2 pour le DMA de la SCU (écritures par la file du VDP2 : le pilote du
  banc laisse RDY haut sur certaines phases d'écriture, non résolu) ; haute résolution ; RBG1.
- SCSP simulé (neuf mémoires d'Altera à remplacer) ; créneaux pris par les voix et le DSP.
- Mode rafale du bus A, écriture en CS2 (Mednafen, aucun jeu connu).
- Tampon d'écriture de la SCU partagé entre les deux SH-2.
