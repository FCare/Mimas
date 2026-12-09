! Durées des instructions du multiplieur et des accès au diviseur (DIVU) du SH7604.
! Liste partagée par deux bancs :
!   - tests/materiel/rom/sh2_durees.S (banc matériel, mesure au FRT dans l'émulateur) ;
!   - outils/temps-sh7604/prog_durees.S (SH7604 de MiSTer simulé, marques datées au cycle).
! Chaque banc définit la macro DUREE avant d'inclure ce fichier :
!   DUREE num, n, pre, i1, i2, i3, i4, i5, i6
! « pre » est joué une fois par tour, hors mesure de la suite ; la suite i1..i6 est répétée n fois.
! Ce que l'on mesure : la durée en cycles des n répétitions, cache allumé, code et données en cache.
! Registres fixés par le banc avant chaque essai :
!   r3 = 12345678H, r5 = 1000, r6 = 0, r7 = 7 (aussi dans DVSR), r8 et r9 = deux tampons de données
!   en RAM haute (zone cachée), r10 = FFFFFF00H (DIVU). r0, r1, r2 et r11 sont libres.
! Adresses du DIVU (manuel du SH7604, section 10) : DVSR FF00H, DVDNT FF04H, DVDNTH FF10H, DVDNTL FF14H.

    .macro NOPS k
    .rept \k
    nop
    .endr
    .endm

    DUREE 1, 16, "", nop
    DUREE 2, 16, "", "dmuls.l r3,r5"
    DUREE 3, 8, "", "dmuls.l r3,r5", "sts mach,r0", "sts macl,r11", "xtrct r0,r11"
    DUREE 4, 8, "", "dmuls.l r3,r5", nop, nop, nop, nop, nop
    DUREE 5, 16, "", "mul.l r3,r5"
    DUREE 6, 8, "", "mul.l r3,r5", "sts macl,r0"
    DUREE 7, 16, "", "muls.w r3,r5"
    DUREE 8, 8, "", "muls.w r3,r5", "sts macl,r0"
    DUREE 9, 16, "", "dmulu.l r3,r5"
    DUREE 10, 16, "mov r8,r1; mov r9,r2", "mac.l @r1+,@r2+"
    DUREE 11, 16, "mov r8,r1; mov r9,r2", "mac.w @r1+,@r2+"
    DUREE 12, 8, "mov r8,r1; mov r9,r2", "mac.l @r1+,@r2+", "sts macl,r0"
    DUREE 13, 8, "", "mov.l r5,@(4,r10)", "mov.l @(20,r10),r0"
    DUREE 14, 8, "", "mov.l r6,@(16,r10)", "mov.l r5,@(20,r10)", "mov.l @(20,r10),r0"
    DUREE 15, 16, "", "mov.l @(20,r10),r0"
    DUREE 16, 16, "", "mov.l r7,@r10"
    DUREE 17, 8, "", "mov.l r7,@r10", "mov #0,r2", "mov.l r6,@(16,r10)", "mov.l r2,@(20,r10)", "mov.l @(20,r10),r0"
    DUREE 18, 4, "", "mov.l r5,@(4,r10)", "NOPS 40", "mov.l @(20,r10),r0"
    DUREE 19, 4, "", "mov.l r5,@(4,r10)", "NOPS 20", "mov.l @(20,r10),r0"
    DUREE 20, 8, "", "mov.l r5,@(4,r10)", "mov.l @(20,r10),r0", "mov.l @(20,r10),r0"
