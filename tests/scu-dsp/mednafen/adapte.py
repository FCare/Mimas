#!/usr/bin/env python3
"""Assemble le code du DSP de la SCU de Mednafen en une seule unité de compilation.

Rien de Mednafen n'est copié dans le dépôt : ce script lit sa copie locale (src/ss) et écrit,
dans le dossier de construction, un fichier qui inclut les sources du DSP tels quels
(scu_dsp_gen.cpp, _mvi, _jmp, _misc, scu_dsp_common.inc) et les morceaux de scu.inc qui
concernent le DSP (choix du bus, DMA du DSP, fin d'un chargement de programme). Les accès
aux bus sont renvoyés vers le banc (colle.cpp). Le script échoue si un repère manque."""
import sys, pathlib

src, dst = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
scu = (src / "scu.inc").read_text()

def extrait(debut, fin):
    a = scu.find(debut)
    if a < 0:
        sys.exit("adapte.py : repère introuvable : " + debut)
    b = scu.find(fin, a)
    if b < 0:
        sys.exit("adapte.py : fin introuvable après : " + debut)
    return scu[a:b + len(fin)]

def corps(nom):
    t = (src / nom).read_text()
    for ligne in ('#include "ss.h"', '#include "scu.h"', '#include "scu_dsp_common.inc"'):
        if ligne not in t:
            sys.exit("adapte.py : %s sans %s" % (nom, ligne))
        t = t.replace(ligne, "")
    return t

morceaux = [
    '#include "cale.h"\nnamespace MDFN_IEN_SS {\n#include "scu_dsp_common.inc"\nDSPS DSP;\n#include "bus.h"\n',
    extrait("static INLINE int AddressToBus(uint32 A)", "\n}\n"),
    extrait("void DSP_FinishPRAMDMA(void)", '#include "scu_dsp_dmatab.inc"\n};\n'),
    "}\n",
] + [corps(n) for n in ("scu_dsp_gen.cpp", "scu_dsp_mvi.cpp", "scu_dsp_jmp.cpp", "scu_dsp_misc.cpp")]
(dst / "mednafen_dsp.cpp").write_text("\n".join(morceaux))
