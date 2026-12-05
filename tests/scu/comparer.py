#!/usr/bin/env python3
"""Compare les résultats de la SCU de Kronos à ceux de la SCU du cœur MiSTer simulée.

  comparer.py <scripts.bin> <resultats MiSTer> <resultats Kronos> [détail]

Rend 0 si tout est identique. Les écarts sont regroupés par famille de scripts (premier mot
de la description) et par ce qui diffère (valeurs lues, interruptions prises)."""
import struct, sys, collections

def lire(chemin):
    b = open(chemin, "rb").read(); p = 0; out = []
    while p < len(b):
        n = struct.unpack_from("<I", b, p)[0]; p += 4
        if n == 0xFFFFFFFF: vals = None
        else: vals = struct.unpack_from("<%dI" % n, b, p); p += 4 * n
        ni = struct.unpack_from("<I", b, p)[0]; p += 4
        ints = struct.unpack_from("<%dI" % ni, b, p); p += 4 * ni
        out.append((vals, ints))
    return out

noms = open(sys.argv[1] + ".txt").read().splitlines()
ref, kro = lire(sys.argv[2]), lire(sys.argv[3])
detail = int(sys.argv[4]) if len(sys.argv) > 4 else 3
familles = collections.OrderedDict(); ecarts = 0; coupes = 0
for nom, (rv, ri), (kv, ki) in zip(noms, ref, kro):
    fam = nom.split(" niveau")[0].split(" :")[0].split(" <-")[0]
    if fam.startswith("registre"): fam = "registres"
    if fam.startswith("DMA entre"): fam = "DMA entre zones"
    if fam == "DMA": fam = "DMA déclenché"
    f = familles.setdefault(fam, {"n": 0, "valeurs": 0, "interruptions": 0, "ex": []})
    f["n"] += 1
    if rv is None: coupes += 1; f["coupes"] = f.get("coupes", 0) + 1; continue
    dv = rv != kv; di = ri != ki
    if dv: f["valeurs"] += 1
    if di: f["interruptions"] += 1
    if dv or di:
        ecarts += 1
        if len(f["ex"]) < detail:
            pos = next((i for i, (a, b) in enumerate(zip(rv, kv)) if a != b), None) if dv else None
            txt = nom
            if pos is not None: txt += " | valeur n°%d : MiSTer %08X, Kronos %08X" % (pos, rv[pos], kv[pos])
            if di: txt += " | interruptions MiSTer %s, Kronos %s" % (" ".join("%02X" % x for x in ri[:8]), " ".join("%02X" % x for x in ki[:8]))
            f["ex"].append(txt)
print("%-34s %7s %10s %14s" % ("famille", "scripts", "valeurs", "interruptions"))
for fam, f in familles.items():
    print("%-34s %7d %10d %14d   (%d non terminés)" % (fam, f["n"], f["valeurs"], f["interruptions"], f.get("coupes", 0)))
    for e in f["ex"]: print("    " + e)
print("TOTAL : %d scripts, %d en écart, %d non terminés en simulation" % (len(noms), ecarts, coupes))
sys.exit(1 if ecarts else 0)
