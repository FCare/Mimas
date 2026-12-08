! Attente d'une instruction qui utilise le registre chargé par l'instruction précédente (manuel
! de programmation SH-1/SH-2, conflits du pipeline), mesurée sur le SH7604 de MiSTer : paires
! « chargement ; instruction » répétées, donnée en RAM haute cachée. Base : prog_scu.S. Même principe que ../prog.S : chaque essai est une suite de N
! fois la même instruction (ou paire), encadrée par deux marques, et tourne deux fois (la
! seconde passe trouve son code dans le cache). Les marques sont des écritures en RAM haute par
! la zone sans cache, à l'adresse 0x260FFFF0 (le banc les date). Le programme règle le bus du
! SH-2 et les registres d'attente du bus A du SCU comme le BIOS (ASR0 = ASR1 = 0x1FF01FF0,
! AREF = 0x1F), se recopie en RAM haute et y fait les essais.

    .section .text
    .global _start
vecteurs:
    .long   debut
    .long   0x06002000
    .long   debut
    .long   0x06002000
    .align  8
debut:
    mova    regs, r0
    mov     r0, r2
    mov     #10, r3                 ! dix paires (adresse, valeur)
1:  mov.l   @r2+, r0
    mov.l   @r2+, r1
    mov.l   r1, @r0
    dt      r3
    bf      1b
    ! recopie en RAM haute et saut
    mova    principal, r0
    mov     r0, r2
    mov.l   k_dest, r1
    mov     r1, r4
    mov.l   k_taille, r3
2:  mov.l   @r2+, r0
    mov.l   r0, @r1
    add     #4, r1
    add     #-4, r3
    cmp/pl  r3
    bt      2b
    jmp     @r4
    nop
    .align  2
k_dest:   .long 0x06004000
k_taille: .long fin - principal
regs:
    .long 0xFFFFFFE0, 0xA55A03F1    ! BCR1
    .long 0xFFFFFFE4, 0xA55A00FC    ! BCR2
    .long 0xFFFFFFE8, 0xA55A5555    ! WCR
    .long 0xFFFFFFEC, 0xA55A0078    ! MCR (rafraîchissement, réglage du BIOS)
    .long 0xFFFFFFF8, 0xA55A0036    ! RTCOR
    .long 0xFFFFFFF0, 0xA55A0008    ! RTCSR
    .long 0x25FE00B0, 0x1FF01FF0    ! ASR0 (valeur écrite par le BIOS)
    .long 0x25FE00B4, 0x1FF01FF0    ! ASR1
    .long 0x25FE00B8, 0x0000001F    ! AREF
    .long 0x25FE00A0, 0x0000BFFF    ! IMS : tout masqué

! --- recopié en RAM haute ---------------------------------------------------------------
    .align  4
principal:
    mova    constantes, r0
    mov     r0, r15
    mov.l   @(0, r15), r14          ! marques
    mov.l   @(4, r15), r9           ! CCR
    mov     #0x10, r0               ! purge puis cache allumé
    mov.b   r0, @r9
    mov     #0x01, r0
    mov.b   r0, @r9
    bra     essais
    nop
    .align  2
constantes:
    .long   0x260FFFF0              ! (0) marques
    .long   0xFFFFFE92              ! (4) CCR
    .long   0x25FE00C8              ! (8) SCU : VER (lecture)
    .long   0x25FE0090              ! (12) SCU : T0C (écriture)
    .long   0x25890008              ! (16) bus A, CS2 : bloc CD, HIRQ
    .long   0x25818000              ! (20) bus A, CS2 : bloc CD, port de données
    .long   0x22000000              ! (24) bus A, CS0 : cartouche
    .long   0x25E00000              ! (28) bus B : VRAM du VDP2
    .long   0x25F80000              ! (32) bus B : registres du VDP2
    .long   0x25C00000              ! (36) bus B : VRAM du VDP1

    .macro  ESSAI num, n, base, i1, i2
    mov.l   @(\base, r15), r1
    mov     r1, r4
    mov     #2, r12
1:  mov     #\num, r13
    mov.l   r13, @r14
    .rept   \n
    \i1
    \i2
    .endr
    mov     #\num + 64, r13
    mov.l   r13, @r14
    dt      r12
    bf      1b
    .endm
    .macro  RIEN
    .endm

    .align  4
essais:
    ESSAI   1, 16, 56, "nop", "nop"
    ESSAI   2, 16, 56, "mov.l @r1, r0", "nop"
    ESSAI   3, 16, 56, "mov.l @r1, r0", "add r0, r2"
    ESSAI   4, 16, 56, "mov.l @r1, r0", "add r3, r2"
    ESSAI   5, 16, 56, "mov.l @r1, r0", "mov.l r0, @r4"
    ESSAI   6, 16, 56, "mov.l @r1, r0", "mov.l r3, @r4"
    ESSAI   7, 16, 56, "mov.l @r1, r5", "mov.l @r5, r3"
    ESSAI   8, 16, 56, "mov.l @r1, r0", "cmp/gt r0, r2"
    ESSAI   9, 16, 56, "mov.w @r1, r0", "add r0, r2"
    ESSAI   10, 16, 56, "mov.l @(4, r1), r0", "mov r0, r3"
    ESSAI   11, 16, 56, "mov.l @r1, r0", "nop; add r0, r2"
    ESSAI   12, 16, 56, "mov.l @r1, r0", "nop; nop"
    ESSAI   13, 16, 56, "mov.l @r1+, r0", "add r0, r2"
    ESSAI   14, 16, 56, "mov.l @r1, r0", "tst #1, r0"
    ESSAI   15, 16, 56, "mov.l @r1, r0", "mov.l @r1, r0"
    ESSAI   16, 16, 56, "mov.l @r1, r0", "mov.l @(r0, r1), r0"
    ESSAI   17, 16, 56, "mov.l @r1, r0", "mov.l @(r0, r1), r3"
    ESSAI   20, 8, 56, "mov.l @r1, r0; mov.l r0, @r4", "nop; nop; nop; nop; nop; nop; nop; nop; nop; nop; nop; nop; nop; nop"
    ESSAI   21, 8, 56, "mov.l @r1, r0; mov.l r3, @r4", "nop; nop; nop; nop; nop; nop; nop; nop; nop; nop; nop; nop; nop; nop"
    ESSAI   22, 8, 56, "mov.l @r1, r5; mov.l r3, @r5", "nop; nop; nop; nop; nop; nop; nop; nop; nop; nop; nop; nop; nop; nop"
    ESSAI   23, 8, 56, "mov.l @r1, r5; mov.l r3, @r4", "nop; nop; nop; nop; nop; nop; nop; nop; nop; nop; nop; nop; nop; nop"
    mov.l   @(60, r15), r4
    mov     #2, r12
1:  mov     #18, r13
    mov.l   r13, @r14
    .rept   16
    mov.l   @r1, r0
    mov.l   r0, @r4
    .endr
    mov     #18 + 64, r13
    mov.l   r13, @r14
    dt      r12
    bf      1b
    mov     #2, r12
1:  mov     #19, r13
    mov.l   r13, @r14
    .rept   16
    mov.l   @r1, r0
    mov.l   r3, @r4
    .endr
    mov     #19 + 64, r13
    mov.l   r13, @r14
    dt      r12
    bf      1b
    mov     #127, r13
    mov.l   r13, @r14
6:  bra     6b
    nop
    .align  4
fin:
