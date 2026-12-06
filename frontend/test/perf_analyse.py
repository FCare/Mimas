#!/usr/bin/env python3
"""Synthèse des journaux de frontend/test/perf.sh : minimum des passes par jeu et par version.

  frontend/test/perf_analyse.py <sortie> <nom1,nom2,...> [images, défaut 3000]

Colonnes (secondes pour toute la passe, sauf indication) : mur (temps réel), cpu (processeur,
tous fils), boucle (processeur du fil principal), vdp2 (processeur du fil VDP2), rendu (données
par ligne + plans + composition dans le fil principal), gpu image et gpu lots (ms par tampon de
commandes, en moyenne ; image = plans, composition, sortie ; lots = VDP1 et RBG), im/s
(images / temps réel, sans cadence), charge (charge de la machine au départ, la plus haute).
"""
import collections
import glob
import os
import re
import sys

d, vers = sys.argv[1], sys.argv[2].split(',')
images = int(sys.argv[3]) if len(sys.argv) > 3 else 3000
R = collections.defaultdict(list)
for f in glob.glob(d + '/*.log'):
    jeu, v, _p, _ = os.path.basename(f).rsplit('.', 3)
    t = open(f, errors='replace').read()
    m = re.search(r'TEMPS ([\d.]+) ([\d.]+) ([\d.]+)', t)
    if not m:
        continue
    r = {'mur': float(m.group(1)), 'cpu': float(m.group(2)) + float(m.group(3))}
    m = re.search(r'boucle principale : [\d.]+ s réels, ([\d.]+) s de processeur', t)
    r['boucle'] = float(m.group(1)) if m else None
    m = re.search(r'temps processeur (?:de la préparation|des relevés) ([\d.]+) s', t)
    r['vdp2'] = float(m.group(1)) if m else None
    m = re.search(r'données par ligne ([\d.]+) s, plans \+ composition ([\d.]+) s', t)
    r['rendu'] = float(m.group(1)) + float(m.group(2)) if m else None
    m = re.search(r'GPU, image[^:]*: \d+ tampons de commandes, ([\d.]+) ms en moyenne', t)
    r['gpu image'] = float(m.group(1)) if m else None
    m = re.search(r'GPU, lots[^:]*: \d+ tampons de commandes, ([\d.]+) ms en moyenne', t)
    r['gpu lots'] = float(m.group(1)) if m else None
    m = re.search(r'CHARGE ([\d.]+)', t)
    r['charge'] = float(m.group(1)) if m else 0.0
    R[(jeu, v)].append(r)

cols = ['mur', 'cpu', 'boucle', 'vdp2', 'rendu', 'gpu image', 'gpu lots']
print('| jeu | version | passes | ' + ' | '.join(cols) + ' | im/s | charge |')
print('|' + '---|' * (len(cols) + 5))
for jeu in sorted({j for j, _ in R}):
    for v in vers:
        L = R.get((jeu, v), [])
        if not L:
            continue
        vals = []
        for k in cols:
            x = [r[k] for r in L if r.get(k) is not None]
            vals.append(min(x) if x else None)
        fps = images / vals[0] if vals[0] else 0
        cell = ['' if x is None else f'{x:.2f}' for x in vals]
        print(f"| {jeu} | {v} | {len(L)} | " + ' | '.join(cell) + f" | {fps:.0f} | {max(r['charge'] for r in L):.1f} |")
