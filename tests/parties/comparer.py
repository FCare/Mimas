#!/usr/bin/env python3
"""Compare les résultats gardés de deux binaires partie par partie (écrans seulement).

    tests/parties/comparer.py <empreinte A> <empreinte B> [partie...]

Les empreintes sont celles des binaires (tests/parties/binaires.py --empreinte <dossier>) ; les
résultats viennent de ~/.cache/kronos-campagne/resultats/<empreinte>/<partie>-<clé>/ (écrits par une
campagne qui a joué la partie en entier, par exemple tests/campagne.sh --accepter). Pour chaque partie :
nombre d'images clés dont l'écran (champ image=) diffère, première image clé en écart, et pour chaque
capture le nombre de points différents. Utile quand un changement voulu (instant d'une interruption,
durée d'un accès) décale l'état de toutes les parties : on regarde ce qui se voit.
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from campagne import RESULTATS, champs, lire_empreintes  # noqa: E402


def dossiers(empreinte):
    out = {}
    for d in sorted((RESULTATS / empreinte).iterdir()) if (RESULTATS / empreinte).is_dir() else []:
        nom = d.name.rsplit("-", 1)[0]
        out[nom] = d
    return out


def points_differents(a, b):
    from PIL import Image, ImageChops
    ia, ib = Image.open(a).convert("RGB"), Image.open(b).convert("RGB")
    if ia.size != ib.size:
        return f"tailles {ia.size} / {ib.size}"
    return sum(1 for p in ImageChops.difference(ia, ib).getdata() if p != (0, 0, 0))


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    a, b = dossiers(sys.argv[1]), dossiers(sys.argv[2])
    noms = sys.argv[3:] or sorted(set(a) & set(b))
    for nom in noms:
        if nom not in a or nom not in b:
            print(f"{nom} : absent de {'A' if nom not in a else 'B'}")
            continue
        ca, _ = lire_empreintes(a[nom] / "empreintes.txt")
        cb, _ = lire_empreintes(b[nom] / "empreintes.txt")
        cles = sorted(set(ca) & set(cb))
        ecarts = [k for k in cles if champs(ca[k]).get("image") != champs(cb[k]).get("image")]
        caps = []
        for pa in sorted(a[nom].glob("capture.*.png"), key=lambda p: int(p.stem.split(".")[1])):
            pb = b[nom] / pa.name
            if pb.exists():
                caps.append(f"{pa.stem.split('.')[1]}:{points_differents(pa, pb)}")
        premier = ecarts[0] if ecarts else "-"
        print(f"{nom} : écrans en écart {len(ecarts)}/{len(cles)} images clés (première : {premier}) ; "
              f"captures (image:points différents) {' '.join(caps)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
