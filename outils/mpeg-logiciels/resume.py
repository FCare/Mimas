#!/usr/bin/env python3
"""Résume une trace KRONOS_CD_LOG=1 (commandes du bloc CD avec PC/PR) pour l'étude de la carte MPEG.

Usage : resume.py <trace.log> [--tout] [--sequence N] [--depuis <cmd>]

- table des commandes de la carte (01H, 90H-AFH, E0H-E2H ; --tout : toutes) : nombre, première
  image, valeurs CR distinctes (les plus fréquentes), réponse (octet de statut), PR de l'appelant ;
- séquence chronologique : les N premières commandes hors 00H/90H/91H (états sondés en boucle),
  répétitions consécutives regroupées, avec la réponse ; --depuis 93 la fait commencer 40
  commandes avant la première 93H (mise en route de la carte).
"""
import collections
import re
import sys

CMD = re.compile(r'\[cd\] image (\d+) ligne (-?\d+) cmd (\w\w) CR (\w+) (\w+) (\w+) (\w+) HIRQ (\w+) PC (\w+) PR (\w+)')
REP = re.compile(r'\[cd\]   réponse (\w+) (\w+) (\w+) (\w+) HIRQ (\w+)')
SONDAGE = {'00', '90', '91'}


def carte(c):
    v = int(c, 16)
    return v == 1 or 0x90 <= v <= 0xAF or 0xE0 <= v <= 0xE2


def lire(chemin):
    evts, dernier = [], None
    for ligne in open(chemin, encoding='utf-8', errors='replace'):
        m = CMD.search(ligne)
        if m:
            dernier = {'image': int(m[1]), 'ligne': int(m[2]), 'cmd': m[3], 'cr': (m[4], m[5], m[6], m[7]),
                       'hirq': m[8], 'pc': m[9], 'pr': m[10], 'rep': None}
            evts.append(dernier)
            continue
        m = REP.search(ligne)
        if m and dernier is not None and dernier['rep'] is None:
            dernier['rep'] = (m[1], m[2], m[3], m[4])
    return evts


def main():
    evts = lire(sys.argv[1])
    tout = '--tout' in sys.argv
    n = int(sys.argv[sys.argv.index('--sequence') + 1]) if '--sequence' in sys.argv else 150
    par = collections.defaultdict(list)
    for e in evts:
        if tout or carte(e['cmd']):
            par[e['cmd']].append(e)
    print('## Commandes')
    print('| cmd | nombre | 1re image | CR1 CR2 CR3 CR4 (les plus fréquents) | statuts de réponse | PR |')
    print('|---|---|---|---|---|---|')
    for c in sorted(par):
        l = par[c]
        crs = collections.Counter(' '.join(e['cr']) for e in l).most_common(4)
        st = collections.Counter((e['rep'][0][:2] if e['rep'] else '?') for e in l)
        prs = collections.Counter(e['pr'] for e in l).most_common(3)
        print(f"| {c}H | {len(l)} | {l[0]['image']} | " + '<br>'.join(f'{k} ×{v}' for k, v in crs) +
              ' | ' + ', '.join(f'{k}H ×{v}' for k, v in sorted(st.items())) +
              ' | ' + ', '.join(p for p, _ in prs) + ' |')
    print('\n## Séquence (hors 00H, 90H, 91H ; répétitions regroupées)')
    print('```')
    debut = 0
    if '--depuis' in sys.argv:                 # --depuis 93 : 40 commandes avant la première 93H
        c = sys.argv[sys.argv.index('--depuis') + 1].lower()
        avant = [i for i, e in enumerate(evts) if e['cmd'] not in SONDAGE]
        for k, i in enumerate(avant):
            if evts[i]['cmd'] == c:
                debut = avant[max(0, k - 40)]
                break
    seq = []
    for e in evts[debut:]:
        if e['cmd'] in SONDAGE:
            continue
        cle = (e['cmd'], e['cr'], e['rep'][0][:2] if e['rep'] else '?')
        if seq and seq[-1][0] == cle:
            seq[-1][2] += 1
            continue
        seq.append([cle, e, 1])
        if len(seq) > n:
            break
    for cle, e, k in seq[:n]:
        rep = ' '.join(e['rep']) if e['rep'] else '?'
        print(f"im {e['image']:5d} {e['cmd']}H CR {' '.join(e['cr'])} -> {rep}  PR {e['pr']}" + (f'  ×{k}' if k > 1 else ''))
    print('```')


if __name__ == '__main__':
    main()
