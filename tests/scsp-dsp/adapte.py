#!/usr/bin/env python3
"""Extrait le DSP du SCSP de Mednafen (src/ss/scsp.inc) dans le dossier de construction.
Rien de Mednafen n'est copié dans le dépôt. Échoue si un repère manque."""
import sys, pathlib
t = (pathlib.Path(sys.argv[1]) / "scsp.inc").read_text()
a = t.find("static INLINE uint32 dspfloat_to_int(const uint16 inv)")
b = t.find("\n#endif", t.find("DSP.MDEC_CT--;", t.find("INLINE void SS_SCSP::RunDSP(void)")))
if a < 0 or b < 0:
    sys.exit("adapte.py : repères du DSP introuvables dans scsp.inc")
(pathlib.Path(sys.argv[2]) / "mednafen_scsp_dsp.inc").write_text(t[a:b] + "\n")
