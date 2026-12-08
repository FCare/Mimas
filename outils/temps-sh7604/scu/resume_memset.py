#!/usr/bin/env python3
# Met en forme les marques de prog_memset.S : cycles par tour de la boucle de remplissage de Die
# Hard Trilogy (64 tours, seconde passe).
import sys
noms = {1: "écriture longue en VRAM du VDP2", 2: "écriture longue en RAM haute sans cache",
        3: "sans écriture (nop)", 4: "écriture longue registre du VDP2 (25F80000H)",
        5: "VRAM du VDP2, sans écriture dans la pile", 6: "sans aucune écriture"}
debut, res = {}, {}
for l in sys.stdin:
    c, m = (int(x) for x in l.split()[:2])
    if m == 127: break
    if m < 64: debut[m] = c
    else: res[m - 64] = c - debut[m - 64]
for k in sorted(noms):
    print("%-48s %8s %10s" % (noms[k], res.get(k, "-"), "%.2f" % (res[k] / 64.0) if k in res else "-"))
