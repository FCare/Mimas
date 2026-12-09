#!/usr/bin/env python3
# Marques du banc à deux SH-2 pour prog_sgl.S : durée des boucles de SGL (Device Reign) sur le SH7604 de MiSTer.
import sys
noms = {1: "esclave : effacement 512 octets (cache)", 2: "maître : effacement 512 octets (cache)", 3: "esclave : table 32 x 32 x 3 plans"}
debut, res = {}, {}
for l in sys.stdin:
    f = [int(x) for x in l.split()]
    c, v = f[0], f[1]
    if v == 127: break
    cpu, m = v >> 8, v & 0xFF
    if m < 64: debut[(cpu, m)] = c
    else: res[(cpu, m - 64)] = (debut.get((cpu, m - 64), c), c)
for (cpu, e), (d, f) in sorted(res.items()):
    print("essai %d (%s), processeur %d : %d cycles" % (e, noms.get(e, "?"), cpu, f - d))
