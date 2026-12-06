#!/usr/bin/env python3
"""Confronte le rendu oracle aux deux modèles du banc matériel sur des états de scène (KBE1).

   scenes.py <dossier des outils> <état ou dossier d'états>... [--detail N] [--jobs J]

Le dossier des outils contient `scene` (oracle, construit par lancer.sh), `vdp2ref` (modèle du
manuel) et, si possible, `vdp2sim` (VDP2 du cœur MiSTer simulé, référence prioritaire). Pour chaque
état : oracle contre vdp2sim (s'il existe), oracle contre vdp2ref (s'il accepte l'état ; il refuse
ce qu'il ne modélise pas). Les images des modèles sont mises en cache comme dans
tests/materiel/outils/rapport.py (~/.cache/kronos-banc-attendus), pour ne pas relancer la simulation.
Sortie : une ligne par état en écart, puis le décompte. Code de retour 0 si aucun écart contre la
référence prioritaire disponible.
"""
import concurrent.futures
import glob
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "materiel", "outils"))
from rapport import lance_modele, lire_ppm  # noqa: E402


def compare(a, b):
    """(points en écart, premier (x, y), couleurs) entre deux images PPM de même taille."""
    la, ha, pa = lire_ppm(a)
    lb, hb, pb = lire_ppm(b)
    if (la, ha) != (lb, hb):
        return -1, None
    n, premier = 0, None
    for i in range(0, len(pa), 3):
        if pa[i:i + 3] != pb[i:i + 3]:
            if premier is None:
                premier = ((i // 3) % la, (i // 3) // la, pa[i:i + 3].hex(), pb[i:i + 3].hex())
            n += 1
    return n, premier


def une(outils, etat):
    import subprocess
    base = etat[:-5] if etat.endswith(".etat") else etat
    o = base + ".oracle.ppm"
    m = subprocess.run([os.path.join(outils, "scene"), etat, o], capture_output=True, text=True)
    if m.returncode != 0:
        return etat, "oracle : " + (m.stderr.strip() or "échec"), None, None
    res = {}
    for nom in ("vdp2sim", "vdp2ref"):
        prog = os.path.join(outils, nom)
        if not os.path.exists(prog):
            continue
        sortie = base + "." + nom + ".ppm"
        code, _, err = lance_modele(prog, etat, sortie)
        if code != 0:
            res[nom] = ("refus", err.strip().splitlines()[-1] if err.strip() else "")
            continue
        res[nom] = compare(o, sortie)
    return etat, None, res.get("vdp2sim"), res.get("vdp2ref")


def main():
    args = sys.argv[1:]
    jobs = 6
    if "--jobs" in args:
        i = args.index("--jobs"); jobs = int(args[i + 1]); del args[i:i + 2]
    outils, cibles = args[0], args[1:]
    etats = []
    for c in cibles:
        etats += sorted(glob.glob(os.path.join(c, "*.etat"))) if os.path.isdir(c) else [c]
    stats = {"sim_ok": 0, "sim_ecart": 0, "ref_ok": 0, "ref_ecart": 0, "ref_refus": 0, "oracle_refus": 0}
    lignes = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as ex:
        for etat, err, sim, ref in ex.map(lambda e: une(outils, e), etats):
            nom = os.path.basename(etat)
            if err:
                stats["oracle_refus"] += 1
                lignes.append("%s : %s" % (nom, err))
                continue
            d = []
            if sim is not None:
                if sim[0] == "refus": d.append("MiSTer simulé : échec (%s)" % sim[1])
                elif sim[0] == 0: stats["sim_ok"] += 1
                else:
                    stats["sim_ecart"] += 1
                    d.append("MiSTer : %d points (premier %s)" % (sim[0], sim[1]))
            if ref is not None:
                if ref[0] == "refus": stats["ref_refus"] += 1
                elif ref[0] == 0: stats["ref_ok"] += 1
                else:
                    stats["ref_ecart"] += 1
                    d.append("vdp2ref : %d points (premier %s)" % (ref[0], ref[1]))
            if d:
                lignes.append("%s : %s" % (nom, " ; ".join(d)))
    for l in lignes:
        print(l)
    print("%d états : contre MiSTer simulé %d identiques, %d en écart ; contre vdp2ref %d identiques, %d en écart, %d refusés ; oracle %d refusés"
          % (len(etats), stats["sim_ok"], stats["sim_ecart"], stats["ref_ok"], stats["ref_ecart"], stats["ref_refus"], stats["oracle_refus"]))
    return 1 if stats["sim_ecart"] else 0


if __name__ == "__main__":
    sys.exit(main())
