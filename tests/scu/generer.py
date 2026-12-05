#!/usr/bin/env python3
"""Tire les scripts d'essai de la SCU (voir script.h) et les écrit dans un fichier.

  generer.py <scripts.bin> [graine]

Chaque script est précédé, dans <scripts.bin>.txt, d'une ligne qui le décrit."""
import random, struct, sys

OP = lambda c, a=0: (c << 24) | (a & 0xFFFFFF)
FIN, ECRIT_REG, LIT_REG, ECRIT_MEM, LIT_MEM, ATTEND, LIGNE, MASQUE = range(8)
BUS_A = [0x02000000, 0x02400000, 0x05800000]
BUS_B = [0x05A00000, 0x05C00000, 0x05E00000]
RAM = 0x06010000

scripts = []
def script(nom, mots): scripts.append((nom, mots + [OP(FIN)]))
def w(reg, val): return [OP(ECRIT_REG, reg), val & 0xFFFFFFFF]
def r(reg): return [OP(LIT_REG, reg)]
def releve_niveau(n): return r(0x20 * n) + r(0x20 * n + 4) + r(0x20 * n + 8) + r(0x7C) + r(0xA4)
def fenetre(adr, mots): return sum(([OP(LIT_MEM), adr + 4 * i] for i in range(mots)), [])

def registres(rnd):
    for reg in list(range(0x00, 0xD0, 4)):
        if 0x80 <= reg <= 0x8F: continue          # ports du DSP : banc du DSP
        for val in (0xFFFFFFFF, 0x00000000, rnd.getrandbits(32)):
            if reg in (0x10, 0x30, 0x50) and (val & 1): val &= ~1    # pas de lancement de DMA ici
            script("registre %02X <- %08X, relecture de tous" % (reg, val),
                   w(reg, val) + sum((r(x) for x in range(0, 0xD0, 4) if not 0x80 <= x <= 0x8F), []))

def dma_direct(rnd, n):
    for _ in range(n):
        niv = rnd.randrange(3)
        src = rnd.choice(BUS_A + BUS_B) + rnd.randrange(0, 0x400, 2) + rnd.choice([0, 0, 0, 1, 2, 3])
        dst = RAM + 0x100 + rnd.choice([0, 0, 0, 1, 2, 3])
        compte = rnd.choice([1, 2, 3, 4, 5, 6, 7, 8, 9, 12, 15, 16, 17, 31, 32, 64, rnd.randrange(1, 96)])
        ad = (rnd.choice([0, 1, 1, 1]) << 8) | rnd.choice([0, 1, 2, 2, 2, 3, 4, 5, 6, 7])
        md = (rnd.randrange(2) << 16) | (rnd.randrange(2) << 8) | 7
        ims = rnd.choice([0x0000, 0xBFFF])
        b = 0x20 * niv
        m = w(0xA0, ims) + [OP(MASQUE, 0)] + w(b, src) + w(b + 4, dst) + w(b + 8, compte) + w(b + 0xC, ad) + w(b + 0x14, md) + w(b + 0x10, 0x101)
        m += [OP(ATTEND, 1500)] + releve_niveau(niv) + fenetre(RAM, 64 + 64)
        script("DMA direct niveau %d : %08X -> %08X, %d octets, AD=%03X, MD=%06X, IMS=%04X" % (niv, src, dst, compte, ad, md, ims), m)

def dma_illegal(rnd, n):
    zones = BUS_A + BUS_B + [0x06000000, 0x06080000, 0x00200000, 0x00000000, 0x05900000, 0x05FE0000, 0x07000000]
    for _ in range(n):
        niv = rnd.randrange(3); src = rnd.choice(zones) + 0x100; dst = rnd.choice(zones) + 0x200; b = 0x20 * niv
        m = w(0xA0, 0) + [OP(MASQUE, 0)] + w(b, src) + w(b + 4, dst) + w(b + 8, 16) + w(b + 0xC, 0x102) + w(b + 0x14, 7) + w(b + 0x10, 0x101)
        m += [OP(ATTEND, 1500)] + releve_niveau(niv) + fenetre(0x06000200, 8) + fenetre(0x06080200, 8)
        script("DMA entre zones niveau %d : %08X -> %08X" % (niv, src, dst), m)

def dma_declenche(rnd, n):
    for _ in range(n):
        niv = rnd.randrange(3); facteur = rnd.randrange(8); ligne = rnd.randrange(7); b = 0x20 * niv
        src = rnd.choice(BUS_A) + 0x40; en = rnd.choice([0x100, 0x100, 0x101, 0x001, 0x000])
        m = w(0xA0, 0xBFFF) + [OP(MASQUE, 15)] + w(b, src) + w(b + 4, RAM + 0x100) + w(b + 8, 8) + w(b + 0xC, 0x102) + w(b + 0x14, facteur) + w(b + 0x10, en)
        m += [OP(ATTEND, 400)] + fenetre(RAM + 0x100, 2) + [OP(LIGNE, ligne), OP(ATTEND, 1500)] + releve_niveau(niv) + fenetre(RAM + 0x100, 3)
        script("DMA niveau %d, facteur %d, EN=%03X, ligne %d" % (niv, facteur, en, ligne), m)

def dma_indirect(rnd, n):
    for _ in range(n):
        niv = rnd.randrange(3); b = 0x20 * niv; table = RAM + 0x800; m = []
        nb = rnd.randrange(1, 4)
        for i in range(nb):
            compte = rnd.choice([4, 8, 5, 12, 16]); dst = RAM + 0x100 + 0x40 * i; src = rnd.choice(BUS_A) + 0x100 * i
            if i == nb - 1: src |= 0x80000000
            for k, v in enumerate((compte, dst, src)): m += [OP(ECRIT_MEM), table + 12 * i + 4 * k, v]
        md = 0x01000007 | (rnd.randrange(2) << 16) | (rnd.randrange(2) << 8)
        m += w(0xA0, 0) + [OP(MASQUE, 0)] + w(b, 0) + w(b + 4, table) + w(b + 8, 0) + w(b + 0xC, 0x102) + w(b + 0x14, md) + w(b + 0x10, 0x101)
        m += [OP(ATTEND, 2500)] + releve_niveau(niv) + fenetre(RAM + 0x100, 56)
        script("DMA indirect niveau %d, %d transferts, MD=%08X" % (niv, nb, md), m)

def interruptions(rnd, n):
    for _ in range(n):
        ims = rnd.choice([0, 0xBFFF, rnd.getrandbits(16)]); masque = rnd.choice([0, 0, 15, rnd.randrange(16)])
        m = w(0xA0, ims) + [OP(MASQUE, masque)]
        desc = []
        for _ in range(rnd.randrange(1, 5)):
            l = rnd.randrange(7); desc.append(str(l)); m += [OP(LIGNE, l), OP(ATTEND, rnd.choice([0, 40, 400]))]
        m += r(0xA4)
        if rnd.random() < 0.5: m += w(0xA0, 0) + [OP(ATTEND, 400)] + r(0xA4)
        if rnd.random() < 0.5: m += [OP(MASQUE, 0), OP(ATTEND, 400)] + r(0xA4)
        if rnd.random() < 0.3: m += w(0xA4, rnd.getrandbits(14)) + r(0xA4)
        script("interruptions : IMS=%04X, masque %d, lignes %s" % (ims, masque, " ".join(desc)), m)

def minuteries(rnd, n):
    for _ in range(n):
        t0c = rnd.choice([0, 1, 2, 3, 5]); t1s = rnd.choice([0, 1, 8, 40, 200, 0x1FF]); t1md = rnd.choice([0x000, 0x001, 0x101])
        m = w(0xA0, 0xBFE7) + [OP(MASQUE, 0)] + w(0x90, t0c) + w(0x94, t1s) + w(0x98, t1md)
        m += [OP(LIGNE, 0), OP(ATTEND, 100), OP(LIGNE, 1), OP(ATTEND, 100)]
        for _ in range(rnd.randrange(1, 8)): m += [OP(LIGNE, 2), OP(ATTEND, rnd.choice([60, 300, 900]))]
        m += r(0xA4)
        script("minuteries : T0C=%d T1S=%d T1MD=%03X" % (t0c, t1s, t1md), m)

def main():
    rnd = random.Random(int(sys.argv[2]) if len(sys.argv) > 2 else 2026)
    registres(rnd); dma_direct(rnd, 700); dma_illegal(rnd, 150); dma_declenche(rnd, 250); dma_indirect(rnd, 150)
    interruptions(rnd, 400); minuteries(rnd, 150)
    with open(sys.argv[1], "wb") as f, open(sys.argv[1] + ".txt", "w") as d:
        for nom, mots in scripts:
            f.write(struct.pack("<I%dI" % len(mots), len(mots), *mots)); d.write(nom + "\n")
    print(len(scripts), "scripts")

main()
