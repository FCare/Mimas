! Zone système (IP.BIN) du disque de test. Structure d'après « Disc Format Standards
! Specification Sheet » (ST-040-R4) et le Boot ROM User's Manual (ST-079B-R3).
! Les blocs de Sega (code de sécurité, codes de zone, initialisation) ne sont pas dans le
! dépôt : ils sont pris à la construction dans une copie locale de libyaul (variable BLOBS).

        .section .text
        .ascii "SEGA SEGASATURN "       ! identifiant matériel
        .ascii "SEGA TP KAISHA-A"       ! fabricant
        .ascii "MIMAS-BM  "            ! produit (10 caractères)
        .ascii "V1.000"                 ! version
        .ascii "20261204"               ! date
        .ascii "CD-1/1  "               ! support
        .ascii "JTUE      "             ! zones
        .ascii "      "
        .ascii "J               "       ! périphériques
        .ascii "BANC MATERIEL MIMAS             "
        .ascii "                                "
        .ascii "                                "
        .ascii "                "
        .long 0, 0, 0, 0
        .long fin - debut               ! taille de l'IP
        .long 0x06002000                ! pile maître
        .long 0
        .long 0x06001000                ! pile esclave
premiere:
        .long 0x06004000                ! adresse de chargement du premier fichier
        .long 0                         ! taille (0 : celle du fichier)
        .long 0, 0
debut = . - 0x100
        .incbin "sys_sec.bin"
        .incbin "sys_arej.bin"
        .incbin "sys_aret.bin"
        .incbin "sys_areu.bin"
        .incbin "sys_aree.bin"
        .incbin "sys_init.bin"
        mov.l   1f, r1
        mov.l   @r1, r1
        jmp     @r1
        nop
        .align 2
1:      .long   0x06002000 + (premiere - debut)
        .fill 256
fin:
