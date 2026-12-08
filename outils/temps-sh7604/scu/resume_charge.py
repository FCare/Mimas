#!/usr/bin/env python3
# Met en forme les marques de prog_charge.S : cycles par paire (16 paires, seconde passe).
import sys
noms = {1: "nop ; nop", 2: "mov.l @r1,r0 ; nop", 3: "mov.l @r1,r0 ; add r0,r2 (utilise r0)",
        4: "mov.l @r1,r0 ; add r3,r2", 5: "mov.l @r1,r0 ; mov.l r0,@r4 (r0 donnée écrite)",
        6: "mov.l @r1,r0 ; mov.l r3,@r4", 7: "mov.l @r1,r5 ; mov.l @r5,r3 (r5 adresse)",
        8: "mov.l @r1,r0 ; cmp/gt r0,r2", 9: "mov.w @r1,r0 ; add r0,r2",
        10: "mov.l @(4,r1),r0 ; mov r0,r3", 11: "mov.l @r1,r0 ; nop ; add r0,r2 (écart 1)",
        12: "mov.l @r1,r0 ; nop ; nop", 13: "mov.l @r1+,r0 ; add r0,r2", 14: "mov.l @r1,r0 ; tst #1,r0", 15: "mov.l @r1,r0 ; mov.l @r1,r0 (même destination)",
        16: "mov.l @r1,r0 ; mov.l @(r0,r1),r0 (même destination)", 17: "mov.l @r1,r0 ; mov.l @(r0,r1),r3",
        18: "mov.l @r1,r0 ; mov.l r0,@r4 (registre interne)", 19: "mov.l @r1,r0 ; mov.l r3,@r4 (registre interne)",
        20: "(x8) mov.l @r1,r0 ; mov.l r0,@r4 ; 14 nop", 21: "(x8) mov.l @r1,r0 ; mov.l r3,@r4 ; 14 nop",
        22: "(x8) mov.l @r1,r5 ; mov.l r3,@r5 ; 14 nop", 23: "(x8) mov.l @r1,r5 ; mov.l r3,@r4 ; 14 nop"}
debut, res = {}, {}
for l in sys.stdin:
    c, m = (int(x) for x in l.split()[:2])
    if m == 127: break
    if m < 64: debut[m] = c
    else: res[m - 64] = c - debut[m - 64]
for k in sorted(noms):
    print("%-52s %6s %8s" % (noms[k], res.get(k, "-"), "%.2f" % (res[k] / 16.0) if k in res else "-"))
