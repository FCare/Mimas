#!/usr/bin/env python3
# Met en forme les marques du banc à deux SH-2 (prog_2sh.S) : durée de chaque rôle par processeur.
import sys
roles = {1: ("lectures", "attente"), 2: ("attente", "lectures"), 3: ("lectures", "lectures"),
         4: ("écritures", "attente"), 5: ("attente", "écritures"), 6: ("écritures", "écritures"),
         7: ("lectures", "écritures"), 8: ("écritures", "lectures"),
         9: ("lectures", "lect+1nop"), 10: ("lectures", "lect+2nop"), 11: ("lectures", "lect+3nop"), 12: ("lectures", "lect+4nop"), 13: ("lectures", "lect+6nop"),
         14: ("lect+1nop", "lectures"), 15: ("lect+3nop", "lectures")}
debut, res = {}, {}
for l in sys.stdin:
    f = [int(x) for x in l.split()]
    c, v = f[0], f[1]
    if v == 127: break
    cpu, m = v >> 8, v & 0xFF
    if m < 64: debut[(cpu, m)] = c
    else: res[(cpu, m - 64)] = (debut[(cpu, m - 64)], c)
for e in sorted(roles):
    rm, rs = roles[e]
    txt = []
    for cpu, nom in ((0, "maître"), (1, "esclave")):
        if (cpu, e) in res:
            d, f = res[(cpu, e)]
            txt.append("%s %s : %d cycles (%.2f par accès), de %d à %d" % (nom, (rm, rs)[cpu], f - d, (f - d) / 256, d, f))
    print("essai %d : %s" % (e, " ; ".join(txt)))
