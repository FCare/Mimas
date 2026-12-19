#!/usr/bin/env python3
"""Chaînes d'appels des commandes MPEG à partir d'une trace KRONOS_CD_LOG=2 et d'un vidage mémoire.

Usage : appels.py <trace.log> <dossier de memoire.py> [--cmd 94,93,...] [--sig N]

Pour chaque commande (90H-AFH, E0H-E2H et 01H par défaut), garde les mots de la pile notés par
la trace qui sont de vraies adresses de retour : l'instruction 4 octets avant est un appel
(JSR @Rn 4n0BH, BSR BxxxH, BSRF Rn 0n03H) dans le vidage. Affiche chaque chaîne distincte,
de l'appelant le plus proche au plus lointain, avec le nombre d'occurrences.

--sig N : écrit aussi, pour chaque adresse de retour, la fenêtre de N octets qui l'entoure
(N/2 avant, N/2 après) : empreinte pour retrouver la même fonction de bibliothèque dans un autre
jeu (chercher_fenetres dans signatures.py n'en a pas besoin : les octets sont comparés tels quels).
"""
import collections
import os
import re
import sys

CMD = re.compile(r'\[cd\] image (\d+) ligne -?\d+ cmd (\w\w) CR (\w+ \w+ \w+ \w+)')
PILE = re.compile(r'\[cd\]   pile(.*)')


class Memoire:
    def __init__(self, dossier):
        self.h = open(os.path.join(dossier, 'hwram.bin'), 'rb').read()
        self.l = open(os.path.join(dossier, 'lwram.bin'), 'rb').read()

    def mot(self, a):
        if 0x06000000 <= a < 0x06100000 - 1:
            return int.from_bytes(self.h[a - 0x06000000:a - 0x06000000 + 2], 'big')
        if 0x00200000 <= a < 0x00300000 - 1:
            return int.from_bytes(self.l[a - 0x00200000:a - 0x00200000 + 2], 'big')
        return None

    def octets(self, a, n):
        if 0x06000000 <= a < 0x06100000:
            return self.h[a - 0x06000000:a - 0x06000000 + n]
        if 0x00200000 <= a < 0x00300000:
            return self.l[a - 0x00200000:a - 0x00200000 + n]
        return b''


def retour(m, a):
    if 0x060FC000 <= a < 0x06100000:          # haut de la mémoire haute : la pile elle-même
        return False
    w = m.mot(a - 4)
    if w is None:
        return False
    return (w & 0xF0FF) == 0x400B or (w & 0xF000) == 0xB000 or (w & 0xF0FF) == 0x0003


def main():
    trace, mem = sys.argv[1], Memoire(sys.argv[2])
    voulues = None
    if '--cmd' in sys.argv:
        voulues = set(sys.argv[sys.argv.index('--cmd') + 1].lower().split(','))
    sig = int(sys.argv[sys.argv.index('--sig') + 1]) if '--sig' in sys.argv else 0
    chaines = collections.Counter()
    premiere = {}
    cmd = None
    for ligne in open(trace, encoding='utf-8', errors='replace'):
        m = CMD.search(ligne)
        if m:
            c = int(m[2], 16)
            ok = c == 1 or 0x90 <= c <= 0xAF or 0xE0 <= c <= 0xE2
            cmd = (m[2], m[3], int(m[1])) if ok and (voulues is None or m[2] in voulues) else None
            continue
        m = PILE.search(ligne)
        if m and cmd:
            adrs = [int(x.split(':')[1], 16) for x in m[1].split()]
            ch = tuple(a for a in adrs if retour(mem, a))
            cle = (cmd[0], ch)
            chaines[cle] += 1
            premiere.setdefault(cle, (cmd[2], cmd[1]))
            cmd = None
    for (c, ch), n in sorted(chaines.items(), key=lambda kv: (kv[0][0], premiere[kv[0]][0])):
        im, cr = premiere[(c, ch)]
        print(f'{c}H ×{n} (1re image {im}, CR {cr}) : ' + ' <- '.join(f'{a:08x}' for a in ch))
        if sig:
            for a in ch:
                print(f'    {a:08x} {mem.octets(a - sig // 2, sig).hex()}')


if __name__ == '__main__':
    main()
