#!/usr/bin/env python3
# Calage du modèle de temps du marcheur (vdp1_exact.c) sur les durées du VDP1 de MiSTer simulé,
# commande par commande : lit les lignes « K type cycles_mister estimation grandeurs... » de
# resultats.txt (tests/vdp1/lancer.sh avec V1X_TEMPS=1), ajuste par moindres carrés pondérés
# (erreur relative) les coûts des grandeurs relevées par le marcheur (V1xEtat.stat), par type de
# commande, et écrit la table C à recopier dans vdp1_exact.c (v1x_couts).
#   temps.py <resultats.txt>
import sys
import numpy as np
COLS = [0, 2, 3, 5, 6, 7, 8, 9, 10, 12, 14]
NOMS = ["commande", "table de couleurs", "Gouraud", "lignes tracées", "lignes sautées", "pas de rangée",
        "points", "anticrénelage", "motifs", "points lus-écrits", "motifs sautés"]
y, est, X, typ = [], [], [], []
for l in open(sys.argv[1]):
    c = l.split()
    if "K" not in c:
        continue
    i = c.index("K")
    typ.append(int(c[i + 1])); y.append(float(c[i + 2])); est.append(float(c[i + 3]))
    X.append([float(v) for v in c[i + 4:i + 20]])
y, est, X, typ = np.array(y), np.array(est), np.array(X), np.array(typ)
lignes = []
for t in range(8):
    m = typ == t
    if m.sum() < 20:
        lignes.append([0.0] * len(COLS)); continue
    A = X[m][:, COLS]
    w = 1 / np.maximum(y[m], 100)
    coef, *_ = np.linalg.lstsq(A * w[:, None], y[m] * w, rcond=None)
    p = A @ coef
    e = np.abs(p - y[m]) / np.maximum(y[m], 100)
    ee = np.abs(est[m] - y[m]) / np.maximum(y[m], 100)
    print("type %d : %5d commandes ; ajusté médian %.1f %%, 90e %.1f %% ; modèle en place médian %.1f %%, 90e %.1f %%" % (
        t, m.sum(), 100 * np.median(e), 100 * np.percentile(e, 90), 100 * np.median(ee), 100 * np.percentile(ee, 90)))
    lignes.append(list(coef))
print("/* " + ", ".join(NOMS) + " */")
print("static const float v1x_couts[8][%d] = {" % len(COLS))
for t, c in enumerate(lignes):
    print("  {" + ", ".join("%.3ff" % v for v in c) + "},   /* type %d */" % t)
print("};")
