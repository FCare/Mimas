! Programme du banc à deux SH-2 (banc_2sh) : coût du partage du bus entre le maître et l'esclave
! (arbitrage de DCC.sv) et entre l'esclave et un DMA de la SCU.
! Les deux processeurs partent du même vecteur ; l'esclave, libéré par le banc quand le maître
! écrit 1 en 0x260FFFE0, reconnaît son rôle au drapeau 0x260FFFE4. Code et boucles en cache,
! données en RAM haute par la zone sans cache (0x26...). Le maître commande les essais par
! 0x260FFFEC, l'esclave répond par 0x260FFFE8. Marques : écritures en 0x260FFFF0, valeur
! (processeur << 8) | essai au début, | (essai + 64) à la fin.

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
    bt      esclave_init
    mova    regs, r0
    mov     r0, r2
    mov     #10, r3
1:  mov.l   @r2+, r0
    mov.l   @r2+, r1
    mov.l   r1, @r0
    dt      r3
    bf      1b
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
esclave_init:
    mova    regs, r0
    mov     r0, r2
    mov     #4, r3                  ! BCR1, BCR2, WCR, MCR de l'esclave
1:  mov.l   @r2+, r0
    mov.l   @r2+, r1
    mov.l   r1, @r0
    dt      r3
    bf      1b
    mov.l   k_esclave, r4
    jmp     @r4
    nop
    .align  2
k_drap:    .long 0x260FFFE4
k_magie:   .long 0x5A5AA5A5
k_dest:    .long 0x06004000
k_taille:  .long fin - principal
k_esclave: .long 0x06004000 + (esclave - principal)
regs:
    .long 0xFFFFFFE0, 0xA55A03F1    ! BCR1
    .long 0xFFFFFFE4, 0xA55A00FC    ! BCR2
    .long 0xFFFFFFE8, 0xA55A5555    ! WCR
    .long 0xFFFFFFEC, 0xA55A0078    ! MCR
    .long 0xFFFFFFF8, 0xA55A0036    ! RTCOR
    .long 0xFFFFFFF0, 0xA55A0008    ! RTCSR
    .long 0x25FE00B0, 0x1FF01FF0    ! ASR0 (BIOS)
    .long 0x25FE00B4, 0x1FF01FF0    ! ASR1
    .long 0x25FE00B8, 0x0000001F    ! AREF
    .long 0x25FE00A0, 0x0000BFFF    ! IMS : tout masqué


! Essai du maître : commande à l'esclave, court délai en cache pour qu'il la voie, rôle du maître,
! puis attente de la réponse de l'esclave.
    .macro  ESSAI num, rm, rs
    mov     #(\num * 8 + \rs), r0
    mov     r0, r7
    mov.l   r0, @r12
    mov     #25, r3
1:  dt      r3
    bf      1b
    mov     #\num, r1
    .if \rm == 0
    bsr     att
    .elseif \rm == 1
    bsr     lect
    .elseif \rm == 2
    bsr     ecri
    .else
    bsr     lectg\rm
    .endif
    nop
2:  mov.l   @r11, r0
    cmp/eq  r7, r0
    bf      2b
    .endm

! --- recopié en RAM haute (0x06004000) --------------------------------------------------
! r14 : marques ; r12 : commande ; r11 : réponse ; r10 : processeur << 8 ; r9 : adresse des données
    .align  4
principal:
    mov.l   c_ccr, r1
    mov     #0x10, r0
    mov.b   r0, @r1
    mov     #0x01, r0
    mov.b   r0, @r1
    mov.l   c_marque, r14
    mov.l   c_cmd, r12
    mov.l   c_rep, r11
    mov     #0, r10
    mov.l   c_donm, r9
    mov     #0, r0
    mov.l   r0, @r12
    mov.l   r0, @r11
    mov.l   c_drap, r1
    mov.l   c_magie, r0
    mov.l   r0, @r1                 ! drapeau : rôle de l'esclave
    mov.l   c_libere, r1
    mov     #1, r0
    mov.l   r0, @r1                 ! le banc libère l'esclave
1:  mov.l   @r11, r0                ! attend l'esclave prêt (réponse 1)
    cmp/eq  #1, r0
    bf      1b
    ! essais : numéro, rôle du maître, rôle de l'esclave (0 : attente en cache, 1 : lectures,
    ! 2 : écritures)
    ESSAI   1, 0, 3
    ESSAI   2, 3, 0
    ESSAI   3, 0, 4
    mov     #127, r0
    mov.l   r0, @r14
9:  bra     9b
    nop

    .align  2
c_ccr:    .long 0xFFFFFE92
c_marque: .long 0x260FFFF0
c_cmd:    .long 0x260FFFEC
c_rep:    .long 0x260FFFE8
c_drap:   .long 0x260FFFE4
c_magie:  .long 0x5A5AA5A5
c_libere: .long 0x260FFFE0
c_donm:   .long 0x26080000
c_dons:   .long 0x26080100

esclave:
    mov.l   s_ccr, r1
    mov     #0x10, r0
    mov.b   r0, @r1
    mov     #0x01, r0
    mov.b   r0, @r1
    mov.l   s_marque, r14
    mov.l   s_cmd, r12
    mov.l   s_rep, r11
    mov.w   c_cent, r10             ! 0x100 : esclave
    mov.l   s_dons, r9
    mov     #1, r0
    mov.l   r0, @r11                ! prêt
    mov     #0, r8                  ! dernière commande vue
2:  mov.l   @r12, r0
    cmp/eq  r8, r0
    bt      2b
    mov     r0, r8
    ! r0 = essai * 4 + rôle de l'esclave
    mov     r0, r1
    shlr2   r1
    shlr    r1                      ! r1 : essai
    and     #7, r0                  ! r0 : rôle
    shll2   r0
    mov     r0, r3
    mova    s_roles, r0
    add     r3, r0
    mov.l   @r0, r0
    jsr     @r0
    nop
    mov     r8, r0
    mov.l   r0, @r11                ! fait
    bra     2b
    nop
    .align  2
s_roles:  .long 0x06004000 + (att - principal), 0x06004000 + (lect - principal), 0x06004000 + (ecri - principal)
          .long 0x06004000 + (lectg3 - principal), 0x06004000 + (lectg4 - principal), 0x06004000 + (lectg5 - principal)
          .long 0x06004000 + (lectg6 - principal), 0x06004000 + (lectg7 - principal)
s_ccr:    .long 0xFFFFFE92
s_marque: .long 0x260FFFF0
s_cmd:    .long 0x260FFFEC
s_rep:    .long 0x260FFFE8
s_dons:   .long 0x26080100
c_cent:   .word 0x100
    .align  2

! Rôles (r1 : essai, r10 : processeur << 8, r9 : données, r14 : marques)
lect:                                   ! 256 lectures de mots longs sans cache
    mov     r10, r0
    or      r1, r0
    mov.l   r0, @r14
    mov     #64, r3
1:  mov.l   @r9, r0
    mov.l   @r9, r0
    mov.l   @r9, r0
    mov.l   @r9, r0
    dt      r3
    bf      1b
    mov     r1, r0
    add     #64, r0
    or      r10, r0
    rts
    mov.l   r0, @r14
ecri:                                   ! 256 écritures de mots longs sans cache
    mov     r10, r0
    or      r1, r0
    mov.l   r0, @r14
    mov     #64, r3
1:  mov.l   r3, @r9
    mov.l   r3, @r9
    mov.l   r3, @r9
    mov.l   r3, @r9
    dt      r3
    bf      1b
    mov     r1, r0
    add     #64, r0
    or      r10, r0
    rts
    mov.l   r0, @r14
lectg3:                                ! effacement de 512 octets en RAM haute par la zone avec cache (SGL, 0606A47CH)
    mov     r10, r0
    or      r1, r0
    mov.l   r0, @r14
    mov.l   k_jeu, r2
    mov     #0, r0
    mov     #64, r3
1:  mov.l   r0, @r2
    mov.l   r0, @(4,r2)
    dt      r3
    bf/s    1b
    add     #8, r2
    mov     r1, r0
    add     #64, r0
    or      r10, r0
    rts
    mov.l   r0, @r14
    .align  2
k_jeu:    .long 0x060E1560
lectg4:                                ! table de SGL (0606A48EH) : 32 x 32 octets sur trois plans espacés de 400H
    mov     r10, r0
    or      r1, r0
    mov.l   r0, @r14
    mov.l   k_tab, r5
    mov     #4, r2
    shll8   r2
    mov     #32, r3
    mov     #31, r7
    mov     #16, r0
2:  sub     r3, r0
    mov     #32, r1
3:  mov     #0, r6
    cmp/pl  r0
    bf      4f
    mov     r0, r6
    cmp/gt  r7, r6
    bf      4f
    mov     r7, r6
4:  mov.b   r6, @r5
    add     r2, r5
    mov.b   r6, @r5
    add     r2, r5
    mov.b   r6, @r5
    sub     r2, r5
    sub     r2, r5
    add     #1, r0
    dt      r1
    bf/s    3b
    add     #1, r5
    dt      r3
    bf/s    2b
    mov     #16, r0
    mov     r8, r1
    shlr2   r1
    shlr    r1
    mov     r1, r0
    add     #64, r0
    or      r10, r0
    rts
    mov.l   r0, @r14
    .align  2
k_tab:    .long 0x060F01A0
lectg5:                                ! 256 lectures sans cache, 3 nop après chacune
    mov     r10, r0
    or      r1, r0
    mov.l   r0, @r14
    mov     #64, r3
1:  mov.l   @r9, r0
    nop
    nop
    nop
    mov.l   @r9, r0
    nop
    nop
    nop
    mov.l   @r9, r0
    nop
    nop
    nop
    mov.l   @r9, r0
    nop
    nop
    nop
    dt      r3
    bf      1b
    mov     r1, r0
    add     #64, r0
    or      r10, r0
    rts
    mov.l   r0, @r14
lectg6:                                ! 256 lectures sans cache, 4 nop après chacune
    mov     r10, r0
    or      r1, r0
    mov.l   r0, @r14
    mov     #64, r3
1:  mov.l   @r9, r0
    nop
    nop
    nop
    nop
    mov.l   @r9, r0
    nop
    nop
    nop
    nop
    mov.l   @r9, r0
    nop
    nop
    nop
    nop
    mov.l   @r9, r0
    nop
    nop
    nop
    nop
    dt      r3
    bf      1b
    mov     r1, r0
    add     #64, r0
    or      r10, r0
    rts
    mov.l   r0, @r14
lectg7:                                ! 256 lectures sans cache, 6 nop après chacune
    mov     r10, r0
    or      r1, r0
    mov.l   r0, @r14
    mov     #64, r3
1:  mov.l   @r9, r0
    nop
    nop
    nop
    nop
    nop
    nop
    mov.l   @r9, r0
    nop
    nop
    nop
    nop
    nop
    nop
    mov.l   @r9, r0
    nop
    nop
    nop
    nop
    nop
    nop
    mov.l   @r9, r0
    nop
    nop
    nop
    nop
    nop
    nop
    dt      r3
    bf      1b
    mov     r1, r0
    add     #64, r0
    or      r10, r0
    rts
    mov.l   r0, @r14
att:                                    ! attente en cache, sans accès au bus (environ 12 000 cycles)
    mov.w   c_att, r3
1:  dt      r3
    bf      1b
    rts
    nop
c_att:    .word 3000
    .align  2
fin:
