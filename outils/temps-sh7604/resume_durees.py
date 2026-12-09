#!/usr/bin/env python3
# Met en forme les marques de prog_durees.S : durée en cycles d'un tour de boucle de chaque essai
# (n répétitions de la suite, seconde passe), moins le coût propre de la boucle (essai 1 : 16 NOP
# = 16 cycles) ; c'est la grandeur que vérifie le banc matériel (rom/sh2_durees.c). Les essais sont décrits dans
# tests/materiel/rom/sh2_durees.inc. Sortie : « numéro durée » puis le libellé.
import re, sys, os
inc = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../tests/materiel/rom/sh2_durees.inc")
noms = {}
for l in open(inc):
    m = re.match(r'\s*DUREE\s+(\d+),\s*(\d+),\s*"[^"]*",\s*(.*)$', l)
    if m: noms[int(m.group(1))] = "%s x (%s)" % (m.group(2), m.group(3).replace('"', ''))
debut, res = {}, {}
for l in sys.stdin:
    c, m = (int(x) for x in l.split()[:2])
    if m == 127: break
    if m < 64: debut[m] = c
    else: res[m - 64] = c - debut[m - 64]
NTOURS = 8
base = res[1] / NTOURS - 16
print("tour de l'essai 1 (16 NOP et la boucle) : %.2f cycles" % (res[1] / NTOURS))
for k in sorted(noms):
    print("%3d %7s   %s" % (k, "%.2f" % (res[k] / NTOURS - base) if k in res else "-", noms[k]))
