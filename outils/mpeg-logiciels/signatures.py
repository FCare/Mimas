#!/usr/bin/env python3
"""Retrouve les fonctions de la bibliothèque Sega (SBL : CDC_Mp*, MPG_*) dans un binaire de jeu.

Usage :
  signatures.py faire <objets COFF SBL...> > signatures.json
  signatures.py chercher <signatures.json> <binaire> [<binaire>...]

« faire » lit les fonctions des objets COFF de SBL (archives SEGA_CDC.A et SEGA_MPG.A extraites
par sh-elf-ar x) et masque les mots longs relogés (adresses des fonctions appelées et des
variables) : une signature = octets de la fonction, None aux octets relogés.
« chercher » parcourt chaque binaire (alignement 2) et affiche les fonctions trouvées avec leur
décalage. Un binaire chargé en mémoire à l'adresse A donne la fonction en A + décalage.

Les objets SBL fournis sont compilés par GCC ; un jeu lié à la version SHC de la bibliothèque ne
donne rien ici (voir appels.py, qui cherche les commandes 9xH/AxH sans signature).
"""
import json
import struct
import sys

RELOC_IMM32 = {1, 0x1f}       # r_imm32 (COFF SH : R_SH_IMM32 = 1 ; selon les versions de BFD)


def coff(chemin):
    d = open(chemin, 'rb').read()
    nsec, symptr, nsym, opt = struct.unpack('>HxxxxIIH', d[2:18])
    sections, base = [], 20 + opt
    for i in range(nsec):
        s = d[base + 40 * i: base + 40 * (i + 1)]
        nom = s[:8].rstrip(b'\0').decode()
        taille, ptr, rel, _, nrel = struct.unpack('>IIIIH', s[16:34])
        sections.append((nom, d[ptr:ptr + taille] if ptr else b'', rel, nrel))
    chaines = d[symptr + 18 * nsym:]
    syms, i = [], 0
    while i < nsym:
        e = d[symptr + 18 * i: symptr + 18 * (i + 1)]
        if e[:4] == b'\0\0\0\0':
            off = struct.unpack('>I', e[4:8])[0]
            nom = chaines[off:chaines.index(b'\0', off)].decode()
        else:
            nom = e[:8].rstrip(b'\0').decode()
        val, sec, typ, cls, aux = struct.unpack('>IhHBB', e[8:18])
        syms.append((nom, val, sec, cls))
        i += 1 + aux
    return d, sections, syms


def faire(objets):
    res = {}
    for chemin in objets:
        d, sections, syms = coff(chemin)
        nom, texte, rel, nrel = sections[0]
        masque = bytearray(len(texte))
        for k in range(nrel):
            adr, _, typ = struct.unpack('>IIH', d[rel + 10 * k: rel + 10 * k + 10])
            for j in range(4):
                if adr + j < len(masque):
                    masque[adr + j] = 1
        fonctions = sorted((v, n) for n, v, s, c in syms if s == 1 and c == 2)
        for idx, (debut, fn) in enumerate(fonctions):
            fin = fonctions[idx + 1][0] if idx + 1 < len(fonctions) else len(texte)
            sig = [None if masque[i] else texte[i] for i in range(debut, fin)]
            while sig and sig[-1] in (0, None):       # bourrage de fin
                sig.pop()
            res[fn.lstrip('_')] = sig
    json.dump(res, sys.stdout)


def chercher(fichier_sig, binaires):
    sigs = json.load(open(fichier_sig))
    for b in binaires:
        d = open(b, 'rb').read()
        trouve = []
        for nom, sig in sigs.items():
            if len(sig) < 24:
                continue
            fixes = [(i, v) for i, v in enumerate(sig) if v is not None]
            i0, v0 = fixes[0]
            pos = d.find(bytes([v0]), i0)
            while pos != -1:
                a = pos - i0
                if a % 2 == 0 and a + len(sig) <= len(d) and all(d[a + i] == v for i, v in fixes):
                    trouve.append((a, nom))
                pos = d.find(bytes([v0]), pos + 1)
        for a, nom in sorted(trouve):
            print(f'{b}\t{a:#08x}\t{nom}')


if __name__ == '__main__':
    if sys.argv[1] == 'faire':
        faire(sys.argv[2:])
    else:
        chercher(sys.argv[2], sys.argv[3:])
