! Entrée de l'interprète de scripts d'essai de la SCU (interp.c), chargé en RAM haute à
! 06004000H et exécuté par le SH7604 du cœur MiSTer en simulation : table des vecteurs d'interruption de
! la SCU (40H à 5FH), et leur gestionnaire commun, qui note le vecteur en RAM haute
! (nombre en 060C0000H, vecteurs à partir de 060C0008H).
    .section .text.debut
    .global _start
_start:
debut:
    mov.l   k_vbr, r0
    ldc     r0, vbr
    mov.l   k_principal, r0
    jmp     @r0
    nop
    .align  2
k_vbr:       .long table_vbr
k_principal: .long _principal

    .macro  talon n
    mov.l   r0, @-r15
    bra     commun
    mov     #\n, r0
    .endm
talons:
    .irp n, 0x40,0x41,0x42,0x43,0x44,0x45,0x46,0x47,0x48,0x49,0x4A,0x4B,0x4C,0x4D,0x4E,0x4F,0x50,0x51,0x52,0x53,0x54,0x55,0x56,0x57,0x58,0x59,0x5A,0x5B,0x5C,0x5D,0x5E,0x5F
    talon \n
    .endr
commun:
    mov.l   r1, @-r15
    mov.l   r2, @-r15
    mov.l   k_journal, r1
    mov.l   @r1, r2                 ! nombre d'interruptions notées
    add     #1, r2
    mov.l   r2, @r1
    shll2   r2
    add     r1, r2
    mov.l   r0, @(4, r2)            ! journal[1 + n] = vecteur
    mov.l   @r15+, r2
    mov.l   @r15+, r1
    mov.l   @r15+, r0
    rte
    nop
    .align  2
k_journal:   .long 0x060C0000

    .global _regle_sr
_regle_sr:
    ldc     r4, sr
    rts
    nop

    .align  4
table_vbr:
    .rept   0x40
    .long   debut
    .endr
    .set    i, 0
    .rept   0x20
    .long   talons + i * 6
    .set    i, i + 1
    .endr
