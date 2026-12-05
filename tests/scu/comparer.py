#!/usr/bin/env python3
"""Compare les résultats de la SCU de Kronos à ceux des références.

  comparer.py <scripts.bin> <résultats MiSTer> <résultats Kronos> [résultats Mednafen] [détail]

Chaque script est rangé dans une de ces classes :
  conforme        Kronos rend les valeurs et prend les interruptions de la SCU de MiSTer simulée ;
  second avis     la SCU de MiSTer ne finit pas le script ou rend autre chose, et Kronos rend
                  les adresses et la mémoire du moteur de DMA de Mednafen (DMA seulement, voir
                  LISEZMOI.md : transferts non alignés, pas d'écriture de 2 vers la RAM haute,
                  adresse d'écriture finale, bus B vers bus A) ;
  écart           le reste.
Rend 0 s'il n'y a aucun écart."""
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

def positions_dma(mots):
    """Rangs des résultats que le second avis sait rendre : DxR, DxW et la mémoire."""
    pos = []; i = 0; n = 0
    while i < len(mots):
        op, arg = mots[i] >> 24, mots[i] & 0xFFFFFF; i += 1
        if op == 0: break
        if op == 1: i += 1
        elif op == 2:
            if arg < 0x60 and (arg & 0x1F) in (0, 4): pos.append(n)
            n += 1
        elif op == 3: i += 2
        elif op == 4: i += 1; pos.append(n); n += 1
    return pos

def scripts(chemin):
    b = open(chemin, "rb").read(); p = 0; out = []
    while p < len(b):
        n = struct.unpack_from("<I", b, p)[0]; out.append(struct.unpack_from("<%dI" % n, b, p + 4)); p += 4 + 4 * n
    return out

args = sys.argv[1:]
detail = 3
if args and args[-1].isdigit(): detail = int(args.pop())
noms = open(args[0] + ".txt").read().splitlines()
progs = scripts(args[0])
ref, kro = lire(args[1]), lire(args[2])
med = lire(args[3]) if len(args) > 3 else [None] * len(noms)
if not (len(noms) == len(progs) == len(ref) == len(kro) == len(med)):
    sys.exit("comparer.py : les fichiers ne décrivent pas le même nombre de scripts")
familles = collections.OrderedDict(); ecarts = 0
for nom, prog, (rv, ri), (kv, ki), m in zip(noms, progs, ref, kro, med):
    fam = nom.split(" niveau")[0].split(" :")[0].split(" <-")[0]
    if fam.startswith("registre"): fam = "registres"
    if fam.startswith("DMA entre"): fam = "DMA entre zones"
    if fam == "DMA": fam = "DMA déclenché"
    f = familles.setdefault(fam, {"n": 0, "conforme": 0, "avis": 0, "ecart": 0, "coupes": 0, "ex": []})
    f["n"] += 1
    if rv is None: f["coupes"] += 1
    if rv is not None and rv == kv and ri == ki: f["conforme"] += 1; continue
    if m is not None and fam.startswith("DMA") and fam != "DMA déclenché":
        pos = positions_dma(prog)
        if len(m[0]) == len(kv) and all(m[0][i] == kv[i] for i in pos): f["avis"] += 1; continue
    f["ecart"] += 1; ecarts += 1
    if len(f["ex"]) < detail:
        txt = nom
        if rv is None: txt += " | simulation non terminée"
        else:
            pos = next((i for i, (a, b) in enumerate(zip(rv, kv)) if a != b), None)
            if pos is not None: txt += " | valeur n°%d : MiSTer %08X, Kronos %08X" % (pos, rv[pos], kv[pos])
            if ri != ki: txt += " | interruptions MiSTer %s, Kronos %s" % (" ".join("%02X" % x for x in ri[:8]), " ".join("%02X" % x for x in ki[:8]))
        f["ex"].append(txt)
print("%-20s %8s %9s %12s %7s   %s" % ("famille", "scripts", "conformes", "second avis", "écarts", "(non terminés par MiSTer)"))
tot = collections.Counter()
for fam, f in familles.items():
    print("%-20s %8d %9d %12d %7d   (%d)" % (fam, f["n"], f["conforme"], f["avis"], f["ecart"], f["coupes"]))
    for k in ("n", "conforme", "avis", "ecart", "coupes"): tot[k] += f[k]
    for e in f["ex"]: print("    " + e)
print("%-20s %8d %9d %12d %7d   (%d)" % ("TOTAL", tot["n"], tot["conforme"], tot["avis"], tot["ecart"], tot["coupes"]))
sys.exit(1 if ecarts else 0)
