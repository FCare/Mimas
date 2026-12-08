! Boucle de remplissage de Die Hard Trilogy (06003 0B8H, code C non optimisé : variables dans la
! pile, en RAM haute cachée) mesurée sur le SH7604 et le SCU de MiSTer : durée d'un tour selon la
! cible de l'écriture (VRAM du VDP2, RAM haute sans cache, aucune). Base : prog_scu.S. Même principe que ../prog.S : chaque essai est une suite de N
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

    .macro  MEMSET num, cible, ecrit, pile="mov.l r3, @r11"
    mov     #2, r12
1:  mov.l   k_cadre\@, r11
    mov.l   k_cible\@, r0
    mov.l   r0, @r11                ! pointeur
    mov     #0, r0
    mov.l   r0, @(4, r11)           ! valeur
    mov.w   k_long\@, r0
    mov.l   r0, @(8, r11)           ! longueur : 64 tours
    mov.l   @r11, r2                ! comme le jeu : r1 = pointeur & longueur
    mov.l   @(8, r11), r3
    mov     r2, r1
    and     r3, r1
    mov     #\num, r13
    mov.l   r13, @r14
2:  mov.l   @(8, r11), r2
    cmp/gt  r2, r1
    bf      3f
    bra     4f
    nop
3:  mov.l   @r11, r2
    mov     r2, r3
    add     #4, r3
    \pile
    mov.l   @(4, r11), r3
    \ecrit
    add     #4, r1
    bra     2b
    nop
4:  mov     #\num + 64, r13
    mov.l   r13, @r14
    dt      r12
    bf      1b
    bra     5f
    nop
    .align  2
k_cadre\@: .long 0x06003000
k_cible\@: .long \cible
k_long\@:  .word 252
    .align  2
5:
    .endm

    .align  4
essais:
    MEMSET  1, 0x25E00000, "mov.l r3, @r2"
    MEMSET  2, 0x26010000, "mov.l r3, @r2"
    MEMSET  3, 0x25E00000, "nop"
    MEMSET  4, 0x25F80000, "mov.l r3, @r2"
    MEMSET  5, 0x25E00000, "mov.l r3, @r2", "nop"
    MEMSET  6, 0x25E00000, "nop", "nop"
    mov     #127, r13
    mov.l   r13, @r14
6:  bra     6b
    nop
    .align  4
fin:
