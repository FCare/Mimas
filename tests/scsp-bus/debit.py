#!/usr/bin/env python3
"""Débit du 68000 sur le bus du son, pour le banc matériel (tests/materiel, section « SCSP 68000
DUREES ») : pour chaque programme de débit (programme.py, programme_debit), nombre moyen de cycles
du 68000 par tour de boucle, une fois les voix et le DSP lancés,
  - mesuré sur SCSP.sv et FX68K du cœur MiSTer simulés (mister/bussim) ;
  - calculé par le 68000 et l'arbitre de Kronos seuls (debit_kronos), qui doivent donner la même
    chose sans le rafraîchissement du manuel (MiSTer ne le réserve pas) ;
  - et avec ce rafraîchissement : c'est l'attendu du banc (règle de Francois : le manuel l'emporte
    sur MiSTer quand il est clair ; il demande deux cycles libres par échantillon).
Écrit l'en-tête C des programmes et des attendus.

  debit.py <bussim> <debit_kronos> <sortie.h> [--verifier]
  --verifier : ne réécrit pas l'en-tête, vérifie que ses programmes et ses attendus sont à jour."""
import os, subprocess, sys, tempfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from programme import image_debit, programme_debit

DEBITS = ["0-0-lw8", "0-0-ew8", "0-0-rw8", "0-0-cw4", "32-0-lw8", "16-mrd24-lw8", "24-mrd16-cw4", "32-mrd32-rw8"]
CYCLES = 400000

def mesure(bussim, nom):
    with tempfile.TemporaryDirectory() as d:
        b, t = os.path.join(d, "p.bin"), os.path.join(d, "t.txt")
        open(b, "wb").write(image_debit(nom))
        subprocess.run([os.path.abspath(bussim), b, str(CYCLES), t], check=True, cwd=os.path.dirname(os.path.abspath(bussim)))   # microrom.mem, nanorom.mem
        tours = [int(l.split()[1]) for l in open(t) if l.startswith("B ") and l.split()[4] == "001002" and l.split()[5] == "w"]
    tours = tours[len(tours) // 4:]          # régime établi : voix et DSP lancés
    return (tours[-1] - tours[0]) / 2 / (len(tours) - 1), len(tours)

def kronos(prog, nom, refresh):
    v, d, m = nom.split("-")
    pas = ",".join(str(k) for k in range(1, 2 * int(d[3:]), 2)) if d.startswith("mrd") else "0"
    with tempfile.TemporaryDirectory() as dd:
        b = os.path.join(dd, "p.bin")
        open(b, "wb").write(image_debit(nom))
        r = subprocess.run([prog, b, v, pas, str(CYCLES)] + (["--refresh"] if refresh else []), check=True, capture_output=True, text=True)
    return float(r.stdout.split()[0])

def main():
    bussim, prog_k, sortie = sys.argv[1], sys.argv[2], sys.argv[3]
    lignes = ["/* Produit par tests/scsp-bus/debit.py : programmes du 68000 (chargés en 400H, compteur de tours",
              "   en 1000H) et nombre moyen de cycles du 68000 par tour (x 1000) : SCSP.sv et FX68K du cœur MiSTer",
              "   simulés (tests/scsp-bus/mister/bussim), plus les deux cycles de rafraîchissement par échantillon du",
              "   manuel (68000 et arbitre de Kronos seuls, égaux à MiSTer sans eux). Ne pas modifier à la main. */",
              "typedef struct { const char *nom; const unsigned short *prog; unsigned mots; unsigned cycles_x1000; } DebitSon;"]
    tab = []
    for k, nom in enumerate(DEBITS):
        c, n = mesure(bussim, nom)
        ck, cr = kronos(prog_k, nom, False), kronos(prog_k, nom, True)
        if abs(ck - c) > c * 0.001:   # fenêtre de mesure pas tout à fait un multiple de la période
            print(f"{nom} : KRONOS DIFFÈRE DE MISTER : {ck:.3f} contre {c:.3f}"); sys.exit(1)
        mots = programme_debit(nom)
        lignes.append(f"static const unsigned short debit_prog_{k}[] = {{" + ", ".join(f"0x{m:04X}" for m in mots) + "};")
        tab.append(f'  {{ "SON 68000 {nom.upper()}", debit_prog_{k}, {len(mots)}, {round(cr * 1000)} }},   /* MiSTer {c:.3f} ({n} tours) ; avec le rafraîchissement {cr:.3f} */')
        print(f"{nom} : MiSTer {c:.3f} cycles par tour ({n} tours), Kronos sans rafraîchissement {ck:.3f}, avec {cr:.3f}")
    lignes.append("static const DebitSon debits_son[] = {")
    lignes += tab
    lignes.append("};")
    texte = "\n".join(lignes) + "\n"
    if "--verifier" in sys.argv:
        if open(sortie).read() != texte:
            print(f"{sortie} N'EST PAS À JOUR (relancer debit.py sans --verifier)"); sys.exit(1)
        print(f"{sortie} à jour")
    else:
        open(sortie, "w").write(texte)

if __name__ == "__main__":
    main()
