# Banc de test du DSP de la SCU

Vérifie le DSP de la SCU de Kronos (`yabause/src/sys/scu/src/scudsp.c`) instruction par
instruction et programme par programme. Rien ici n'est compilé dans l'émulateur.

## Lancer

```bash
tests/scu-dsp/lancer.sh                       # Kronos (et Mednafen) contre le modèle : 22,9 millions d'essais, 2 à 3 min
tests/scu-dsp/lancer.sh --mister              # d'abord le modèle contre le DSP de MiSTer simulé (10 min de plus, Docker)
tests/scu-dsp/lancer.sh --enregistrer         # après un changement voulu du DSP de Kronos
tests/scu-dsp/lancer.sh /chemin/autre/copie   # le même banc sur une autre copie des sources
banc-scu-dsp-build/<copie>/banc --vitesse     # temps d'une boucle de calcul (BANC_TRANCHE=cycles par appel, BANC_NOP=1)
banc-scu-dsp-build/<copie>/banc --cat 5 --debut 34188 --nombre 1    # un essai précis
```

`lancer.sh` rend 0 si Kronos n'a aucun écart avec le modèle et si l'empreinte de ses
résultats est celle de `reference/empreinte.txt`. Le rapport est dans
`banc-scu-dsp-build/<copie>/rapport.txt`.

## Les références, dans l'ordre fixé par Francois (5 décembre 2026)

1. **Le cœur MiSTer** (`rtl/Saturn/SCU/DSP.sv`, MiSTer-devel/Saturn_MiSTer), simulé par
   Verilator : référence prioritaire.
2. **Mednafen** (`src/ss/scu_dsp_*.cpp`, `scu.inc`), compilé tel quel dans le banc.
3. **Le manuel de la SCU** (ST-097-R5-072694, chapitre 4).

Quand MiSTer et Mednafen sont d'accord, ils l'emportent sur le manuel ; quand ils diffèrent,
MiSTer l'emporte et le cas est listé plus bas.

Le banc quotidien n'a besoin ni de Verilator ni de Docker : il compare Kronos à un **modèle
de référence en C** (`dspref.c`), écrit d'après le manuel et aligné sur MiSTer. Ce modèle
est validé à part : il doit passer par les mêmes états que le DSP de MiSTer simulé, à
chaque cycle, sur tous les essais (`mister/`, `lancer.sh --mister`). Résultat au
5 décembre 2026 : 22,9 millions d'essais, aucun écart.

Ni le source de MiSTer ni celui de Mednafen ne sont dans le dépôt : `mister/adapte.py` et
`mednafen/adapte.py` lisent leurs copies locales (`MISTER`, `MEDNAFEN`) à la construction.

## Ce qui est vérifié

Chaque essai part d'un état tiré (valeurs limites et aléatoires dans AC, P, RX, RY, les
quatre banques de RAM, CT0 à CT3, TOP, LOP, les drapeaux S Z C V), charge un programme et
le lance par les ports comme le fait le SH-2. On compare à l'arrêt : AC, P, RX, RY, CT0 à
CT3, PC, TOP, LOP, S, Z, C, V, E, EX, le port d'état relu, les 256 mots de RAM de données,
les 256 mots de RAM de programme, les mots échangés avec les bus par le DMA, et le nombre
d'instructions exécutées (donc le coût des sauts, de LPS, de BTM).

| Catégorie | Essais | Contenu |
|---|---|---|
| Commandes d'opération | 17 956 864 | tous les champs : 16 codes ALU × 64 bus X × 64 bus Y × toutes les sources et destinations du bus D1 |
| Instruction quelconque | 2 000 000 | 32 bits au hasard, codes indéfinis compris |
| MVI | 131 072 | 16 destinations × 128 conditions × drapeaux, avec et sans T0 |
| JMP | 32 768 | 128 conditions × drapeaux, quatre contenus de la case de retard (dont un autre saut) |
| LPS et BTM | 200 000 | LOP de 0 à FFFH, toute instruction répétée |
| DMA | 65 536 | les 1024 combinaisons des bits 17 à 8, comptes immédiats ou en RAM (0, 1, 255…), programme qui continue, chargement de programme |
| Programmes au hasard | 2 000 000 | 2 à 30 instructions |
| Programmes avec ports | 500 000 | arrêt, pause, reprise, pas à pas, lecture de l'état en cours d'exécution |

Deux sortes d'essais n'ont pas de résultat à comparer, et sont comptées à part :

- **sans fin** : le programme ne s'arrête pas dans le temps imparti ;
- **selon la durée** : l'état d'arrêt dépend du temps que met le DMA sur le bus. C'est le cas
  d'une instruction conditionnelle sur T0, d'un chargement de programme non suivi d'un MVI
  vers PC (les mots sont rangés là où PC se trouve à chaque mot), d'un arrêt par le SH-2
  pendant qu'un DMA a fait attendre le programme. Le banc le détecte en rejouant le modèle
  avec un bus plus rapide et plus lent.

Le DMA est servi par le banc à la place de la SCU : les adresses lues et écrites (RA0, WA0,
pas d'adresse, maintien) ne sont pas encore vérifiées. Elles le seront avec la SCU entière
(voir « Ce que le banc ne couvre pas »).

## Ce que le matériel fait et que le manuel ne dit pas

Tiré du cœur MiSTer, confirmé par Mednafen sauf mention contraire.

- **Une instruction d'avance.** Le DSP lit l'instruction suivante pendant qu'il exécute
  la courante. Un saut (JMP, MVI vers PC, BTM) ne change que PC : l'instruction déjà lue
  s'exécute encore. Un saut placé dans cette case de retard est pris lui aussi. Le premier
  cycle après le chargement de PC ne fait que lire la première instruction.
- **PC relu** sur le port d'état est le pointeur de lecture : après END à l'adresse a, on
  relit a + 2.
- **La lecture du port d'état efface V et E.** V est collant : mis par ADD, SUB, AD2,
  jamais remis à zéro par le programme.
- **AD2** calcule S, Z, C et V sur 48 bits. Les opérations sur 32 bits laissent les 16 bits
  hauts de l'ALU à ceux de AC.
- **Conditions** : le bit 24 donne le sens, les bits 22 à 19 désignent T0, C, S, Z, dans
  n'importe quelle combinaison. Sens 1 : vraie si l'un des drapeaux désignés est à 1.
  Sens 0 : vraie si tous sont à 0. Un JMP dont le bit 25 est à 0 saute toujours.
- **LOP** a 12 bits. LPS et BTM le décrémentent toujours : à 0 il repasse à FFFH. LPS
  fait exécuter l'instruction suivante LOP + 1 fois, un cycle par exécution.
- **Compte de DMA** : 8 bits, 0 vaut 256. Un compte en RAM ne garde que ses 8 bits bas.
- **Pendant un DMA** le programme continue, sauf s'il touche à la banque de RAM du
  transfert, à RA0, à WA0 ou lance un autre DMA : il attend alors la fin du transfert.
- **Chargement de programme par DMA** : les mots sont rangés à partir de PC. Avec un MVI
  vers PC juste après (l'usage normal), le programme s'arrête, les mots vont à partir de la
  nouvelle adresse, puis PC reprend à TOP, c'est-à-dire après le MVI.
- **Pas à pas (ES)** : un cycle. **Pause (EP)** : le programme s'arrête, EX relu vaut 0.

### Où MiSTer et Mednafen diffèrent (MiSTer retenu)

| Cas | MiSTer | Mednafen |
|---|---|---|
| Le bus X et le bus D1 écrivent P dans la même instruction | X l'emporte | D1 l'emporte |
| Le bus X et le bus D1 écrivent RX dans la même instruction | X l'emporte, et les incréments de CT dus à D1 n'ont pas lieu | D1 l'emporte, incréments faits |
| D1 écrit dans une banque lue par X, Y ou D1 dans la même instruction | l'écriture a lieu, CT n'avance pas | pas d'écriture |
| LPS dont l'instruction répétée arrête le programme (END) : LOP et PC à l'arrêt | voir `rapport.txt`, classe LPS | une unité d'écart |
| DMA vers D0 depuis une « banque » 4 à 7 | la banque désignée par les deux bits bas, relue sans avancer | FFFFFFFFH |

## Écarts de Kronos avant la réécriture (5 décembre 2026)

Le DSP d'origine (dans `scu.c`) avait 3 208 454 essais en écart sur les 17 956 864
commandes d'opération, 22 564 sur 131 072 MVI et 25 610 sur 32 768 JMP ; les autres
catégories faisaient planter le banc (un compte de DMA lu en RAM n'était pas borné, le
chargement de programme écrivait au-delà de la RAM de programme). Par sorte :

| Écart | Kronos faisait | Matériel |
|---|---|---|
| V | jamais calculé ; la lecture du port n'effaçait ni V ni E | collant, effacé à la lecture |
| Z de AD2 | testé sur 64 bits | sur 48 bits |
| LOP | 16 bits par `MOV [s],LOP` ; pas de décrément à 0 | 12 bits ; repasse à FFFH |
| LPS | LPS et l'instruction suivante en alternance, deux cycles par tour | un cycle par tour |
| Saut dans une case de retard | ignoré | pris |
| JMP avec des bits de condition sans le bit 25, conditions combinées | pas de saut | voir plus haut |
| `MOV MCx,MCx` | CT avance | CT ne bouge pas |
| D1 vers MCx avec lecture de MCx par X ou Y | écrit à CT + 1 | écrit à CT |
| P ou RX écrits par X et D1 | D1 l'emporte | X l'emporte |
| Compte de DMA nul | aucun mot | 256 mots |
| PC relu | à jour seulement après END | toujours |
| ES, EP | sans effet | pas à pas, pause |
| Coût d'un saut pris | l'instruction de la case de retard ne coûtait rien | un cycle chacune |
| Cycles impairs passés à `ScuExec` | perdus | — |

Depuis la réécriture : aucun écart.

## Ce que le banc ne couvre pas

- Les **adresses du DMA** du DSP (valeur de RA0 et WA0 après un transfert, pas d'adresse,
  bit de maintien, bus A, B ou C) et sa **durée** : elles dépendent de la SCU et des bus.
  Dans `scudsp.c` elles suivent la lecture de `SCU.sv` et portent `PROVISOIRE` ; elles seront
  vérifiées avec la SCU entière.
- Les écritures de RAM de données et de programme par les ports pendant que le programme
  tourne.
- L'interruption de fin de programme vue du SH-2 (elle relève du banc de la SCU).

## Fichiers

| Fichier | Rôle |
|---|---|
| `dspref.c`, `dspref.h` | modèle de référence, au cycle près |
| `essai.h` | description d'un essai, pilote commun au modèle et à MiSTer simulé, comparaison |
| `tirage.h` | tirage des essais par catégorie |
| `instr.h` | résultat d'un essai au niveau de l'instruction (Kronos, Mednafen), journal des bus |
| `banc.c` | Kronos et Mednafen contre le modèle, rapport, empreinte, mesure de vitesse |
| `kronos_colle.c` | branche `scu.c` et `scudsp.c` de Kronos sur le banc |
| `mednafen/` | assemble et branche le DSP de Mednafen (`adapte.py`, `cale.h`, `bus.h`, `colle.cpp`) |
| `mister/` | modèle contre le DSP de MiSTer sous Verilator (`adapte.py`, `ram_sim.sv`, `valide.cpp`, `construire.sh`) |
| `construire.sh`, `lancer.sh` | construction et lancement |
| `reference/empreinte.txt` | empreinte enregistrée des résultats de Kronos |
