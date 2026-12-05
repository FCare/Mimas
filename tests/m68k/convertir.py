#!/usr/bin/env python3
"""Convertit la suite SingleStepTests/680x0 (68000, v1, JSON compressé) en fichiers binaires
simples pour le banc. Un fichier .bin par fichier .json.gz, refait seulement s'il manque.

Par test : nom (64 octets), 19 registres de départ (d0-d7, a0-a6, usp, ssp, sr, pc), les deux
mots préchargés, la RAM de départ (n, puis adresse et octet), 19 registres d'arrivée, la RAM
d'arrivée, la durée en cycles, le nombre d'accès au bus en lecture et en écriture."""
import gzip, json, struct, sys, pathlib
from concurrent.futures import ProcessPoolExecutor

REGS = ["d0", "d1", "d2", "d3", "d4", "d5", "d6", "d7", "a0", "a1", "a2", "a3", "a4", "a5", "a6", "usp", "ssp", "sr", "pc"]

def un(args):
    src, dst = args
    tests = json.load(gzip.open(src))
    out = bytearray(struct.pack("<I", len(tests)))
    for t in tests:
        i, f = t["initial"], t["final"]
        out += t["name"].encode()[:63].ljust(64, b"\0")
        out += struct.pack("<19I2H", *[i[r] for r in REGS], *i["prefetch"])
        out += struct.pack("<H", len(i["ram"]))
        for a, v in i["ram"]:
            out += struct.pack("<IB", a, v)
        out += struct.pack("<19I", *[f[r] for r in REGS])
        out += struct.pack("<H", len(f["ram"]))
        for a, v in f["ram"]:
            out += struct.pack("<IB", a, v)
        lect = sum(1 for x in t["transactions"] if x[0] == "r")
        ecr = sum(1 for x in t["transactions"] if x[0] in ("w", "t"))   # t : lecture-écriture indivisible de TAS
        out += struct.pack("<IHH", t["length"], lect, ecr)
    pathlib.Path(dst).write_bytes(out)
    return src

def main():
    src, dst = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
    dst.mkdir(parents=True, exist_ok=True)
    travail = []
    for f in sorted(src.glob("*.json.gz")):
        b = dst / (f.name[:-8] + ".bin")
        if not b.exists() or b.stat().st_mtime < f.stat().st_mtime:
            travail.append((str(f), str(b)))
    with ProcessPoolExecutor() as ex:
        for _ in ex.map(un, travail):
            pass
    print(f"{len(travail)} fichiers convertis dans {dst}")

if __name__ == "__main__":
    main()
