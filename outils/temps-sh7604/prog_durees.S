! Durées du multiplieur et des accès au diviseur sur le SH7604 de MiSTer simulé (banc.sv).
! Les essais sont ceux de tests/materiel/rom/sh2_durees.inc (le banc matériel mesure les mêmes
! suites dans l'émulateur). Chaque essai tourne deux fois, encadré par deux marques (écritures en
! zone CS1, datées par le banc) ; la seconde passe trouve son code et ses données dans le cache.
!
!   PROG=prog_durees.S RESUME=resume_durees.py outils/temps-sh7604/lancer.sh

    .section .text
    .global _start
vecteurs:
    .long   debut
    .long   0x06002000
    .long   debut
    .long   0x06002000
    .align  8
debut:
    ! bus réglé comme le BIOS (sans rafraîchissement : les essais ne sortent pas du cache)
    mov.l   k_bcr1a, r0
    mov.l   k_bcr1v, r1
    mov.l   r1, @r0
    mov.l   k_bcr2a, r0
    mov.l   k_bcr2v, r1
    mov.l   r1, @r0
    mov.l   k_wcra, r0
    mov.l   k_wcrv, r1
    mov.l   r1, @r0
    mov.l   k_mcra, r0
    mov.l   k_mcrv, r1
    mov.l   r1, @r0
    mov.l   k_marque, r14
    mov.l   k_ccr, r1
    mov     #0x10, r0               ! purge, puis cache allumé
    mov.b   r0, @r1
    mov     #0x01, r0
    mov.b   r0, @r1
    mov.l   k_r3, r3
    mov.w   k_r5, r5
    mov     #0, r6
    mov     #7, r7
    mov.l   k_r8, r8
    mov.l   k_r9, r9
    mov.l   k_r10, r10
    mov.l   r7, @r10                ! DVSR = 7
    bra     essais
    nop
    .align  2
k_bcr1a:  .long 0xFFFFFFE0
k_bcr1v:  .long 0xA55A03F1
k_bcr2a:  .long 0xFFFFFFE4
k_bcr2v:  .long 0xA55A00FC
k_wcra:   .long 0xFFFFFFE8
k_wcrv:   .long 0xA55A5555
k_mcra:   .long 0xFFFFFFEC
k_mcrv:   .long 0xA55A0070
k_marque: .long 0x22000000
k_ccr:    .long 0xFFFFFE92
k_r3:     .long 0x12345678
k_r8:     .long 0x06010000
k_r9:     .long 0x06010400
k_r10:    .long 0xFFFFFF00
k_r5:     .word 1000

    ! Même boucle que le banc matériel (tests/materiel/rom/sh2_durees.S) : NTOURS tours de
    ! « pre, n répétitions, dt, bt, bra, nop » entre deux marques ; deux passes (r15 les compte).
    .equ    NTOURS, 8
    .macro  DUREE num, n, pre, i1, i2, i3, i4, i5, i6
    mov     #2, r15
4:  mov     #\num, r13
    mov.l   r13, @r14
    mov     #NTOURS, r12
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
    dt      r12
    bt      3f
    bra     1b
    nop
3:  mov     #\num + 64, r13
    mov.l   r13, @r14
    dt      r15
    bt      5f
    bra     4b
    nop
5:
    .endm

    .align  4
essais:
    .include "../../tests/materiel/rom/sh2_durees.inc"
    mov     #127, r13
    mov.l   r13, @r14
2:  bra     2b
    nop
