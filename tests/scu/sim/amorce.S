! Amorce en ROM du banc de la SCU : règle le bus du SH-2 et les attentes du bus A comme le
! fait le BIOS, puis saute à l'interprète que le banc a chargé en RAM haute (06004000H).
    .section .text
    .global _start
_start:
    .long   debut
    .long   0x06002000
    .long   debut
    .long   0x06002000
debut:
    mova    regs, r0
    mov     r0, r2
    mov     #9, r3
1:  mov.l   @r2+, r0
    mov.l   @r2+, r1
    mov.l   r1, @r0
    dt      r3
    bf      1b
    mov.l   k_icr, r0               ! ICR : vecteur d'interruption donné par la SCU
    mov     #1, r1
    mov.w   r1, @r0
    mov.l   k_interp, r0
    jmp     @r0
    nop
    .align  2
k_icr:    .long 0xFFFFFEE0
k_interp: .long 0x06004000
regs:
    .long 0xFFFFFFE0, 0xA55A03F1    ! BCR1
    .long 0xFFFFFFE4, 0xA55A00FC    ! BCR2
    .long 0xFFFFFFE8, 0xA55A5555    ! WCR
    .long 0xFFFFFFEC, 0xA55A0078    ! MCR
    .long 0xFFFFFFF8, 0xA55A0036    ! RTCOR
    .long 0xFFFFFFF0, 0xA55A0008    ! RTCSR
    .long 0x25FE00B0, 0x1FF01FF0    ! ASR0
    .long 0x25FE00B4, 0x1FF01FF0    ! ASR1
    .long 0x25FE00B8, 0x0000001F    ! AREF
