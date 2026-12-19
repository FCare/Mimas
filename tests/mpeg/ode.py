#!/usr/bin/env python3
# Image d'un disque de démonstration pour un émulateur de lecteur (ODE : Rhea, Phoebe, Satiator, Fenrir…) :
# un seul fichier BIN en secteurs bruts de 2352 octets et sa feuille CUE, comme une image de jeu
# (WipEout : piste 1 MODE1/2352 brute, pistes suivantes déclarées avec leur prégap).
#   ode.py <piste 1 .iso (2048 octets par secteur)> <piste 2 .bin (2352)> <sortie sans extension> [prégap]
# Piste 1 : secteurs mode 1 rebâtis (synchro, en-tête MSF, données, EDC, ECC P et Q selon ECMA-130) ;
# piste 2 : recopiée telle quelle (mode 2 forme 2, EDC facultatif). Le prégap (en secteurs, défaut 0)
# est inséré entre les deux et déclaré INDEX 00 / INDEX 01 : un graveur de CD place de toute façon
# deux secondes avant toute piste, et un prégap implicite décalerait les données (FAD lues par le
# programme). Prégap 150 : la piste 2 commence à la FAD 150 + secteurs de la piste 1 + 150.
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

def bcd(v):
    return ((v // 10) << 4) | (v % 10)


def entete(sec, lba, mode):
    sec[0:12] = b"\x00" + b"\xff" * 10 + b"\x00"
    fad = lba + 150
    sec[12:16] = bytes([bcd(fad // 4500), bcd((fad // 75) % 60), bcd(fad % 75), mode])


def secteur_mode1(lba, donnees):
    sec = bytearray(2352)
    entete(sec, lba, 1)
    sec[16:2064] = donnees
    sec[2064:2068] = edc(sec[0:2064]).to_bytes(4, "little")
    ecc_bloc(sec, 86, 24, 2, 86, 0x81C)
    ecc_bloc(sec, 52, 43, 86, 88, 0x8C8)
    return bytes(sec)


# Mode 2 forme 1 (données d'un Video CD) : EDC sur le sous-en-tête et les données (16 à 2071), ECC
# P et Q calculées l'en-tête à zéro (ECMA-130, vérifié sur un vrai Video CD commercial).
def secteur_mode2_forme1(lba, sous_entete, donnees):
    sec = bytearray(2352)
    entete(sec, lba, 2)
    sec[16:20] = sous_entete; sec[20:24] = sous_entete
    assert len(donnees) <= 2048
    sec[24:24 + len(donnees)] = donnees
    sec[2072:2076] = edc(sec[16:2072]).to_bytes(4, "little")
    h = bytes(sec[12:16])
    sec[12:16] = b"\0\0\0\0"             # ECC : les quatre octets d'en-tête comptent pour zéro
    ecc_bloc(sec, 86, 24, 2, 86, 0x81C)
    ecc_bloc(sec, 52, 43, 86, 88, 0x8C8)
    sec[12:16] = h
    return bytes(sec)


# Mode 2 forme 2 (paquet MPEG vidéo ou son) : 2324 octets utiles, EDC facultative mais présente sur
# les vrais Video CD (sur le sous-en-tête et les données, 16 à 2347).
def secteur_mode2_forme2(lba, sous_entete, donnees):
    sec = bytearray(2352)
    entete(sec, lba, 2)
    sec[16:20] = sous_entete; sec[20:24] = sous_entete
    assert len(donnees) <= 2324
    sec[24:24 + len(donnees)] = donnees
    sec[2348:2352] = edc(sec[16:2348]).to_bytes(4, "little")
    return bytes(sec)

def main():
    iso, piste2, sortie = sys.argv[1:4]
    pregap = int(sys.argv[4]) if len(sys.argv) > 4 else 0
    d = open(iso, "rb").read()
    n1 = len(d) // 2048
    nom = os.path.basename(sortie)
    with open(sortie + ".bin", "wb") as f:
        for i in range(n1):
            f.write(secteur_mode1(i, d[i * 2048:(i + 1) * 2048]))
        for i in range(pregap):
            f.write(secteur_mode2_forme2(n1 + i, bytes([0, 0, 0x20, 0]), b""))
        f.write(open(piste2, "rb").read())
    msf = lambda n: "%02d:%02d:%02d" % (n // 4500, (n // 75) % 60, n % 75)
    with open(sortie + ".cue", "w") as f:
        f.write('FILE "%s.bin" BINARY\n  TRACK 01 MODE1/2352\n    INDEX 01 00:00:00\n'
                '  TRACK 02 MODE2/2352\n' % nom)
        if pregap:
            f.write('    INDEX 00 %s\n' % msf(n1))
        f.write('    INDEX 01 %s\n' % msf(n1 + pregap))

if __name__ == "__main__":
    main()
