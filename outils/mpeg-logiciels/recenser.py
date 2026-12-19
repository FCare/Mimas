#!/usr/bin/env python3
"""Recense les disques Saturn qui portent des flux MPEG-1 pour la carte MPEG.

Usage : recenser.py <dossier d'archives redump> [sortie.tsv]

Pour chaque .zip (image redump .cue + .bin), lit seulement le .cue : un disque de jeu dont une
piste au-delà de la première est en MODE2/2352 est candidat (les jeux MPEG rangent leurs flux sur
des pistes Video CD, secteurs forme 2). Pour ces pistes, lit les premiers secteurs (flux
décompressé à la volée, sans tout extraire) et compte les secteurs dont les données commencent par
un en-tête de pack ou de séquence MPEG-1 (00 00 01 BA ou B3), où qu'il soit dans le secteur
(forme 1 : fichier MPEG en secteurs de 2048 octets ; forme 2 : un pack par secteur, comme un Video CD). Rien n'est écrit hors de la sortie.

Colonnes : archive, pistes MODE2 (numéros), secteurs lus, secteurs forme 2, packs MPEG trouvés.
Lancer avec python3 -I (archives = données non sûres).
"""
import os
import re
import sys
import zipfile

SECTEURS = 1500         # secteurs lus au début de chaque piste MODE2 (après la prégap)


def pistes_mode2(cue):
    """[(numéro, fichier, décalage en octets de INDEX 01)] des pistes MODE2 au-delà de la 1re."""
    res, fichier, num, mode = [], None, None, None
    for ligne in cue.splitlines():
        mots = ligne.strip().split()
        if not mots:
            continue
        if mots[0] == 'FILE':
            fichier = ligne.strip()[5:].rsplit(' ', 1)[0].strip('"')
        elif mots[0] == 'TRACK':
            num, mode = int(mots[1]), mots[2]
        elif mots[0] == 'INDEX' and mots[1] == '01' and mode and mode.startswith('MODE2') and num > 1:
            m, s, f = (int(x) for x in mots[2].split(':'))
            res.append((num, fichier, ((m * 60 + s) * 75 + f) * 2352))
    return res


def analyser(z, fichier, decalage):
    forme2 = packs = lus = 0
    with z.open(fichier) as f:
        reste = decalage
        while reste > 0:                       # avance dans le flux compressé
            b = f.read(min(reste, 1 << 20))
            if not b:
                return lus, forme2, packs
            reste -= len(b)
        for _ in range(SECTEURS):
            s = f.read(2352)
            if len(s) < 2352:
                break
            lus += 1
            if s[15] != 2:
                continue
            if s[18] & 0x20:                     # sous-mode : forme 2
                forme2 += 1
            donnees = s[24:24 + (2324 if s[18] & 0x20 else 2048)]
            if b'\x00\x00\x01\xba' in donnees or b'\x00\x00\x01\xb3' in donnees:
                packs += 1
    return lus, forme2, packs


def main():
    dossier = sys.argv[1]
    sortie = open(sys.argv[2], 'w') if len(sys.argv) > 2 else sys.stdout
    print('archive\tpistes_mode2\tlus\tforme2\tpacks_mpeg', file=sortie)
    for nom in sorted(os.listdir(dossier)):
        if not nom.endswith('.zip'):
            continue
        try:
            z = zipfile.ZipFile(os.path.join(dossier, nom))
            cues = [i for i in z.namelist() if i.lower().endswith('.cue')]
            if not cues:
                continue
            pistes = pistes_mode2(z.read(cues[0]).decode('latin-1'))
            if not pistes:
                continue
            total = [0, 0, 0]
            for num, fichier, dec in pistes[:4]:   # quatre pistes suffisent pour trancher
                if fichier not in z.namelist():
                    continue
                r = analyser(z, fichier, dec)
                total = [a + b for a, b in zip(total, r)]
            print(f"{nom}\t{','.join(str(p[0]) for p in pistes)}\t{total[0]}\t{total[1]}\t{total[2]}",
                  file=sortie, flush=True)
        except (zipfile.BadZipFile, OSError, ValueError) as e:
            print(f"{nom}\terreur {e}", file=sortie, flush=True)


if __name__ == '__main__':
    main()
