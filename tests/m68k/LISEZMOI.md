# Banc de test du 68000

Vérifie le 68000 du son de Kronos (Musashi, `yabause/src/core/m68k/musashi`, compilé avec
le `m68kconf.h` de Kronos) instruction par instruction : registres, drapeaux, PC, piles,
mémoire et durée en cycles. Rien ici n'est compilé dans l'émulateur.

## Lancer

```bash
tests/m68k/lancer.sh                 # Musashi et Mednafen contre la référence : une seconde (deux à trois minutes la première fois)
tests/m68k/lancer.sh --mister        # recalcule d'abord la référence : FX68K simulé sur tous les tests (2 min, Docker)
tests/m68k/lancer.sh --enregistrer   # après un changement voulu de Musashi
tests/m68k/lancer.sh /chemin/copie   # le même banc sur une autre copie des sources
banc-m68k-build/<copie>/banc banc-m68k-build/sst2 --fx banc-m68k-build/fx/res --fichier DIVS --detail 20 --durees
```

`lancer.sh` rend 0 si Musashi n'a aucun écart, ni de résultat ni de durée, erreurs d'adresse
comprises, si les scénarios d'interruption donnent les mêmes dates que FX68K, et si
l'empreinte de ses résultats est celle de `reference/empreinte.txt`. Le
rapport est dans `banc-m68k-build/<copie>/rapport.txt`.

## Les tests

La suite publique SingleStepTests/680x0 (68000, v1) : 124 fichiers, 8 065 tests par
instruction, 1 000 060 en tout. Chaque test donne un état de départ tiré au hasard
(D0-D7, A0-A6, USP, SSP, SR, PC, les deux mots préchargés, la mémoire touchée), une
instruction, et un état d'arrivée avec la durée. `M68K_TESTS` désigne les `.json.gz`
(par défaut `~/workspace/saturnVulkan-refs/m68k-tests`) ; `convertir.py` les met en binaire.

`essais_perso.py` ajoute ce que le hasard de la suite ne couvre pas : 400 divisions par
zéro (DIVU et DIVS, tous les drapeaux de départ, dividendes limites).

## La référence : le 68000 du cœur MiSTer

Dans l'ordre fixé par Francois (5 décembre 2026) : le cœur MiSTer, puis Mednafen, puis la
documentation.

Le 68000 du cœur MiSTer est **FX68K**, construit à partir du microprogramme du vrai 68000.
`mister/valide.cpp` le simule par Verilator et lui fait passer tous les tests ; ses états
d'arrivée et ses durées deviennent la référence du banc (`banc-m68k-build/fx/res`). Aucun
état n'est forcé dans le processeur : chaque test part d'une remise à zéro, un petit
programme charge les registres, puis un RTE installe SR et PC et précharge les deux mots.
Le passage d'une instruction à la suivante est lu dans le microprogramme, et la fin de
l'instruction dans l'état du bus (détail en tête de `valide.cpp`).

Ce montage est validé par son accord avec la suite : 810 570 tests où FX68K rend
exactement l'état d'arrivée et la durée donnés par la suite. Le reste, ce sont les erreurs
d'adresse (voir plus bas) et 11 403 tests où **la suite se trompe** :

| Instruction | Tests | Ce que la suite donne de faux |
|---|---|---|
| ASR.b, ASR.w, ASR.l | 3 736 | les drapeaux pour un décalage par registre ; Musashi et Mednafen rendent ceux de FX68K |
| DIVS, DIVU | 5 001 | drapeaux et durée ; Mednafen rend ceux de FX68K |
| LINK A7 | 1 005 | la valeur empilée (A7 d'avant le décrément sur le matériel) ; Mednafen comme FX68K |
| CHK | 926 | le drapeau N, quand il n'y a pas de piège |
| ADD.l, SUB.l | 731 | la durée |
| ASL.b, MOVEM.l | 4 | cas isolés |

Le 68000 de Mednafen (`src/hw_cpu/m68k`) est compilé tel quel dans le banc comme second
avis. Il donne les mêmes résultats que FX68K sauf sur CHK (drapeaux), la durée de SUBX et
621 tests de JSR.

## Musashi avant et après (5 décembre 2026)

Sur les 822 348 tests hors erreurs d'adresse :

| | Conformes | Durée différente | Résultat différent |
|---|---|---|---|
| Avant | 773 454 | 33 771 | 15 123 |
| Après | 822 348 | 0 | 0 |

Ce qui a été corrigé dans Musashi (`m68k_in.c`, `m68kcpu.h`, `m68kcpu.c`) :

- **ABCD, SBCD, NBCD** : résultat sur des chiffres hors de 0-9, drapeaux N et V.
- **DIVU, DIVS** : division pas à pas comme le microprogramme, avec sa durée (elle dépend
  des opérandes) ; dépassement : registre inchangé, N et V à 1 ; division par zéro : V et C à
  0, DIVU : N = bit 31 du dividende et Z = mot haut nul, DIVS : Z à 1 ; durée du piège.
- **MULU, MULS** : 38 cycles plus 2 par bit à 1 de la source (MULU) ou par changement de bit
  (MULS), au lieu de 54.
- **CHK** : N suit le signe de Dn, Z, V et C à 0 ; piège en 38 ou 40 cycles selon les
  opérandes, plus le calcul de l'adresse.
- **TAS** en mémoire : 4 cycles de moins.
- **BCHG, BCLR, BSET** sur un registre de données : 2 cycles de moins pour les bits 0 à 15.
- **LINK A7** : empile A7 d'avant le décrément.
- **Bcc** avec un déplacement FFH : saut court de -1 sur 68000 (c'était une instruction illégale).
- **Durées fixes** : ADD, SUB, AND, OR vers Dn et ADDA, SUBA en long depuis un registre
  (8 cycles) ou une valeur immédiate (16) ; les mêmes en octet et en mot depuis une valeur
  immédiate (8, et 12 pour ADDA.W, SUBA.W) ; ADDQ.W et SUBQ.W vers An (8) ; BTST Dn sur une
  valeur immédiate (10) ; ANDI.L vers Dn (16).

En jeu (huit jeux de référence, 3 000 images) : images identiques avant et après ; le son
change sur les huit, comme attendu puisque des durées d'instructions changent.
`kronos-run --son` donne l'empreinte du son, reproductible d'une passe à l'autre.

## Erreurs d'adresse (décembre 2026)

Musashi est maintenant compilé avec `M68K_EMULATE_ADDRESS_ERROR`. La trame du groupe 0 est
celle de FX68K : mot d'état (bits 15-5 de IR, R/W, I/N à 0, FC), adresse fautive, IR, SR au
moment de la faute, PC. Ce qui dépend du microprogramme (PC empilé, durée, effets faits avant
la faute) est lu dans `m68k_aerr.inc`, par gestionnaire de Musashi et rang de l'accès fautif ;
la table est apprise sur les résultats de FX68K :

```bash
banc-m68k-build/son-68k/banc banc-m68k-build/sst2 --fx banc-m68k-build/fx/res --apprendre-ae m68k_aerr.inc
```

(deux passes : la deuxième part de la table de la première). Effets appris : drapeaux de MOVE
déjà posés (N et Z d'après l'opération, le mot fort ou faible, Z enchaîné), V et C remis à
0, lecture avant écriture (CLR, MOVE depuis SR), prédécrémentation pas encore faite ou
faite d'un seul mot, postincrémentation déjà faite (CMPM), compteur de DBcc pas encore
décrémenté, adresse de retour de JSR pas encore empilée, PC empilé = adresse fautive (BSR),
adresse décalée (long en -(An) : mot faible d'abord). Un saut à une adresse impaire fait
fauter l'instruction qui saute. BRA et BSR avec un déplacement FFH font un saut court de -1.

Résultat : 178 112 tests sur 178 112 conformes. 1 204 sont jugés d'après la suite : FX68K y
voit l'instruction finie au décodage de la suivante, avant la dernière écriture qui faute
(MOVE vers -(An)...) ; le banc FX68K ne voit pas la faute, la suite si.

## Interruptions et STOP (décembre 2026)

`mister/irq.cpp` joue sur FX68K, branché comme sur la Saturn (autovecteur : VPA quand FC =
7), 12 720 scénarios : corps NOP, MULU, accès mémoire ou STOP ; niveau 1 à 7 apparu au cycle T
(0 à 159) ; masque nul, inférieur ou égal. `irq_banc.c` mène Musashi comme Kronos (jusqu'à la
date T, dépassement d'une instruction compris, puis `m68k_set_irq_ago`) et compare la fin du
traitement, le PC et le SR empilés : 12 720 sur 12 720 identiques. Règles relevées
(`m68kcpu.c`) :

- l'interruption est prise à la fin de la première instruction dont le dernier cycle de bus
  commence au moins 2 cycles après l'apparition du niveau ; ce cycle est presque toujours le
  préchargement final, mais il est au début pour MULU, DIVU, les décalages par registre...
  (`m68k_dernier_bus.inc`, tiré de FX68K par `dernier_bus.py` : `mister/valide` écrit pour
  chaque test la date du début de son dernier cycle de bus) ;
- arrêté par STOP, le 68000 regarde IPL tous les 4 cycles depuis la fin du STOP ;
- le cycle d'acquittement commence 12 cycles après le début du traitement et finit sur
  l'horloge E (10 cycles, comptée depuis la remise à zéro du 68000) ; le traitement finit 37
  cycles plus tard ;
- le niveau est un état tenu par le SCSP (il n'est plus effacé à la prise) ; le niveau 7 est
  pris sur son front.

## Ce que le banc ne couvre pas

- La trace, le bit T.
- L'ordre et la date des accès au bus à l'intérieur d'une instruction (Musashi n'émule pas
  le préchargement) ; seule la date du dernier est connue (interruptions).
- Une erreur d'adresse pendant la pile d'une exception de groupe 1 ou 2 : Musashi arrête le
  68000 comme pour une double faute.

## Fichiers

| Fichier | Rôle |
|---|---|
| `convertir.py` | suite SingleStepTests en binaire |
| `essais_perso.py` | essais ajoutés (division par zéro) |
| `banc.c` | Musashi et Mednafen contre la référence, rapport, empreinte |
| `mednafen/` | ce que le 68000 de Mednafen attend du reste de Mednafen, et sa colle |
| `mister/valide.cpp`, `mister/construire.sh` | les tests passés à FX68K sous Verilator |
| `construire.sh`, `lancer.sh` | construction et lancement |
| `irq_banc.c`, `mister/irq.cpp`, `mister/construire_irq.sh` | interruptions et STOP contre FX68K |
| `dernier_bus.py` | table `m68k_dernier_bus.inc` (début du dernier cycle de bus) d'après FX68K |
| `reference/empreinte.txt` | empreinte enregistrée des résultats de Musashi |
