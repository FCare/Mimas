#!/usr/bin/env python3
"""Fabrique un Video CD minimal (image cue/bin) à partir d'un flux MPEG-1 au format VCD.

  vcd.py <flux.mpg> <sortie sans extension>

Le flux doit venir de ffmpeg -target ntsc-vcd (ou pal-vcd) : paquets de 2324 octets.
Disposition (norme Video CD 2.0, « White Book », dans ses grandes lignes) :
  piste 1 (mode 2, 2352 octets) : système de fichiers ISO 9660 en forme 1, avec VCD/INFO.VCD et
           VCD/ENTRIES.VCD, complété jusqu'à 300 secteurs ;
  piste 2 (mode 2, 2352 octets) : 150 secteurs vides (prégap), puis un secteur forme 2 par paquet,
           sous-mode vidéo (62H) ou son (64H), dernier secteur marqué EOR et EOF.
ENTRIES.VCD donne un point d'entrée : le début des données de la piste 2.
Les répertoires MPEGAV, CDI, EXT, SEGMENT ne sont pas écrits (à ajouter si un lecteur les exige).
"""
import os
import subprocess
import sys
import tempfile

SYNC = b"\x00" + b"\xff" * 10 + b"\x00"


def bcd(v):
    return ((v // 10) << 4) | (v % 10)


def msf(fad):
    return fad // 4500, (fad // 75) % 60, fad % 75


def secteur(fad, sous_entete, donnees, forme2):
    s = bytearray(2352)
    s[0:12] = SYNC
    m, se, f = msf(fad)
    s[12:16] = bytes([bcd(m), bcd(se), bcd(f), 2])
    s[16:20] = sous_entete
    s[20:24] = sous_entete
    n = 2324 if forme2 else 2048
    s[24:24 + len(donnees[:n])] = donnees[:n]
    return bytes(s)


def main():
    flux, base = sys.argv[1], sys.argv[2]
    d = open(flux, "rb").read()
    assert len(d) % 2324 == 0, "paquets de 2324 octets attendus (ffmpeg -target ntsc-vcd)"
    paquets = [d[i:i + 2324] for i in range(0, len(d), 2324)]
    pal = b"\x00\x00\x01\xb3\x16\x01\x20" in d[:20000]   # 352 x 288 dans l'en-tête de séquence

    PISTE1 = 300                      # secteurs de la piste 1
    debut2 = 150 + PISTE1             # FAD du prégap de la piste 2
    donnees2 = debut2 + 150           # FAD des données de la piste 2

    # INFO.VCD
    info = bytearray(2048)
    info[0:8] = b"VIDEO_CD"
    info[8:10] = (2).to_bytes(2, "big")       # version 2.0
    info[10] = 0                               # profil
    info[11:27] = b"KRONOS".ljust(16)          # identifiant d'album
    info[27:29] = (1).to_bytes(2, "big")       # volumes
    info[29:31] = (1).to_bytes(2, "big")       # numéro de volume
    info[31:44] = bytes([0x80 if pal else 0]) + bytes(12)   # pistes PAL (bit de la piste 2)
    # ENTRIES.VCD
    ent = bytearray(2048)
    ent[0:8] = b"ENTRYVCD"
    ent[8] = 2
    ent[9] = 0
    ent[10:12] = (1).to_bytes(2, "big")
    m, s, f = msf(donnees2)
    ent[12:16] = bytes([bcd(2), bcd(m), bcd(s), bcd(f)])

    with tempfile.TemporaryDirectory() as t:
        racine = os.path.join(t, "racine")
        os.makedirs(os.path.join(racine, "VCD"))
        open(os.path.join(racine, "VCD", "INFO.VCD"), "wb").write(info)
        open(os.path.join(racine, "VCD", "ENTRIES.VCD"), "wb").write(ent)
        # MPEGAV/AVSEQ01.DAT : fichier provisoire, son entrée de répertoire est ensuite pointée sur les
        # données de la piste 2 (le lecteur ouvre le film par le système de fichiers)
        os.makedirs(os.path.join(racine, "MPEGAV"))
        open(os.path.join(racine, "MPEGAV", "AVSEQ01.DAT"), "wb").write(b"\0" * 2048)
        iso = os.path.join(t, "p1.iso")
        subprocess.run(["xorriso", "-as", "mkisofs", "-quiet", "-V", "VIDEOCD", "-sysid", "CD-RTOS CD-BRIDGE",
                        "-o", iso, racine], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        p1 = open(iso, "rb").read()
    assert len(p1) <= PISTE1 * 2048
    p1 = bytearray(p1.ljust(PISTE1 * 2048, b"\0"))
    # entrée AVSEQ01.DAT : étendue = premier secteur de données de la piste 2 (LBA = FAD - 150),
    # taille = secteurs x 2048, comme vcdimager
    nom = b"AVSEQ01.DAT;1"
    k = p1.find(bytes([len(nom)]) + nom)
    assert k > 33, "entrée AVSEQ01.DAT introuvable"
    r = k - 32                                 # début de l'enregistrement de répertoire
    lba, taille = donnees2 - 150, len(paquets) * 2048
    p1[r + 2:r + 6] = lba.to_bytes(4, "little"); p1[r + 6:r + 10] = lba.to_bytes(4, "big")
    p1[r + 10:r + 14] = taille.to_bytes(4, "little"); p1[r + 14:r + 18] = taille.to_bytes(4, "big")
    # Video CD : INFO.VCD et ENTRIES.VCD à des secteurs fixes (00:04:00 et 00:04:01, LBA 150 et 151)
    assert len(p1) > 152 * 2048
    p1[150 * 2048:151 * 2048] = info
    p1[151 * 2048:152 * 2048] = ent
    out = bytearray()
    for i in range(PISTE1):
        out += secteur(150 + i, bytes([0, 0, 0x08, 0]), p1[i * 2048:(i + 1) * 2048], False)
    open(base + ".piste1.bin", "wb").write(out)

    out = bytearray()
    for i in range(150):
        out += secteur(debut2 + i, bytes([0, 0, 0x20, 0]), b"", True)
    der_v = max(i for i, p in enumerate(paquets) if b"\x00\x00\x01\xe0" in p)
    der_a = max(i for i, p in enumerate(paquets) if b"\x00\x00\x01\xc0" in p)
    for i, p in enumerate(paquets):
        if b"\x00\x00\x01\xe0" in p:
            sm, ci = 0x62, 0x0F
        elif b"\x00\x00\x01\xc0" in p:
            sm, ci = 0x64, 0x7F
        else:
            sm, ci = 0x60, 0x00
        if i in (der_v, der_a):
            sm |= 0x01
        if i == len(paquets) - 1:
            sm |= 0x80
        out += secteur(donnees2 + i, bytes([1, 1, sm, ci]), p, True)
    open(base + ".piste2.bin", "wb").write(out)
    nom = os.path.basename(base)
    open(base + ".cue", "w").write(
        f'FILE "{nom}.piste1.bin" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n'
        f'FILE "{nom}.piste2.bin" BINARY\n  TRACK 02 MODE2/2352\n    INDEX 00 00:00:00\n    INDEX 01 00:02:00\n')
    print(f"{base}.cue : {len(paquets)} secteurs MPEG, entrée au FAD {donnees2}")


if __name__ == "__main__":
    main()
