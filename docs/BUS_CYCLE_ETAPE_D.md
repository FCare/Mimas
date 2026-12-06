# Bus au cycle et étape D de l'ordonnanceur (branche `bus-cycle-exact`)

Demande (6 décembre 2026) : étape 5 « bus au cycle » (attentes des bus A et B, latence des
cibles du bus B, durée des DMA de la SCU et du DMAC, arrêt du SH-2 pendant un DMA), arbitrage du
bus entre les deux SH-2, la SCU et le DMAC, étape D de l'ordonnanceur (deux SH-2 exacts avec une
référence à un cycle comme oracle), boucles d'attente non reconnues et vitesse du recompilateur
avec le cache émulé. Sources : voir le tableau ci-dessous (règle du 6 décembre au soir) ; chaque valeur porte sa
source en commentaire dans le code.

Rien n'est fusionné dans `modernisation` ni poussé.

## Sources : valeur, manuel, MiSTer, Mednafen, choix

Règle de Francois (6 décembre 2026, soir) : le manuel (doc Saturn corrigée ; SH7604 pour le SH-2)
est la référence ; s'il n'est pas clair, MiSTer ; s'il est clair mais que MiSTer et Mednafen sont
précisément d'accord contre lui, MiSTer et Mednafen. MiSTer seul ne l'emporte plus sur un manuel
clair. Les manuels lus : `saturnVulkan-refs/sega-docs` (SCU ST-097-R5, SCSP ST-077-R2, VDP2 corrigé
ST-058-R2 v1.0) et `sh7604-docs`.

| Valeur | Manuel | MiSTer | Mednafen | Choix |
|---|---|---|---|---|
| Priorité des niveaux de DMA de la SCU | clair : niveau 2 le plus haut ; un niveau plus haut interrompt le plus bas (DxBK), qui reprend ensuite (3.2, figure 3.15) | un seul moteur, ordre 0, 1, 2, jamais d'interruption | comme le manuel (UpdateDMA du niveau 2 au 0) | **manuel** (changé ici ; MiSTer avait été retenu avant). Interruption à la fin de l'unité, reprise au coût SCU_DMA_NEXT : PROVISOIRE |
| Durée des DMA de la SCU par bus | pas de chiffres (chronogrammes non exploitables) | mesuré (prog_dma.S) | bus B et lecture du bus A identiques à MiSTer ; écriture du bus A 5 + attentes (MiSTer 4), CD 8 par mot (MiSTer 10) | MiSTer (manuel pas clair) |
| Attentes du bus A selon ASR0 | sens des bits clair (attentes, précharge après lecture A0RPC bit 29, après écriture A0WPC bit 30), cycles de base non chiffrés | 5 + attentes (+ précharge) en lecture, 4 + … en écriture | lecture identique, écriture 5 + … | MiSTer pour l'écriture (manuel pas clair) ; bits pris comme le manuel |
| VRAM du VDP2 : créneaux du processeur | clair : banc non séparé, le processeur accède aux créneaux E ou F, et aux codes d'un plan non affiché ; banc séparé, E dans les deux bancs et la commande d'avant « sans accès » ; sinon il attend | même règle, mesurée créneau par créneau ; un créneau F d'avant est permis (VA_PIPE[1].AxNA) | pénalité moyenne de 0 à 4 cycles, DMA seulement | **manuel**, chronologie de MiSTer (le manuel ne donne pas les points) ; le créneau « F avant E » corrigé ici selon le manuel |
| VRAM du VDP2 : latence d'une lecture libre | non chiffrée | 10 - p cycles | 20 cycles fixes (accès du SH-2) | MiSTer |
| Mémoire du SCSP vue de la SCU | clair : 128 créneaux par échantillon (4 fronts), priorité son/DSP > rafraîchissement > DMA > SCU > 68000 ; deux créneaux de rafraîchissement par échantillon | même structure (SCSP.sv) | durée fixe (lecture 24, écriture 13 à 17) | manuel et MiSTer d'accord ; voix, DSP et rafraîchissement non pris en compte : À FAIRE |
| Arbitrage du bus entre les deux SH-2 | clair sur le principe (SH7604, 7.10 : l'esclave demande, le maître rend le bus à la fin de son cycle), pas de durée exploitable | mesuré (banc_2sh) : esclave +1,6 cycle par accès ; l'esclave garde le bus sur des accès enchaînés | non modélisé (chaque SH-2 a son temps) | MiSTer (le manuel ne contredit pas) |
| DMAC du SH-2 : durée d'une unité | chronogrammes (section 9), pas de cycles par cas | mesuré (essais 50 à 57) | BSC_BusRead puis BSC_BusWrite | MiSTer |
| VDP1 : le processeur pendant le tracé | le tracé ralentit quand le processeur accède | le processeur passe d'abord (VS_IDLE) | le tracé ralentit (CheckDrawSlowdown) | les trois d'accord : pas d'attente du processeur |
| Lecture d'instruction en RAM basse, table du mode indirect | non chiffrées | mesurées | – | MiSTer |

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

Divergences trouvées en validant (outil : `KRONOS_ITRACE=<fichier> KRONOS_ITRACE_FRAME=<image>`,
une ligne par instruction de l'interpréteur ; on compare la référence et le mode exact sur
l'image où les traces par image divergent) :

- **Burning Rangers, image 344** : le jeu scrute le PC du DSP de la SCU (`PPAF`, 0x25FE0080) ; la
  SCU avancée par morceaux ne redonnait pas le pas du DSP au cycle près (demi-cycle laissé par une
  tranche qui contient l'arrêt du programme, `ScuDspRun`, corrigé ; et avance par morceaux pendant
  que le DSP tourne). Le mode exact avance maintenant la SCU cycle par cycle tant que le DSP
  tourne (`scuAdvanceTo`), comme la référence.
- **Sega Rally, image 684** : le maître démasque HBLANK-IN (`IMS`) ; l'esclave reçoit aussi cette
  interruption (`ScuTestAllInterrupt`) et la prenait une instruction trop tôt, parce que la
  réévaluation demandée par l'écriture se faisait au début du morceau suivant de la SCU. Elle a
  maintenant lieu au pas qui commence à l'instant de l'accès (`ScuCpuEvaluate`, `scuEvalAt`, avec le
  bus partagé seulement : référence et mode exact), et les fenêtres sont bornées juste après
  (`ScuNextEvent`). `scuEvalAt` est dans la sauvegarde (section SCU).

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

### Boucles d'attente et recompilateur

- L'esclave d'Astal attend dans `0x060B7B40 : MOV.L @R13,R2 ; MOV.L @R2,R0 ; TST R0,R0 ; BT 7B7A`,
  `7B7A : BRA 7B40 ; NOP` (relevé dans la RAM haute à l'image 1400). Ce n'est pas une boucle sur
  FRC (FRC n'est remis à zéro puis relu qu'autour d'une commande, pour en mesurer la durée) ; elle
  n'était pas reconnue parce qu'elle se ferme hors du bloc. `SH2DynWait` la reconnaît maintenant
  (branchement vers un bloc « BRA début ; NOP »). Astal, 2400 images : 31,2 puis 82,6 millions de
  tours sautés, traces identiques avant et après, et identiques à l'interpréteur.
- Cache émulé : une lecture de donnée qui trouve sa ligne est servie par `SH2CacheReadFast`
  (sans l'aiguillage de `SH2MappedMemoryRead*`). `KRONOS_SH2DYN_NOFAST=1` pour comparer.

## Tests

- `tests/sh2/lancer.sh` : empreinte de référence inchangée, recompilateur identique à l'interpréteur
  (après chaque changement du SH-2).
- `tests/scu/lancer.sh` : aucun écart.
- `outils/temps-sh7604/bbus/verifie.c` : le code de Kronos (`vdp2bus.inc`) redonne les 1980 mesures
  du VDP2 de MiSTer.
- Mode exact contre référence à un cycle (`frontend/test/sched-exact.sh`, traces des deux SH-2 et
  des RAM de travail à chaque image) : voir le tableau de vitesse.
- Sauvegardes d'état (`frontend/test/savestate.sh`, Sega Rally, 600 + 200 images) : mode par défaut,
  recompilateur et interpréteur : identique (suite et aller-retour) ; mode exact (recompilateur et interpréteur) : identique.
- Banc matériel (`tests/materiel/lancer.sh`) : 1384 vérifications, 1272 conformes : aucune vérification ne passe de conforme à écart par rapport
  à la référence enregistrée ; 31 passent d'écart à conforme (DIVU 64 bits, SMPC, CRAM en mode 0,
  code de fin VDP1 : la référence du worktree date d'avant des corrections de `modernisation`).
  La référence n'est pas réenregistrée ici.
- Huit jeux (Sega Rally, Virtua Fighter 2, Burning Rangers, Astal, Mass Destruction, Doom, Quake,
  Grandia), mode par défaut, 3000 images, avant (d75bd894e, base de la branche) et après : mêmes
  scènes aux images 1500 et 3000 (planche regardée) ; les traces diffèrent par des décalages dans
  le temps (durées des DMA de la SCU, attentes du bus A, mode indirect, lecture en RAM basse).

## Vitesse

Temps « SH-2+SCU » (`KRONOS_TIMING=1`), machine partagée avec d'autres fils (chiffres à ±10 %) :

| Jeu, images | référence à 1 cycle | mode exact | traces | quantum (défaut) |
|---|---|---|---|---|
| Virtua Fighter 2, 600 | 6,79 s | 1,92 s | identiques (revérifié après les derniers changements : 8,70 / 3,54 s) | – |
| Astal, 1500 | 22,91 s | 19,01 s | identiques (revérifié : 26,17 / 15,27 s) | – |
| Sega Rally, 1200 | 24,6 s | 12,5 s | identiques jusqu'à l'image 1174 | 4,4 s |
| Burning Rangers, 1500 | 29,5 s | 25,5 s | identiques jusqu'à l'image 885 | – |

Troisième cause, trouvée après la fusion (Sega Rally, image 1177 ; Burning Rangers, image 884) :
une écriture d'un SH-2 vers la capture d'entrée du FRT de l'autre (0x21000000 / 0x21800000)
allongeait de 10 cycles la tranche de celui qui écrit (réglage ancien de Kronos, pour Scorcher). La
tranche du mode exact étant plus longue que celle de la référence, le maître exécutait une
instruction de plus avant l'esclave et prenait le bus avant lui. Avec le bus partagé, plus
d'allongement : l'ordre reste celui des instants de départ. Outils : `KRONOS_ETRACE=image:de:à`
(décisions du mode exact) et `KRONOS_BTRACE` (prises du bus). Après correction, Sega Rally et
Burning Rangers (1500 images) sont identiques à la référence (24,2 s contre 37,5 s, et 29,8 s
contre 41,1 s).

Mode par défaut, huit jeux, 3000 images, somme des temps SH-2+SCU : 111,7 s avant, 114,7 s après
(dans le bruit de la machine chargée). Chemin court des succès de cache (`SH2CacheReadFast`), Sega Rally, 1500 images, deux passes :
SH-2+SCU 9,45 et 10,01 s sans, 7,41 et 5,76 s avec (25 à 40 % de moins ; machine bruitée),
traces du recompilateur identiques à celles de l'interpréteur (Astal, 2400 images).

### Longueur des fenêtres (`KRONOS_SCHED_STATS=1`)

Sega Rally, 1200 images : le maître exécute 76 millions de fenêtres de 7,5 cycles en moyenne,
l'esclave 73 millions de 3,7 cycles : quand les deux processeurs tournent, chaque fenêtre s'arrête
à l'instant de l'autre et ils avancent « à saute-mouton », une ou deux instructions à la fois. Le
maître sort sur le bus partagé tous les 22 cycles, l'esclave tous les 620 seulement. C'est la
mesure qui guide la suite : laisser l'esclave avancer au-delà de l'instant du maître tant qu'il ne
sort pas sur le bus (succès de cache, registres) allongerait ses fenêtres d'un facteur ~100, et
celles du maître avec. Ce qui l'empêche aujourd'hui : (1) arrêter une instruction avant son
premier accès partagé demande la reprise d'instruction d'`ExecSave` (interpréteur seulement) ;
(2) une écriture du maître vers la capture d'entrée du FRT de l'esclave (ou une NMI) tombée dans
l'intervalle oblige à revenir en arrière (copie de l'état de l'esclave au début de l'avance,
réexécution jusqu'à l'instant de l'écriture). Ce n'est pas fait.

## Fusion avec la branche `son-68k` (SCSP au cycle) — faite le 6 décembre 2026 au soir

Faite (fusion de `modernisation` dans `bus-cycle-exact`, puis l'inverse) selon les points
ci-dessous. Avec le bus partagé, le temps donné au SCSP est le temps de l'image (`cycles +
frameOff`) dans la référence comme dans le mode exact : sinon Astal divergeait à l'image 642.
Après la fusion, mode par défaut, jeux de référence (6000 images) : cinq empreintes inchangées ;
NiGHTS, Virtua Fighter 2 et 3D Baseball changent (mêmes scènes, décalées dans le temps ; planche
regardée) et ont été réenregistrées.


Le fil son borne la tranche de `sh2RunSpan` par `ScspExactNextEvent` puis la fait suivre de
`ScspExactSyncTo`, appelle `ScspExactFrameBegin`/`ScspExactFrameEnd` dans `YabauseEmulate`, et
`scsp.c` date les accès par `context->cycles`. À la fusion, dans `sh2RunSpanExact` (`yabause.c`) :

1. borner chaque fenêtre aussi par le prochain événement du SCSP, comme par celui de la SCU :
   `h = ScspExactNextEvent(); if ((s32)(h - limit) < 0) limit = h;` à côté de `ScuNextEvent()`,
   converti dans le temps de l'image du mode exact (`sh2Now` = `cycles + frameOff`) ;
2. amener le SCSP à l'instant du SH-2 choisi avant sa fenêtre (`ScspExactSyncTo(t)` à côté de
   `ScuExec(t - ScuNow())`), et à `end` en fin de tranche ;
3. une écriture d'un SH-2 vers le SCSP ferme déjà la fenêtre (`SH2BusWrite`, genre 10 :
   `SH2ExactBreak`) ; une interruption du SCSP vers la SCU passe par `SH2EvaluateInterrupt`, qui la
   ferme aussi ;
4. les dates des accès du SCSP doivent être prises en `cycles + frameOff` (pas `cycles` seul) dès que
   le mode exact est actif, sinon l'esclave démarré en cours d'image a un décalage ;
5. attente du bus B : le modèle de créneaux (`scspSlotWait`, `sh2core.c`) ne double pas le
   rattrapage du fil son, mais l'ancien `SyncSh2And68k` (+50 cycles par accès à la mémoire du son)
   s'y ajouterait : à retirer en mode exact (`g_bus_arb`) ;
6. `savestate.c` : conflit de lignes seulement dans la table (SYS v2 et SCU v2 ici, SCSP v2 là-bas).

## Mode par défaut aligné sur le mode exact (décision de Francois, 6 décembre au soir)

« Le mode exact doit être la référence. » Inventaire des différences de comportement entre le mode
par défaut (quantum) et le mode exact, hors vitesse pure, et ce qui en est fait :

| Différence | Nature | Décision |
|---|---|---|
| Écriture vers la capture d'entrée du FRT de l'autre SH-2 : +10 cycles à la tranche de celui qui écrit (Scorcher) | rustine sans source | **retirée** (tous modes) |
| Accès de l'esclave +1,6 cycle (banc à deux SH-2) | mesure | tous modes |
| Créneaux de la VRAM du VDP2 et de la mémoire du SCSP sur les lectures et écritures du SH-2 | mesure, manuel | tous modes |
| +50 cycles par accès à la mémoire du son (`SyncSh2And68k`) | rustine (« 128 accès par échantillon ») | **retirée**, remplacée par les créneaux du SCSP |
| Réévaluation des interruptions de la SCU demandée par un SH-2 : au pas de l'accès (`ScuCpuEvaluate`) | précision | tous modes |
| Minuteries internes lues : amenées à l'instant de l'accès (au lieu de la fin de la dernière tranche) | précision | tous modes |
| Son daté en temps de l'image (`cycles + frameOff`) | cohérence des deux SH-2 | tous modes |
| Partage du bus (`SH2BusClaim`, `dmacReserve`) | demande l'ordre du temps | mode exact seulement (le quantum n'exécute pas les accès dans l'ordre) |
| Quantum resserré à 16 cycles après une écriture en RAM par la zone sans cache (`g_sh2_signal`, Mass Destruction) | réglage de l'entrelacement du quantum | gardé dans le mode par défaut : c'est la granularité du quantum, pas un comportement de la machine ; le mode exact n'en a pas besoin |
| SCU avancée cycle par cycle quand le DSP tourne, lectures directes de la RAM haute du recompilateur coupées | granularité, vitesse | mode exact seulement |

Vérification (mode par défaut) : bancs tests/sh2, tests/scu, tests/scu-dsp au vert ; Scorcher
(Europe), 4000 images, sans l'allongement : même écran titre à l'image 2000, même menu de pause en
course à l'image 4000 ; jeux de référence (6000 images) : Daytona, Guardian Heroes, Virtual Hydlide,
Alone in the Dark inchangés ; NiGHTS, Virtua Fighter 2, Sega Rally, 3D Baseball décalés dans le temps
(mêmes scènes, planche regardée), empreintes réenregistrées. Mode exact : Sega Rally (1500 images)
identique à la référence à un cycle après ces changements.

## Avance privée de l'esclave (mode exact)

Faite (`aheadWindow`, `aheadHook`, `yabause.c` ; arrêt avant tout accès partagé `SH2AheadBlock`,
`sh2core.h`, `memory.c`, `sh2int.c`). Quand la fenêtre de l'esclave s'arrête sur l'instant du maître,
il continue par l'interpréteur rejouable tant que ses instructions restent privées (succès de cache,
registres, lectures des registres internes) ; la première qui sortirait sur le bus est défaite et
attend. Si le maître écrit la capture d'entrée de l'esclave ou si la SCU lui présente un niveau
d'interruption pendant ce temps, l'esclave revient à l'état copié au début de l'avance et l'effet
est différé jusqu'à l'instant où il est arrivé. Active par défaut en mode exact depuis le
6 décembre 2026 (`KRONOS_SCHED_AHEAD=0` l'éteint). Avant les deux derniers correctifs ci-dessous, Astal, Burning Rangers (1500 images) et VF2 (600) sont
identiques à la référence (Burning Rangers : 18,3 s de SH-2+SCU contre 43,0 s pour la référence,
Astal 12,0 s contre 35,2 s) ; Sega Rally diverge encore à l'image 1141.
Défauts trouvés et corrigés en la validant :
- le retour arrière ne doit avoir lieu que si l'esclave a exécuté quelque chose après l'instant de
  l'effet (sinon le maître a pu agir sur le bus entre-temps) ;
- l'arrêt de l'avance était effacé par un second accès de la même instruction
  (`SH2UpdateABusAccess` puis `SH2UpdateBlockedState`) : un JSR était acquis sans le défaut de cache
  de sa case de retard (Astal, image 738) ;
- l'effet d'une capture d'entrée est daté du début de l'instruction qui écrit (`unitStart`, case de
  retard comprise : la référence exécute l'instruction d'un bloc), tenu par l'interpréteur et par le
  recompilateur (y compris ses instructions interprétées) ;
- une instruction rejouée (avance arrêtée, attente d'un DMA de la SCU) retrouve son `fetchNext`.
Après ces correctifs : mode exact sans avance identique à la référence sur les quatre jeux ; mode
par défaut, les huit empreintes de référence inchangées.
Correctif trouvé en chemin (tous modes) : un DMAC du SH-2 mis en marche au milieu d'un appel à
`SH2Exec` ne compte que les cycles depuis l'écriture qui le met en marche (`dmacArm`) ; Sega Rally
divergeait sinon à l'image 881 avec l'avance. Après ce correctif : mode exact sans avance identique à
la référence sur Sega Rally, Astal, Burning Rangers (1500 images) et VF2 (600) ; mode par défaut,
seule l'empreinte de VF2 change (même combat, décalé ; réenregistrée).
Deux derniers correctifs (6 décembre 2026) :
- chaîne non interruptible : une instruction défaite par l'avance alors qu'elle suivait sans
  interruption possible la précédente (`doNotInterrupt`) la garde ; l'esclave compte alors pour
  l'instant du début de la chaîne (`chainT`) et la finit dès que le maître a passé cet instant, comme
  la référence qui l'exécute dans la même tranche (Sega Rally, image 1142 : le maître prenait le bus
  avant le défaut de cache de l'esclave) ;
- SCU amenée à l'instant d'une écriture d'un SH-2 (`ScuCatchUp`, `scu.c`, mode exact, tous les
  cas) : la SCU avance par morceaux et une fenêtre longue la laissait à son début ; le DSP lancé par
  le maître partait quelques cycles trop tôt (Quake, image 1236). Ce défaut touchait aussi le mode
  exact sans avance : Quake y divergeait de la référence à l'image 1251.
Résultat : sur les huit jeux de `tests/ordonnanceur` (1500 images), mode exact avec et sans avance
identiques à la référence à un cycle. SH-2+SCU (avance / exact sans avance / référence) : Sega Rally
15,0 / 25,9 / 38,2 s ; VF2 11,7 / 21,8 / 32,7 ; Burning Rangers 16,7 / 32,1 / 46,7 ; Astal
12,7 / 23,7 / 35,1 ; Mass Destruction 12,4 / 18,6 / 31,5 ; Doom 11,5 / 31,0 / 43,5 ; Quake
11,3 / 15,5 / 31,7 ; Grandia 13,1 / 25,2 / 49,8.
Les traces de la référence sont dans `tests/ordonnanceur/references` ; `frontend/test/sched-jeux.sh
enr avance` compare sans relancer la référence ; `frontend/test/sched-ecart.sh` trouve la première
instruction qui diverge (voir `tests/ordonnanceur/LISEZMOI.md`).
Outils : `KRONOS_AHEAD_TRACE=<image>` (retours arrière, effets appliqués) ; `KRONOS_ITRACE` garde
les instructions d'une avance jusqu'à ce qu'elle soit acquise et les oublie si elle est défaite.

Mesures (1500 images, `KRONOS_SCHED_STATS=1`) : Burning Rangers, 5 millions d'avances de 89 cycles
en moyenne, 206 retours arrière ; les fenêtres du maître passent de quelques cycles à 58 cycles ;
SH-2+SCU 19,0 s contre 29,8 s sans avance ; traces identiques à la référence à un cycle.

## Reste à faire

- Esclave qui garde le bus sur des accès enchaînés (écart au banc à deux SH-2).
- Créneaux de la VRAM du VDP2 pour le DMA de la SCU (écritures par la file du VDP2 : le pilote du
  banc laisse RDY haut sur certaines phases d'écriture, non résolu) ; haute résolution ; RBG1.
- SCSP simulé (neuf mémoires d'Altera à remplacer) ; créneaux pris par les voix et le DSP.
- Mode rafale du bus A, écriture en CS2 (Mednafen, aucun jeu connu).
- Tampon d'écriture de la SCU partagé entre les deux SH-2.
- Durée du DMA du DSP de la SCU (`scudsp.c`, PROVISOIRE) et son effet sur le bus : à mesurer sur la
  SCU de MiSTer (banc `banc_scu.sv`, programme DSP à écrire).
- Avance privée du maître (seul l'esclave avance aujourd'hui) ; avance par le recompilateur au lieu
  de l'interpréteur rejouable.
- Défauts en BIOS, écritures en BIOS et quelques cas de mot du tableau des temps d'accès : encore
  déduits par proportion (`sh2core.c`).
