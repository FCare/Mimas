#!/usr/bin/env python3
# Met en forme les marques du banc SCU : durée de la seconde passe de chaque essai, en cycles
# du SH-2, et le coût par accès une fois retiré l'essai de référence (16 NOP).
import sys
noms = {1: (16, "16 NOP (référence)"), 2: (16, "lecture longue RAM haute sans cache"),
        3: (16, "lecture longue registre du SCU"), 4: (16, "écriture longue registre du SCU"),
        5: (8, "écriture longue registre du SCU + 8 NOP"), 6: (16, "lecture longue bloc CD (HIRQ)"),
        7: (16, "lecture de mot bloc CD (HIRQ)"), 8: (16, "écriture de mot bloc CD"),
        9: (16, "lecture longue bloc CD, port de données"), 10: (16, "lecture longue cartouche (bus A, CS0)"),
        11: (16, "écriture de mot cartouche"), 12: (16, "lecture longue VRAM du VDP2"),
        13: (16, "lecture de mot VRAM du VDP2"), 14: (16, "écriture longue VRAM du VDP2"),
        15: (16, "écriture de mot VRAM du VDP2"), 16: (8, "écriture longue VRAM du VDP2 + 8 NOP"),
        17: (16, "lecture de mot registre du VDP2"), 18: (16, "écriture de mot registre du VDP2"),
        19: (16, "lecture longue VRAM du VDP1"), 20: (16, "écriture longue VRAM du VDP1"),
        21: (16, "lecture de mot registre du VDP1"), 22: (16, "lecture longue RAM du SCSP"),
        23: (16, "écriture longue RAM du SCSP"), 24: (16, "lecture de mot registre du SCSP"),
        25: (16, "écriture de mot registre du SCSP")}
debut, res = {}, {}
for l in sys.stdin:
    c, m = (int(x) for x in l.split()[:2])
    if m == 127: break
    if m < 64: debut[m] = c
    else: res[m - 64] = c - debut[m - 64]
ref = res.get(1, 0) / 16.0
print("%-48s %8s %12s" % ("essai (seconde passe)", "cycles", "par accès"))
for k in sorted(noms):
    n, nom = noms[k]
    if k not in res: print("%-48s %8s" % (nom, "-")); continue
    extra = "" if k == 1 else "%12.2f" % ((res[k] - ref * n * (9 if k in (5, 16) else 1)) / n)
    print("%-48s %8d %s" % (nom, res[k], extra))
