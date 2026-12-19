#!/usr/bin/env python3
"""Lecture du système de fichiers ISO 9660 d'un disque Saturn (.cue, ou piste .bin brute 2352 octets).

Usage :
  iso.py liste <disque.cue|piste.bin>                      fichiers (LBA, taille, chemin)
  iso.py ip <disque.cue|piste.bin>                         en-tête IP.BIN (produit, zones, 1re lecture)
  iso.py extraire <disque.cue|piste.bin> <dossier>         tous les fichiers dans <dossier>
  iso.py lire <disque.cue|piste.bin> <chemin> <sortie>     un seul fichier

Lancer avec python3 -I (images de disque = données non sûres). Les noms sont nettoyés : pas de
chemin absolu ni de « .. » dans <dossier>.
"""
import os
import struct
import sys


class Piste:
    """Une piste .bin, ou tout le disque par son .cue (pistes redump mises bout à bout, prégaps
    comprises : un LBA du système de fichiers désigne alors aussi les pistes suivantes)."""
    def __init__(self, chemin):
        if chemin.lower().endswith('.cue'):
            dossier = os.path.dirname(chemin)
            noms = [l.strip()[5:].rsplit(' ', 1)[0].strip('"') for l in open(chemin, encoding='latin-1')
                    if l.strip().startswith('FILE')]
            self.morceaux = []
            for n in dict.fromkeys(noms):
                self.morceaux.append((open(os.path.join(dossier, n), 'rb'),
                                      os.path.getsize(os.path.join(dossier, n)) // 2352))
            self.brut = True
        else:
            f = open(chemin, 'rb')
            self.brut = os.path.getsize(chemin) % 2352 == 0 and f.read(12) == b'\x00' + b'\xff' * 10 + b'\x00'
            self.morceaux = [(f, os.path.getsize(chemin) // (2352 if self.brut else 2048))]

    def secteur(self, lba):
        for f, n in self.morceaux:
            if lba < n:
                break
            lba -= n
        else:
            return bytes(2048)
        if not self.brut:
            f.seek(lba * 2048)
            return f.read(2048)
        f.seek(lba * 2352)
        s = f.read(2352)
        if s[15] == 2:              # mode 2 forme 1 : sous-en-tête de 8 octets
            return s[24:24 + 2048]
        return s[16:16 + 2048]

    def lire(self, lba, taille):
        morceaux, reste = [], taille
        while reste > 0:
            d = self.secteur(lba)
            morceaux.append(d[:min(reste, 2048)])
            reste -= 2048
            lba += 1
        return b''.join(morceaux)


def fichiers(p):
    pvd = p.secteur(16)
    if pvd[1:6] != b'CD001':
        raise ValueError('pas de volume ISO 9660')
    racine = pvd[156:156 + 34]
    res = []

    def parcourir(lba, taille, chemin, vus):
        if lba in vus:
            return
        vus.add(lba)
        d = p.lire(lba, taille)
        i = 0
        while i < len(d):
            n = d[i]
            if n == 0:
                i = (i // 2048 + 1) * 2048
                continue
            e = d[i:i + n]
            elba, etaille = struct.unpack('<I', e[2:6])[0], struct.unpack('<I', e[10:14])[0]
            drap, lnom = e[25], e[32]
            nom = e[33:33 + lnom]
            i += n
            if nom in (b'\x00', b'\x01'):
                continue
            nom = nom.decode('latin-1').split(';')[0]
            if drap & 2:
                parcourir(elba, etaille, chemin + nom + '/', vus)
            else:
                res.append((elba, etaille, chemin + nom))

    parcourir(struct.unpack('<I', racine[2:6])[0], struct.unpack('<I', racine[10:14])[0], '', set())
    return sorted(res)


def ip(p):
    h = p.lire(0, 256)
    return {
        'materiel': h[0:16].decode('latin-1'), 'fabricant': h[16:32].decode('latin-1'),
        'produit': h[32:42].decode('latin-1'), 'version': h[42:48].decode('latin-1'),
        'date': h[48:56].decode('latin-1'), 'zones': h[64:80].decode('latin-1').strip(),
        'peripheriques': h[80:96].decode('latin-1').strip(), 'titre': h[96:208].decode('shift_jis', 'replace').strip(),
        'ip_taille': hex(struct.unpack('>I', h[0xe0:0xe4])[0]),
        'pile_maitre': hex(struct.unpack('>I', h[0xe8:0xec])[0]),
        'adresse_1re_lecture': hex(struct.unpack('>I', h[0xf0:0xf4])[0]),
        'taille_1re_lecture': hex(struct.unpack('>I', h[0xf4:0xf8])[0]),
    }


def sur(dossier, chemin):
    morceaux = [m for m in chemin.replace('\\', '/').split('/') if m not in ('', '.', '..')]
    return os.path.join(dossier, *morceaux)


def main():
    cmd, piste = sys.argv[1], Piste(sys.argv[2])
    if cmd == 'liste':
        for lba, taille, chemin in fichiers(piste):
            print(f'{lba:7d} {taille:10d} {chemin}')
    elif cmd == 'ip':
        for k, v in ip(piste).items():
            print(f'{k}: {v}')
    elif cmd == 'extraire':
        for lba, taille, chemin in fichiers(piste):
            dest = sur(sys.argv[3], chemin)
            os.makedirs(os.path.dirname(dest), exist_ok=True)
            with open(dest, 'wb') as f:
                f.write(piste.lire(lba, taille))
    elif cmd == 'lire':
        for lba, taille, chemin in fichiers(piste):
            if chemin.upper() == sys.argv[3].upper():
                with open(sys.argv[4], 'wb') as f:
                    f.write(piste.lire(lba, taille))
                return
        sys.exit('fichier absent')


if __name__ == '__main__':
    main()
