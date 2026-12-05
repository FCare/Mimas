# Étape 5 : ordonnanceur (branche `ordonnanceur`, étude en cours)

Décision de Francois (4 décembre 2026) : après la fusion du dynarec, passer à l'ordonnanceur
à horizons. État : instrumentation et premières mesures faites, **conception non écrite**,
aucun changement de comportement dans le code.

## Outils ajoutés (sans effet par défaut)

- `KRONOS_SCHED_STATS=1` : ce que font les tranches de 32 cycles (tranches « au même
  état », interruptions prises, captures FRT, travail du SCU), écrit à l'arrêt.
- `KRONOS_STEP=n` : taille de tranche d'essai (change la chronologie ; étude seulement).

## Mesures (3000 images, dynarec, Vulkan)

- 16 044 tranches par image et par SH-2 ; 2 à 6 interruptions prises par image par le
  maître ; 0 à 36 captures FRT par image ; SCU sans rien à faire dans 98,4 à 99,8 % des
  tranches. Tranches rendues au même état (PC et registres identiques) : maître 5 à 46 %,
  esclave 1 à 25 % selon le jeu (sous-estime l'attente : une boucle de plusieurs
  instructions ne finit pas toujours au même PC).
- Taille de tranche, temps SH-2+SCU et image finale :

| Jeu | 32 | 1 | 8 | 128 | 1000 |
|---|---|---|---|---|---|
| Virtua Fighter 2 | 6,7 s | 20,5 s, bloqué | 11,8 s, autre image | 5,1 s, autre image | 4,9 s, autre image |
| Sega Rally | 10,7 s | 19,6 s, bloqué | 15,7 s, même image | 9,0 s, même image | 8,7 s, même image |
| Burning Rangers | 10,0 s | 20,2 s, bloqué | 14,4 s, même image | 8,6 s, même image | 8,4 s, même image |
| Guardian Heroes | 8,2 s | 19,7 s, bloqué | 13,6 s, autre image | 6,5 s, autre image | 6,6 s, autre image |

  « bloqué » : les quatre jeux donnent la même empreinte finale (14650FB0739D0383), donc le
  même écran ; cause non cherchée, capture non regardée. « autre image » : non regardée non
  plus (peut n'être qu'un décalage de quelques images).

Lecture : le découpage en tranches coûte 15 à 27 % du temps SH-2+SCU, et la chronologie
actuelle dépend de la taille de tranche (elle ne tient même pas à 1 cycle, qui devrait être
le cas le plus fidèle).

## Changements de chronologie faits sur cette branche

1. **Demi-cycle du DSP du SCU reporté d'une tranche à l'autre** (`ScuExec`, `dspHalf`).
   Avant, `timing>>1` perdait un demi-cycle à chaque tranche impaire. Ce n'est pas neutre à
   32 cycles : les décilignes de 25, 103, 125 et 15 cycles finissent par une tranche
   impaire, le DSP perdait donc déjà quelques demi-cycles par ligne. Effet mesuré : traces
   différentes de `modernisation` à partir de l'image 104 (Virtua Fighter 2 et Guardian
   Heroes) ; image finale de Virtua Fighter 2 différente à 3000 images, celle de Guardian
   Heroes identique. Avec ce report, la machine démarre à 1 cycle. PROVISOIRE : à valider
   sur les jeux de référence et le banc matériel avant toute fusion.

## Captures selon la taille de tranche

Virtua Fighter 2 et Guardian Heroes, 3000 images, tranches de 32, 8, 128 et 1000 cycles :
même scène dans les quatre cas (combat de démonstration de VF2, dialogue d'introduction de
Guardian Heroes). Les empreintes diffèrent parce que le déroulement se décale (le combat de
démonstration de VF2 n'est pas le même au coup près). Aucun des quatre jeux essayés ne casse.

## Conception proposée (à valider par Francois)

Constat : entre deux événements datés (interruptions H et V, minuteries, fin de DMA,
rendez-vous son, SMPC, CD), la seule chose qui oblige à découper est l'échange entre les
deux SH-2 par la mémoire partagée et les captures FRT. On découpe 16 000 fois par image
pour quelques dizaines d'événements.

**Référence.** Aujourd'hui « exact » veut dire « comme avec des tranches de 32 cycles »,
ce qui est un réglage. Avec le demi-cycle du DSP reporté, la machine tourne à 1 cycle :
l'entrelacement instruction par instruction devient une référence possible, la plus proche
du matériel que cette structure permette. Elle est trois à quatre fois plus lente : elle ne
sert qu'à comparer.

**Étapes**, chacune vérifiable seule :

A. *Ligne de temps* (neutre). Remplacer la table des 18 décilignes par une liste
   d'événements datés en cycles dans la ligne, aux mêmes instants qu'aujourd'hui. Les SH-2
   avancent jusqu'au prochain événement, par quantum Q. Critère : traces identiques à
   avant.
B. *Modules à horizon* (neutre à Q fixé). SCU (DMA, DSP, minuteries), FRT, WDT, SMPC, CD
   donnent la date de leur prochain effet et ne sont plus appelés à chaque tranche ; les
   modules à demi-fréquence gardent leur reste. Déjà en partie fait par `sh2-vitesse`.
C. *Un SH-2 seul court jusqu'à l'horizon* : esclave arrêté, ou l'un des deux prouvé en
   attente (boucle revenue au même état, sans écriture ; il n'est réveillé que par une
   interruption, une capture FRT ou une écriture de l'autre dans les pages qu'il lit).
   Exact par rapport à l'entrelacement à Q. C'est là qu'est le gain sûr.
D. *Les deux SH-2 actifs en même temps* : c'est la décision de fond, trois possibilités :
   1. garder un quantum fixe (32 aujourd'hui, ou plus fin puisque c'est maintenant
      possible) : simple, mais reste un réglage ;
   2. rendez-vous sur les accès partagés : un SH-2 prend de l'avance tant qu'il ne touche
      que des pages que l'autre n'utilise pas. Rapide, mais la première fois qu'une page
      devient partagée, l'écart avec la référence est déjà commis : pas exact ;
   3. spéculation avec retour arrière : le maître avance d'une fenêtre en journalisant ses
      écritures, l'esclave refait la fenêtre ; s'ils se croisent sur une page, on défait
      le maître et on rejoue la fenêtre en entrelacement fin. Exact par rapport à la
      référence, mais gros travail (journal, fenêtre coupée avant tout accès à un
      périphérique).

Recommandation : A, B, C d'abord (neutres ou exacts, gain mesurable), en gardant Q = 32 ;
puis décider de D sur mesures. Le prototype saturnVulkan avait conclu la même chose : les
deux SH-2 restent un îlot entrelacé en série, la spéculation seulement si elle se justifie.

## Fait depuis la conception (4 décembre 2026, soir)

- Étape A : l'entrelacement maître, esclave, SCU est dans une seule fonction,
  `sh2RunSpan` (`yabause.c`). Francois confirme que tous les appels qui passent un nombre
  de cycles partent de `yabause.c`, et que seuls le DSP et le DMA du SCU sont à
  demi-fréquence. Traces identiques avant/après (VF2, Sega Rally, 2000 images).
- SLEEP traduit par le dynarec en une seule opération (3 cycles par tour jusqu'à la fin de
  la tranche, calculés d'un coup). Exact (banc, traces de Burning Rangers et NiGHTS
  identiques à l'interpréteur), mais gain dans le bruit (1 à 2 %).

Ce que cela apprend sur l'étape C : le temps n'est pas dans des SH-2 endormis. Les suites
de tranches « au même état » de 8 à 63 tranches (35 % du maître dans Burning Rangers et
NiGHTS) ne sont pas des SLEEP. Reste à identifier ces boucles (sans doute des attentes par
scrutation) avant de compter sur C. Le gros du coût, 15 à 27 %, est le découpage lui-même
quand les deux SH-2 travaillent : c'est l'étape D, donc la décision de Francois.

Pour fusionner des quanta à l'identique il faudrait des frontières virtuelles de 32 cycles
partout où la tranche sert d'unité : prise d'interruption en début de tranche,
`timersEnd`/`frtWake`/WDT (rattrapage « à la fin de la dernière tranche »), DMA interne du
SH-2, `ScuExec`, et les lectures de `target_cycles` par le DMA du SCU. Faisable mais
intrusif.

## Analyse du démarrage d'Astal (4 décembre 2026, à la demande de Francois)

Francois : « un jeu comme Astal a besoin d'implémenter le cache pour fonctionner ».

- Sans cache émulé (`kronos_usecache=disabled`, le défaut) : Astal reste sur l'écran de
  licence Sega. Avec (`--option kronos_usecache=enabled`) : écran titre puis jeu. Le
  dynarec donne les mêmes traces que l'interpréteur dans les deux cas.
- Sans cache, le maître boucle en 0x060E5864 : il a mis à 1 le drapeau 0x060F5AFC et
  attend que sa routine d'interruption de fin d'image (0x060E5928, ligne 226) le remette à
  zéro. Cette routine n'est plus appelée après l'image 736.
- Cause : **l'esclave écrit 0x0000000F dans le masque d'interruptions du SCU** (IMS,
  0x25FE00A0) par la routine du BIOS en 0x060007D4, pendant son initialisation (retour en
  0x060B7B08). Le maître, lui, règle le masque à 0xFFFFF77C et ses enveloppes
  d'interruption (0x06000918 / 0x06000942) le sauvent et le restaurent depuis la copie en
  RAM.
  - avec cache : l'écriture de l'esclave tombe image 737, ligne 199, au milieu de
    l'initialisation du maître, qui réécrit 0xFFFFF77C juste après : sans effet ;
  - sans cache : elle tombe image 737, ligne 0, après la dernière écriture du maître
    (image 736, ligne 262). Le masque reste à 0xF (VBlank-IN masqué) et chaque enveloppe
    le restaure tel quel : le maître n'a plus jamais son interruption.
- CORRIGÉ le 5 décembre (voir `CACHE_SH2.md`) : avec les temps d'accès de MiSTer, Astal a la
  même vitesse avec et sans cache émulé et ne démarre toujours qu'avec : c'est le contenu du
  cache (une copie restée en cache), pas la vitesse, qui décide.
- Lecture d'origine : c'est donc une course entre les deux SH-2 qui se joue à environ 70 lignes d'écart
  (plus de 100 000 cycles), décidée par la **vitesse d'exécution** de chacun (le cache
  change le coût des accès), pas par la finesse de l'entrelacement.
- Vérifié : avec cache, Astal donne la même image finale avec des tranches de 2, 8, 32,
  128 et 1000 cycles ; sans cache, il reste bloqué pour toutes ces tailles.

Conséquence pour l'étape D : sur ce jeu, la taille du quantum ne compte pas ; ce qui
compte est le modèle de coût en cycles (cache). Ce sont deux sujets séparés. Le cache émulé
coûte cher aujourd'hui (Astal, 3600 images : SH-2+SCU 5,9 s sans, 22,6 s avec) et le
dynarec n'y gagne rien, puisque chaque accès passe par les fonctions du cache.

Outils ajoutés pour cette analyse (sans effet par défaut) : PC, PR et état du cache des
deux SH-2 dans `KRONOS_SH2_TRACE` ; `KRONOS_DUMP_HWRAM=<fichier>` (+ `KRONOS_DUMP_FRAME`) ;
`KRONOS_WATCH=<adresse>` (+ `KRONOS_WATCH_FROM=<image>`), à utiliser avec
`KRONOS_SH2=interp`.

## Étape D.1 : quantum jusqu'au prochain événement (4 décembre 2026)

Décision de Francois : « l'ordonnancement peut changer si c'est plus efficace ; aujourd'hui
la découpe à 32 ne l'est pas ». Fait : `sh2RunSpan` fait avancer le maître, puis l'esclave,
puis le SCU de tout l'intervalle jusqu'au prochain événement de la ligne (12 à 155 cycles
en NTSC, 260 en PAL, d'après la table `cycles`). `KRONOS_STEP=32` redonne l'ancien quantum.

Validation :

- banc matériel (`tests/materiel/lancer.sh --vulkan`) : 313 vérifications, résultats
  identiques à la référence enregistrée ;
- huit jeux de référence, 6000 images : mêmes écrans aux six captures qu'avec le quantum
  de 32 (planches comparées à l'œil) ; quatre images finales identiques au point près,
  quatre décalées dans le temps (combat de démonstration de VF2, NiGHTS, Guardian Heroes,
  3D Baseball) ;
- Astal (avec cache) : même image finale ;
- 36 jeux de test, 4000 images, quantum sans plafond contre quantum de 32 : 28 images
  finales identiques, 6 seulement décalées dans le temps (Thunder Force V, Konami Antiques,
  Chaos Control, Batsugun, Mortal Kombat II, Sonic R, Golden Axe The Duel : même scène),
  et **une régression : Mass Destruction**, dont l'introduction ne s'affichait plus (écran
  noir).
- Cause cernée : le dernier intervalle de la ligne fait 260 cycles en NTSC. Mass
  Destruction fonctionne pour tout quantum de 32 à 240 cycles et casse à 256 et plus,
  avec l'interpréteur comme avec le dynarec. Ce n'est pas un compteur d'un module : à 260
  cycles, découper le seul SCU en deux, ou le seul maître, ou le seul esclave, ne répare
  rien. C'est l'alternance qui compte : le quantum est le délai de réponse d'un SH-2 à
  l'autre, et ce jeu ne tolère pas 256 cycles (sans doute une attente bornée du maître
  sur l'esclave ; non désassemblé). Le quantum est donc **plafonné à 128 cycles**
  (`SPAN_STEP_RUN`), ce qui ne coupe que cet intervalle et laisse une marge de deux.
  Pour aller au-delà il faudrait rendre la main à l'autre SH-2 sur les accès qui servent
  de signal (capture d'entrée du FRT, sémaphores) : c'est la variante D.2.
- Avec le plafond : Mass Destruction affiche son introduction, banc matériel identique à
  la référence, huit jeux de référence relancés (empreintes dans la campagne
  `ref_128`, planche non regardée pour VF2 et 3D Baseball, seules différentes).
- 36 jeux avec le plafond (et le raccourci des boucles d'attente), 4000 images : 27 images
  finales identiques au quantum de 32 ; les 9 autres montrent la même scène aux deux
  captures (Thunder Force V, Konami Antiques, Chaos Control, Panzer Dragoon II Zwei, Doom,
  Quake, Batsugun, Sonic R, Golden Axe The Duel ; planches comparées à l'œil). Mass
  Destruction est identique.
- À FAIRE : `determinisme.sh` (lancé).

Temps SH-2+SCU, 3000 images, dynarec :

| Jeu | quantum 32 | jusqu'à l'événement |
|---|---|---|
| Virtua Fighter 2 | 6,2 s | 4,7 s |
| Sega Rally | 10,4 s | 8,0 s |
| Burning Rangers | 9,5 s | 8,3 s |
| Daytona USA | 6,5 s | 5,0 s |

Les empreintes de référence (`empreintes-reference.txt`) changent pour les jeux décalés :
à réenregistrer à la fusion.

## Attentes : boucles de scrutation en mémoire (4 décembre 2026)

Francois : les attentes ne sont pas des SLEEP, mais la scrutation du registre de
synchronisation du compteur avec l'esclave, ou l'attente d'un sémaphore en mémoire. Ordre
décidé : D.1, les attentes, puis le cache.

Fait dans le dynarec (`SH2DynWait`, `sh2dyn.c`) pour les sémaphores en mémoire : un bloc
qui boucle sur sa première instruction par un BT ou BF, sans aucune écriture ni appel de
gestionnaire, appelle `SH2DynWait` sur son arc de retour. Quand la boucle est revenue trois
fois de suite au même état **dans le même appel à `Exec`** (mêmes registres, même nombre
de cycles par tour, toutes les lectures servies directement par la RAM haute), les tours
qui tiennent avant `target_cycles` sont sautés d'un coup ; le dernier tour, partiel, est
exécuté normalement. Exemple : NiGHTS, maître, `mov.b @(3,GBR),r0 ; cmp/pz r0 ; bt`.

Piège rencontré : il faut que les trois observations soient dans le même appel à `Exec`.
Entre deux appels l'autre SH-2 tourne et laisse la RAM haute sur une autre rangée ; la
première lecture de la nouvelle tranche coûte alors 2 cycles de plus, alors que le tour en
cours au changement de tranche paraissait identique. Sans cette condition, la tranche
finissait une instruction trop tôt (traces différentes sur trois jeux sur quatre).

Vérifié : traces identiques à l'interpréteur sur NiGHTS, Virtua Fighter 2, Burning Rangers
et Sega Rally (3000 images) ; 68 à 111 millions de tours sautés par jeu. Le banc `tests/sh2`
ne couvre pas ce raccourci (ses lectures passent toujours par la fonction mémoire).
`KRONOS_SH2DYN_NOWAIT=1` le désactive.

Temps SH-2+SCU, 3000 images, quantum jusqu'à l'événement, sans puis avec le raccourci :
Virtua Fighter 2 5,9 s → 4,8 s ; Sega Rally 9,8 s → 9,0 s ; Burning Rangers 9,5 s → 8,1 s ;
NiGHTS 8,1 s → 6,9 s.

**Scrutation du FRT** (fait ensuite). Les lectures qui ne vont pas droit en RAM haute
passent par `dynReadByte/Word/Long`, qui les classent : RAM et BIOS (sans autre effet que la
pénalité de rangée, visible dans les cycles), registre d'état du FRT (FTCSR, 0xFFFFFE11), ou
autre périphérique (la boucle n'est alors jamais sautée). Une lecture de FTCSR fait avancer
le compteur jusqu'au cycle courant (`FRTExec`), ce qui est additif jusqu'au prochain
événement du compteur (`frtcycles + frtWake`) : on ne saute que les tours qui finissent
avant cet événement, et le premier tour exécuté ensuite fait la mise à jour pour tous.

Vérifié : traces identiques à l'interpréteur sur Sega Rally, Guardian Heroes, Virtua
Fighter 2 et Daytona USA (3000 images). Tours sautés : Sega Rally 181 millions, Guardian
Heroes 190 millions. Temps SH-2+SCU du dynarec : Sega Rally 9,0 s → 7,9 s ; Guardian Heroes
7,3 s → 5,4 s.

Validation d'ensemble des raccourcis (dynarec contre interpréteur, 3000 images, traces
identiques) : seize jeux, dont NiGHTS, Burning Rangers, Virtual Hydlide, Alone in the Dark,
3D Baseball, Mass Destruction, Panzer Dragoon II Zwei, Doom, Quake, Sonic R, Thunder Force V
et Grandia. Banc `tests/sh2` et banc ARM64 sous qemu (compilateur du NDK) à l'empreinte de
référence.

À FAIRE : boucles qui recopient FRC en mémoire à chaque tour (esclave d'Astal : elles
écrivent), boucles fermées par BT/S ou BF/S.

## Cache émulé (commencé le 4 décembre 2026)

Constat à la lecture (`sh2core.c`, `CacheRead*`, `CacheWrite`, `CacheFetch`) : le cache
émulé ne porte que sur les accès aux données en RAM basse et haute ; il tient de vraies
copies des lignes (`cacheData`) et une table `tagWay[64][0x80000]` de 32 Mo par processeur.
Il n'ajoute pas de pénalité de cycles sur un défaut ; son effet sur la chronologie vient
surtout de ce qu'il supprime la pénalité de changement de rangée de la RAM (2 cycles en RAM
haute, 4 en RAM basse, appliquée seulement cache éteint).

Premier gain, sans changement de comportement : chaque purge du cache (`InvalidateCache`)
remettait les 32 Mo de `tagWay` à 4 par `memset`. On note maintenant les entrées écrites
depuis la dernière remise à zéro (`tagWaySet`, journal de 65 536 entrées, `memset` complet
seulement s'il déborde) et on ne remet que celles-là. Astal avec cache, 3600 images :
SH-2+SCU 18,6 s → 11,6 s, traces identiques avant et après.

À FAIRE : le reste du coût est dans chaque accès (appel par pointeur, table de 32 Mo,
copie de ligne). Pistes : chercher l'étiquette dans les quatre voies de la ligne au lieu
de `tagWay` (attention : `CacheInvalidate` efface aujourd'hui la voie notée pour
l'étiquette même si une autre étiquette l'occupe depuis, comportement à garder ou à
corriger sur décision) ; accès directs du dynarec quand la ligne est présente.

## Mass Destruction : fenêtre de dialogue entre SH-2 (5 décembre 2026)

Francois : « suis le problème de Mass Destruction. Il faut sûrement de vrais délais dans le
contrôleur de CD ». Ce n'est pas le contrôleur de CD :

- le journal des commandes du bloc CD (`KRONOS_CD_LOG=1`, `cs2.c`) est identique, commande
  par commande, quand l'introduction passe (quantum 96) et quand elle ne passe pas (128) ;
- la divergence est une course dans la file de commandes que le maître tient pour
  l'esclave en RAM haute : pointeur de lecture de l'esclave en 0x260FFC44, d'écriture du
  maître en 0x260FFC48, table des commandes de l'esclave en 0x06010D10. À l'image 660,
  ligne 110, le maître (0x06010B88) remet la file à zéro (les deux pointeurs au début),
  écrit la commande 8 et publie le pointeur d'écriture. Au quantum 128, l'esclave est
  encore en train de lire d'anciennes entrées : il écrit son pointeur de lecture par-dessus
  la remise à zéro, saute la commande 8, et les valeurs qu'elle pose (0x060FFF18,
  0x060FFF20, recopiées par le maître en 0x060FFC70 et 0x060FFC68) manquent au test qui
  lance le film (0x0600CDCC). Au quantum 96, l'esclave a fini avant et traite la commande ;
- de 1 à 24 cycles (presque le pas à pas), l'introduction passe toujours ; au-dessus, elle
  passe ou non sans seuil (32, 64, 96 oui ; 48, 112, 128 non) : c'est le délai de réponse
  d'un SH-2 à l'autre qui décide, comme sur la machine où les deux tournent ensemble.

Correction (`sh2RunSpan`, `yabause.c`) : les deux SH-2 ne voient pas le cache l'un de
l'autre, ils se parlent donc par la zone sans cache (adresses 0x2...). Quand un SH-2 écrit
en RAM de travail (basse ou haute) par cette zone (`g_sh2_signal`, `memory.c`, écritures de
l'interpréteur comme du dynarec, qui passe par les fonctions mémoire hors de la zone
cachée), le quantum descend à 16 cycles pendant 1024 cycles, puis revient à 128.
`KRONOS_SIGNAL=0` pour s'en passer. Mass Destruction affiche son introduction ; coût mesuré
(3000 images, temps total) : Virtua Fighter 2 23,1 s → 21,4 s, Sega Rally 23,1 → 22,6,
Guardian Heroes 20,4 → 21,0, Daytona 18,8 → 18,9 (dans le bruit).

PROVISOIRE : 16 et 1024 sont choisis, pas mesurés ; un dialogue par la zone cachée avec
purge ou par les registres du FRT (capture d'entrée) n'ouvre pas de fenêtre.

## Mortal Kombat II : instruction rejouée après un bus suspendu (5 décembre 2026)

Avec le cache toujours émulé, Mortal Kombat II s'arrêtait après le logo Probe (image 1692)
sur une assertion du jeu (`RetObj`, `mkobjs.c` ligne 460 : réserve d'objets vide). Le code du
jeu chargé depuis le CD était décalé de 4 octets entre 0x06048E0C et 0x06049000 : un mot long
du port de données du bloc CD avait été lu deux fois.

Cause : quand le SCU fait un DMA sur le bus du processeur ou que le VDP2 refuse un créneau,
`ExecSave` (`sh2int.c`) rend au SH-2 ses registres d'avant l'instruction et la rejoue quand
le bus est libre. Mais l'accès avait déjà atteint le périphérique : la lecture du port de
données du CD (boucle de copie en 0x060AA7F2) faisait sortir un mot de la FIFO, perdu, puis
la relecture prenait le suivant. Les nouveaux temps d'accès ont seulement fait tomber cette
lecture dans une fenêtre bloquée. Correction : pendant une instruction exécutée par
`ExecSave` (`inReplayable`), un accès qui trouve le bus suspendu (`SH2_BUS_STALLED`,
`sh2core.h`) ne touche plus le périphérique (lecture rendue à 0, écriture abandonnée) ;
l'instruction rejouée fait l'accès une seule fois. L'entrée en interruption, faite hors de
l'instruction et jamais rejouée, garde ses accès. Le jeu passe le logo, montre son menu puis un combat de démonstration (image 4000).

## À faire ensuite

0. Attendre l'avis de Francois sur la conception (référence à 1 cycle ? D.1, D.2 ou D.3 ?),
   et commencer A.

Notes plus anciennes :



1. Blocage à 1 cycle : expliqué par Francois (4 décembre 2026), des modules tournent à
   demi-fréquence. Vérifié : `ScuExec` appelle `ScuDspExec(timing>>1)`, qui vaut 0 pour une
   tranche de 1 cycle (le DSP du SCU n'avance plus) ; le DMA du SCU compte aussi en
   demi-cycles (`consumedCycles = (target_cycles - cycles)/2`). À 2 et 3 cycles, Sega Rally
   démarre et finit sur la même image qu'à 32. Pour l'ordonnanceur : ces modules doivent
   garder le reste de la division d'une tranche à l'autre (ou avoir leur propre horloge),
   sinon une tranche impaire perd un demi-cycle.
2. Regarder les captures de Virtua Fighter 2 et Guardian Heroes à 8 et 128.
3. Écrire la conception et la soumettre à Francois. Piste : prendre pour référence
   l'entrelacement instruction par instruction, et exiger de l'ordonnanceur (tranches
   jusqu'au prochain événement, rendez-vous sur les accès partagés entre les deux SH-2)
   qu'il donne les mêmes traces que cette référence (`KRONOS_SH2_TRACE`).
