#!/usr/bin/env python3
# Met en forme les marques du banc des DMA du SCU (prog_dma.S) : pour chaque essai, durée entre
# les marques (cycles du SH-2) et durée d'activité des bus du SCU (premier au dernier accès).
import sys
noms = {
  1: "B (VDP2) -> C, 16 octets", 2: "B (VDP2) -> C, 256", 3: "B (VDP2) -> C, 4096",
  4: "C -> B (VDP2) +2, 16", 5: "C -> B (VDP2) +2, 256", 6: "C -> B (VDP2) +2, 4096",
  7: "A (cartouche) -> C, 16", 8: "A (cartouche) -> C, 256", 9: "A (cartouche) -> C, 4096",
  10: "C -> A (cartouche) +2, 16", 11: "C -> A +2, 256", 12: "C -> A +2, 4096",
  13: "A -> B, 16", 14: "A -> B, 256", 15: "A -> B, 4096",
  19: "CD port -> C, 16", 20: "CD port -> C, 256", 21: "CD port -> C, 4096",
  22: "niveau 1 : B -> C, 256", 23: "niveau 2 : B -> C, 256",
  24: "C -> VDP1 +2, 256", 25: "C -> SCSP +2, 256", 26: "C -> B (VDP2) +4, 256",
  30: "boucle 100 tours, sans DMA", 31: "boucle 100 tours, DMA B -> C 2048",
  32: "boucle 2000 tours, sans DMA", 33: "boucle 2000 tours, DMA B -> C 2048",
  40: "16 lectures reg. VDP2, sans DMA", 41: "16 lectures reg. VDP2, DMA A -> B",
  42: "16 lectures RAM haute sans cache, sans DMA", 43: "16 lectures RAM haute sans cache, DMA B -> C",
  44: "16 lectures reg. VDP2, DMA B -> C",
  50: "DMAC RAM haute -> RAM haute, 64 longs", 51: "DMAC id., rafale",
  52: "DMAC RAM haute -> VDP2, 64 longs", 53: "DMAC VDP2 -> RAM haute, 64 longs",
  54: "DMAC RAM basse -> RAM haute, 64 longs", 55: "DMAC RAM haute -> RAM haute, 256 longs",
  56: "DMAC RAM haute -> RAM haute, 64 mots", 57: "DMAC RAM haute -> RAM haute, 16 x 16 octets", 58: "DMAC RAM haute fixe -> VDP2 +, 1024 mots",
  60: "indirect, 1 entrée B -> C 16 octets", 61: "indirect, 2 entrées", 62: "indirect, 4 entrées"}
debut, res, bus = {}, {}, {}
for l in sys.stdin:
    f = [int(x) for x in l.split()]
    c, m = f[0], f[1]
    if m == 127: break
    if m < 64: debut[m] = c
    else:
        res[m - 64] = c - debut[m - 64]
        if len(f) >= 4 and f[2]: bus[m - 64] = f[3] - f[2] + 1
print("%-44s %8s %8s" % ("essai", "marques", "bus"))
for k in sorted(noms):
    if k not in res: print("%-44s %8s" % (noms[k], "-")); continue
    print("%-44s %8d %8s" % (noms[k], res[k], bus.get(k, "")))
