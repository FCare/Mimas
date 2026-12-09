#!/usr/bin/env python3
"""Programme de reprise pour banc_jeu (lancer_jeu.sh) : remet les registres des deux SH-2 relevés par
Kronos (KRONOS_DUMP_PC) puis saute au PC relevé par RTE. Le maître règle le bus (comme prog_2sh.S),
allume le cache, lève le drapeau 0x20180000 (le banc libère l'esclave) ; l'esclave reconnaît son rôle
à ce drapeau.
  prepare_jeu.py <dump.bin> <sortie.S>
"""
import struct, sys

d = open(sys.argv[1], 'rb').read()
regs = d[0x200000:]
cpu = []
for k in range(2):
    v = struct.unpack('>23I', regs[k * 92:(k + 1) * 92])
    cpu.append(dict(R=v[:16], PC=v[16], PR=v[17], SR=v[18], GBR=v[19], VBR=v[20], MACH=v[21], MACL=v[22]))

def reprise(nom, c):
    sp = (c['R'][15] - 8) & 0xFFFFFFFF
    t = []
    t.append(f"{nom}:")
    t.append("    mov.l   {0}_ccr, r1\n    mov     #0x10, r0\n    mov.b   r0, @r1\n    mov     #0x01, r0\n    mov.b   r0, @r1".format(nom))
    t.append(f"    mov.l   {nom}_sp, r1\n    mov.l   {nom}_pc, r2\n    mov.l   r2, @r1\n    mov.l   {nom}_sr, r2\n    mov.l   r2, @(4,r1)")
    t.append(f"    mova    {nom}_tab, r0\n    mov     r0, r15")
    t.append("    mov.l   @r15+, r1\n    ldc     r1, gbr\n    mov.l   @r15+, r1\n    ldc     r1, vbr\n    mov.l   @r15+, r1\n    lds     r1, mach\n    mov.l   @r15+, r1\n    lds     r1, macl\n    mov.l   @r15+, r1\n    lds     r1, pr")
    for i in range(15):
        t.append(f"    mov.l   @r15+, r{i}")
    t.append(f"    mov.l   {nom}_sp, r15\n    rte\n    nop")
    t.append("    .align  2")
    t.append(f"{nom}_ccr: .long 0xFFFFFE92")
    t.append(f"{nom}_sp:  .long 0x{sp:08X}")
    t.append(f"{nom}_pc:  .long 0x{c['PC']:08X}")
    t.append(f"{nom}_sr:  .long 0x{c['SR']:08X}")
    t.append(f"{nom}_tab:")
    for v in (c['GBR'], c['VBR'], c['MACH'], c['MACL'], c['PR']) + tuple(c['R'][:15]):
        t.append(f"    .long 0x{v:08X}")
    return "\n".join(t)

src = f"""! Produit par prepare_jeu.py depuis {sys.argv[1]} : ne pas modifier.
    .section .text
    .global _start
vecteurs:
    .long   debut
    .long   0x06002000
    .long   debut
    .long   0x06002000
    .align  8
debut:
    mov.l   k_drap, r1
    mov.l   @r1, r0
    mov.l   k_magie, r2
    cmp/eq  r2, r0
    bt      esclave
    mova    regs, r0
    mov     r0, r2
    mov     #10, r3
1:  mov.l   @r2+, r0
    mov.l   @r2+, r1
    mov.l   r1, @r0
    dt      r3
    bf      1b
    mov.l   k_drap, r1
    mov.l   k_magie, r0
    mov.l   r0, @r1
    bra     maitre
    nop
esclave:
    mova    regs, r0
    mov     r0, r2
    mov     #4, r3
1:  mov.l   @r2+, r0
    mov.l   @r2+, r1
    mov.l   r1, @r0
    dt      r3
    bf      1b
    bra     esclave_r
    nop
    .align  2
k_drap:    .long 0x20180000
k_magie:   .long 0x5A5AA5A5
regs:
    .long 0xFFFFFFE0, 0xA55A03F1
    .long 0xFFFFFFE4, 0xA55A00FC
    .long 0xFFFFFFE8, 0xA55A5555
    .long 0xFFFFFFEC, 0xA55A0078
    .long 0xFFFFFFF8, 0xA55A0036
    .long 0xFFFFFFF0, 0xA55A0008
    .long 0x25FE00B0, 0x1FF01FF0
    .long 0x25FE00B4, 0x1FF01FF0
    .long 0x25FE00B8, 0x0000001F
    .long 0x25FE00A0, 0x0000BFFF
    .align  2
{reprise('maitre', cpu[0])}
    .align  2
{reprise('esclave_r', cpu[1])}
"""
open(sys.argv[2], 'w').write(src)
for k, n in ((0, 'maître'), (1, 'esclave')):
    print(f"{n} : PC {cpu[k]['PC']:08X} SR {cpu[k]['SR']:03X} R15 {cpu[k]['R'][15]:08X} GBR {cpu[k]['GBR']:08X}")
