#!/usr/bin/env python3
"""Essais ajoutés à la suite SingleStepTests, au même format binaire que convertir.py.

La suite tire ses opérandes au hasard : un diviseur nul n'y sort presque jamais. Ces essais
couvrent la division par zéro (DIVU et DIVS, tous les drapeaux de départ, dividendes limites).
Ils n'ont pas d'état d'arrivée : c'est le 68000 du cœur MiSTer simulé (mister/valide) qui le
donne.

  essais_perso.py <dossier de sortie>"""
import pathlib, random, struct, sys

def ecrire(chemin, tests):
    out = bytearray(struct.pack("<I", len(tests)))
    for nom, regs, pre, ram in tests:
        out += nom.encode()[:63].ljust(64, b"\0") + struct.pack("<19I2H", *regs, *pre) + struct.pack("<H", len(ram))
        for a, v in ram:
            out += struct.pack("<IB", a, v)
        out += struct.pack("<19I", *regs) + struct.pack("<H", 0) + struct.pack("<IHH", 0, 0, 0)
    pathlib.Path(chemin).write_bytes(out)

def division_par_zero():
    random.seed(5)
    # Vecteur 5 (division par zéro) vers 2000H, où attendent des NOP.
    ram = [(0x14, 0), (0x15, 0), (0x16, 0x20), (0x17, 0), (0x2000, 0x4E), (0x2001, 0x71), (0x2002, 0x4E), (0x2003, 0x71),
           (0x2004, 0x4E), (0x2005, 0x71), (0xC04, 0x4E), (0xC05, 0x71)]
    tests = []
    for op, lettre in ((0x80C1, "U"), (0x81C1, "S")):          # DIVU D1,D0 ; DIVS D1,D0
        for ccr in range(32):
            for d0 in (0, 0x80000000, 0x7FFFFFFF, 0xFFFFFFFF, 0x00010000, random.getrandbits(32)):
                regs = [d0, 0] + [random.getrandbits(32) for _ in range(13)] + [0x1000, 0x800, 0x2700 | ccr, 0xC00]
                tests.append(("%04x [DIV%s par zero, ccr=%02X d0=%08X] %d" % (op, lettre, ccr, d0, len(tests)), regs, (op, 0x4E71), ram))
        for d0 in (0x00001234, 0x0000FFFF, 0x00008000, 0x80000000, 0x80001234, 0xFFFF0000, 0x00000001, 0x7FFF0000):
            regs = [d0, 0] + [0] * 13 + [0x1000, 0x800, 0x271F, 0xC00]
            tests.append(("%04x [DIV%s par zero, d0=%08X] %d" % (op, lettre, d0, len(tests)), regs, (op, 0x4E71), ram))
    return tests

if __name__ == "__main__":
    sortie = pathlib.Path(sys.argv[1]); sortie.mkdir(parents=True, exist_ok=True)
    ecrire(sortie / "DIV0.bin", division_par_zero())
