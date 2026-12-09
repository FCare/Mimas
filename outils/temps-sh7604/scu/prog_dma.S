! Programme de mesure des DMA du SCU sur le SH7604 et le SCU de MiSTer (même banc que
! prog_scu.S) : durée d'un transfert selon les bus source et destination et le nombre
! d'octets, et ce que fait le SH-2 pendant un DMA qui prend le bus C (RAM haute).
! Chaque essai : registres du niveau de DMA posés, marque de début, lancement (DxEN = 101H),
! scrutation de DSTA jusqu'à la fin, marque de fin. Le banc ajoute aux marques le premier et
! le dernier cycle d'activité des bus A, B et C du SCU, ce qui donne la durée du DMA sans le
! délai de scrutation. Mêmes réglages de bus que le BIOS (voir prog_scu.S).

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
    .align  2
k_dest:   .long 0x06004000
k_taille: .long fin - principal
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

! --- recopié en RAM haute ---------------------------------------------------------------
    .align  4
principal:
    mova    constantes, r0
    mov     r0, r15
    mov.l   @(0, r15), r14          ! marques
    mov.l   @(4, r15), r9           ! CCR
    mov     #0x10, r0
    mov.b   r0, @r9
    mov     #0x01, r0
    mov.b   r0, @r9
    mov.l   @(8, r15), r10          ! DSTA
    bra     essais
    nop
    .align  2
constantes:
    .long   0x260FFFF0              ! (0) marques
    .long   0xFFFFFE92              ! (4) CCR
    .long   0x25FE007C              ! (8) DSTA
    .long   0x00733333              ! (12) masque de DSTA : un DMA en cours ou en attente
    .long   0x06040000              ! (16) RAM haute (bus C)
    .long   0x05E00000              ! (20) VRAM du VDP2 (bus B)
    .long   0x02000000              ! (24) cartouche, CS0 (bus A)
    .long   0x05818000              ! (28) bloc CD, port de données (bus A, CS2)
    .long   0x05C00000              ! (32) VRAM du VDP1 (bus B)
    .long   0x05A00000              ! (36) RAM du SCSP (bus B)
    .long   0x25F80000              ! (40) registre du VDP2 (lecture du processeur)
    .long   0x26010000              ! (44) RAM haute sans cache (lecture du processeur)

! DMA num, niveau (0 à 2), source, destination (indices des constantes), octets, DxAD
    .macro  DMA num, lvl, src, dst, n, ad
    mov.l   1f, r1                  ! base des registres du niveau
    mov.l   @(\src, r15), r0
    mov.l   r0, @r1                 ! DxR
    mov.l   @(\dst, r15), r0
    mov.l   r0, @(4, r1)            ! DxW
    mov.l   2f, r0
    mov.l   r0, @(8, r1)            ! DxC
    mov.l   3f, r0
    mov.l   r0, @(12, r1)           ! DxAD
    mov     #7, r0
    mov.l   r0, @(20, r1)           ! DxMD : lancement par DxEN, sans mise à jour
    mov.l   4f, r2
    mov     #\num, r13
    mov.l   r13, @r14               ! marque de début
    mov.l   r2, @(16, r1)           ! DxEN = 101H
    mov.l   @(12, r15), r3
5:  mov.l   @r10, r0
    tst     r3, r0
    bf      5b
    mov     #\num + 64, r13
    mov.l   r13, @r14
    bra     6f
    nop
    .align  2
1:  .long   0x25FE0000 + 0x20 * \lvl
2:  .long   \n
3:  .long   \ad
4:  .long   0x101
6:
    .endm

! Le processeur pendant un DMA du bus B vers le bus C : K tours d'une boucle entièrement en
! cache (dt/bf), lancés juste après le DMA, puis la marque de fin. Avec dma = 0, la même
! boucle sans DMA (référence). Deux passes : la seconde a son code en cache.
    .macro  BOUCLE num, dma, k
    mov     #2, r12
7:  mov.l   1f, r1
    mov.l   @(20, r15), r0
    mov.l   r0, @r1
    mov.l   @(16, r15), r0
    mov.l   r0, @(4, r1)
    mov.l   2f, r0
    mov.l   r0, @(8, r1)
    mov.l   3f, r0
    mov.l   r0, @(12, r1)
    mov     #7, r0
    mov.l   r0, @(20, r1)
    mov.l   4f, r2
    mov.l   5f, r3
    mov     #\num, r13
    mov.l   r13, @r14
    .if \dma
    mov.l   r2, @(16, r1)
    .else
    nop
    .endif
8:  dt      r3
    bf      8b
    mov     #\num + 64, r13
    mov.l   r13, @r14
    mov.l   @(12, r15), r3
9:  mov.l   @r10, r0
    tst     r3, r0
    bf      9b
    dt      r12
    bf      7b
    bra     6f
    nop
    .align  2
1:  .long   0x25FE0000
2:  .long   2048
3:  .long   0x102
4:  .long   0x101
5:  .long   \k
6:
    .endm

! Le processeur lit 16 fois une zone pendant un DMA (ou sans) : coût de chaque lecture.
!   zone : indice de la constante à lire ; dma : 0 sans, 1 DMA bus A -> bus B, 2 DMA bus B -> bus C
    .macro  LECT num, zone, dma
    mov     #2, r12
7:  mov.l   1f, r1
    .if \dma == 1
    mov.l   @(24, r15), r0
    mov.l   r0, @r1
    mov.l   @(20, r15), r0
    mov.l   r0, @(4, r1)
    .else
    mov.l   @(20, r15), r0
    mov.l   r0, @r1
    mov.l   @(16, r15), r0
    mov.l   r0, @(4, r1)
    .endif
    mov.l   2f, r0
    mov.l   r0, @(8, r1)
    mov.l   3f, r0
    mov.l   r0, @(12, r1)
    mov     #7, r0
    mov.l   r0, @(20, r1)
    mov.l   4f, r2
    mov.l   @(\zone, r15), r4
    mov     #\num, r13
    mov.l   r13, @r14
    .if \dma
    mov.l   r2, @(16, r1)
    .else
    nop
    .endif
    .rept   16
    mov.l   @r4, r0
    .endr
    mov     #\num + 64, r13
    mov.l   r13, @r14
    mov.l   @(12, r15), r3
9:  mov.l   @r10, r0
    tst     r3, r0
    bf      9b
    dt      r12
    bf      7b
    bra     6f
    nop
    .align  2
1:  .long   0x25FE0000
2:  .long   1024
    .if \dma == 1
3:  .long   0x101
    .else
3:  .long   0x102
    .endif
4:  .long   0x101
6:
    .endm


! DMAC du SH-2, canal 0, demande automatique : source, destination (adresses SH-2), unités, CHCR.
! Scrute TE (bit 1 de CHCR0) ; durée entre les marques (le banc ne voit pas ce bus-là : colonne bus
! sans objet sauf vers la SCU).
    .macro  DMAC num, src, dst, n, chcr
    mov.l   1f, r1                  ! SAR0
    mov.l   2f, r0
    mov.l   r0, @r1
    mov.l   3f, r0
    mov.l   r0, @(4, r1)            ! DAR0
    mov.l   4f, r0
    mov.l   r0, @(8, r1)            ! TCR0
    mov.l   7f, r4                  ! DMAOR
    mov     #1, r0
    mov.l   r0, @r4                 ! DME = 1
    mov.l   5f, r2
    mov     #\num, r13
    mov.l   r13, @r14
    mov.l   r2, @(12, r1)           ! CHCR0 : départ
8:  mov.l   @(12, r1), r0
    tst     #2, r0
    bt      8b
    mov     #\num + 64, r13
    mov.l   r13, @r14
    mov     #0, r0
    mov.l   r0, @(12, r1)           ! TE à zéro
    bra     6f
    nop
    .align  2
1:  .long   0xFFFFFF80
2:  .long   \src
3:  .long   \dst
4:  .long   \n
5:  .long   \chcr
7:  .long   0xFFFFFFB0
6:
    .endm


! DMA indirect, niveau 0 : table de n entrées en RAM haute (0x06060000), chacune bus B (VDP2) ->
! bus C, 16 octets ; durée comparée à n DMA directs (essai 1) : coût de la lecture de la table.
    .macro  INDIR num, n
    mov.l   1f, r4                  ! table
    mov.l   2f, r5                  ! source (VDP2)
    mov.l   3f, r6                  ! destination (RAM haute)
    mov     #\n, r7
10: mov     #16, r0
    mov.l   r0, @r4                 ! compte
    mov.l   r6, @(4, r4)            ! destination
    mov     r5, r0
    dt      r7
    bf      11f
    mov.l   4f, r8
    or      r8, r0                  ! dernière entrée : bit 31
11: mov.l   r0, @(8, r4)            ! source
    add     #12, r4
    add     #16, r5
    add     #16, r6
    tst     r7, r7
    bf      10b
    mov.l   5f, r1                  ! registres du niveau 0
    mov.l   1f, r0
    mov.l   r0, @(4, r1)            ! D0W = table
    mov.l   6f, r0
    mov.l   r0, @(12, r1)           ! D0AD
    mov.l   7f, r0
    mov.l   r0, @(20, r1)           ! D0MD : indirect, lancement par D0EN
    mov.l   8f, r2
    mov     #\num, r13
    mov.l   r13, @r14
    mov.l   r2, @(16, r1)           ! D0EN = 101H
    mov.l   @(12, r15), r3
9:  mov.l   @r10, r0
    tst     r3, r0
    bf      9b
    mov     #\num + 64, r13
    mov.l   r13, @r14
    bra     12f
    nop
    .align  2
1:  .long   0x26060000
2:  .long   0x05E00000
3:  .long   0x06070000
4:  .long   0x80000000
5:  .long   0x25FE0000
6:  .long   0x102
7:  .long   0x01000007
8:  .long   0x101
12:
    .endm

    .align  4
essais:
    ! bus B (VDP2) -> bus C (RAM haute), lecture +4, écriture +4
    DMA     1, 0, 20, 16, 16, 0x102
    DMA     2, 0, 20, 16, 256, 0x102
    DMA     3, 0, 20, 16, 4096, 0x102
    ! bus C -> bus B (VDP2), écriture +2
    DMA     4, 0, 16, 20, 16, 0x101
    DMA     5, 0, 16, 20, 256, 0x101
    DMA     6, 0, 16, 20, 4096, 0x101
    ! bus A (cartouche CS0) -> bus C
    DMA     7, 0, 24, 16, 16, 0x102
    DMA     8, 0, 24, 16, 256, 0x102
    DMA     9, 0, 24, 16, 4096, 0x102
    ! bus C -> bus A (cartouche CS0), écriture +2
    DMA     10, 0, 16, 24, 16, 0x101
    DMA     11, 0, 16, 24, 256, 0x101
    DMA     12, 0, 16, 24, 4096, 0x101
    ! bus A (cartouche) -> bus B (VDP2)
    DMA     13, 0, 24, 20, 16, 0x101
    DMA     14, 0, 24, 20, 256, 0x101
    DMA     15, 0, 24, 20, 4096, 0x101
    ! bus B -> bus A : le SCU de MiSTer ne finit pas ce transfert (tests/scu/LISEZMOI.md), essais 16 à 18 retirés
    ! bloc CD, port de données (lecture sans avance) -> bus C : le cas des jeux
    DMA     19, 0, 28, 16, 16, 0x002
    DMA     20, 0, 28, 16, 256, 0x002
    DMA     21, 0, 28, 16, 4096, 0x002
    ! niveaux 1 et 2 (même chemin que le niveau 0 ?)
    DMA     22, 1, 20, 16, 256, 0x102
    DMA     23, 2, 20, 16, 256, 0x102
    ! bus C -> bus C+B : RAM haute vers VDP1 et SCSP (cibles prêtes tout de suite dans le banc)
    DMA     24, 0, 16, 32, 256, 0x101
    DMA     25, 0, 16, 36, 256, 0x101
    ! écriture +4 vers le bus B (deux mots par écriture longue ?)
    DMA     26, 0, 16, 20, 256, 0x102
    ! le processeur pendant un DMA bus B -> bus C de 2048 octets
    BOUCLE  30, 0, 100
    BOUCLE  31, 1, 100
    BOUCLE  32, 0, 2000
    BOUCLE  33, 1, 2000
    ! lectures du processeur pendant un DMA
    LECT    40, 40, 0
    LECT    41, 40, 1
    LECT    42, 44, 0
    LECT    43, 44, 2
    LECT    44, 40, 2
    ! DMAC du SH-2 (CHCR : SM, DM +, mot long, demande automatique ; 5A01 vol de cycle, 5A11 rafale)
    DMAC    50, 0x26040000, 0x26050000, 64, 0x5A01
    DMAC    51, 0x26040000, 0x26050000, 64, 0x5A11
    DMAC    52, 0x26040000, 0x25E00000, 64, 0x5A01
    DMAC    53, 0x25E00000, 0x26050000, 64, 0x5A01
    DMAC    54, 0x20200000, 0x26050000, 64, 0x5A01
    DMAC    55, 0x26040000, 0x26050000, 256, 0x5A01
    DMAC    56, 0x26040000, 0x26050000, 64, 0x5601
    DMAC    57, 0x26040000, 0x26050000, 16, 0x5E01
    ! le cas de Device Reign (SGL, effacement de la VRAM du VDP2) : source fixe, destination +, mots
    DMAC    58, 0x26040000, 0x25E00000, 1024, 0x4601
    INDIR   60, 1
    INDIR   61, 2
    INDIR   62, 4
    mov     #127, r13
    mov.l   r13, @r14
3:  bra     3b
    nop
    .align  4
fin:
