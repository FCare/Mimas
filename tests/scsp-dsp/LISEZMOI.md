# Banc de test du DSP du SCSP

Compare le DSP du SCSP de Kronos (`yabause/src/sys/scsp/src/scspdsp.c`, appelé par
`scsp.c`) à celui du cœur MiSTer (`rtl/Saturn/SCSP/SCSP.sv`, simulé par Verilator :
`mister/dspsim`), qui fait foi, et à celui de Mednafen (`src/ss/scsp.inc`, extrait à la
construction par `adapte.py`, jamais copié dans le dépôt), en second avis.

```bash
tests/scsp-dsp/lancer.sh                 # 3 000 programmes au hasard, 6 échantillons chacun (2 min 30, Docker)
tests/scsp-dsp/lancer.sh --essais 10000  # plus d'essais
tests/scsp-dsp/lancer.sh --enregistrer   # après un changement voulu
tests/scsp-dsp/lancer.sh /chemin/copie   # une autre copie des sources
```

## La référence : SCSP.sv de MiSTer simulé

`mister/construire.sh` copie `SCSP.sv` et `SCSP_pkg.sv` (jamais dans le dépôt), retire le
`define SIM` (le modèle « SIM » du fichier a des mémoires d'un seul mot et une lecture non
registrée) et remplace les mémoires Altera par leur équivalent comportemental
(`mister/altera_sim.sv` : lecture à adresse registrée, comme sur le FPGA). `dspsim` crée le
SCSP pour chaque essai, le remet à zéro, puis pose l'état du DSP directement dans ses
mémoires et registres à la frontière entre deux échantillons (fin du pas 127 : MDEC_CT
recule, les bancs de MIXS s'échangent, EXTS est pris) et relève EFREG, TEMP, MEMS et MDEC_CT
à chaque frontière, puis la RAM du son. L'horloge suit celle de MiSTer : une validation du
SCSP (CE) tous les 5 fronts ; avec CE à chaque front, les lectures à adresse registrée
n'ont pas le temps de se poser et le DSP lit l'opérande du pas précédent.

Le banc écrit les essais (`banc --ecrire-cas`), `dspsim` les joue, et le banc compare
(`banc --mister`). MDEC_CT est comparé modulo la taille de l'anneau (MiSTer compte sur 16
bits, Kronos modulo 2000H << RBL).

## Écarts de Kronos (et de Mednafen) corrigés le 6 décembre 2026 d'après MiSTer

| Écart | Kronos et Mednafen | MiSTer |
|---|---|---|
| Décaleur (SHFT = 01, 10) | décalage sur 32 bits, signe d'origine gardé pour la saturation | décalage dans les 26 bits du registre (bit 25 perdu), signe lu au bit 25 du résultat : la saturation part dans l'autre sens quand le bit 24 diffère du signe |
| Accès à la mémoire du son | à chaque pas | seulement après un pas impair (le bus est aux voix pendant les autres) : MRD ou MWT sur un pas pair est perdu |
| Mot lu | converti à la lecture, selon le NOFL de l'instruction MRD | gardé brut (DSP_INP_REG), converti au moment de IWT selon le NOFL de l'instruction d'il y a deux pas ; vaut 0 brut au départ (400000H une fois converti) |
| Écriture | ne touche pas le mot lu | charge aussi DSP_INP_REG avec le mot écrit (PROVISOIRE : vu sur la simulation, la mémoire du banc rend le mot écrit) |
| Au-delà de 40000H mots | lecture à 0 | lecture à l'adresse repliée (A18-A1), écriture ignorée |
| Instruction en partie écrite | exécutée telle quelle | un pas exécute une instruction nulle tant que le dernier mot (décalage 6) de son instruction n'a pas été écrit depuis la remise à zéro (DSP_MPRO_SET) |

### Choix selon la règle de Francois (6 décembre 2026, soir)

Le manuel fait foi ; s'il n'est pas clair, MiSTer ; s'il est clair mais que MiSTer et Mednafen
sont d'accord contre lui, MiSTer et Mednafen. Il n'y a pas de manuel corrigé du SCSP : la
référence est ST-077-R2 (`~/workspace/saturnVulkan-refs/sega-docs`), dont le chapitre 5 sur le
DSP ne fait que lister les mémoires.

| Correction | Manuel ST-077 | MiSTer | Mednafen | Choix |
|---|---|---|---|---|
| Décaleur sur 26 bits | muet | 26 bits, signe au bit 25 | 32 bits | MiSTer |
| Accès mémoire après les pas impairs | « le DSP accède à la mémoire au plus 64 fois » par échantillon (4.1) | 64 accès (pas impairs) | 128 | manuel, donc MiSTer |
| Mot lu converti à IWT (NOFL d'il y a deux pas) | muet | oui | conversion à la lecture | MiSTer |
| Écriture qui charge le mot lu | muet | oui (simulation) | non | MiSTer, PROVISOIRE |
| Lecture au-delà de 40000H mots | muet (mémoire de 512 Ko) | adresse repliée | 0 | MiSTer |
| Instruction armée par son dernier mot | muet | oui | non | MiSTer |

Après correction : 0 écart sur 10 000 essais (Mednafen, lui, diffère presque toujours de
MiSTer désormais, par les accès mémoire).

Chaque essai tire un programme de 128 pas (tous les champs, bits non attribués compris),
les coefficients, les adresses MADRS, TEMP, MEMS, RBL, RBP, MDEC_CT et la RAM du son, puis
fait tourner six échantillons avec des entrées MIXS et EXTS nouvelles. On compare après
chaque échantillon EFREG (les sorties), TEMP, MEMS et MDEC_CT, et à la fin la RAM du son.

## Écarts de Kronos corrigés le 5 décembre 2026 (contre Mednafen)

Avant correction, 2 994 essais sur 3 000 différaient. Trois causes :

| Écart | Kronos faisait | MiSTer et Mednafen |
|---|---|---|
| Bit NOFL (lecture et écriture mémoire sans conversion flottante) | lu au bit 15 de l'instruction | bit 8 |
| Pas exécutés par échantillon | de 0 au dernier pas non nul | les 128 : une instruction nulle fait avancer le registre de décalage et termine un accès mémoire en attente |
| Adresse mémoire | 18 bits | 19 bits ; au-delà de la RAM (40000H mots) rien n'est écrit et on lit 0 |

Ces trois corrections sont confirmées par MiSTer.

## Ce que le banc ne couvre pas

Le mélange en amont du DSP (niveau des voies vers MIXS) et en aval (EFSDL, EFPAN), qui sont
dans `scsp.c`.

## Mise au point

Variables du banc pour isoler un champ : `BANC_MASQUE=<hex>` (bits de l'instruction gardés),
`BANC_FORCE=<hex>` (bits forcés à 1), `BANC_ZERO=1` (programme nul), `BANC_PAIR_SANS_MEM=1`
(pas d'accès mémoire sur les pas pairs). Traces des accès mémoire : construire avec
`SCSPDSP_DEFS=-DSCSPDSP_TRACE tests/scsp-dsp/construire.sh . <sortie>`, puis
`TRACE_ESSAI=n` pour le banc et pour `dspsim` (les pas de MiSTer y sont décalés de 1).
