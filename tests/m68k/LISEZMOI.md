# Banc du 68000

Vérifie le 68000 du son de Kronos : Moira (Dirk W. Hoffmann, licence MIT,
`yabause/src/core/m68k/moira`, réglages et ajouts de Kronos dans `m68kbus.cpp` et
`MOIRA.txt`), en mode précis : chaque cycle de bus a sa date. La référence est FX68K, le 68000
du cœur MiSTer, construit à partir du microprogramme du vrai 68000 et simulé par Verilator.
Rien ici n'est compilé dans l'émulateur.

```bash
tests/m68k/lancer.sh                 # 1 min (huit minutes la première fois : références de FX68K)
tests/m68k/lancer.sh --mister        # recalcule d'abord les références (Docker)
tests/m68k/lancer.sh --enregistrer   # après un changement voulu du 68000
tests/m68k/lancer.sh /chemin/copie   # le même banc sur une autre copie des sources
banc-m68k-build/<copie>/bus_banc banc-m68k-build/sst2 banc-m68k-build/fx/res --fichier DIVS --detail 20
```

`lancer.sh` rend 0 si le cœur rend, pour chacun des 1 000 460 tests, le même état d'arrivée, la
même durée et les mêmes cycles de bus (date, sens, UDS et LDS, FC, adresse) que FX68K, avec et
sans états d'attente, si les 12 720 scénarios d'interruption et de STOP donnent les mêmes dates,
et si l'empreinte de ses résultats est celle de `reference/empreinte.txt`.

## Les tests

La suite publique SingleStepTests/680x0 (68000, v1) : 124 fichiers, 8 065 tests par
instruction. Chaque test donne un état de départ (registres, SR, PC, les deux mots préchargés,
la mémoire touchée) et une instruction. `M68K_TESTS` désigne les `.json.gz` (par défaut
`~/workspace/saturnVulkan-refs/m68k-tests`) ; `convertir.py` les met en binaire.
`essais_perso.py` ajoute 400 divisions par zéro.

## Les références

`mister/valide.cpp` fait passer chaque test à FX68K sous Verilator : aucun état n'est forcé, un
petit programme charge les registres puis un RTE installe SR et PC et précharge les deux mots.
Il relève l'état d'arrivée, la durée (comme la suite : de la fin du dernier cycle de bus de
l'instruction précédente à la fin du sien) et chaque cycle de bus de l'instruction (fichiers
`.bus`). Une erreur d'adresse sur l'écriture finale d'un MOVE vers -(An) arrive après le
passage du microprogramme à l'instruction suivante : quand la suite attend une erreur
d'adresse, la fin est prise à l'entrée du gestionnaire. Le cycle d'une erreur d'adresse (AS
sans UDS ni LDS) n'est pas compté : aucun accès n'a lieu.

Avec `FX_ATTENTE=3`, DTACK est présenté de 0 à 3 cycles après AS, tiré de (numéro du test, rang
de l'accès) par la même formule des deux côtés (`attente_de`) ; le 68000 ne regarde DTACK
qu'un cycle après AS : 0 à 2 états d'attente.

`mister/irq.cpp` : branché comme sur la Saturn (autovecteur : VPA quand FC = 7), corps de NOP,
MULU, accès mémoire ou STOP ; niveau 1 à 7 présenté au cycle T (0 à 159) ; masque nul,
inférieur ou égal.

## Ce que Kronos a dû ajouter à Moira

Voir `yabause/src/core/m68k/MOIRA.txt`. Moira (mode « DEFAULT », celui du vrai 68000) rendait
d'emblée 999 987 tests sur 1 000 460 au cycle de bus près ; le reste, d'après FX68K :

- MOVEM.l mémoire vers registres lit le mot de trop à la fin (pas de lecture anticipée) ;
- TAS : lecture et écriture dans un seul cycle de bus ;
- CMPM.l, erreur d'adresse sur la source : le registre source reste intact ;
- MOVE vers -(An), erreur d'adresse sur l'écriture finale : bit I/N du mot d'état pris de
  l'instruction suivante (déjà décodée : à 1 si elle est illégale, en ligne A ou F, ou
  privilégiée en mode utilisateur) ;
- arrêté par STOP, le 68000 regarde IPL tous les 4 cycles, au milieu de la période.

Et dans `m68kbus.cpp` : le niveau IPL parvient au 68000 4 cycles après son apparition (il prend
l'interruption à la fin de la première instruction dont le dernier cycle de bus commence au
moins 2 cycles après) ; le cycle d'acquittement par VPA se cale sur l'horloge E (10 cycles,
comptée depuis la remise à zéro) : 5 à 14 cycles de plus que ce que Moira compte.

## Ce que le banc ne couvre pas

- La trace (bit T), les erreurs de bus (le SCSP n'en fait pas).
- Les états d'attente du bus du son eux-mêmes : banc `tests/scsp-bus` (SCSP.sv et FX68K
  simulés ensemble) et section « SCSP 68000 DUREES » du banc matériel.

## Fichiers

| Fichier | Rôle |
|---|---|
| `convertir.py`, `essais_perso.py` | la suite en binaire ; essais ajoutés |
| `mister/valide.cpp`, `mister/construire.sh` | les tests passés à FX68K (état, durée, cycles de bus, attentes) |
| `mister/irq.cpp`, `mister/construire_irq.sh` | interruptions et STOP sur FX68K |
| `bus_banc.cpp` | le cœur contre FX68K, cycle de bus par cycle de bus |
| `irq_moira.cpp` | interruptions et STOP contre FX68K |
| `construire.sh`, `lancer.sh` | construction (aussi `tests/scsp-bus/debit_kronos`) et lancement |
| `reference/empreinte.txt` | empreinte enregistrée des résultats du cœur |
