# Cache du SH-2 : réalignement sur le matériel

Décision de Francois (4 décembre 2026) : « il faut réaligner le fonctionnement du cache en
se rapprochant du matériel ». Référence unique : SH7604 Hardware Manual (ADE-602-085C),
section 8 (texte extrait dans `saturnVulkan-refs/sh7604-docs/sh7604_hardware_manual.txt`,
lignes 9528 à 10220). État : analyse faite, plan proposé, rien de changé encore sauf la
purge sans `memset` (voir `ORDONNANCEUR.md`).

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
