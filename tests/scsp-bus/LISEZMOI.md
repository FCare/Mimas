# Banc du bus du son

Vérifie l'arbitre de la mémoire du SCSP de Kronos (`yabause/src/sys/scsp/src/scspbus.c`) : qui
prend chaque cycle de la mémoire du son (générateur, DSP, DMA, SCU, 68000), et quand le 68000
reçoit DTACK, donc ses états d'attente.

```bash
tests/scsp-bus/lancer.sh            # 30 scénarios, une dizaine de secondes (la première fois : Docker, Verilator)
```

## La référence

Le manuel (ST-077-R2, 3.2) donne l'ordre de priorité (générateur et DSP, rafraîchissement, DMA,
processeur principal, 68000) et le nombre de cycles (128 par échantillon, 2 réservés au
rafraîchissement) mais pas leur place ni la durée des accès. Le détail vient de SCSP.sv, simulé
avec FX68K par Verilator (`mister/son.sv`, `mister/bussim.cpp`), comme dans le cœur MiSTer : la
mémoire du son répond un cycle de la mémoire plus tard, comme la SDRAM de MiSTer.

`programme.py` écrit en langage machine des programmes du 68000 : ils règlent le SCSP (voix qui
lisent la mémoire, programme du DSP qui y lit ou y écrit, DMA dans un sens ou dans l'autre),
attendent, puis enchaînent lectures et écritures de la mémoire et des registres. Des accès de la
SCU sont posés au hasard directement dans SCSP.sv (SCU_RPEND, SCU_WPEND : ce que laisse le
protocole du bus B). `bussim` relève chaque cycle de bus du 68000 (chute de AS, DTACK), chaque
cycle de la mémoire et son propriétaire, et la fin de chaque accès de la SCU.

`rejeu.c` refait la trace avec l'arbitre de Kronos et compare tout ; `occupation.py` compare la
place des cycles du générateur et du DSP à celle que Kronos calcule (voix s : cycles 4 (s + 2) + 1
et + 3 de l'échantillon ; pas impair k du DSP qui lit ou écrit : cycle k + 25).

## Ce que l'on a appris de SCSP.sv

- Un cycle de la mémoire dure 2 cycles du 68000 ; une lecture de la mémoire par le 68000 coûte au
  repos 2 états d'attente (3 selon l'alignement), une lecture de registre 0 ou 1, une écriture 0 :
  les écritures sont postées (DTACK tout de suite), sauf si la précédente attend encore.
- Le DSP n'accède à la mémoire qu'aux pas impairs ; une lecture ou écriture demandée à un pas
  pair est perdue.
- Les écritures du 68000 dans MPRO, MADRS... pendant le premier échantillon après la remise à
  zéro du SCSP sont perdues (il efface ces mémoires).
- SCSP.sv efface la lecture en attente du 68000 à la fin de tout cycle du port des registres
  servi au 68000, écriture comprise : la lecture repart un cycle plus tard.
- MiSTer ne réserve pas de rafraîchissement ; Kronos réserve les deux premiers cycles libres de
  chaque échantillon, comme le demande le manuel (PROVISOIRE : leur place n'est pas documentée).
  Le banc compare sans cette réserve.
- Le générateur cesse de lire la mémoire quand l'enveloppe atteint 3C0H (MiSTer et Mednafen
  d'accord ; le manuel dit 3FFH).

## Fichiers

| Fichier | Rôle |
|---|---|
| `mister/son.sv`, `mister/bussim.cpp`, `mister/construire.sh` | SCSP.sv et FX68K simulés ensemble |
| `programme.py` | programmes du 68000 des scénarios ; occupation prévue |
| `rejeu.c` | rejeu d'une trace par l'arbitre de Kronos |
| `occupation.py` | place des cycles du générateur et du DSP |
| `lancer.sh` | tout le banc |
