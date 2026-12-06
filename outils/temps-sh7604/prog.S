! Programme de mesure pour le SH7604 de MiSTer. Chaque essai est une suite de N fois la même
! instruction (ou paire d'instructions), encadrée par deux écritures de marque en zone CS1 ;
! le banc date ces marques en cycles du processeur. Chaque essai tourne deux fois : la
! seconde passe trouve son code dans le cache (quand le cache est allumé).
! Le programme démarre en ROM (CS0), puis se recopie en RAM haute et recommence (r11 = 1), puis
! en RAM basse (r11 = 2).
! RAFR = 1 : registres de bus du maître avec rafraîchissement de la SDRAM, 0 : sans.

    .section .text
    .global _start
vecteurs:
    .long   debut           ! PC à la mise sous tension
    .long   0x06002000      ! pile
    .long   debut
    .long   0x06002000
    .align  8
debut:
    mov     #0, r11                 ! 0 : exécution en ROM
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
    mov.l   k_rtcora, r0
    mov.l   k_rtcorv, r1
    mov.l   r1, @r0
    mov.l   k_rtcsra, r0
    mov.l   k_rtcsrv, r1
    mov.l   r1, @r0
    bra     principal
    nop
    .align  2
k_bcr1a:  .long 0xFFFFFFE0
k_bcr1v:  .long 0xA55A03F1
k_bcr2a:  .long 0xFFFFFFE4
k_bcr2v:  .long 0xA55A00FC
k_wcra:   .long 0xFFFFFFE8
k_wcrv:   .long 0xA55A5555
k_mcra:   .long 0xFFFFFFEC
k_mcrv:   .long 0xA55A0070 + 8 * RAFR
k_rtcora: .long 0xFFFFFFF8
k_rtcorv: .long 0xA55A0036
k_rtcsra: .long 0xFFFFFFF0
k_rtcsrv: .long 0xA55A0008 * RAFR + 0xA55A0000 * (1 - RAFR)

! --- le programme recopiable commence ici (indépendant de sa position) -----------------
    .align  4
principal:
    mova    constantes, r0
    mov     r0, r15
    mov.l   @(0, r15), r14          ! marques (CS1, zone sans cache)
    mov.l   @(4, r15), r1           ! RAM haute, zone cachée
    mov.l   @(8, r15), r2           ! la même adresse par la zone sans cache
    mov.l   @(12, r15), r3          ! RAM haute cachée, lignes jamais vues (défauts)
    mov.l   @(16, r15), r4          ! RAM haute sans cache, une ligne par accès
    mov.l   @(20, r15), r5          ! RAM haute cachée, écritures sans succès
    mov.l   @(24, r15), r6          ! ROM (CS0) sans cache
    mov.l   @(28, r15), r7          ! RAM basse sans cache
    mov.l   @(32, r15), r8          ! RAM basse cachée, lignes jamais vues
    mov.l   @(36, r15), r9          ! CCR
    bra     essais
    nop
    .align  2
constantes:
    .long   0x22000000
    .long   0x06010000
    .long   0x26010000
    .long   0x06020000
    .long   0x26030000
    .long   0x06040000
    .long   0x20000400
    .long   0x20200000
    .long   0x00210000
    .long   0xFFFFFE92
    .long   0x06000000              ! (40) destination de la copie
    .long   fin - principal         ! (44) taille à copier
    .long   constantes - principal  ! (48) distance du début du programme aux constantes
    .long   0x00200000              ! (52) destination du troisième tour (RAM basse)

    .macro  ESSAI num, n, i1, i2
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
    ! ---- cache allumé (purge, puis CE) -------------------------------------------------
    mov     #0x10, r0
    mov.b   r0, @r9
    mov     #0x01, r0
    mov.b   r0, @r9
    ESSAI   1, 16, nop, RIEN
    ESSAI   2, 16, "mov.l @r1, r0", RIEN
    ESSAI   3, 16, "mov.l @r2, r0", RIEN
    ESSAI   4, 16, "mov.l @r3, r0", "add #16, r3"
    ESSAI   5, 16, nop, "add #16, r10"
    ESSAI   6, 16, "mov.l @r4, r0", "add #16, r4"
    ESSAI   7, 16, "mov.l r0, @r5", "add #16, r5"
    ESSAI   8, 16, "mov.l r0, @r1", RIEN
    ESSAI   9, 16, "mov.l r0, @r2", RIEN
    ESSAI   10, 16, "mov.w @r2, r0", RIEN
    ESSAI   11, 16, "mov.b @r2, r0", RIEN
    ESSAI   12, 16, "mov.l @r6, r0", RIEN
    ESSAI   13, 16, "mov.l @r7, r0", RIEN
    ESSAI   14, 16, "mov.l @r8, r0", "add #16, r8"
    ESSAI   15, 8, "mov.l @r2, r0", nop
    ESSAI   16, 8, "mov.l r0, @r2", nop
    ESSAI   17, 8, "mov.l @r2, r0", "mov.l r0, @r2"
    ESSAI   18, 16, "mov.l r0, @r7", RIEN
    ESSAI   19, 16, "mov.w r0, @r7", RIEN
    ESSAI   20, 16, "mov.w @r7, r0", RIEN
    ! ---- cache éteint ------------------------------------------------------------------
    mov     #0x00, r0
    mov.b   r0, @r9
    ESSAI   21, 16, nop, RIEN
    ESSAI   22, 16, "mov.l @r1, r0", RIEN
    ESSAI   23, 16, "mov.l r0, @r1", RIEN
    ESSAI   24, 16, "mov.l @r7, r0", RIEN
    ESSAI   25, 16, "mov r1, r0", RIEN
    ESSAI   26, 16, "mov.l r0, @r7", RIEN
    ESSAI   27, 16, "mov.l @r6, r0", RIEN
    ESSAI   28, 8, "mov.l @r2, r0", nop
    ! ---- recopie en RAM haute et second tour ------------------------------------------
    mov     r11, r0
    cmp/eq  #2, r0
    bt      termine
    mov.l   @(40, r15), r1          ! destination : RAM haute au premier tour
    tst     r11, r11
    bt      3f
    mov.l   @(52, r15), r1          ! puis RAM basse (coût de la lecture des instructions, cache éteint)
3:
    mov.l   @(44, r15), r3          ! taille
    mov.l   @(48, r15), r0
    mov     r15, r2
    sub     r0, r2                  ! source : début du programme
    mov     r1, r4
copie:
    mov.l   @r2+, r0
    mov.l   r0, @r1
    add     #4, r1
    add     #-4, r3
    cmp/pl  r3
    bt      copie
    mov     #100, r13               ! marque : second tour (code en RAM haute), 101 : troisième (RAM basse)
    add     r11, r13
    mov.l   r13, @r14
    add     #1, r11
    jmp     @r4
    nop
termine:
    mov     #127, r13
    mov.l   r13, @r14
2:  bra     2b
    nop
    .align  4
fin:
