# Banc de test du jeu d'instructions SH-2

Vérifie l'interpréteur SH-2 de Kronos (`yabause/src/core/sh2/sh2_kronos`) instruction par
instruction, sur tout l'espace des codes de 16 bits, contre un modèle de référence
indépendant. Rien ici n'est compilé dans l'émulateur : le banc est un programme à part.

## Lancer

```bash
tests/sh2/lancer.sh                              # construit et lance tout (environ 2 min la première fois, 40 s ensuite)
tests/sh2/lancer.sh .worktrees/sh2-vitesse       # le même banc sur une autre copie des sources
tests/sh2/lancer.sh --enregistrer                # après une correction voulue de l'interpréteur
tests/sh2/lancer.sh . --code 4000-4FFF --sequences 0   # une plage de codes (empreinte non comparée)
```

`lancer.sh` rend 0 si le comportement est celui de la référence enregistrée
(`reference/empreinte.txt`), 1 sinon. Le rapport complet (un exemple détaillé par sorte
d'écart) est écrit dans `banc-sh2-build/<copie>/rapport.txt`.

Options du programme `banc` : `--etats N` (états de départ par code, seul : 256),
`--etats-case N` (par code et par sorte de case de retard : 24), `--graine G`,
`--code XXXX[-YYYY]`, `--sans-cases`, `--sequences N` (20 000), `--seulement-sequences`,
`--detail-sequences`, `--resume fichier`.

## Ce qui est vérifié

**Pas unique.** Pour chacun des 65 536 codes, dans 11 contextes (seul, puis dans la case de
retard de BRA, BSR, JMP, JSR, RTS, BRAF, BSRF, BT/S, BF/S et RTE), on tire des états de
départ : valeurs limites (0, ±1, 0x7F/0x80, 0x7FFF/0x8000, 0x7FFFFFFF/0x80000000…) et
aléatoires dans les registres et dans la mémoire, SR quelconque sur ses dix bits. L'interpréteur
et le modèle exécutent un pas sur la même mémoire, puis on compare :

- R0 à R15 (y compris ceux que l'instruction ne doit pas toucher), SR (T, S, Q, M, masque
  d'interruption), GBR, VBR, MACH, MACL, PR, PC ;
- la suite des accès mémoire : sens, taille, adresse, valeur, dans l'ordre ;
- le nombre de cycles, contre le tableau des états d'exécution du manuel (compté à part) ;
- la retenue des interruptions après LDC/LDS/STC/STS (l'interpréteur ne doit pas pouvoir
  s'arrêter entre une telle instruction et la suivante).

Par défaut : 32,5 millions de tests. L'interpréteur est appelé par sa vraie boucle
(`SH2Core->Exec`), table du code décodé comprise.

**Séquences.** Des programmes de quelques dizaines d'instructions (code droit, boucles de
décompte `DT ; BF`, boucles d'attente sur une case mémoire qu'un « autre processeur » simulé
écrit à dates fixes, sauts conditionnels avec et sans case de retard) sont exécutés
instruction par instruction contre le modèle, puis par tranches de cycles de taille
quelconque comme dans l'émulateur. Les deux exécutions doivent passer par les mêmes états
aux mêmes cycles. C'est ce qui vérifie l'exécution par blocs et l'avance rapide des boucles
de la branche d'accélération (vérifié : 20 000 programmes déclenchent environ 150 000 avances
rapides, et une erreur d'un cycle glissée dans l'avance rapide fait échouer un tiers des
programmes).

**Empreinte.** Tous les résultats de l'interpréteur sont condensés en une empreinte. Deux
constructions de même empreinte se comportent de façon identique sur tous les tests : c'est
le critère pour une optimisation qui ne doit rien changer.

## La référence

`sh2ref.c` est un modèle écrit d'après le manuel de programmation SH-1/SH-2 de Hitachi, sans
code de Kronos. Il est lui-même contrôlé par deux sources extérieures :

- `sst_sh4` le rejoue contre le jeu de tests SingleStepTests/sh4 (tiré de l'interpréteur de
  Reicast) pour les instructions communes au SH-2 et au SH-4 : 133 classes d'instruction
  sur 142, 66 500 tests, aucun échec. Les 9 classes restantes n'y sont pas ou diffèrent sur
  SH-4 : MAC.L, MAC.W, RTE, TRAPA, SLEEP, et STC/LDC sur SR ;
- `verif_decodage` compare le décodage des 65 536 codes à la table de Mednafen : aucun
  désaccord.

Pour les 9 classes non couvertes et les cas que le manuel laisse flous (PC vu depuis une
case de retard, PC empilé par les exceptions, ordre des lectures de MAC, saturation), le
modèle suit ce que le code de Mednafen indique, relu à la main ; MAME a servi de troisième
avis pour le PC empilé par une instruction illégale.

## Écarts connus de l'interpréteur (4 décembre 2026)

Sur 141 classes d'instruction (mnémonique et mode d'adressage), 133 sont conformes en usage
normal, cycles compris, et 120 le sont aussi quand on les place dans une case de retard (les
13 autres sont les branchements, TRAPA et SLEEP, dont le seul écart est le traitement en
case de retard). Les écarts, du plus au moins susceptible de compter :

| Instruction | Écart | Appui |
|---|---|---|
| TAS.B @Rn | lit à `0x20000000 \| Rn` et écrit à `Rn` : hors des zones 0x0 et 0x2 (tableau de données du cache à 0xC0000000, par exemple) la lecture se fait à une autre adresse que l'écriture | manuel |
| MAC.W, S = 1 | au dépassement, MACL sature mais le bit 0 de MACH n'est pas mis à 1 | manuel SH-2, Mednafen (MAME fait comme Kronos) |
| LDS Rm,PR ; LDS.L @Rm+,PR ; LDS.L @Rm+,MACL ; LDC Rm,VBR | ne retiennent pas les interruptions jusqu'à l'instruction suivante, alors que les autres LDC/LDS/STC/STS le font | manuel, Mednafen |
| Instruction illégale | le PC empilé est l'adresse suivante au lieu de l'adresse de l'instruction illégale | Mednafen, MAME |
| Case de retard illégale (code indéfini, branchement, TRAPA, RTE ou RTS dans une case de retard) | pas d'exception « instruction illégale en case de retard » (vecteur 6, PC empilé = destination) : le branchement de la case est exécuté, un code indéfini passe par le vecteur 4 | manuel, Mednafen |
| MAC.L, MAC.W | les deux lectures sont faites dans l'ordre @Rn puis @Rm ; la console lit @Rm d'abord. Sans effet sur le résultat | Mednafen (« ordre confirmé ») |
| MAC.L, S = 1 | produit nul d'opérandes de signes opposés avec un accumulateur déjà hors des 48 bits : saturation vers le haut au lieu du bas. Cas extrême, comportement réel non confirmé | Mednafen seul |
| BRA sur place (0xAFFE) | la case de retard n'est pas exécutée et le pas coûte le reste de la tranche : raccourci voulu de Kronos pour les boucles d'attente | — |
| SLEEP en case de retard | le PC reste deux octets avant la destination | Mednafen |

## Ce que le banc ne couvre pas

- Les erreurs d'adresse : les tests n'utilisent que des accès alignés et des PC pairs.
- La prise d'interruption (seule la retenue après LDC/LDS/STC/STS est vérifiée), le NMI.
- Le cache, les périphériques internes (FRT, WDT, DIVU, DMAC…) et la carte mémoire de la
  Saturn : la mémoire du banc est plate.
- La chronologie fine : les cycles sont comparés au tableau du manuel, sans contention de
  bus ni états d'attente ; les cycles des exceptions pour instruction illégale ne sont pas
  comparés (le manuel ne les donne pas).

## Fichiers

| Fichier | Rôle |
|---|---|
| `sh2ref.c`, `sh2ref.h` | modèle de référence SH7604 |
| `banc.c` | tirage des cas, mémoire de test, comparaison, séquences, rapport |
| `kronos_glue.c`, `dut.h` | branche l'interpréteur de Kronos sur la mémoire du banc |
| `sst_sh4.c` | modèle de référence contre SingleStepTests/sh4 |
| `verif_decodage.c` | décodage du modèle contre la table de Mednafen |
| `construire.sh`, `lancer.sh` | construction et lancement |
| `reference/` | empreinte et liste des écarts enregistrées |
