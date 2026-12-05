# Banc de test du DSP du SCSP

Compare le DSP du SCSP de Kronos (`yabause/src/sys/scsp/src/scspdsp.c`, appelé par
`scsp.c`) à celui de Mednafen (`src/ss/scsp.inc`, extrait à la construction par
`adapte.py`, jamais copié dans le dépôt).

```bash
tests/scsp-dsp/lancer.sh                 # 100 000 programmes au hasard, 6 échantillons chacun (20 s)
tests/scsp-dsp/lancer.sh --enregistrer   # après un changement voulu
tests/scsp-dsp/lancer.sh /chemin/copie   # une autre copie des sources
```

Chaque essai tire un programme de 128 pas (tous les champs, bits non attribués compris),
les coefficients, les adresses MADRS, TEMP, MEMS, RBL, RBP, MDEC_CT et la RAM du son, puis
fait tourner six échantillons avec des entrées MIXS et EXTS nouvelles. On compare après
chaque échantillon EFREG (les sorties), TEMP, MEMS et MDEC_CT, et à la fin la RAM du son.

## Références

Mednafen est compilé dans le banc. Le cœur MiSTer (`rtl/Saturn/SCSP`) n'est pas encore
simulé pour le DSP du SCSP : seule la disposition des champs de l'instruction
(`MPRO_t` de `SCSP_pkg.sv`) a été confrontée, et elle est celle de Mednafen. À faire :
simuler `SCSP.sv` et lui passer les mêmes essais.

## Écarts de Kronos corrigés le 5 décembre 2026

Avant correction, 2 994 essais sur 3 000 différaient. Trois causes :

| Écart | Kronos faisait | MiSTer et Mednafen |
|---|---|---|
| Bit NOFL (lecture et écriture mémoire sans conversion flottante) | lu au bit 15 de l'instruction | bit 8 |
| Pas exécutés par échantillon | de 0 au dernier pas non nul | les 128 : une instruction nulle fait avancer le registre de décalage et termine un accès mémoire en attente |
| Adresse mémoire | 18 bits | 19 bits ; au-delà de la RAM (40000H mots) rien n'est écrit et on lit 0 |

Depuis : aucun écart.

## Ce que le banc ne couvre pas

Le mélange en amont du DSP (niveau des voies vers MIXS) et en aval (EFSDL, EFPAN), qui sont
dans `scsp.c`.
