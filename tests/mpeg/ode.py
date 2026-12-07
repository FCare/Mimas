#!/usr/bin/env python3
# Image d'un disque de démonstration pour un émulateur de lecteur (ODE : Rhea, Phoebe, Satiator, Fenrir…) :
# un seul fichier BIN en secteurs bruts de 2352 octets et sa feuille CUE.
#   ode.py <piste 1 .iso (2048 octets par secteur)> <piste 2 .bin (2352)> <sortie sans extension>
# Piste 1 : secteurs mode 1 rebâtis (synchro, en-tête MSF, données, EDC, ECC P et Q selon ECMA-130) ;
# piste 2 : recopiée telle quelle (mode 2 forme 2, EDC facultatif). Pas de prégap entre les deux : le
# programme lit la piste 2 à la FAD 150 + nombre de secteurs de la piste 1 (construire.sh).
import os, sys

def tables():
    edc = []
    for i in range(256):
        e = i
        for _ in range(8):
            e = (e >> 1) ^ (0xD8018001 if e & 1 else 0)
        edc.append(e)
    f, b = [0] * 256, [0] * 256
    for i in range(256):
        j = ((i << 1) ^ (0x11D if i & 0x80 else 0)) & 0xFF
        f[i] = j
        b[i ^ j] = i
    return edc, f, b

EDC, ECC_F, ECC_B = tables()

def edc(data):
    e = 0
    for c in data:
        e = (e >> 8) ^ EDC[(e ^ c) & 0xFF]
    return e

def ecc_bloc(sec, majeurs, mineurs, mult, inc, dest):
    src = sec[0xC:]
    taille = majeurs * mineurs
    for maj in range(majeurs):
        idx = (maj >> 1) * mult + (maj & 1)
        a = b = 0
        for _ in range(mineurs):
            t = src[idx]
            idx += inc
            if idx >= taille:
                idx -= taille
            a ^= t
            b ^= t
            a = ECC_F[a]
        a = ECC_B[ECC_F[a] ^ b]
        sec[dest + maj] = a
        sec[dest + maj + majeurs] = a ^ b

def secteur_mode1(lba, donnees):
    sec = bytearray(2352)
    sec[0:12] = b"\x00" + b"\xff" * 10 + b"\x00"
    fad = lba + 150
    bcd = lambda v: ((v // 10) << 4) | (v % 10)
    sec[12:16] = bytes([bcd(fad // 4500), bcd((fad // 75) % 60), bcd(fad % 75), 1])
    sec[16:2064] = donnees
    sec[2064:2068] = edc(sec[0:2064]).to_bytes(4, "little")
    ecc_bloc(sec, 86, 24, 2, 86, 0x81C)
    ecc_bloc(sec, 52, 43, 86, 88, 0x8C8)
    return bytes(sec)

def main():
    iso, piste2, sortie = sys.argv[1:4]
    d = open(iso, "rb").read()
    n1 = len(d) // 2048
    nom = os.path.basename(sortie)
    with open(sortie + ".bin", "wb") as f:
        for i in range(n1):
            f.write(secteur_mode1(i, d[i * 2048:(i + 1) * 2048]))
        f.write(open(piste2, "rb").read())
    m, s, fr = n1 // 4500, (n1 // 75) % 60, n1 % 75
    with open(sortie + ".cue", "w") as f:
        f.write('FILE "%s.bin" BINARY\n  TRACK 01 MODE1/2352\n    INDEX 01 00:00:00\n'
                '  TRACK 02 MODE2/2352\n    INDEX 01 %02d:%02d:%02d\n' % (nom, m, s, fr))

if __name__ == "__main__":
    main()
