#!/usr/bin/env python3
# Prépare pour la simulation (Verilator) une copie du VDP1 du cœur MiSTer Saturn :
#  - trois entrées de banc : SIM_TVMR et SIM_FBCR forcent ces registres, SIM_START lance un tracé
#    (comme une écriture de PTMR = 1) sans passer par le bus du processeur ;
#  - les mémoires « altdpram » d'Altera remplacées par leur équivalent comportemental
#    (écriture sur front, lecture non registrée).
# Usage : adapte.py <dossier VDP1 d'origine> <dossier de sortie>
import os, re, sys
s = open(os.path.join(sys.argv[1], "VDP1_pkg.sv")).read()
def remplace(a, b):
    global s
    if a not in s:
        sys.exit("adapte.py : motif absent : " + a[:60])
    s = s.replace(a, b, 1)
# Code transparent en mode RVB : le manuel dit 0000H, mais MiSTer (bit 15 à 0) et Mednafen (bits 15
# et 14 à 0) s'accordent pour ne jamais tracer un point dont le bit 15 est nul ; on garde MiSTer
# (décision de Francois : Mednafen et MiSTer d'accord l'emportent sur la doc). Le code de fin
# (MiSTer : 7FFFH ; Mednafen : bit 15 à 0 et bit 14 à 1) reste une question ouverte.
open(os.path.join(sys.argv[2], "VDP1_pkg.sv"), "w").write(s)
s = open(os.path.join(sys.argv[1], "VDP1.sv")).read()
remplace("input      [ 7: 0] DBG_EXT\n",
         "input      [ 7: 0] DBG_EXT,\n\tinput      [15: 0] SIM_TVMR,\n\tinput      [15: 0] SIM_FBCR,\n\tinput              SIM_START\n")
remplace("\t\t\tSTART_DRAW_PEND <= 0;\n\t\t\tDRAW_TERMINATE <= 0;\n",
         "\t\t\tSTART_DRAW_PEND <= 0;\n\t\t\tDRAW_TERMINATE <= 0;\n\t\t\tTVMR <= SIM_TVMR & TVMR_MASK;\n\t\t\tFBCR <= SIM_FBCR & FBCR_MASK;\n\t\t\tif (SIM_START) START_DRAW_PEND <= 1;\n")
# sorties affectées dans des blocs « always » : Verilator les veut déclarées « reg »
remplace("output             IRQ_N,", "output reg         IRQ_N,")
remplace("output     [15: 0] VOUTO,", "output reg [15: 0] VOUTO,")
def memoire(nom, larg):
    global s
    m = re.search(r"\taltdpram\s+" + nom + r"\s*\((.*?)\);\s*defparam(.*?);\n\s*\n", s, re.S)
    if not m:
        sys.exit("adapte.py : instance absente : " + nom)
    corps = m.group(1)
    def port(p):
        return re.search(r"\." + p + r"\s*\(([^()]*(?:\([^()]*\))?[^()]*)\)", corps).group(1).strip()
    code = ("\treg [15:0] mem_%s [0:%d];\n\talways @(posedge CLK) if (%s) mem_%s[%s] <= %s;\n\tassign %s = mem_%s[%s];\n\n"
            % (nom, (1 << larg) - 1 if isinstance(larg, int) else 0, port("wren"), nom, port("wraddress"), port("data"),
               port("q"), nom, port("rdaddress")))
    s = s[:m.start()] + code + s[m.end():]
memoire("altdpram_component", 8)   # FIFO de motifs : largeur d'adresse = paramètre l (au plus 8 ici)
memoire("altdpram0", 4)            # table de couleurs : 16 mots
open(os.path.join(sys.argv[2], "VDP1.sv"), "w").write(s)
