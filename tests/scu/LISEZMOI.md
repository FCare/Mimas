# Banc de test de la SCU

Vérifie la SCU de Kronos (`yabause/src/sys/scu/src/scu.c`) hors DSP : registres, interruptions,
minuteries et DMA. Le DSP a son banc (`tests/scu-dsp`). Rien ici n'est compilé dans l'émulateur.

## Lancer

```bash
tests/scu/lancer.sh                          # Kronos contre les résultats enregistrés de MiSTer : 2 secondes
tests/scu/lancer.sh --mister                 # rejoue d'abord les scripts sur MiSTer simulé (5 min, Docker, sh-elf)
tests/scu/lancer.sh --mister --enregistrer   # après un changement de generer.py ou du montage de simulation
tests/scu/lancer.sh /chemin/copie            # le même banc sur une autre copie des sources
```

`lancer.sh` rend 0 s'il n'y a aucun écart. Le rapport est dans
`banc-scu-build/<copie>/rapport.txt`.

## Le principe : des scripts joués des deux côtés

`generer.py` tire 1 944 scripts (graine fixe). Un script est une suite d'opérations
(`script.h`) : écrire ou lire un registre de la SCU, écrire ou lire la RAM haute, attendre,
faire bouger une ligne d'interruption (suppression verticale, horizontale, SCSP, VDP1, manette,
SMPC), régler le masque d'interruption du SH-2. Les valeurs lues et les vecteurs des
interruptions prises forment le résultat.

- **Référence** : le SH7604 et la SCU du cœur MiSTer, simulés par Verilator (`sim/`). Un
  interprète (`interp.c`) tourne sur le SH7604 simulé et joue les scripts ; les interruptions
  sont prises pour de bon par le processeur. Le câblage est le modèle partagé
  `outils/temps-sh7604/scu`. Bus A : chaque mot est une fonction de son adresse ; bus B :
  toujours 5678H ; bus C : la RAM haute. Les résultats sont enregistrés dans
  `reference/mister.bin.xz`.
- **Kronos** : `kronos.c` joue les mêmes scripts sur `scu.c` compilé tel quel, avec les mêmes bus.
- **Second avis** : le moteur de DMA de Mednafen, compilé tel quel (`mednafen/`), joue les
  scripts de DMA et rend les adresses finales et la mémoire.

| Famille | Scripts | Contenu |
|---|---|---|
| registres | 144 | chaque registre écrit avec trois valeurs, tous relus (masques d'écriture et de lecture) |
| DMA direct | 700 | bus A ou B vers la RAM haute, adresses et comptes alignés ou non, tous les pas, RUP, WUP |
| DMA entre zones | 150 | toutes les paires de zones, dont les illégales |
| DMA déclenché | 250 | les huit facteurs de départ, validé ou non, chaque ligne |
| DMA indirect | 150 | tables de 1 à 3 transferts, RUP, WUP |
| interruptions | 400 | masques IMS, masque du SH-2, plusieurs lignes à la suite, démasquage tardif |
| minuteries | 150 | T0C, T1S, mode de la minuterie 1, lignes à des intervalles variés |

## Résultat (5 décembre 2026)

| Famille | Scripts | Conformes à MiSTer | Tranchés par Mednafen | Écarts |
|---|---|---|---|---|
| registres | 144 | 144 | 0 | 0 |
| DMA direct | 700 | 331 | 369 | 0 |
| DMA entre zones | 150 | 143 | 7 | 0 |
| DMA déclenché | 250 | 250 | 0 | 0 |
| DMA indirect | 150 | 150 | 0 | 0 |
| interruptions | 400 | 400 | 0 | 0 |
| minuteries | 150 | 150 | 0 | 0 |

Avant les corrections : 799 scripts en écart sur 1 944.

## Où MiSTer ne tranche pas : le DMA hors des cas courants

L'ordre des références fixé par Francois est MiSTer, puis Mednafen, puis la documentation.
Pour le DMA, la SCU de MiSTer ne couvre que les cas courants, et c'est Mednafen qui est retenu
ailleurs. **Décision à confirmer par Francois.** Les raisons :

- **Source non alignée** (adresse de lecture non multiple de 4) : la SCU de MiSTer ne finit
  jamais le transfert dans 134 scripts sur 443.
- **Bus B vers bus A** : la SCU de MiSTer n'a pas d'état pour ce sens, le transfert ne part pas
  et le niveau reste occupé (7 scripts). Mednafen le fait.
- **Destination non alignée, pas d'écriture de 2 vers la RAM haute, adresse d'écriture finale**
  (WUP) : MiSTer et Mednafen rendent des mémoires ou des adresses différentes. Les tables de
  Mednafen (`scu_dma_*.inc`) décrivent chaque cas un par un (alignement, compte, pas), avec
  des irrégularités qui ne s'inventent pas : tout indique des relevés sur une vraie Saturn,
  sans que ses sources le disent en toutes lettres. MiSTer applique une règle générale.

Sur les cas courants (source et destination multiples de 4, pas d'écriture autre que 2 vers
la RAM haute) les deux références donnent la même mémoire et Kronos aussi. La SCU de Kronos
reprend le moteur de Mednafen ; `comparer.py` vérifie qu'elle rend bien ses adresses et sa
mémoire sur les 850 scripts de DMA direct et indirect (aucun écart).

Autres points où MiSTer et Mednafen diffèrent, MiSTer retenu :

| Cas | MiSTer (retenu) | Mednafen |
|---|---|---|
| Bus B | 05A00000H à 05FDFFFFH | jusqu'à 05FBFFFFH |
| Bus C | 06000000H à 06FFFFFFH | à partir de 06000000H, 07xxxxxxH compris |

## Ce que le matériel fait et que Kronos ne faisait pas

MiSTer et Mednafen d'accord, sauf mention.

- **Interruptions** : un bit de IST est une interruption en attente. Elle n'est présentée au
  SH-2 que démasquée et si aucune autre ne l'est déjà, la plus prioritaire d'abord ; son bit
  de IST retombe alors. Quand le SH-2 la prend, IMS passe à BFFFH (tout masqué).
- **DMA illégal** : source et destination sur le même bus, ou adresse hors des bus A, B et C :
  interruption de DMA illégal, rien n'est transféré, pas d'interruption de fin.
- **RUP et WUP** : à la fin d'un DMA, le registre d'adresse de lecture est mis à jour si RUP
  est à 1, celui d'écriture si WUP est à 1. En mode indirect, WUP range l'adresse de la table
  et RUP ne fait rien.
- **Départ direct** (facteur 7) : il faut le bit de validation et le bit de départ (101H).
- **Transferts non alignés** : lecture par mots de 32 bits, écritures de 1, 2 ou 4 octets selon
  l'alignement et le compte restant (tables de Mednafen).
- **Minuterie 0** : compteur de lignes sur 10 bits, remis à zéro à la sortie de la suppression
  verticale et à la validation ; n'avance que validé ; l'interruption part sur le front de
  l'égalité avec T0C (donc aussi à la validation si T0C = 0) (MiSTer).
- **Minuterie 1** : chargée à T1S × 4 cycles (2 048 si T1S = 0) à l'entrée en suppression
  horizontale seulement si elle est arrivée à zéro ; en mode synchronisé elle ne sonne que
  sur une ligne où la minuterie 0 a correspondu, et son interruption attend que celle de la
  minuterie 0 ait été prise (MiSTer).
- **Registres** : masques d'écriture et de lecture (IST relu sur 14 bits, adresses sur 27),
  DSTA en lecture seule, écriture d'un octet dans IST, registres remis à zéro au démarrage.

## Ce que le banc ne couvre pas

- La **durée** d'un DMA et l'arrêt du SH-2 pendant un transfert : Kronos garde son découpage
  par tranches de temps.
- Les DMA dont la **destination** est le bus A ou le bus B (mémoire écrite non relue ; seules
  les interruptions et les registres le sont).
- Le DMA du DSP à travers la SCU (adresses RA0 et WA0), DSTP, l'interruption du bus A et son
  acquittement, la priorité entre les trois niveaux de DMA lancés ensemble.
- Les durées de `kronos.c` (40 cycles par tour d'attente, 30 par opération) sont calées sur la
  simulation ; les minuteries passent de 36 à 64 cycles par tour.

## Fichiers

| Fichier | Rôle |
|---|---|
| `script.h` | opérations d'un script, format des fichiers |
| `generer.py` | tirage des scripts |
| `kronos.c` | les scripts joués sur la SCU de Kronos |
| `mednafen/` | le moteur de DMA de Mednafen extrait (`adapte.py`) et branché (`colle.cpp`, `bus_dma.h`) |
| `sim/` | SH7604 et SCU de MiSTer sous Verilator : amorce, interprète, banc |
| `comparer.py` | classement des scripts et rapport |
| `construire.sh`, `lancer.sh` | construction et lancement |
| `reference/` | résultats enregistrés de la simulation, empreinte des scripts |
