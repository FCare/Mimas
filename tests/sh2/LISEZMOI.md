# Banc de test du jeu d'instructions SH-2

Vérifie l'interpréteur SH-2 de Kronos (`yabause/src/core/sh2/sh2_kronos`) instruction par
instruction, sur tout l'espace des codes de 16 bits, contre les manuels
Hitachi du SH7604. Rien ici n'est compilé dans l'émulateur : le banc est un programme à part.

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
- le nombre de cycles, contre la colonne « State » du manuel plus l'attente d'une instruction
  qui lit le registre qu'une lecture mémoire vient de charger (manuel, 7.5) (un intervalle pour les
  multiplications, que le manuel donne « 2 to 4 ») ; compté à part ;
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

## La référence : les manuels Hitachi, et eux seuls

Deux documents font foi, aucun autre (ni Kronos, ni un autre émulateur) :

- « SuperH RISC Engine SH-1/SH-2 Programming Manual », Hitachi, 3 septembre 1996 (celui du
  kit de développement Sega) : comportement de chaque instruction, cycles, retenue des
  interruptions, PC vu depuis une case de retard ;
- « SH7604 Hardware Manual », Hitachi, ADE-602-085C : exceptions d'instruction (sections 4.5
  à 4.7) et accès de TAS à travers le cache (8.4.4).

Le modèle de référence **est le listing C du manuel**. La section 6 du manuel de
programmation donne, pour chacune des 142 instructions, une fonction C ; ces fonctions sont
extraites du PDF dans `manuel_listing.inc` et compilées telles quelles. `sh2ref.c` ne fait
que leur fournir ce que le manuel demande en 6.1 (registres, `Read_*`, `Write_*`,
`Delay_Slot`) et le décodage.

Le listing imprimé contient des fautes. Elles sont toutes listées en tête de
`manuel_listing.inc` : fautes de frappe (espaces, points-virgules, noms de variables),
lignes réservées au SH-1 retirées, et deux corrections de fond appuyées sur le texte de la
même rubrique (les octets comparés par CMP/STR ; le « + 4 » manquant de BRAF et BSRF).

Le manuel ne suffit pas, ou se contredit, à trois endroits (détail dans `sh2ref.c`) :

1. **MAC.L avec S = 1.** Le listing imprimé ignore le signe de l'accumulateur ; le texte
   décrit sans équivoque une saturation sur 48 bits entre H'FFFF800000000000 et
   H'00007FFFFFFFFFFF. Le modèle applique le texte. Si les 16 bits hauts de MACH ne
   prolongent pas le signe du bit 47, le cas est classé « non tranché par le manuel ».
2. **MAC.W avec S = 1 et dépassement.** Le texte dit que le bit 0 de MACH est mis à 1 ; le
   listing marque cette ligne « SH-1 seulement ». Francois a tranché (4 décembre 2026) : on
   suit le listing, MACH reste inchangé sur SH-2.
3. **Instruction illégale et case de retard illégale.** Pas de listing : le modèle applique
   les sections 4.5.3 et 4.5.4 et le tableau 4.11 du manuel matériel.

Les cas « non tranchés par le manuel » (MAC.L, point 1) sont comparés mais rapportés à part,
jamais comptés comme écarts de l'interpréteur.

Deux contrôles du modèle lui-même :

- `verif_decodage` : les 65 536 codes contre les 142 motifs de la colonne « Code » du manuel
  (les deux manuels donnent les mêmes) : aucun désaccord ;
- `sst_sh4`, facultatif : le modèle rejoué contre le jeu de tests SingleStepTests/sh4. Ce
  n'est pas une source de vérité, seulement un filet contre une faute de transcription du
  listing (c'est lui qui a révélé le « + 4 » manquant de BRAF et BSRF, que le texte du
  manuel confirme). 66 500 tests, aucun échec.

**Convention.** Pendant le sommeil (SLEEP), le PC n'est pas observable : seule compte
l'adresse empilée au réveil. Le listing du manuel et Kronos ne rangent pas la même valeur
dans leur variable PC pendant ce temps (Kronos reste sur le SLEEP et avance au réveil) ; le
banc compare dans la convention de Kronos.

## Écarts de l'interpréteur avec le manuel (4 décembre 2026)

Sur 32,5 millions de tests, 2 445 diffèrent du manuel, tous dans les deux cas ci-dessous,
laissés tels quels :

| Instruction | Écart | Manuel |
|---|---|---|
| TAS.B @Rn avec Rn hors des zones 0x0 et 0x2 | la lecture se fait à `0x20000000 \| Rn`, l'écriture à `Rn`. En zone 0x0 ou 0x2 c'est conforme et voulu (la lecture de TAS passe à travers le cache, matériel 8.4.4) ; ailleurs, par exemple à 0xC0000000, ce n'est plus la même adresse. Cas exotique | programmation 6.66 : lecture et écriture à la même adresse |
| BRA sur place (0xAFFE) | la case de retard n'est pas exécutée et le pas coûte le reste de la tranche : raccourci voulu de Kronos pour les boucles d'attente | — |

Rapporté à part, le manuel ne tranchant pas : MAC.L avec S = 1 quand les 16 bits hauts de
MACH ne prolongent pas le signe de l'accumulateur de 48 bits (Kronos additionne les 64
bits). Pour un accumulateur normal, Kronos est conforme au texte.

Corrigés le 4 décembre 2026 dans `sh2_opcodes.c`, à la demande de Francois :

- instruction illégale : le PC empilé est l'adresse de l'instruction illégale (c'était
  l'adresse suivante) ; matériel 4.5.4 et tableau 4.11 ;
- case de retard illégale : un code indéfini, BF, BT, BF/S, BT/S, BRA, BSR, BRAF, BSRF, JMP,
  JSR, RTS, RTE ou TRAPA placé juste après un branchement retardé lève l'exception du
  vecteur 6, avec la destination du branchement comme PC empilé (l'instruction de la case
  était exécutée) ; matériel 4.5.3 et tableau 4.9 ;
- LDS Rm,PR, LDS.L @Rm+,PR, LDS.L @Rm+,MACL et LDC Rm,VBR retiennent les interruptions
  jusqu'à l'instruction suivante, comme les autres LDC/LDS/STC/STS ; programmation 6.27 et
  6.28, matériel tableau 4.10.

## Ce que le banc ne couvre pas

- Les erreurs d'adresse : les tests n'utilisent que des accès alignés et des PC pairs.
- La prise d'interruption (seule la retenue après LDC/LDS/STC/STS est vérifiée), le NMI.
- Le cache, les périphériques internes (FRT, WDT, DIVU, DMAC…) et la carte mémoire de la
  Saturn : la mémoire du banc est plate.
- La chronologie fine : les cycles sont comparés au tableau du manuel, sans contention de
  bus ni états d'attente ; les cycles des exceptions pour instruction illégale ne sont pas
  comparés (le manuel ne les donne pas).

## Le recompilateur dynamique

`lancer.sh` passe aussi le recompilateur dynamique (`sh2dyn.c`, voir
`docs/modernisation/SH2_DYNAREC.md`) quand la copie des sources en a un, dans deux modes :

- tout compiler à la première visite (`BANC_SH2=dynarec`) : le banc décode d'avance les
  instructions du programme de test pour que chaque test passe par le code natif ; ce mode
  n'existe que pour le banc ;
- compiler à la deuxième visite ce que l'interpréteur a décodé (`BANC_SH2=dynarec
  BANC_DYN_SEUIL=2`) : le régime de l'émulateur, avec écritures dans le code et blocs tués.

Les deux doivent donner l'empreinte de l'interpréteur. `arm64.sh` fait la même comparaison
pour ARM64, sous qemu dans un conteneur Docker. La mémoire du banc est plate : la lecture
directe de la RAM haute par le code natif n'y est jamais prise (elle est vérifiée par les
traces de jeux, `frontend/test/sh2-dynarec.sh`).

## Fichiers

| Fichier | Rôle |
|---|---|
| `manuel_listing.inc` | listing C des 142 instructions, extrait du manuel de programmation |
| `sh2ref.c`, `sh2ref.h` | modèle de référence : exécute le listing, décodage, exceptions |
| `banc.c` | tirage des cas, mémoire de test, comparaison, séquences, rapport |
| `kronos_glue.c`, `dut.h` | branche l'interpréteur de Kronos sur la mémoire du banc |
| `sst_sh4.c` | filet facultatif : modèle contre SingleStepTests/sh4 |
| `verif_decodage.c` | décodage du modèle contre le tableau des codes du manuel |
| `construire.sh`, `lancer.sh` | construction et lancement |
| `arm64.sh`, `arm64/Dockerfile` | le banc compilé pour ARM64 et lancé sous qemu |
| `reference/` | empreinte et liste des écarts enregistrées |
