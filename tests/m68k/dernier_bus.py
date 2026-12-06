#!/usr/bin/env python3
"""Date du dernier cycle de bus des instructions du 68000, d'après FX68K simulé.

Le 68000 décide de prendre une interruption au début du dernier cycle de bus d'une
instruction (le préchargement, le plus souvent à la fin, mais tôt pour MULU, DIVU, les
décalages par registre...). mister/valide écrit pour chaque test de la suite
SingleStepTests, à côté de ses résultats (.fx), la date du début de ce cycle depuis le
début de l'instruction (.dernier). Ce script les regroupe par opcode et sort, pour chaque
opcode vu, la date (constante pour un opcode : vérifié ici) :

    dernier_bus.py <sst2> <résultats fx> <m68kops.c produit par m68kmake> > m68k_dernier_bus.inc

Les tests d'erreur d'adresse et ceux que FX68K n'a pas passés sont ignorés."""
import os, struct, sys
from collections import defaultdict

NREG = 19

def tests(chemin):
    with open(chemin, 'rb') as f:
        d = f.read()
    n, = struct.unpack_from('<I', d, 0)
    p = 4
    for _ in range(n):
        nom = d[p:p + 64].split(b'\0')[0].decode('latin-1'); p += 64
        dep = struct.unpack_from('<19I', d, p); p += 4 * NREG
        pre = struct.unpack_from('<2H', d, p); p += 4
        k, = struct.unpack_from('<H', d, p); p += 2 + 5 * k
        arr = struct.unpack_from('<19I', d, p); p += 4 * NREG
        k, = struct.unpack_from('<H', d, p); p += 2 + 5 * k
        duree, = struct.unpack_from('<I', d, p); p += 8
        yield nom, dep, pre, duree

def resultats_fx(chemin):
    with open(chemin, 'rb') as f:
        d = f.read()
    p = 0
    while p < len(d):
        etat = d[p]; p += 1
        fin = struct.unpack_from('<19I', d, p); p += 4 * NREG
        duree, ne = struct.unpack_from('<IH', d, p); p += 6 + 5 * ne
        yield etat, fin, duree

def gestionnaires(m68kops_c):
    """opcode -> nom du gestionnaire de Musashi, comme m68ki_build_opcode_table (les entrées
    suivantes l'emportent)."""
    import re
    nom = ['m68k_op_illegal'] * 0x10000
    for m in re.finditer(r'\{(m68k_op_\w+)\s*,\s*0x([0-9a-f]+),\s*0x([0-9a-f]+),', open(m68kops_c).read()):
        h, mask, match = m.group(1), int(m.group(2), 16), int(m.group(3), 16)
        for op in range(0x10000):
            if op & mask == match:
                nom[op] = h
    return nom

def main():
    sst, res, ops = sys.argv[1], sys.argv[2], sys.argv[3]
    nom = gestionnaires(ops)
    dates = defaultdict(set)    # gestionnaire -> dates du début du dernier cycle de bus
    restes = defaultdict(set)   # gestionnaire -> durée - date
    for nomf in sorted(os.listdir(sst)):
        if not nomf.endswith('.bin'):
            continue
        base = nomf[:-4]
        fdern = os.path.join(res, base + '.dernier')
        ffx = os.path.join(res, base + '.fx')
        if not os.path.exists(fdern):
            continue
        with open(fdern, 'rb') as f:
            dern = struct.unpack('<%dh' % (os.path.getsize(fdern) // 2), f.read())
        for (nomt, dep, pre, duree), (etat, fin, dfx), dt in zip(tests(os.path.join(sst, nomf)), resultats_fx(ffx), dern):
            if not etat or dt < 0:
                continue
            if dep[16] - fin[16] == 14:   # erreur d'adresse
                continue
            if fin[18] == 0x1400 and dep[18] != 0x1400 and dfx > 30:   # autre exception (piège, privilège...) : non retenu
                continue
            h = nom[pre[0]]
            dates[h].add(dt)
            restes[h].add(dfx - dt)
    print('/* Produit par tests/m68k/dernier_bus.py d\'après FX68K (le 68000 du cœur MiSTer) simulé :')
    print('   début du dernier cycle de bus de l\'instruction, par gestionnaire de Musashi.')
    print('   0x8000 | n : n cycles après le début de l\'instruction ; n : n cycles avant sa fin.')
    print('   Absents : 4 cycles avant la fin (préchargement final). */')
    # valide relève la chute de AS, un cycle après le début du cycle de bus (S0-S1) : la date
    # retenue est celle du début du cycle (date - 1, reste + 1). Vérifié par irq_banc : le
    # préchargement final d'un NOP (reste relevé 3) donne bien la règle « 4 cycles avant la fin ».
    douteux = 0
    for h in sorted(dates):
        d, r = dates[h], restes[h]
        if len(r) == 1:
            v = min(r) + 1
            if v != 4:
                print('\t{ %s, %d },' % (h, v))
        elif len(d) == 1:
            print('\t{ %s, 0x8000 | %d },' % (h, min(d) - 1))
        else:
            # Deux ordres selon le test (écriture puis préchargement, ou l'inverse) : on garde le
            # plus fréquent, le préchargement en dernier. APPROCHÉ.
            douteux += 1
            print('\t/* %s : dernier cycle selon le test (restes %s) : APPROCHÉ, préchargement final */' % (h, sorted(x + 1 for x in r)[:6]))
            print('# %s : dates %s restes %s' % (h, sorted(d)[:8], sorted(r)[:8]), file=sys.stderr)
    print('# %d gestionnaires, %d sans règle constante' % (len(dates), douteux), file=sys.stderr)

main()
