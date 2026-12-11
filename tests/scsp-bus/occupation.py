#!/usr/bin/env python3
"""Compare l'occupation de la mémoire du son par le générateur (P) et le DSP (D) relevée dans
une trace de bussim à celle que prévoit le scénario (programme.occupation_prevue), échantillon
par échantillon, une fois les voix lancées et le programme du DSP écrit (après le premier accès
du 68000 aux données, 10000H).

  occupation.py <scénario> <trace.txt>      code 0 si identique"""
import sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from programme import occupation_prevue

nom, trace = sys.argv[1], sys.argv[2]
pcm_att, dsp_att = occupation_prevue(nom)
S, M, debut = [], [], None
for l in open(trace):
    x = l.split()
    if x[0] == "S": S.append(int(x[1]))
    elif x[0] == "M": M.append((int(x[1]), x[2]))
    elif x[0] == "B" and debut is None and 0x10000 <= int(x[4], 16) < 0x100000: debut = int(x[1])
if debut is None:
    print(f"{nom} : le programme n'a pas atteint ses accès"); sys.exit(1)
par_ech = {}
for t, p in M:
    if p in "PD":
        k = max(i for i in range(len(S)) if S[i] <= t) if t >= S[0] else -1
        if k >= 0: par_ech.setdefault(k, ([], []))["PD".index(p)].append((t - S[k]) // 4)
ok = ko = 0
for k in range(len(S) - 1):
    if S[k] < debut + 1024: continue
    pcm, dsp = par_ech.get(k, ([], []))
    if set(pcm) == pcm_att and set(dsp) == dsp_att: ok += 1
    else:
        ko += 1
        if ko <= 3: print(f"  échantillon {k} : PCM {sorted(set(pcm) ^ pcm_att)} DSP {sorted(set(dsp) ^ dsp_att)} diffèrent")
print(f"{nom} : occupation de {ok} échantillons conforme, {ko} différents")
sys.exit(1 if ko or not ok else 0)
