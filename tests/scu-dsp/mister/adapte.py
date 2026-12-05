#!/usr/bin/env python3
"""Copie DSP.sv et DSP_PKG.sv du cœur MiSTer en les rendant acceptables par Verilator.

Deux retouches de forme, sans effet sur le comportement :
- un tableau de fils initialisé à la déclaration devient une déclaration suivie d'un assign ;
- DMA_END_PEND est déclaré avant son premier usage ;
- le paquet est importé avant la liste des ports, qui s'en sert.
Le script échoue si le texte attendu n'est plus là (source MiSTer modifié)."""
import sys, pathlib

src, dst = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
t = (src / "DSP.sv").read_text()

def remplace(t, avant, apres):
    if t.count(avant) != 1:
        sys.exit("adapte.py : texte attendu introuvable ou multiple : " + avant[:60])
    return t.replace(avant, apres)

t = remplace(t, "wire DATA_TRANS_CS[4] = '{", "wire DATA_TRANS_CS[4];\n\tassign DATA_TRANS_CS = '{")
t = remplace(t, "\t\tbit       DMA_END_PEND;\n", "")
t = remplace(t, "\tbit        LPS_EXE;\n", "\tbit        LPS_EXE;\n\tbit        DMA_END_PEND;\n")
t = remplace(t, "module SCU_DSP (", "module SCU_DSP import SCUDSP_PKG::*; (")
(dst / "DSP.sv").write_text(t)
(dst / "DSP_PKG.sv").write_text((src / "DSP_PKG.sv").read_text())
