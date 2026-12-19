#!/usr/bin/env python3
"""Tire les mémoires de travail d'une sauvegarde d'état Kronos, dans l'ordre du SH-2 (gros-boutiste).

Usage : memoire.py <etat.kss> <dossier>
Écrit <dossier>/hwram.bin (06000000H, 1 Mo) et <dossier>/lwram.bin (00200000H, 1 Mo), à
désassembler par :
  sh-elf-objdump -D -b binary -m sh2 -EB --adjust-vma=0x06000000 hwram.bin
La section MEM du KSS (outils/kss.py) range les mots de 16 bits dans l'ordre de l'hôte : on les
remet dans l'ordre de la console.
"""
import os
import subprocess
import sys
import tempfile

ici = os.path.dirname(os.path.abspath(__file__))
etat, dossier = sys.argv[1], sys.argv[2]
os.makedirs(dossier, exist_ok=True)
with tempfile.TemporaryDirectory(dir=dossier) as t:
    subprocess.run([sys.executable, os.path.join(ici, '..', 'kss.py'), 'extraire', etat, t],
                   check=True, stdout=subprocess.DEVNULL)
    d = open(os.path.join(t, 'MEM.bin'), 'rb').read()


def remettre(b):
    r = bytearray(b)
    r[0::2], r[1::2] = b[1::2], b[0::2]
    return bytes(r)


open(os.path.join(dossier, 'hwram.bin'), 'wb').write(remettre(d[:0x100000]))
open(os.path.join(dossier, 'lwram.bin'), 'wb').write(remettre(d[0x100000:0x200000]))
