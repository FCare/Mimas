#!/usr/bin/env python3
# Durée d'une commande du VDP1 sans puis avec Gouraud : modèle de Mimas (v1x_commande) contre le VDP1
# de MiSTer simulé, pour chaque primitive, trois tailles et les trois calculs de couleur que le Gouraud
# accompagne. Vérifie que le surcoût du Gouraud est celui de MiSTer à 2 cycles du VDP1 près pour
# les lignes et polylignes, et pour tous les quadrilatères un tiers de la durée du polygone sans texture de
# même forme, sans Gouraud ni lecture du tampon, à 10 % près (mesure de Sega, DevelopMental, avril 1996 ;
# décisions de Francois). Vérifie aussi que la
# durée d'une figure de 8 points de côté est juste à 15 % près : c'est là que pèse la part fixe de
# la commande.
#   tests/vdp1/durees.py        (15 s ; après tests/vdp1/lancer.sh, qui construit vdp1ref)
# Durées en cycles du VDP1 (deux cycles de l'horloge du système, l'unité du journal de vdp1ref).
import os, struct, subprocess, sys, tempfile
ici = os.path.dirname(os.path.abspath(__file__))
depot = os.path.dirname(os.path.dirname(ici))
sortie = os.environ.get("SORTIE", os.path.expanduser("~/.cache/mimas-vdp1-banc"))
vdp1ref = os.path.join(sortie, "mister", "vdp1ref")
NOMS = {4: "polygone", 0: "sprite normal", 1: "sprite agrandi", 2: "sprite déformé", 5: "polyligne", 6: "ligne"}


def etat(cmds):
    e = bytearray(0xC2000)
    e[0:4] = b"KBV1"
    e[7] = 3
    def mot(a, v): e[0x2000 + a:0x2002 + a] = struct.pack(">H", v & 0xFFFF)
    for a in range(0x10000, 0x30000, 2): mot(a, 0x9234)
    for i, g in enumerate((0xC210, 0x801F, 0x83E0, 0xFC00)): mot(0x30000 + 2 * i, g)
    for n, d in enumerate([{0: 9, 10: 319, 11: 223}, {0: 10}] + cmds + [{0: 0x8000}]):
        for k, v in d.items(): mot(n * 32 + 2 * k, v)
    return bytes(e)


def commande(t, n, ccb):
    x = y = 8
    m = n - 1
    d = {0: t, 2: 0xC0 | (0x28 if t < 4 else 0) | ccb, 3: 0x9234, 4: 0x10000 // 8, 6: x, 7: y, 14: 0x30000 // 8}
    if t < 4: d[5] = ((n // 8) << 8) | n
    if t == 1: d.update({10: x + m, 11: y + m})
    elif t == 6: d.update({8: x + m, 9: y})
    elif t: d.update({8: x + m, 9: y, 10: x + m, 11: y + m, 12: x, 13: y + m})
    return d


faux = 0
polygone = {}                    # durée du polygone sans texture ni Gouraud, par côté
with tempfile.TemporaryDirectory() as tmp:
    v = os.path.join(depot, "yabause/src/sys/vdp1")
    comp, fe, fj = (os.path.join(tmp, f) for f in ("compare", "e.kbv1", "journal"))
    subprocess.run(["gcc", "-O2", "-I" + v + "/include", "-o", comp, ici + "/compare.c", v + "/src/vdp1_exact.c"], check=True)
    print("%-15s %4s %4s | %21s | %21s |" % ("primitive", "côté", "CCB", "MiSTer sans  Gouraud", "Mimas sans  Gouraud"))
    for t in NOMS:
        for n in (8, 16, 64):
            for ccb in (0, 2, 3):
                # deux fois la paire : la première commande suit une découpe, on lit la seconde
                open(fe, "wb").write(etat([commande(t, n, q) for q in (ccb, ccb | 4) * 2]))
                subprocess.run([vdp1ref, fe, "/dev/null"], env={**os.environ, "VDP1REF_JOURNAL": fj},
                               stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=300, check=True)
                r = subprocess.run([comp, fe, fj], env={**os.environ, "V1X_TEMPS": "1"}, capture_output=True, text=True).stdout
                k = [[int(c) for c in p.split()[:3]] for p in r.split("K ")[1:]]
                k = [c for c in k if c[0] == t]
                if not r.startswith("OK") or len(k) != 4: sys.exit("tracé en écart : " + r[:200])
                (_, ms, es), (_, mg, eg) = k[2:]
                if t == 4 and ccb == 0: polygone[n] = ms
                surcout = polygone[n] / 3 if t <= 4 else mg - ms
                marge = 0.1 * surcout if t <= 4 else 4
                bon = abs((eg - es) - surcout) <= marge and (n > 8 or abs(es - ms) <= 0.15 * ms)
                faux += not bon
                print("%-15s %4d %4d | %6.0f %6.0f (%+4.0f) | %6.0f %6.0f (%+4.0f) | %s" % (
                    NOMS[t], n, ccb, ms / 2, mg / 2, (mg - ms) / 2, es / 2, eg / 2, (eg - es) / 2, "" if bon else "ECART"))
print("%d écart(s)" % faux)
sys.exit(faux != 0)
