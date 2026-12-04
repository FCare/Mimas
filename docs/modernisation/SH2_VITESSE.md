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
