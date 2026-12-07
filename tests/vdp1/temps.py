#!/usr/bin/env python3
# Calage du modèle de temps du marcheur (vdp1_exact.c) sur les durées du VDP1 de MiSTer simulé,
# commande par commande : lit les lignes « K type cycles_mister estimation grandeurs... » de
# resultats.txt (tests/vdp1/lancer.sh avec V1X_TEMPS=1), ajuste par moindres carrés pondérés
# (erreur relative) les coûts des grandeurs relevées par le marcheur (V1xEtat.stat), par type de
# commande, et écrit la table C à recopier dans vdp1_exact.c (v1x_couts).
#   temps.py <resultats.txt> [scène...]
# Le surcoût d'un point lu puis écrit (demi-transparence, ombre, MSB On) est fixé pour les sprites
# déformés, les polygones et les lignes (RMW_FIXE) : l'étage d'écriture de MiSTer y passe 5 cycles au
# lieu de 2, et l'ajustement libre le sous-estimait de 20 % sur les grandes figures (estimation de la
# part de ligne parcourue avant la sortie de la découpe) ; « D POLYGONES DEMI TRANSP » du banc
# matériel durait 17 % de trop peu. Les fichiers « scène » en plus (lignes K d'une scène) ne servent
# qu'au contrôle.
import sys
import numpy as np
COLS = [0, 2, 3, 5, 6, 7, 8, 9, 10, 12, 14]
RMW = COLS.index(12)
RMW_FIXE = {2: 3.0, 3: 3.0, 4: 3.0, 5: 3.0, 6: 3.0, 7: 3.0}
# coût d'un point écrit sans lecture, fixé là où MiSTer passe ses 2 cycles d'écriture à coup sûr
# (polygones, lignes et polylignes : pas de texture qui ralentisse)
PTS = COLS.index(8)
PTS_FIXE = {4: 2.0, 5: 2.0, 6: 2.0, 7: 2.0}
NOMS = ["commande", "table de couleurs", "Gouraud", "lignes tracées", "lignes sautées", "pas de rangée",
        "points", "anticrénelage", "motifs", "points lus-écrits", "motifs sautés"]
y, est, X, typ = [], [], [], []
for l in open(sys.argv[1]):
    c = l.split()
    if "K" not in c:
        continue
    if c.index("K") + 19 > len(c):
        continue
    i = c.index("K")
    typ.append(int(c[i + 1])); y.append(float(c[i + 2])); est.append(float(c[i + 3]))
    X.append([float(v) for v in c[i + 4:i + 20]])
y, est, X, typ = np.array(y), np.array(est), np.array(X), np.array(typ)
def lire(f):
    yy, ee, xx, tt = [], [], [], []
    for l in open(f):
        for part in l.split("K ")[1:]:
            c = part.split()
            if len(c) < 18:
                continue
            tt.append(int(c[0])); yy.append(float(c[1])); ee.append(float(c[2]))
            xx.append([float(v) for v in c[3:19]])
    return np.array(yy), np.array(ee), np.array(xx), np.array(tt)
controle = [lire(f) for f in sys.argv[2:]]
lignes = []
for t in range(8):
    m = typ == t
    if m.sum() < 20:
        lignes.append([0.0] * len(COLS)); continue
    A = X[m][:, COLS]
    w = 1 / np.maximum(y[m], 100)
    cible = y[m].copy()
    fixes = {}
    if t in RMW_FIXE: fixes[RMW] = RMW_FIXE[t]
    if t in PTS_FIXE: fixes[PTS] = PTS_FIXE[t]
    libres = [k for k in range(len(COLS)) if k not in fixes]
    for k, v in fixes.items():
        cible -= v * A[:, k]
    c2, *_ = np.linalg.lstsq(A[:, libres] * w[:, None], cible * w, rcond=None)
    coef = np.zeros(len(COLS))
    coef[libres] = c2
    for k, v in fixes.items():
        coef[k] = v
    p = A @ coef
    e = np.abs(p - y[m]) / np.maximum(y[m], 100)
    ee = np.abs(est[m] - y[m]) / np.maximum(y[m], 100)
    msg = ""
    for (cy, ce, cx, ct) in controle:
        mm = ct == t
        if mm.any():
            msg += " ; contrôle %s %%" % np.round(100 * ((cx[mm][:, COLS] @ coef) - cy[mm]) / cy[mm], 1)[:4]
    print("type %d : %5d commandes ; ajusté médian %.1f %%, 90e %.1f %% ; modèle en place médian %.1f %%, 90e %.1f %%%s" % (
        t, m.sum(), 100 * np.median(e), 100 * np.percentile(e, 90), 100 * np.median(ee), 100 * np.percentile(ee, 90), msg))
    lignes.append(list(coef))
print("/* " + ", ".join(NOMS) + " */")
print("static const float v1x_couts[8][%d] = {" % len(COLS))
for t, c in enumerate(lignes):
    print("  {" + ", ".join("%.3ff" % v for v in c) + "},   /* type %d */" % t)
print("};")
