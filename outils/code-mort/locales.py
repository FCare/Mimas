#!/usr/bin/env python3
"""Retire les variables locales signalées « unused variable » par GCC.

  outils/code-mort/locales.py <journal de compilation> [--liste]

Ne touche qu'aux déclarations simples (une ligne, terminée par « ; ») dont l'initialiseur
n'appelle aucune fonction (pas de « nom( ») : retirer la variable ne retire alors aucun effet.
Les autres sont listées sur la sortie d'erreur, à traiter à la main.
"""
import re
import sys
from collections import defaultdict

AVERT = re.compile(r"^(/[^:]+|[^/:][^:]*):(\d+):(\d+): warning: unused variable .(\w+). \[-Wunused-variable\]")
APPEL = re.compile(r"[A-Za-z_]\w*\s*\(")


def declarateurs(liste):
    """Découpe « a, b = 1, c[3] = {0, 1} » aux virgules de premier niveau."""
    res, prof, cur = [], 0, ''
    for ch in liste:
        if ch in '([{':
            prof += 1
        elif ch in ')]}':
            prof -= 1
        if ch == ',' and prof == 0:
            res.append(cur); cur = ''
        else:
            cur += ch
    res.append(cur)
    return res


def main():
    journal = sys.argv[1]
    liste = '--liste' in sys.argv
    par_ligne = defaultdict(set)
    for l in open(journal, encoding='utf-8', errors='replace'):
        m = AVERT.match(l)
        if m and '/_deps/' not in m.group(1) and '/tools/' not in m.group(1) and not m.group(1).endswith('.h'):
            par_ligne[(m.group(1), int(m.group(2)))].add(m.group(4))
    fichiers = defaultdict(dict)
    for (f, n), noms in par_ligne.items():
        fichiers[f][n] = noms
    for f, lignes_noms in sorted(fichiers.items()):
        with open(f, encoding='latin-1', newline='') as h:
            lignes = h.read().split('\n')
        for n in sorted(lignes_noms, reverse=True):
            l = lignes[n - 1]
            fin = '\r' if l.endswith('\r') else ''
            corps = l.rstrip('\r')
            com = ''
            k = corps.find('//')
            if k >= 0:
                corps, com = corps[:k], corps[k:]
            m = re.match(r'^(\s*)((?:static\s+|const\s+|struct\s+)*(?:(?:unsigned|signed)(?:\s+(?:long|int|short|char))*|[A-Za-z_]\w*)\s*\**)\s*([^;]*);\s*$', corps)
            if not m or 'return' in m.group(2):
                print(f'{f}:{n}: laissé (déclaration non simple) : {l.strip()}', file=sys.stderr); continue
            indent, typ, reste = m.groups()
            decl = declarateurs(reste)
            garder, ok = [], True
            for d in decl:
                nom = re.match(r'\s*\**\s*(\w+)', d)
                if nom and nom.group(1) in lignes_noms[n]:
                    if APPEL.search(d.split('=', 1)[1] if '=' in d else ''):
                        ok = False
                    continue
                garder.append(d.strip())
            if not ok:
                print(f'{f}:{n}: laissé (initialiseur avec appel) : {l.strip()}', file=sys.stderr); continue
            if liste:
                print(f'{f}:{n}: {l.strip()}  ->  {"(retirée)" if not garder else typ.strip() + " " + ", ".join(garder) + ";"}')
                continue
            if garder:
                lignes[n - 1] = f'{indent}{typ.rstrip()} {", ".join(garder)};' + (' ' + com if com else '') + fin
            else:
                lignes[n - 1] = None     # la ligne entière, commentaire de fin compris
        with open(f, 'w', encoding='latin-1', newline='') as h:
            h.write('\n'.join(x for x in lignes if x is not None))


if __name__ == '__main__':
    main()
