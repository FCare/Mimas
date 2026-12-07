#!/usr/bin/env python3
# Prépare pour la simulation (Verilator) une copie du VDP1 du cœur MiSTer Saturn :
#  - entrées de banc (SIM_FORCE à 1 ; à 0, registres écrits par le bus, vdp1rejeu) : SIM_TVMR, SIM_FBCR, SIM_EWDR, SIM_EWLR et SIM_EWRR forcent ces registres, SIM_START lance un
#    tracé (comme une écriture de PTMR = 1) sans passer par le bus du processeur ;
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
# (décision de Francois : MiSTer et Mednafen d'accord l'emportent sur la doc). Code de fin : 7FFFH,
# celui de MiSTer, qui prime sur Mednafen (bit 15 à 0 et bit 14 à 1).
#
# Demi-transparence (CCB 3 et 7, fond au bit 15 à 1) : le manuel corrigé écrit « one half (average)
# the sum of the data of the original graphic and the background », soit (a + b) / 2 par
# composante, comme Mednafen ; MiSTer prend a/2 + b/2 (une unité de moins quand les deux sont
# impairs). Règle de Francois (6 décembre 2026, soir) : un manuel clair l'emporte sur MiSTer seul.
remplace("""	function bit [15:0] ColorCalc(""", """	function RGB_t ColorAvg(input RGB_t CA, input RGB_t CB);
		RGB_t CR;
		bit [5:0] R, G, B;
		R = {1'b0,CA.R} + {1'b0,CB.R};
		G = {1'b0,CA.G} + {1'b0,CB.G};
		B = {1'b0,CA.B} + {1'b0,CB.B};
		CR.R = R[5:1]; CR.G = G[5:1]; CR.B = B[5:1];
		return CR;
	endfunction

	function bit [15:0] ColorCalc(""")
remplace("""			3'b011: begin A = BACK[15] ? ORIG_HALF : ORIG_ONE; B = BACK[15] ? BACK_HALF : '0;       MSB = BACK[15] | ORIG[15]; end""",
         """			3'b011: begin A = BACK[15] ? ColorAvg(ORIG_ONE, BACK_ONE) : ORIG_ONE; B = '0;       MSB = BACK[15] | ORIG[15]; end""")
remplace("""			3'b111: begin A = BACK[15] ? GOUR_HALF : GOUR_ONE; B = BACK[15] ? BACK_HALF : '0;       MSB = BACK[15] | ORIG[15]; end""",
         """			3'b111: begin A = BACK[15] ? ColorAvg(GOUR_ONE, BACK_ONE) : GOUR_ONE; B = '0;       MSB = BACK[15] | ORIG[15]; end""")
open(os.path.join(sys.argv[2], "VDP1_pkg.sv"), "w").write(s)
s = open(os.path.join(sys.argv[1], "VDP1.sv")).read()
remplace("input      [ 7: 0] DBG_EXT\n",
         "input      [ 7: 0] DBG_EXT,\n\tinput              SIM_FORCE,\n\tinput      [15: 0] SIM_TVMR,\n\tinput      [15: 0] SIM_FBCR,\n\tinput              SIM_START,\n\tinput      [15: 0] SIM_EWDR,\n\tinput      [15: 0] SIM_EWLR,\n\tinput      [15: 0] SIM_EWRR\n")
remplace("\t\t\tSTART_DRAW_PEND <= 0;\n\t\t\tDRAW_TERMINATE <= 0;\n",
         "\t\t\tSTART_DRAW_PEND <= 0;\n\t\t\tDRAW_TERMINATE <= 0;\n\t\t\tif (SIM_FORCE) begin TVMR <= SIM_TVMR & TVMR_MASK; FBCR <= SIM_FBCR & FBCR_MASK; EWDR <= SIM_EWDR; EWLR <= SIM_EWLR; EWRR <= SIM_EWRR; end\n\t\t\tif (SIM_START) START_DRAW_PEND <= 1;\n")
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
