#!/usr/bin/env python3
# Met en forme les marques du banc : durée de la seconde passe de chaque essai, par tour
# (code en ROM, puis recopié en RAM haute).
import sys
noms = {1: "16 NOP", 2: "16 lectures RAM haute, ligne en cache", 3: "16 lectures RAM haute sans cache (0x26...)",
        4: "16 x (lecture RAM haute, défaut de cache + ADD)", 5: "16 x (NOP + ADD)", 6: "16 x (lecture RAM haute sans cache, lignes différentes + ADD)",
        7: "16 x (écriture RAM haute, pas de ligne + ADD)", 8: "16 écritures RAM haute, ligne en cache", 9: "16 écritures RAM haute sans cache",
        10: "16 lectures de mot RAM haute sans cache", 11: "16 lectures d'octet RAM haute sans cache", 12: "16 lectures ROM sans cache",
        13: "16 lectures RAM basse sans cache", 14: "16 x (lecture RAM basse, défaut de cache + ADD)", 15: "8 x (lecture sans cache + NOP)",
        16: "8 x (écriture sans cache + NOP)", 17: "8 x (lecture + écriture sans cache)",
        18: "16 écritures longues RAM basse sans cache", 19: "16 écritures de mot RAM basse sans cache", 20: "16 lectures de mot RAM basse sans cache",
        26: "cache éteint : 16 écritures RAM basse", 27: "cache éteint : 16 lectures ROM", 28: "cache éteint : 8 x (lecture RAM haute + NOP)",
        21: "cache éteint : 16 NOP", 22: "cache éteint : 16 lectures RAM haute", 23: "cache éteint : 16 écritures RAM haute",
        24: "cache éteint : 16 lectures RAM basse", 25: "cache éteint : 16 MOV Rm,Rn"}
tour, debut, res = 0, {}, [{}, {}, {}]
for l in sys.stdin:
    c, m = (int(x) for x in l.split())
    if m == 100: tour = 1; continue
    if m == 101: tour = 2; continue
    if m == 127: break
    if m < 64: debut[m] = c
    else: res[tour][m - 64] = c - debut[m - 64]     # la seconde passe écrase la première
print("%-62s %8s %8s %9s" % ("essai (seconde passe, cycles)", "en ROM", "en RAM", "RAM basse"))
for k in sorted(noms):
    print("%-62s %8s %8s %9s" % (noms[k], res[0].get(k, "-"), res[1].get(k, "-"), res[2].get(k, "-")))
