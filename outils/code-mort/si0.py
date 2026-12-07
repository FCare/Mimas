#!/usr/bin/env python3
"""Retire les blocs « #if 0 » (garde la partie #else s'il y en a une).

  outils/code-mort/si0.py [--liste] <fichier>...
"""
import re
import sys

SI = re.compile(r'^\s*#\s*if')
SI0 = re.compile(r'^\s*#\s*if\s+0\b')
SINON = re.compile(r'^\s*#\s*else\b')
ELIF = re.compile(r'^\s*#\s*elif\b')
FIN = re.compile(r'^\s*#\s*endif\b')


def traiter(lignes, liste, nom):
    out, i, n = [], 0, 0
    while i < len(lignes):
        if not SI0.match(lignes[i]):
            out.append(lignes[i]); i += 1; continue
        prof, j, sinon, elif_ = 0, i, None, False
        while j < len(lignes):
            if SI.match(lignes[j]):
                prof += 1
            elif FIN.match(lignes[j]):
                prof -= 1
                if prof == 0:
                    break
            elif prof == 1 and SINON.match(lignes[j]):
                sinon = j
            elif prof == 1 and ELIF.match(lignes[j]):
                elif_ = True
            j += 1
        if elif_ or j >= len(lignes):      # cas rare : laissé tel quel
            out.append(lignes[i]); i += 1; continue
        n += 1
        if liste:
            print(f'{nom}:{i + 1}: {j - i + 1} lignes' + (' (#else gardé)' if sinon else ''))
        if sinon is not None:
            out.extend(lignes[sinon + 1:j])
        i = j + 1
    return out, n


def main():
    args = sys.argv[1:]
    liste = '--liste' in args
    for f in [a for a in args if a != '--liste']:
        with open(f, encoding='latin-1', newline='') as h:
            lignes = h.read().split('\n')
        out, n = traiter(lignes, liste, f)
        if n and not liste:
            with open(f, 'w', encoding='latin-1', newline='') as h:
                h.write('\n'.join(out))


if __name__ == '__main__':
    main()
