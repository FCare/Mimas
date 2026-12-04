# Vitesse des SH-2 : plan d'amélioration (évaluation du 4 décembre 2026)

Demande de Francois : évaluer un plan pour accélérer les SH-2, premier poste de temps.

## Où va le temps aujourd'hui (VF2, Vulkan, 3000 images)

Mesures `KRONOS_TIMING=1` (temps réel de la boucle principale) et profil
`frontend/test/profil/profil.sh` (échantillons de temps processeur ; pris pendant qu'une
campagne de tests chargeait la machine, à refaire au calme).

- Boucle principale : SH-2 + SCU 10,4 s, événements VDP 4,4 s, son 1,6 s, SMPC + CD 0,4 s
  (retro_run 17,1 s).
- Profil du fil principal, hors décompression du zip au chargement (`inflate_*`, environ
  2,3 s, une seule fois) :
  - `SH2KronosInterpreterExec` 11,8 % (boucle de répartition, gestionnaires en ligne) ;
  - `notify` + `SH2KronosWriteNotify` 8,5 % : **chaque écriture** d'un SH-2 (ou d'un DMA)
    invalide le code décodé de cette adresse, pour les deux processeurs et les deux alias
    (jusqu'à 8 boucles par écriture), même dans une page où rien n'a jamais été exécuté ;
  - lectures mémoire (`SH2MappedMemoryRead*`, `HighWramMemoryRead*`, `T2ReadLong`) ≈ 6 % :
    `switch` sur la zone, puis pointeur de fonction par tranche de 64 Ko ;
  - surcoût par tranche ≈ 6 % : `sh2ExecuteSync`, `SH2Exec`, `FRTExec`, `ScuExec`,
    `ScuDmaCheck`, `setupBusConcurrency`, `SH2bf`… Les deux SH-2 et le SCU avancent par
    tranches de **32 cycles** (`MIN_STEP_RUN`, yabause.c) : environ 90 millions de tranches
    pour 3000 images, avec à chaque fois le test des interruptions, du FRT, du WDT, du DMA
    et du SCU.
- Le fil son attend les SH-2 en tournant (`hz_wait_until` : la moitié du temps processeur
  des autres fils). Sans effet sur un PC à 16 fils, mais il prend un cœur entier sur un
  téléphone.
- Écart à comprendre : le fil principal consomme nettement moins de temps processeur que
  son temps réel. Une partie de la boucle attend donc (GPU, lecture de l'image par
  `kronos-run`, réveils de fils). C'est à mesurer avant tout le reste.

## Plan proposé (par ordre, chaque étape vérifiable seule)

Règle : le comportement émulé ne change pas. Les empreintes des 8 jeux de référence et des
36 jeux de test (`JEUX_DE_TEST.md`) restent identiques, et `determinisme.sh` stable.

0. **Mesurer juste** (petit). Temps processeur du fil (`CLOCK_THREAD_CPUTIME_ID`) à côté du
   temps réel pour chaque famille de `KRONOS_TIMING` ; nombre de tranches ; attentes du fil
   principal (GPU, sémaphores). Au calme, sur VF2 et deux jeux qui chargent le SH-2 esclave
   (Sega Rally, Burning Rangers).
1. **Invalidation du code décodé à la page** (petit, gain attendu 5 à 8 % du fil principal).
   Une table par processeur des pages de 4 Ko qui contiennent du code décodé ;
   `SH2KronosWriteNotify` ne touche une page que si elle en contient (cas courant : données,
   piles, tampons). Une seule boucle pour les alias.
2. **Surcoût par tranche** (moyen, 3 à 6 %). Interruptions, FRT, WDT, DMA et SCU testés
   seulement quand un événement est dû : chaque bloc donne la date de son prochain
   événement, la tranche saute les autres. La taille de tranche (32 cycles) ne change pas :
   c'est elle qui fixe l'entrelacement maître/esclave.
3. **Lectures mémoire directes** (moyen, 3 à 5 %). Pour la RAM haute et basse et le BIOS,
   lecture par pointeur direct quand la zone n'a pas d'effet de bord. Les pénalités d'accès
   au bus (`SH2UpdateABusAccess`, `setupBusConcurrency`) restent appelées comme aujourd'hui.
4. **Interpréteur par blocs** (gros, ×1,5 à ×2 sur la partie interprétation). Aujourd'hui
   chaque demi-mot a son pointeur de gestionnaire (`cacheCode`), choisi au premier passage.
   Version par blocs : une suite d'instructions décodée une fois (gestionnaire, opérandes,
   cycles), exécutée sans repasser par la table, arrêtée au cycle près quand la tranche est
   finie (c'est indispensable pour garder l'entrelacement), invalidée par page comme en 1.
   Compatible avec la chronologie au cycle prévue (chaque instruction garde son coût).
5. **Attente du fil son** (petit). Tourner un court moment, puis dormir sur un futex.
   Utile surtout sur Android.
6. **Recompilation dynamique** (très gros, à décider plus tard). L'ancien dynarec de Kronos
   a été retiré (plus lent que l'interpréteur sur x86, bogué : commits 0bb04e56c, 6b514e006).
   À n'envisager que si les étapes 1 à 4 ne suffisent pas pour les cibles faibles (Android),
   en x86-64 et ARM64. Les recompilateurs SH-2 existants ont des licences à vérifier
   (Kronos est en GPL).

Non retenu : faire tourner le maître et l'esclave dans deux fils. Ils échangent sans cesse
par la mémoire partagée (sémaphores, files de commandes) ; il faudrait se synchroniser toutes
les 32 cycles pour garder le même comportement, ce qui coûterait plus que le gain.

## Estimation

Les étapes 1 à 3 (une à deux journées) devraient retirer 10 à 20 % du temps des SH-2.
L'étape 4 (plusieurs jours) apporterait le gros du gain. Chaque étape se vérifie par les
empreintes : comme le comportement ne change pas, toute différence est un défaut.

## Résultats (4 décembre 2026, branche `sh2-vitesse`)

Plan mis en œuvre, étapes 0 à 5. Le comportement émulé est inchangé : mêmes empreintes sur
les 8 jeux de référence et les 36 jeux de test, `determinisme.sh` stable, banc du jeu
d'instructions (`tests/sh2`) à l'empreinte enregistrée. Détail des vérifications et des
mesures dans `ETAT.md`.

Temps « SH-2 + SCU » de la boucle principale, 3000 images, rendu Vulkan, machine calme
(minimum de plusieurs passes ; les mesures sous charge varient de 10 %) :

| Jeu | Avant | Après |
|---|---|---|
| Virtua Fighter 2 | 11,7 s | 8,3 s |
| Sega Rally | 14,8 s | 11,3 s |
| Burning Rangers | 13,7 s | 10,6 s |

(Mesure finale du soir, binaires alternés ; les chiffres par étape du tableau suivant
viennent d'une passe plus calme, où VF2 allait de 10,8 s à 7,6 s.)

| Étape | Ce qui a été fait | Effet (VF2) |
|---|---|---|
| 0 | `KRONOS_TIMING=1` : temps réel et temps processeur de la boucle, tranches, attente du fil son, compteurs de l'invalidation ; `=2` : temps processeur par famille | le fil principal calcule (17,8 s de processeur pour 19,7 s réels), il n'attend presque pas |
| 1 | compte par page de 4 Ko des entrées décodées ; une écriture hors page de code ne parcourt plus rien ; un seul passage pour les alias et les deux processeurs | 10,8 s → 8,35 s |
| 2 | FRT, WDT, DMA des SH-2 et canaux DMA du SCU appelés seulement quand quelque chose est dû ; rattrapage avant tout accès aux registres internes | 8,35 s → 7,8 s |
| 3 | gestionnaires de la RAM haute, de la RAM basse et du BIOS appelés en ligne ; test d'accès au bus sans appel | 7,8 s → 7,6 s |
| 4 | quatre essais, aucun gain net : retirés (voir ci-dessous) | néant |
| 5 | le fil son s'endort sur un futex après 2 ms sans travail | au rythme réel (`kronos-run --pace`), 1500 images : 33,7 s → 17,8 s de temps utilisateur |

Constat sur l'étape 1 : l'essai antérieur noté dans `ETAT.md` (filtre par bit d'instruction,
sans effet) laissait croire que l'invalidation ne pesait pas. Elle pesait près d'un quart du
temps des SH-2 : 568 millions d'appels pour 35 144 entrées effacées, et quatre boucles par
appel.

### Étape 4 : ce qui a été essayé, et pourquoi rien n'est gardé

L'estimation (×1,5 à ×2 sur l'interprétation) était fausse. Les gestionnaires de Kronos
sont déjà spécialisés par code d'instruction (65 536 fonctions aux opérandes figés) et
`cacheCode` est déjà la suite décodée : il ne reste rien à gagner sur le décodage. Chaque
essai garde les gestionnaires d'origine et s'arrête au cycle près ; tous donnent les mêmes
empreintes. Ils restent dans l'historique de la branche (commits `fae7360dd`, `e97e14919`,
`54309aeb6`, puis leurs « Revert »).

1. **Blocs d'entrées consécutives** : l'entrée du PC cherchée une fois, puis parcours
   d'entrée en entrée tant que le PC suit. Aucun effet mesurable (7,6 s → 7,6 s) : la
   recherche (trois lectures en cache) n'était pas le coût.
2. **Blocs d'instructions sur registres** : les 65 gestionnaires sans accès mémoire ni
   branchement, recopiés automatiquement de `sh2_opcodes.c`, exécutés à la suite sans appel
   ni mise à jour du PC et des cycles à chaque instruction ; vérification croisée contre
   les gestionnaires d'origine. Plus lent (7,6 s → 9,2 s) : ces suites ne font que 1,22
   instruction en moyenne (405 millions d'instructions en 331 millions de suites sur VF2),
   et un gestionnaire générique qui extrait ses opérandes coûte plus qu'un gestionnaire
   spécialisé.
3. **Avance rapide des boucles d'attente**. Mesure à l'origine de l'essai : 60 à 65 % des
   instructions exécutées sont des boucles de deux ou trois instructions où un SH-2 attend
   l'autre ou décompte (`dt ; bf` : 31 % des instructions de VF2 ; attente du drapeau de
   capture du FRT par l'esclave : 42 % de celles de Sega Rally). Dans une tranche, seul ce
   SH-2 tourne : on peut sauter des tours sans changer le résultat (décompte calculé d'un
   coup ; boucle revenue deux fois au même état sans effet de bord ; lecture de FTCSR bornée
   par le prochain événement du FRT). Exact : 135 millions de sauts comparés à l'exécution
   tour par tour sur trois jeux. Gain : VF2 −5 %, Sega Rally −3 %, Burning Rangers +7 à
   +12 %. Ces boucles sont les instructions les moins chères (environ 1 ns pièce, bien
   prédites) ; les supprimer rapporte peu, et la surveillance coûte sur tout le reste.
4. **Gestionnaires regroupés à l'édition de liens** (`--section-ordering-file`, les 10 658
   codes réellement exécutés mis côte à côte, les plus fréquents d'abord) : aucun effet. Le
   code des gestionnaires (3 Mo) ne sort donc pas du cache de façon gênante.

### Où va le temps maintenant (VF2, 3000 images, SH-2 + SCU ≈ 7,6 s)

- 1,34 milliard d'instructions SH-2 passent par la boucle de répartition, en 48 millions de
  tranches de 32 cycles (38 millions avec l'esclave).
- Coût par tranche : au plus 1,8 s (mesuré en passant les tranches à 128 cycles, essai non
  gardé puisqu'il change l'entrelacement : 8,4 s → 7,2 s pour trois fois moins de tranches).
- Le reste, environ 5,8 s, est l'exécution des instructions. Hors boucles d'attente, une
  instruction coûte autour de 7 ns : accès mémoire (aiguillage par zone, pénalités de bus et
  de rangée, invalidation à l'écriture), appel indirect mal prédit, instruction du
  créneau de retard relue par le chemin mémoire complet.

### Suite possible (à décider)

- **Ne pas exécuter un SH-2 qui attend.** C'est là qu'est le gros du temps perdu, mais pas
  dans les instructions elles-mêmes : dans les 38 millions de tranches de l'esclave, dont
  la plupart ne font que guetter. L'avance rapide de l'essai 3 sait reconnaître ces boucles
  de façon exacte ; il faudrait la brancher sur l'ordonnanceur à horizons de l'étape 5 du
  plan général (un SH-2 en attente ne reprend qu'à l'événement qui peut le réveiller :
  capture d'entrée, interruption, écriture de l'autre processeur dans la case guettée).
  C'est un changement de chronologie, à faire avec le reste de cette étape.
- **Chemin mémoire** : quelques pour cent encore à prendre (test de page de code en ligne à
  l'écriture, lecture directe du créneau de retard), sans changer le comportement.
- **Recompilation dynamique** (étape 6, non validée) : c'est la seule voie vers un facteur
  1,5 à 2 sur l'interprétation.

### Étape 6 : recompilation dynamique (4 décembre 2026, branche `sh2-dynarec`)

Faite à la demande de Francois, voir `SH2_DYNAREC.md`. Le recompilateur est une couche
au-dessus de l'interpréteur (mêmes fonctions mémoire, même fin de tranche au cycle près) ;
il donne les mêmes traces image par image sur les huit jeux de référence et retire 20 à
30 % du temps SH-2+SCU sur x86-64. Le facteur 1,5 à 2 espéré sur l'interprétation n'est
pas atteint sur le temps total : le coût fixe par tranche de 32 cycles et les accès
mémoire pèsent maintenant plus que les instructions.
