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
