#!/usr/bin/env python3
# Prépare pour Verilator une copie du VDP2 du cœur MiSTer. Verilator refuse l'initialisation d'un
# tableau de fils dans sa déclaration (« wire x[2] = '{a, b}; ») ; on la sépare en déclaration et
# affectation continue. Usage : adapte.py <VDP2.sv d'origine> <VDP2.sv adapté>
import re, sys
s = open(sys.argv[1]).read()
# les passages « synopsys translate_off » sont ignorés par la synthèse ; certains citent des signaux
# qui n'existent plus : on les retire comme le ferait l'outil de synthèse
s = re.sub(r"//\s*synopsys translate_off.*?//\s*synopsys translate_on", "", s, flags=re.S)
motif = re.compile(r"(\bwire\s*(?:\[[^\]]*\])?\s*(\w+)\[\d+\])\s*=\s*('\{.*?\});", re.S)
s, n = motif.subn(lambda m: "%s;\n\tassign %s = %s;" % (m.group(1), m.group(2), m.group(3)), s)
if n == 0:
    sys.exit("adapte.py : aucun tableau de fils initialisé trouvé")
# HCNT et VCNT écrits en affectation bloquante dans un bloc où REGS l'est aussi en non bloquante :
# même effet au front d'horloge en non bloquante, ce que Verilator accepte
s, k = re.subn(r"(REGS\.(?:HCNT\.HCT|VCNT\.VCT)) = ", r"\1 <= ", s)
# sorties affectées dans des blocs « always » : Verilator les veut déclarées « reg »
entete = s[:s.index(");")]
for m in re.finditer(r"output(\s+)(\[[^\]]*\]\s*)?(\w+)\s*,", entete):
    nom = m.group(3)
    if re.search(r"\b%s\s*(\[[^\]]*\])?\s*<=" % nom, s):
        s = s.replace(m.group(0), m.group(0).replace("output", "output reg", 1), 1)
open(sys.argv[2], "w").write(s)
