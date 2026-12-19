# Outils : logiciels de la carte MPEG

Outils de l'étude `docs/modernisation/MPEG_LOGICIELS.md` (quels logiciels pilotent la carte MPEG et
comment). Les images de disque viennent des archives (lecture seule) ; lancer les scripts Python
avec `python3 -I`. Sorties et extractions dans `~/.cache/kronos-mpeg-etude/` (à effacer après usage).

| Outil | Usage |
|---|---|
| `recenser.py <archives redump> [sortie.tsv]` | disques à flux MPEG-1 sur une piste Video CD (lit les .cue et le début des pistes MODE2 dans les .zip) |
| `iso.py liste\|ip\|extraire\|lire <disque.cue> …` | fichiers ISO 9660 et en-tête IP.BIN |
| `tracer.sh <nom> <disque.cue> [images] [options de kronos-run]` | trace du bloc CD avec pile, journal de la carte, captures, états (`KRONOS_MPEG_VERSION=2` : carte PAL MK-80310 simulée ; `KRONOS_REGION=12` : console européenne ; `KRONOS_SH2=dynarec` : plus rapide ; `BIOS=` ; `KRONOS_MPEG_ROM=` pour un lecteur Video CD) |
| `resume.py <trace.log> [--depuis 93] [--sequence N] [--tout]` | table des commandes et séquence condensée |
| `memoire.py <etat.kss> <dossier>` | mémoires haute et basse dans l'ordre du SH-2 |
| `appels.py <trace.log> <dossier> [--cmd 94,93] [--sig N]` | chaînes d'appels de chaque commande |
| `signatures.py faire\|chercher` | fonctions CDC_Mp*/MPG_* de SBL 6.01 (version GCC) dans un binaire |

Exemple :

```bash
outils/mpeg-logiciels/tracer.sh lunar ".../Lunar - Silver Star Story Complete (Japan).cue" 4200 --tap start:2400:600
python3 -I outils/mpeg-logiciels/resume.py ~/.cache/kronos-mpeg-etude/traces/lunar/trace.log --depuis 93
```
