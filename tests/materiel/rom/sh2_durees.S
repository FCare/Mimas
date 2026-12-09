! Banc matériel : boucles de mesure des durées du multiplieur et du diviseur (liste dans
! sh2_durees.inc, partagée avec outils/temps-sh7604/prog_durees.S, qui donne les attendus du
! SH7604 de MiSTer). Chaque essai est une fonction C :
!   void duree_<num>(u32 tours, const u32 *regs)
! regs = { r3, r5, r6, r7, r8, r9, r10 } (voir sh2_durees.inc) ; la boucle est la même que celle
! du programme de MiSTer : « pre, n répétitions, dt, bt, bra, nop ».
    .text
    .macro  DUREE num, n, pre, i1, i2, i3, i4, i5, i6
    .align  4
    .global _duree_\num
_duree_\num:
    mov.l   r8, @-r15
    mov.l   r9, @-r15
    mov.l   r10, @-r15
    mov.l   r11, @-r15
    mov     r5, r1
    mov.l   @(0, r1), r3
    mov.l   @(8, r1), r6
    mov.l   @(12, r1), r7
    mov.l   @(16, r1), r8
    mov.l   @(20, r1), r9
    mov.l   @(24, r1), r10
    mov.l   @(4, r1), r5
    .align  4
1:  \pre
    .rept   \n
    \i1
    \i2
    \i3
    \i4
    \i5
    \i6
    .endr
    dt      r4
    bt      3f
    bra     1b
    nop
3:  mov.l   @r15+, r11
    mov.l   @r15+, r10
    mov.l   @r15+, r9
    rts
    mov.l   @r15+, r8
    .endm

    .include "sh2_durees.inc"
