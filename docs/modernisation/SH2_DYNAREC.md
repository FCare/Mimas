# Recompilateur dynamique SH-2

Demande de Francois (4 décembre 2026) : un dynarec SH-2 plus rapide que l'interpréteur
actuel **et exact**. Cibles : Linux x86-64 et Android ARM64. C'est l'étape 6 de
`SH2_VITESSE.md`.

État : écrit pour x86-64 et ARM64, exact sur tout ce qui a été vérifié. Fusionné dans
`modernisation` et cœur SH-2 par défaut (`SH2CORE_KRONOS_DYNAREC`, 10) sur décision de
Francois (4 décembre 2026). `KRONOS_SH2=interp` choisit l'interpréteur.

## Pourquoi les anciens dynarecs ont été retirés

- Le premier (`sh2_dynarec`, 21 000 lignes, retiré par le commit 6b514e006) avait sa propre
  sémantique des instructions et comptait les cycles par bloc : il divergeait de
  l'interpréteur (« old and buggy »).
- Le second (`sh2_dynarec_devmiyax`, commit 0bb04e56c : « still slower than standard
  interpreter on x86 ») recopiait un gabarit d'assembleur par instruction, avec un
  séparateur entre deux instructions (PC, compteur) et des accès mémoire par pointeur de
  fonction. Il faisait donc le même travail que l'interpréteur, dont les gestionnaires sont
  déjà spécialisés par code d'instruction, sans rien enlever.

Leçons retenues : ne pas avoir une seconde sémantique à maintenir à côté de l'interpréteur,
et ne compiler que là où l'on enlève vraiment du travail (répartition, PC, cycles, T, accès
aux registres, boucles).

## Principe : l'interpréteur reste la référence

Le dynarec est une couche au-dessus de l'interpréteur (`sh2int.c`), pas un second cœur.

- **Il ne compile que ce que l'interpréteur a déjà décodé.** Un bloc couvre des entrées
  consécutives de `cacheCode` qui contiennent toutes le gestionnaire de l'instruction lue
  en mémoire. Le premier passage sur une instruction reste donc fait par l'interpréteur
  (`decode`, avec sa lecture mémoire et ses effets : pénalité de rangée, accès au bus).
- **Toute écriture dans `cacheCode` passe par `cacheSet`**, qui prévient le dynarec
  (`SH2DynCacheWrite`) quand l'entrée est couverte par un bloc. Entrée remise à `decode`
  (écriture dans le code) ou remplacée par un crochet (`decodeInt`, `outOfInt`, crochets
  BUP) : le bloc est **suspendu** (compteur d'écarts non nul, mot placé devant son code) et
  l'interpréteur reprend, instruction par instruction, par `cacheCode`. Entrée revenue au
  gestionnaire d'origine : le bloc repart. Entrée devenue une autre instruction : le bloc
  est **tué**. Le code natif en cours d'exécution sort à la fin de l'instruction (drapeau
  `exitFlag`, testé après chaque instruction qui a appelé du C).
- **Les accès mémoire appellent les mêmes fonctions** (`SH2MappedMemoryRead*/Write*`), avec
  `regs.PC` et `cycles` aux valeurs que le gestionnaire aurait à ce moment-là (PC de
  l'instruction ; destination − 2 dans un créneau de retard ; cycles du branchement déjà
  comptés avant le créneau).
- **La tranche finit au même cycle** : test `cycles >= target_cycles` après chaque
  instruction, sauf après celles qui retiennent les interruptions (`SH2next`,
  `doNotInterrupt`). À la sortie, on note le bloc et l'instruction où l'on s'est arrêté ; la
  tranche suivante reprend là (chaque instruction d'un bloc est un point d'entrée).
- **Le créneau de retard est relu à chaque exécution** par le chemin mémoire, comme
  `SH2delay`, et comparé à l'instruction compilée ; s'il a changé, c'est le C qui l'exécute
  (`SH2KronosDelaySlotExec`). Une instruction illégale en créneau passe toujours par le C.
- **Ce qui n'est pas traduit appelle le gestionnaire de l'interpréteur** : RTE, TRAPA,
  SLEEP, LDC SR, LDC.L SR, codes illégaux, `BRA` sur place (fin de bloc, retour au
  répartiteur) ; DIV1, MAC.L, MAC.W, TAS.B, TST.B/AND.B/XOR.B/OR.B (le bloc continue).
  Dans un créneau de retard, les instructions relatives au PC (MOVA, MOV @(disp,PC))
  passent aussi par leur gestionnaire.
- `ExecSave` (bus occupé) et le cœur de débogage ne changent pas.

Trois raccourcis seulement s'écartent de la traduction instruction par instruction ; ils
donnent le même état :

1. **SR dans un registre hôte**, rangé dans le contexte avant tout appel au C et à la
   sortie, relu après un gestionnaire.
2. **Boucle de décompte `DT Rn ; BF` sur elle-même** : avant le DT, on saute d'un coup les
   m tours que la tranche et Rn permettent, m = min((target − 1 − cycles) / 4, Rn − 1). Ces
   tours n'ont d'effet que sur Rn, T et les cycles ; les tours restants sont exécutés
   normalement. Non appliqué si la tranche est déjà finie (instruction forcée par
   `doNotInterrupt`).
3. **Accès directs à la RAM haute** : si l'adresse est dans la zone 0x060, dans la même
   rangée que le dernier accès (`SH2DynMem.hwKey`, tenu par `memory.c`), que les
   gestionnaires de la zone sont ceux d'origine (pas de cache émulé, pas de point d'arrêt
   mémoire) et que l'état d'accès au bus ne changerait pas, la fonction mémoire ne ferait
   que lire ou écrire : le code natif le fait lui-même. Pour une écriture, il faut en plus
   une adresse alignée et une page de 4 Ko où aucun des deux processeurs n'a de code décodé
   (`SH2DynMem.hwCode`, tenu par `cacheSet` et `notify`) : l'invalidation n'aurait rien à
   faire. Dans tous les autres cas le code appelle la fonction. Conséquence : le compteur
   d'appels à l'invalidation affiché par `KRONOS_TIMING` ne compte plus ces écritures.

Ajoutés avec l'étape 5 (détail et pièges dans `ORDONNANCEUR.md`) :

4. **SLEEP** : les tours de 3 cycles jusqu'à la fin de la tranche sont comptés d'un coup.
5. **Boucles d'attente** (`SH2DynWait`) : un bloc qui boucle sur sa première instruction
   par BT ou BF sans rien écrire, revenu trois fois au même état dans le même appel à
   `Exec`, saute les tours qui tiennent avant la fin de la tranche. Les lectures qui ne
   vont pas droit en RAM haute passent par `dynReadByte/Word/Long`, qui les classent : RAM
   et BIOS, registre d'état du FRT (les tours sautés s'arrêtent avant le prochain événement
   du compteur), autre périphérique (jamais de saut). `KRONOS_SH2DYN_NOWAIT=1` désactive
   le saut.

Hypothèse à connaître : les fonctions mémoire ne modifient pas les registres du SH-2 qui
exécute (vérifié à la lecture : seuls les gestionnaires d'instruction, le BIOS émulé et les
remises à zéro, faites hors tranche, y touchent).

## Organisation du code

| Fichier | Rôle |
|---|---|
| `core/sh2/sh2_kronos/src/sh2dyn.c` | blocs, tables (hachage par PC, listes par page de 64 entrées), répartiteur (`SH2KronosDynarecExec`), traduction des instructions (`body`, `translate`), sorties |
| `core/sh2/sh2_kronos/src/sh2dyn_x64.h` | émetteur x86-64 (System V) : rbx contexte, r13 état du dynarec, r12d cycles, r14d SR, r15 `SH2DynMem` |
| `core/sh2/sh2_kronos/src/sh2dyn_a64.h` | émetteur ARM64 : x19, x20, w21, w22, x23, même interface (`be_*`) |
| `core/sh2/sh2_kronos/include/sh2dyn.h` | interface avec `sh2int.c` et `memory.c`, réglages du banc |
| `sh2int.c` | `cacheSet` et `notify` préviennent le dynarec ; `SH2KronosIsHook` ; cœur `SH2KronosDynarec` |
| `sh2_opcodes.c` | `SH2KronosDelaySlotExec` (créneau de retard exécuté par le C) |
| `sys/memory/src/memory.c` | `HW_BANK_SET`, `SH2DynMemRefresh` : clé des accès directs à la RAM haute |

La traduction est écrite une seule fois, contre une trentaine de primitives (`be_ld`,
`be_stop`, `be_setcc`, `be_call`...) que chaque émetteur fournit. Les registres du SH-2
restent dans le contexte (opérandes mémoire) ; seuls les cycles et SR sont en registres.

Déroulement : le répartiteur cherche un bloc quand il arrive d'un bloc ou après un saut
(pas à chaque instruction interprétée). Un début de bloc vu `SH2DynThreshold` fois (4 ;
`KRONOS_SH2DYN_THRESHOLD`) est compilé : jusqu'à 64 instructions, jusqu'au premier
branchement inconditionnel ou à la première entrée non compilable. Les branchements vers
une adresse connue sont liés directement au bloc de destination (dont l'en-tête teste le
compteur d'écarts) ; un saut dans le bloc lui-même ne repasse pas par le répartiteur. Les
sauts calculés (RTS, JMP, JSR, BRAF, BSRF) reviennent au répartiteur. Le code est émis
dans une zone de 48 Mo ; quand elle est pleine, tout est jeté d'un coup. Si le système
refuse la mémoire exécutable, le cœur se comporte comme l'interpréteur.

Zones compilées : BIOS, RAM basse, RAM haute (les trois lues sans effet de bord). Ailleurs
(cartouche, RAM son, VRAM, tableau de données), l'interpréteur.

`KRONOS_SH2DYN_STATS=1` écrit les compteurs à l'arrêt (blocs compilés, tués, entrées en
code natif, instructions interprétées, recherches, liens).

## Vérifier

L'exactitude se vérifie par comparaison avec l'interpréteur, jamais par un autre émulateur.

1. `tests/sh2/lancer.sh` : le banc passe aussi le dynarec, dans ses deux modes (tout
   compiler à la première visite ; compiler à la deuxième visite ce qui est décodé). Les
   trois empreintes doivent être celle de `tests/sh2/reference`. Mode à la main :
   `BANC_SH2=dynarec [BANC_DYN_SEUIL=2] banc-sh2-build/<copie>/banc`.
2. `frontend/test/sh2-dynarec.sh "<jeu>" [images] [passes]` : interpréteur puis dynarec sur
   un jeu ; `KRONOS_SH2_TRACE=<fichier>` écrit à chaque image un condensé des registres et
   des cycles des deux SH-2 et de toute la RAM de travail ; les deux fichiers doivent être
   identiques. Le script donne aussi les temps « SH-2+SCU ».
3. ARM64 sans téléphone : le banc compilé pour ARM64 et lancé sous `qemu-aarch64`
   (`CC=aarch64-linux-gnu-gcc LDFLAGS=-static tests/sh2/construire.sh . <sortie>`, ou le
   `clang` du NDK ; `qemu-user` et le compilateur croisé viennent d'une image Docker
   Debian, voir la skill `dynarec-sh2`).
4. Après un changement du traducteur, glisser exprès une erreur et vérifier que le banc la
   voit (fait pour le raccourci des boucles : 4543 séquences sur 20 000 en écart).

## Résultats (4 décembre 2026)

Exactitude :

- banc x86-64 : empreinte CD004D938F6DB176 (celle de la référence) pour l'interpréteur et
  les deux modes du dynarec ;
- banc ARM64 sous qemu : même empreinte pour l'interpréteur et les deux modes du dynarec
  (banc complet ; le mode « tout compiler » complet a été passé avant l'ajout des accès
  directs à la RAM, que le banc n'exerce pas, puis sur un extrait avec les sources
  finales) ; le binaire produit par le `clang` du NDK Android donne les mêmes empreintes ;
- neuf jeux, 6000 images, rendu Vulkan : traces identiques à l'interpréteur à chaque image
  (registres et cycles des deux SH-2, RAM haute et basse).

Vitesse (x86-64, i9-9900K, temps « SH-2+SCU » de `KRONOS_TIMING`, 6000 images, une passe,
pendant que d'autres tests tournaient sur la machine : à refaire au calme) :

| Jeu | Interpréteur | Dynarec | Écart |
|---|---|---|---|
| NiGHTS into Dreams | 22,2 s | 16,9 s | −24 % |
| Daytona USA | 19,8 s | 13,4 s | −32 % |
| Guardian Heroes | 21,9 s | 15,5 s | −29 % |
| Virtua Fighter 2 | 18,8 s | 13,8 s | −27 % |
| Sega Rally | 21,4 s | 15,4 s | −28 % |
| Virtual Hydlide | 18,5 s | 14,0 s | −24 % |
| Alone in the Dark | 9,1 s | 6,4 s | −29 % |
| 3D Baseball | 21,5 s | 15,6 s | −27 % |
| Burning Rangers | 24,0 s | 19,5 s | −19 % |

Où va le temps restant (Virtua Fighter 2) : la boucle hors SH-2 coûte environ 0,6 s ; le
reste se partage entre le coût fixe de chaque tranche de 32 cycles (85 millions d'appels à
`Exec`, 94 millions d'entrées en code natif, saut indirect vers le point de reprise), les
298 millions d'appels aux fonctions mémoire et le code natif lui-même.

## Limites et suite

- PROVISOIRE : l'émetteur ARM64 n'a tourné que sous qemu, jamais sur un téléphone ; la
  vitesse sur ARM64 n'est pas mesurée. Le build Android du cœur (`jni/`) ne compile pas
  aujourd'hui pour d'autres raisons (rendu OpenGL, `VERSION`), indépendantes du dynarec.
- PROVISOIRE : les accès directs à la RAM haute et le saut des boucles d'attente ne sont
  pas couverts par le banc (sa mémoire est plate, ses lectures passent toujours par la
  fonction mémoire) ; ils le sont par les traces des jeux.
- À FAIRE (vitesse) : accès directs à la RAM basse ; sauts calculés sans repasser par le répartiteur ; boucles d'attente
  sur un registre interne (FTCSR) ; registres du SH-2 dans des registres hôtes sur ARM64.
- À FAIRE : option libretro pour choisir le cœur (aujourd'hui `KRONOS_SH2=interp` pour
  l'interpréteur) ;
  Windows (mémoire exécutable, convention d'appel) : le cœur y retombe sur l'interpréteur.
- Le coût par tranche de 32 cycles borne le gain : il se traite avec l'ordonnancement
  (étape 5 du plan général), pas dans le dynarec.
