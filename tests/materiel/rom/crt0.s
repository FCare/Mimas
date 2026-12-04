! Entrée du programme de test (chargé en 0x06004000 par le BIOS).
        .section .entree, "ax"
        .global _start
_start:
        mov.l   pile, r15
        mov.l   sr_init, r0
        ldc     r0, sr                  ! interruptions masquées
        mov.l   bss_debut, r1
        mov.l   bss_fin, r2
        mov     #0, r0
1:      cmp/hs  r2, r1
        bt      2f
        mov.l   r0, @r1
        bra     1b
        add     #4, r1
2:      mov.l   principal, r1
        jsr     @r1
        nop
3:      bra     3b
        nop
        .align 2
pile:      .long 0x06100000
sr_init:   .long 0x000000F0
bss_debut: .long __bss_debut
bss_fin:   .long __bss_fin
principal: .long _principal
