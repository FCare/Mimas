#!/usr/bin/env python3
"""Extrait le moteur de DMA de la SCU de Mednafen (src/ss/scu.inc) pour le second avis du banc.

Rien de Mednafen n'est copié dans le dépôt : ce script lit sa copie locale et écrit, dans le
dossier de construction, les morceaux de scu.inc qui font un transfert (tables du pas
d'écriture, choix du bus, début d'un transfert, mode indirect, boucle de lecture et
d'écriture, fin). Les accès aux bus sont fournis par colle.cpp. Échoue si un repère manque."""
import sys, pathlib

src, dst = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
scu = (src / "scu.inc").read_text()

def extrait(debut, fin, garde_fin=True):
    a = scu.find(debut)
    if a < 0: sys.exit("adapte.py : repère introuvable : " + debut)
    b = scu.find(fin, a + len(debut))
    if b < 0: sys.exit("adapte.py : fin introuvable après : " + debut)
    return scu[a:b + (len(fin) if garde_fin else 0)]

morceaux = [
    extrait("struct DMAWriteTabS", "static struct DMALevelS", False),
    extrait("static struct DMALevelS", "} DMALevel[3];"),
    '#include "bus_dma.h"',
    extrait("static INLINE int AddressToBus(uint32 A)", "bool SCU_CheckVDP1HaltKludge(void)", False),
    extrait("template<unsigned count>\nstatic INLINE uint32 DMA_Read(DMALevelS* d)", "//\n// TODO: Check start read/write address", False),
    extrait("static INLINE void UpdateDMAInner(DMALevelS* d)", "\n}\n"),
]
(dst / "mednafen_dma.inc").write_text("\n".join(morceaux))
