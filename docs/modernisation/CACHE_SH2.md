# Cache du SH-2 : réalignement sur le matériel

Décision de Francois (4 décembre 2026) : « il faut réaligner le fonctionnement du cache en
se rapprochant du matériel ». Référence unique : SH7604 Hardware Manual (ADE-602-085C),
section 8 (texte extrait dans `saturnVulkan-refs/sh7604-docs/sh7604_hardware_manual.txt`,
lignes 9528 à 10220). État : étapes 1 et 2 du plan faites (5 décembre 2026), voir « Fait »
en fin de document ; le tableau ci-dessous décrit le code **avant** ces étapes.

## Ce que dit le manuel, et ce que fait le code (`sys/sh2/src/sh2core.c`, `sys/memory/src/memory.c`)

| Sujet | Manuel (section) | Code aujourd'hui | Écart |
|---|---|---|---|
| Nature | 4 Ko, 4 voies, 64 entrées de 16 octets, **instructions et données mêlées** (8.1) | données seulement ; les instructions passent par `cacheCode` (code décodé), avec des tests `cacheOn` épars pour imiter un code resté en cache | **oui** |
| Zone cachée | toute la partition A31-A29 = 000 quand CE = 1 (8.3) | seulement la RAM basse (0x002) et la RAM haute (0x060 à 0x07F) | **oui** (BIOS, cartouche, VRAM, RAM son lus par 0x0... ne sont pas cachés) |
| Activation | bit CE de CCR, par processeur (8.2) | `enableCache` remplace des listes de fonctions **globales** : un SH-2 qui active le cache l'active aussi pour l'autre (avec les tables de l'autre) | **oui**, défaut net |
| Bit OD | pas de remplacement sur défaut en lecture de donnée (8.2, 8.4.5) | ignoré | **oui** |
| Bit ID | pas de remplacement sur défaut en lecture d'instruction | ignoré (pas de cache d'instructions) | **oui** |
| Lecture, succès | donnée lue dans la voie, LRU mis à jour, pas d'attente (8.4.1) | conforme | non |
| Lecture, défaut | voie choisie par LRU, étiquette et V écrits, **quatre lectures de mots longs sur le bus** (A+4, A+8, A+12, puis A) (8.4.1) | la ligne est lue (dans l'ordre 0, 4, 8, 12), **sans aucun cycle compté** | **oui** (chronologie) |
| Écriture | écriture au travers : toujours en mémoire ; dans la voie s'il y a succès ; LRU mis à jour sur succès (8.4.2, 8.4.5) | conforme | non |
| Zone sans cache (001) | lecture hors cache ; écriture comparée à l'étiquette, rien écrit dans le cache (8.4.3) | conforme (la voie n'est pas mise à jour) | non |
| TAS | lecture hors cache, écriture avec mise à jour de la voie (8.4.4) | conforme (lecture en 0x20000000 \| Rn) | non |
| LRU | tables 8.3 et 8.4 ; ordre initial 3, 2, 1, 0 ; mode deux voies : voies 2 et 3 seulement | conforme (`UpdateLRU`, `getLRU`), y compris le mode deux voies | non |
| Purge totale (CP) | bits V et LRU à zéro (8.4.6) | conforme ; en plus `SH2WriteNotify(ctx, 0, 0x1000)` (invalide le code décodé du début du BIOS, sans objet) | mineur |
| Purge associative (010) | invalide la ligne **si** l'étiquette est présente dans une des quatre voies ; 2 cycles ; rien d'autre (8.4.7, 8.5.2) | efface la voie *notée* pour cette étiquette dans `tagWay`, même si une autre étiquette l'occupe depuis ; **remet à zéro le LRU de la ligne** ; 2 cycles | **oui** |
| Tableau de données (110) | c'est la mémoire même des voies : voie 0 en 0xC0000000, voie 1 en 0xC0000400, etc. ; RAM de 4 Ko cache éteint, de 2 Ko en mode deux voies (8.4.8) | tampon à part (`DataArray[0x1000]`), sans lien avec `cacheData` | **oui** |
| Tableau d'adresses (011) | lecture : étiquette, LRU, V de la voie W1-W0 ; écriture : étiquette et V pris dans l'adresse, LRU dans la donnée (8.4.9) | conforme, sauf V déduit de « étiquette différente de zéro » | mineur |
| Bit V | un bit par voie et par entrée | pas de bit : `tagWay[64][0x80000]` (32 Mo par processeur) vaut 4 quand l'étiquette n'est pas en cache | structure à refaire |

Effet de chronologie non écrit dans le manuel mais présent dans le code : la pénalité de
changement de rangée de la RAM (2 cycles en RAM haute, 4 en RAM basse) n'est comptée que
cache éteint. Cache allumé, un succès ne coûte rien (conforme) mais un défaut non plus (non
conforme : quatre accès au bus).

## Plan proposé

Chaque étape se vérifie par des tests ajoutés au banc matériel (`tests/materiel`, attendus
tirés du manuel) et par les jeux (Astal ne démarre qu'avec le cache).

1. **Tests d'abord.** Tranche « cache du SH-2 » dans `tests/materiel` : ordre de
   remplacement après purge (voies 3, 2, 1, 0), tables 8.3 et 8.4 relues par le tableau
   d'adresses, purge associative (étiquette présente, absente), tableau de données = contenu
   des voies, écriture au travers, lecture en zone sans cache d'une donnée modifiée derrière
   le cache, TAS, bits OD et ID, mode deux voies, indépendance des deux processeurs.
2. **Structure conforme, même zone qu'aujourd'hui.** Cache par processeur : étiquettes,
   bits V, LRU, et les 4 Ko de données qui sont aussi le tableau de données. Recherche de
   l'étiquette dans les quatre voies (plus de `tagWay`, 64 Mo de moins). Activation par
   processeur (`context->cacheOn` consulté à l'accès, plus de listes globales). Purge
   associative conforme. Bit OD.
3. **Toute la partition 000 passe par le cache** (BIOS, cartouche, VRAM, RAM son...).
4. **Instructions dans le cache** (bit ID) : une ligne de code est lue en mémoire quand
   elle entre dans le cache et le SH-2 exécute ensuite ce contenu-là, même si la mémoire
   change, jusqu'à la purge ou au remplacement. Cela remplace les tests `cacheOn` épars.
   C'est le gros morceau : il touche `cacheCode`, l'invalidation et le dynarec (un bloc
   compilé doit rester lié aux lignes de cache qu'il a lues).
5. **Coût d'un défaut** : quatre lectures de mots longs au coût du bus de la zone lue.
   Le manuel ne donne pas ce coût en cycles pour la Saturn (il dépend du contrôleur de
   bus) : à décider avec Francois, ou à mesurer.
6. **Vitesse** : accès directs du dynarec quand la ligne est en cache (succès), sur le
   modèle des accès directs à la RAM haute.

Questions ouvertes pour Francois : le coût d'un défaut (étape 5) ; faut-il que le cache
devienne actif par défaut (`kronos_usecache`) une fois réaligné.

## Fait (5 décembre 2026, branche `ordonnanceur`)

**Étape 1, tests.** `tests/materiel/rom/cache.c` : 38 vérifications (purge, ordre de
remplacement et LRU, copie gardée, tableau de données, écriture au travers, purge
associative, OD, CE, TAS, deux voies). Le banc est lancé avec `kronos_usecache=enabled`.
L'ancien cache en ratait 20.

**Étape 2, structure.** `sys/sh2/src/sh2core.c`, section « Cache » :

- par processeur : `cacheValid[64]` (un bit par voie), `cacheTagArray`, `cacheLRU`,
  `cacheData` ; l'étiquette est cherchée dans les quatre voies (`cacheFind`) ; la table
  `tagWay` de 32 Mo par processeur a disparu ;
- `cacheData` est aussi le tableau de données de la zone 0xC0000000 ;
- activation par processeur : `memory.c` consulte `context->cacheOn` et `sh2CachedArea`
  à chaque accès ; plus de listes de fonctions globales remplacées ;
- éteindre le cache ne le purge plus ; purge associative seulement si l'étiquette est
  présente, sans toucher au LRU ; bit OD ; lecture du tableau d'adresses avec V au bit 2 ;
- sur un défaut, les quatre mots longs sont lus dans l'ordre du manuel (celui de l'adresse
  demandée en dernier).

Résultats : les 38 vérifications passent ; Astal (avec cache) démarre et donne la même
image finale ; traces dynarec = interpréteur avec cache (Astal, 3600 images) et sans
(Virtua Fighter 2) ; banc `tests/sh2` inchangé.

**La chronologie change, cache allumé.** L'ancien code lisait une voie en appelant le
gestionnaire de la RAM sur le tampon de la ligne, ce qui remettait à zéro la « dernière
rangée » de la RAM haute ; l'écriture suivante en mémoire payait alors 2 cycles de
changement de rangée, presque à chaque fois. Ce n'est plus le cas : un succès de cache ne
touche plus à l'état du bus. Le maître va donc un peu plus vite cache allumé (compteur
d'une boucle d'attente du BIOS différent dès l'image 5).

Effet de bord relevé : la vérification « APPEL ET RETOUR » du VDP1 (banc matériel) passe en
écart cache allumé. Le test attend le drapeau de fin de tracé (EDSR, CEF) ; avec la nouvelle
chronologie il le lit à 1 avant que le tracé demandé soit dans le tampon. C'est le VDP1
émulé qui est en cause (CEF devrait retomber dès que le tracé part), pas le cache : signalé
au fil du banc matériel, écart enregistré dans la référence.

À FAIRE dans cette étape : les étiquettes, bits V et LRU ne sont pas dans les sauvegardes
d'état (ils ne l'étaient pas non plus avant) ; une sauvegarde chargée repart cache purgé.
Outil : `KRONOS_CACHE_STALE=1` signale les lectures où la voie ne contient plus ce qu'il y
a en mémoire.

## Temps d'accès d'après le cœur MiSTer (5 décembre 2026)

Francois : le coût d'un défaut de cache est inconnu sur la Saturn ; en première approche,
le déduire du cœur MiSTer, « une implémentation matérielle quasiment fonctionnelle ».

Méthode : plutôt que de compter les états à la lecture, le SH7604 de MiSTer
(`rtl/SH/SH7604`, `rtl/SH/core`) est simulé avec Verilator et exécute un programme de
mesure. Tout est dans `outils/temps-sh7604` (`lancer.sh` ; les sources de MiSTer ne sont pas
dans le dépôt, la copie locale est `~/workspace/saturnVulkan-refs/Saturn_MiSTer`). Le SH7604
est câblé comme le maître dans `Saturn.sv` (MD = 001000, ROM et RAM basse sur CS0 en 16
bits, RAM haute en SDRAM sur CS3 en 32 bits) avec les registres que le BIOS écrit (relevés
dans Kronos : BCR1 = 03F1, BCR2 = 00FC, WCR = 5555, MCR = 0078 pour le maître et 0070 pour
l'esclave, RTCSR = 0008, RTCOR = 36). Chaque essai répète 16 fois une instruction entre
deux marques ; on lit la seconde passe (code déjà en cache).

**Limite importante** : la mémoire du banc répond tout de suite (WAIT_N reste à 1). C'est
exact pour la RAM haute, que le SH7604 pilote seul ; pour la ROM, la RAM basse et les bus A
et B, ce sont des minima : l'attente que leur impose le reste de la machine (`DCC.sv`,
SCU) n'est pas simulée. À FAIRE.

Résultats, en cycles par instruction (une instruction sans accès mémoire = 1) :

| Cas | Cycles | Remarque |
|---|---|---|
| Cache allumé, lecture, ligne en cache | 1,5 | une lecture sur deux attend : l'accès mémoire et la lecture d'instruction se disputent le cache (conflit IF/MA) |
| Cache allumé, lecture RAM haute par la zone sans cache | 8,25 | la SDRAM fait une rafale de quatre mots même pour un seul |
| Cache allumé, **défaut de cache en RAM haute** | 8,2 | même coût qu'une lecture sans cache |
| Cache allumé, écriture RAM haute (avec ou sans ligne) | 4 | 4 par écriture quand elles se suivent ; une instruction sans accès placée après l'écriture ne coûte rien de plus (le bus finit pendant qu'elle s'exécute) |
| Cache allumé, lecture ROM ou RAM basse sans cache | 7,7 au moins | sans l'attente externe |
| Cache allumé, **défaut de cache en RAM basse** | 24 au moins | bus de 16 bits : huit accès |
| Cache éteint, instruction sans accès, code en ROM | 4,6 | chaque lecture d'instruction passe par le bus |
| Cache éteint, instruction sans accès, code en RAM haute | 5,2 | |
| Cache éteint, lecture RAM haute, code en RAM haute | 11 | |
| Cache éteint, écriture RAM haute, code en RAM haute | 8,7 | |

Le rafraîchissement de la SDRAM (maître) ajoute 1 à 3 % : quelques cycles de temps en
temps.

Ce que cela dit de Kronos :

- Kronos compte 1 cycle par instruction avec ou sans cache. D'après MiSTer, **cache éteint,
  le SH-2 est quatre à cinq fois plus lent**, parce que chaque instruction est lue sur le
  bus. Le BIOS allume le cache du maître dès le démarrage (CCR = 01), donc le cas normal est
  « cache allumé », et c'est lui qui ressemble au compte actuel de Kronos.
- La « pénalité de changement de rangée » de Kronos (2 cycles en RAM haute, 4 en RAM basse,
  cache éteint seulement) n'a pas d'équivalent dans MiSTer. Ce qui existe : un cycle gagné
  quand deux lectures en SDRAM se suivent.
- Un défaut de cache coûte environ 7 cycles de plus qu'un succès en RAM haute, 23 de plus
  au moins en RAM basse. Une lecture par la zone sans cache coûte autant qu'un défaut.
- Le conflit entre lecture d'instruction et accès mémoire (un demi-cycle en moyenne par
  lecture en cache) n'est pas compté par Kronos ; le manuel de programmation le décrit.

Proposition pour reporter cela dans Kronos, à valider par Francois : coût d'un défaut et
d'une lecture hors cache = 7 cycles de plus en RAM haute ; écriture = 3 cycles de bus qui ne
retardent que l'accès suivant ; cache éteint = coût de lecture de chaque instruction. Le
dernier point change beaucoup la vitesse des jeux qui éteignent le cache : à mesurer sur
les jeux avant de l'activer.

## Temps d'accès appliqués à Kronos (5 décembre 2026)

Décision de Francois : appliquer les coûts cache allumé **et** éteint.

Mesures complétées (`outils/temps-sh7604`, marques datées au début de chaque écriture) :
écriture longue en RAM basse 5 cycles de plus (bus de 16 bits, deux accès), écriture de mot
2 de plus, lecture de mot 3,7 de plus ; cache éteint, lecture ROM 7 de plus, écriture RAM
basse 6 de plus.

Modèle (`sys/sh2/src/sh2core.c`, « Temps d'accès au bus » ; `memory.c` ; `sh2int_kronos.h`) :

- coûts en quarts de cycle, reste gardé par processeur (`busQ`) ;
- le choix « cache allumé / éteint » suit le **bit CE** de CCR posé par le programme
  (`cacheCE`), pas l'option « cache émulé » de Kronos (`cacheOn`). Sans l'option, un
  programme qui allume le cache est traité comme si chaque lecture était un succès ;
- cache éteint : chaque instruction coûte sa lecture sur le bus (`SH2FetchCost` : BIOS et
  RAM basse 3,5 cycles, RAM haute 4,25), lectures et écritures à coût fixe ;
- cache allumé : un succès coûte un demi-cycle (conflit entre lecture d'instruction et
  accès), un défaut ou une lecture hors cache 7,25 cycles en RAM haute (6,75 en BIOS et RAM
  basse pour un mot long, 3,75 pour un mot ; défaut 24), une écriture occupe le bus 4 cycles
  en RAM haute (6 pour un mot long en RAM basse, 3 pour un mot) pendant que le processeur
  continue, et l'accès au bus suivant l'attend (`busUntil`) ;
- l'ancienne pénalité de « changement de rangée » (2 et 4 cycles, cache éteint) est retirée ;
- les lectures d'instruction par l'interpréteur (décodage, créneau de retard) passent par
  `SH2MappedMemoryFetchWord`, sans coût de données ni cache de données ;
- le BIOS fait maintenant partie de la zone cachée (avec la RAM basse et la RAM haute).

Dynarec : cache éteint (bit CE à 0), il laisse l'interpréteur exécuter (il ne compte pas la
lecture d'instruction) ; le code natif sort quand le bit CE change (`SH2CacheStateHook`) ;
les boucles d'attente comparent aussi l'état du bus et les défauts de cache, sur une période
de un à sept tours (le reste en quarts de cycle fait alterner les durées). Les accès directs
à la RAM haute sont coupés (À FAIRE : les rétablir pour un succès de cache).

Vérifié : banc `tests/sh2` identique (interpréteur et dynarec ; il n'a pas de coûts de bus) ;
traces dynarec = interpréteur sur Virtua Fighter 2, Burning Rangers, Guardian Heroes ; huit
jeux de référence aux mêmes écrans sur 6000 images ; banc matériel au même nombre d'écarts
(la vérification VDP1 sensible au temps change de place : « IGNOREE PUIS SUIVANTE » au lieu
d'« APPEL ET RETOUR », même cause, voir plus haut).

Astal : démarre avec le cache émulé, reste sur l'écran de licence sans. Avec ce modèle, les
deux cas ont la même vitesse d'exécution (même bit CE) : ce n'est donc plus une question de
vitesse mais de **contenu** du cache (le programme lit une copie restée en cache). Le cache
émulé est nécessaire à ce jeu, comme Francois l'avait dit ; l'analyse « course décidée par la
vitesse » de `ORDONNANCEUR.md` est à corriger dans ce sens.

Vitesse : le dynarec perd une partie de son avance (accès à la RAM haute par les fonctions
mémoire) : Virtua Fighter 2, 3000 images, interpréteur 9,1 s, dynarec 6,0 s.

PROVISOIRE : BIOS, RAM basse et bus A et B sans l'attente imposée par le reste de la
machine ; instructions supposées toujours en cache quand CE = 1 ; coûts des autres zones
(VDP, SCU, son) inchangés ; état du bus non sauvé dans les sauvegardes d'état.

Jeux de test (36, 4000 images) avec ces temps : 11 images finales identiques à avant, les
autres décalées dans le temps ou plus loin dans le jeu (Golden Axe The Duel atteint le combat),
sauf **Mass Destruction : RÉGRESSION**, son introduction (logo, char en fil de fer) ne
s'affiche plus ; le jeu arrive quand même à son écran titre (image 8000). Analyse :

- avec ces temps, l'introduction s'affiche ou non selon la taille de tranche, sans seuil :
  32, 64 et 96 cycles oui ; 48, 112 et 128 (le défaut) non ; interpréteur et dynarec pareils ;
- dans les deux cas les deux SH-2 restent vivants : le maître envoie à l'esclave une commande
  de synchronisation par image dans une file en RAM haute (pointeurs en 0x260FFC44 et
  0x260FFC48) et l'esclave répond ; quand l'introduction passe, le maître attend en plus des
  fins de DMA (lecture du film) ; quand elle ne passe pas, ces DMA n'ont pas lieu ;
- la divergence commence vers l'image 1300, avant la file ; la piste la plus probable est
  une fenêtre de temps dans le dialogue avec le bloc CD (le film est lu sur le disque), pas
  le SH-2. Non vérifié.

## Fin du réalignement (5 décembre 2026)

Francois : « termine le cache, on verra Mass Destruction après ».

**Étape 3, toute la partition 0x0 passe par le cache** (`sh2CachedArea`, `memory.c`), y
compris les registres de périphériques lus par une adresse 0x0... (sur le matériel aussi ;
les jeux passent normalement par 0x2...).

**Étape 4, instructions dans le cache** (cache émulé allumé seulement) :

- chaque instruction est lue par le cache avant son exécution (`SH2InstrFetch`,
  `SH2CacheFetch`) : un accès par mot long (deux instructions) ou par cible de saut ;
  succès : LRU ; défaut : remplissage de la ligne (même coût que pour une donnée), sauf bit
  ID où le mot est lu sur le bus sans remplacement ; cache éteint ou PC hors de la zone
  cachée : coût de lecture sur le bus ;
- le décodage lit le mot dans la ligne quand elle est en cache
  (`SH2MappedMemoryFetchWord`, `SH2CacheLineWord`) : le processeur exécute ce que contient
  son cache, même si la mémoire a changé derrière ;
- le code décodé d'un processeur est gardé quand un autre (ou un DMA, ou lui-même par la
  zone sans cache) écrit dans une ligne qu'il a en cache (`keepCached`, `notify`) ; il est
  oublié quand la ligne entre ou sort de son cache : remplacement, purge totale ou
  associative, écriture du tableau d'adresses, cache allumé ou éteint
  (`SH2KronosCodeLineChanged`) ;
- les DMA (SCU, DMAC des SH-2) notifient sans écrivain (`SH2WriteNotify(NULL, ...)`) ; les
  anciens raccourcis « seulement si le cache est éteint » sont retirés ;
- le remplissage d'une ligne de données n'invalide plus le code décodé (l'ancien
  `CacheFetch` le faisait).

Banc matériel : six vérifications ajoutées (code exécuté depuis le cache après une
modification en mémoire, purge, écriture par la zone cachée, purge associative, cache
éteint), toutes conformes ; l'ancien cache ratait « code modifié hors cache ».

**Étape 6, accès directs du dynarec** : rétablis pour la RAM haute par la zone cachée
(adresse >> 25 = 3), cache émulé éteint ; le code produit compte un succès de cache en
lecture et l'occupation du bus en écriture, comme `SH2BusHit` et `SH2BusWrite`. Cache
émulé allumé, le dynarec laisse l'interpréteur exécuter (lecture d'instruction par le
cache). Traces dynarec = interpréteur sur Virtua Fighter 2, Guardian Heroes, Burning
Rangers et Astal (avec cache émulé).

**Étape 5, attente externe sur CS0.** `DCC.sv` de MiSTer tient le signal WAIT bas pendant 5
fronts pour un accès à la RAM basse et 6 pour le BIOS, le SMPC et la sauvegarde ; le banc de
simulation le reproduit (`DCC=1`). Les accès en zone CS0 coûtent alors à peu près deux fois
plus : lecture longue hors cache en RAM basse 15 cycles de plus (au lieu de 6,75), en BIOS
17 ; défaut de cache en RAM basse 57 ; écriture longue en RAM basse 14 cycles d'occupation du
bus ; cache éteint, une instruction lue dans le BIOS 9,5 cycles. Tables de `sh2core.c` et
`memory.c` mises à jour (PROVISOIRE : défaut et écriture en BIOS, quelques cas de mot et la
lecture d'instruction en RAM basse sont déduits par proportion).

Non traité : les bus A et B (cartouche, CD, VDP, SCSP), dont l'attente vient du SCU ; et les
attentes propres à la mémoire de la carte MiSTer (DWAIT, MEM_WAIT_N), qui n'existent pas sur
la Saturn.

Vérifié avec les derniers coûts (5 décembre 2026) : banc `tests/sh2` identique
(interpréteur et dynarec, x86-64 et ARM64 sous qemu) ; banc matériel identique à sa
référence (357 vérifications, dont 44 sur le cache, toutes conformes) ; traces dynarec =
interpréteur sur Virtua Fighter 2, Sega Rally, Guardian Heroes, Burning Rangers et Astal
(cache émulé) ; huit jeux de référence aux mêmes écrans sur 6000 images ; 36 jeux de test
aux mêmes écrans (25 images finales identiques à la passe précédente, 11 décalées dans le
temps). Mass Destruction toujours sans son introduction (à reprendre, décision de Francois).

## Cache toujours émulé, suite (5 décembre 2026)

Demande de Francois : le cache est émulé sur toute la partition 0x0 et toujours actif
(`enableCache` ne regarde plus l'option `kronos_usecache`). Le dynarec lit ses instructions
par le cache dans son code natif, avec la même règle que l'interpréteur (un accès par mot long
ou par cible de saut) ; traces dynarec = interpréteur.

Deux jeux ont alors changé de comportement, aucun à cause du cache lui-même :

- **Mortal Kombat II** s'arrêtait après le logo : une instruction rejouée après un bus
  suspendu (DMA du SCU, créneau VDP2) relisait le port de données du bloc CD. Corrigé
  (`SH2_BUS_STALLED`) ; détail dans `ORDONNANCEUR.md`.
- **Mass Destruction** perdait son introduction : course entre les deux SH-2 dans la file de
  commandes du jeu, le flux de commandes du bloc CD étant identique. Corrigé par une fenêtre
  d'entrelacement fin après chaque écriture en RAM par la zone sans cache ; détail dans
  `ORDONNANCEUR.md`.

Outil : `KRONOS_CACHE_STALE=1` signale aussi les instructions exécutées depuis une voie qui
ne suit plus la mémoire (aucune sur Mortal Kombat II : le cache n'y était pour rien).

### Code décodé gardé quand une ligne quitte le cache

Le code décodé d'une ligne était oublié à chaque remplacement : Virtua Fighter 2 (1500
images) passait 21 millions d'instructions par l'interpréteur pour les redécoder, et le
dynarec perdait ses blocs d'autant. Or ce code a été lu dans la ligne, qui vaut la mémoire
sauf si une écriture a été gardée hors du cache. Chaque voie porte donc un bit `cacheKept`
(`sh2core.h`) : posé quand une écriture d'un autre processeur, d'un DMA ou du processeur
lui-même par la zone sans cache touche une ligne présente (`SH2KronosWriteNotify`), ou quand
le tableau de données est écrit ; posé pour toutes les lignes valides quand le cache est
rallumé (cache éteint, les écritures ne les mettaient pas à jour). Au remplacement et à la
purge (totale ou associative), le code décodé n'est oublié que pour une voie notée. Virtua
Fighter 2 : 21 millions → 0,14 million d'instructions interprétées.

Deux artefacts de l'émulateur ont été retirés au passage, vérifiés par l'égalité des traces
de l'interpréteur avec et sans ce changement (Virtua Fighter 2, 1500 images) :

- un changement de ligne effaçait aussi les crochets de la table (retour d'interruption,
  bibliothèque de sauvegarde du BIOS) : ils sont maintenant gardés (`SH2KronosIsHook`) ;
- le décodage d'une instruction (`SH2MappedMemoryFetchWord`) changeait l'état du bus du
  processeur (`isAccessingCPUBUS`), donc le blocage pendant un DMA du SCU, selon qu'une
  adresse était déjà décodée ou non : il n'y touche plus ; la lecture d'instruction est
  comptée par `SH2InstrFetch` à chaque exécution.

### Bibliothèque de sauvegarde émulée (BUP) et cache

Avec le code décodé gardé, les crochets de la bibliothèque de sauvegarde (`BUPInstallHooks`,
`sh2int.c`) ne sont plus effacés par hasard au premier remplacement de ligne : les fonctions
émulées de `bios.c` servent vraiment. Panzer Dragoon II Zwei affichait alors « The file could
not be saved » : `DeleteSave` écrit la RAM de sauvegarde par accès direct (`DMAMappedMemory*`)
alors que `FindSave` la relit par le processeur, donc par son cache (la RAM de sauvegarde est
dans la partition 0x0) ; la vérification après écriture ne retrouvait pas le fichier.
`GetDeviceStats` rend maintenant les adresses de la RAM de sauvegarde et de la cartouche dans
la zone sans cache (0x2...). Le jeu sauvegarde et continue.

## Zones derrière le SCU : bus A et B (5 décembre 2026)

Banc `outils/temps-sh7604/scu/lancer_scu.sh` : le SH7604 et le SCU de MiSTer simulés ensemble
(Verilator), câblés comme dans `Saturn.sv` (`banc_scu.sv`). Le module sort les bus A, B et C du
SCU et ses entrées d'interruption : il sert aussi de modèle partagé pour l'étude des DMA et des
interruptions du SCU. Registres d'attente du bus A posés comme par le BIOS (ASR0 = ASR1 =
0x1FF01FF0, AREF = 0x1F, relevés dans Kronos). Code en cache, RAM haute, seconde passe ; en
cycles du SH-2 par accès, une fois retirée la référence (16 NOP) :

| Zone | lecture longue | lecture de mot | écriture enchaînée | écriture isolée |
|---|---|---|---|---|
| registres du SCU | 7,5 | — | 2,9 (long) | ≈ 0 |
| bloc CD, registres | 16,8 | 16,8 | 4,5 (mot) | — |
| bloc CD, port de données | 28,3 | — | — | — |
| cartouche (bus A, CS0) | 51,6 | — | 21,9 (mot) | — |
| VRAM du VDP2 | 19,8 | 20,0 | 4,5 (long), 3,6 (mot) | ≈ 0 |
| registres du VDP2 | — | 19,8 | 3,6 (mot) | — |
| VRAM du VDP1 | 18,8 | — | 7,1 (long) | — |
| registres du VDP1 | — | 19,0 | — | — |
| RAM du SCSP | 28,0 | — | 11,9 (long) | — |
| registres du SCSP | — | 28,0 | 9,8 (mot) | — |

Ce que montre `SCU.sv` : une lecture tient le processeur jusqu'à la fin de l'accès sur le bus
A ou B ; une écriture est prise dans un tampon de deux entrées du SCU et le processeur continue
(« écriture isolée ≈ 0 ») ; seule l'écriture suivante, ou une lecture, attend que le tampon se
vide (« écriture enchaînée »).

Appliqué dans Kronos (`sh2core.c`, genres 4 à 10 de `sh2MemKind`) : lecture = coût du tableau,
après la fin des écritures en tampon ; écriture = occupation du tampon (`scuUntil`, par
processeur), que l'accès suivant à une zone du SCU attend. Les attentes propres au VDP1 déjà
présentes dans `vdp1.c` (changement de rangée de sa VRAM) restent : elles viennent de la cible.

PROVISOIRE : cibles du bus B prêtes tout de suite dans le banc (créneaux d'accès à la VRAM du
VDP2, VDP1 occupé à dessiner, SCSP : non modélisés ; les attentes de ces cibles dans MiSTer
dépendent de sa mémoire, pas de la Saturn) ; bloc CD : attente de `YGR019.sv` recopiée dans le
C++ (FIFO prête) ; mêmes valeurs cache allumé ou éteint ; un tampon par processeur alors que le
SCU est commun aux deux ; écriture longue au bloc CD et écriture de mot au VDP1 déduites.

