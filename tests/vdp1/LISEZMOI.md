# Banc du tracé exact du VDP1

Vérifie le port en C de l'automate de tracé du VDP1 du cœur MiSTer
(`yabause/src/sys/vdp1/src/vdp1_exact.c`) contre ce même VDP1 simulé par Verilator
(`tests/materiel/modele/vdp1_mister`), écriture par écriture : adresse, valeur, octets écrits,
ordre. Voir `docs/modernisation/VDP1_EXACT.md`.

```bash
tests/vdp1/lancer.sh [nombre d'états, 200] [première graine, 1] [famille, 0]
```

- `gen.c` tire au hasard un état « KBV1 » (même disposition que les scènes V1 du banc matériel) :
  liste de commandes biaisée vers les cas limites (triangles, figures réduites, retournements,
  HSS, codes de fin, découpes à cheval, coordonnées locales, débordements, tous les modes de
  couleur et de calcul, maillage, MSB, 8 bits, rotation, double entrelacement). Famille 1 : sans
  8 bits ni entrelacement.
- `compare.c` rejoue l'état avec le port C et compare au journal de `vdp1ref`
  (`VDP1REF_JOURNAL`). Avec `gpu`, il rejoue aussi la méthode du GPU sur le processeur (marcheur
  seul, chaque ligne tracée à part, écritures rangées par mot du tampon et appliquées dans
  l'ordre des clés) et compare les tampons.
- Le banc ne garde ni les états ni les journaux (des centaines de Ko et des dizaines de Mo par
  état) : seulement un résumé par état (nombre et empreinte des écritures, débuts des commandes)
  dans `~/.cache/mimas-vdp1-banc/resumes`. Détail d'un écart : `gen <graine> e.kbv1 <famille>`,
  `VDP1REF_JOURNAL=j.txt vdp1ref e.kbv1 /dev/null`, puis `compare e.kbv1 j.txt`.
- `V1X_TEMPS=1` : `compare` écrit aussi, par commande, la durée chez MiSTer et les grandeurs du
  marcheur ; `temps.py resultats.txt` cale les coûts du modèle de temps (table `v1x_couts`).
- `durees.py` (15 s, après `lancer.sh`) : durée de chaque primitive sans puis avec Gouraud, Mimas contre
  MiSTer simulé ; code 1 si le surcoût du Gouraud ou la durée d'une figure de 8 points s'écarte.
- `disque.sh` : disque de mesure du Gouraud pour la vraie console (`rom/gouraud.c`, `disques/LISEZMOI.md`).
- Compilé avec `-DV1X_DEBUG`, le port écrit ses lignes et ses points sur la sortie d'erreur quand
  `V1X_DEBUG` est posée.

État au 6 décembre 2026 : 10 000 états sur 10 000 identiques (une minute pour 1000 états sur
16 cœurs).
