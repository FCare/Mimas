#!/usr/bin/env python3
"""Lit le bloc de résultats du banc matériel (fichier .bin écrit par kronos-run --banc).

  rapport.py <bloc.bin> [--tsv fichier] [--releves]

Affiche les vérifications par section, puis les écarts. --tsv écrit une ligne par
vérification (section, nom, référence doc, statut, attendu, obtenu), pour la comparaison
à la référence enregistrée. --releves affiche, pour les écarts de zone du tampon d'image,
la zone attendue et la zone obtenue.
Le format du bloc est décrit dans tests/materiel/rom/banc.h.
"""
import struct
import sys

STATUTS = {1: "conforme", 2: "ECART", 3: "relevé"}
ZL, ZH = 32, 24


def chaine(b):
    return b.split(b"\0")[0].decode("ascii", "replace")


def lire(chemin):
    d = open(chemin, "rb").read()
    magie, etat, n, _scene, n_releves = struct.unpack(">4sIIII", d[:20])
    if magie != b"KBM1":
        sys.exit("bloc de résultats absent (le programme de test n'a pas démarré)")
    entrees = []
    for i in range(n):
        e = d[0x40 + i * 64: 0x40 + (i + 1) * 64]
        nom, ref, attendu, obtenu, aux0, aux1, statut, drapeaux, section = struct.unpack(">28s12sIIIIBBH", e[:60])
        entrees.append(dict(i=i, nom=chaine(nom), ref=chaine(ref), attendu=attendu, obtenu=obtenu, aux0=aux0,
                            aux1=aux1, statut=statut, provisoire=bool(drapeaux & 1), section=section))
    releves = {}
    taille = 8 + 4 * ZL * ZH
    for i in range(n_releves):
        r = d[0x10000 + i * taille: 0x10000 + (i + 1) * taille]
        entree, origine = struct.unpack(">II", r[:8])
        mots = struct.unpack(">%dH" % (2 * ZL * ZH), r[8:])
        releves[entree] = (origine >> 16, origine & 0xFFFF, mots[:ZL * ZH], mots[ZL * ZH:])
    return etat, entrees, releves


def grille(mots, autres):
    """Une lettre par valeur distincte ; '.' pour la valeur la plus fréquente (le fond)."""
    lignes = []
    for y in range(ZH):
        l = ""
        for x in range(ZL):
            v = mots[y * ZL + x]
            l += ("%04X" % v)[0] if v != autres[y * ZL + x] else ("." if v == mots[0] else "#")
        lignes.append(l)
    return lignes


def main():
    args = sys.argv[1:]
    if not args:
        sys.exit(__doc__)
    etat, entrees, releves = lire(args[0])
    tsv = args[args.index("--tsv") + 1] if "--tsv" in args else None
    section = None
    ecarts = [e for e in entrees if e["statut"] == 2]
    for e in entrees:
        if e["section"] != section:
            section = e["section"]
            print("\n== section %d ==" % section)
        note = " (provisoire)" if e["provisoire"] else ""
        if e["statut"] == 2:
            detail = "attendu %X, obtenu %X" % (e["attendu"], e["obtenu"])
            if e["i"] in releves or e["aux1"]:
                detail = "%d points en écart ; premier en (%d,%d) : attendu %04X, obtenu %04X" % (
                    e["obtenu"], e["aux0"] >> 16, e["aux0"] & 0xFFFF, e["aux1"] >> 16, e["aux1"] & 0xFFFF)
            print("  ECART     %-28s [%s] %s%s" % (e["nom"], e["ref"], detail, note))
        elif e["statut"] == 3:
            print("  relevé    %-28s [%s] %X" % (e["nom"], e["ref"], e["obtenu"]))
        else:
            print("  conforme  %-28s [%s]%s" % (e["nom"], e["ref"], note))
    if "--releves" in args:
        for e in ecarts:
            if e["i"] in releves:
                zx, zy, att, obt = releves[e["i"]]
                print("\n%s : zone en (%d,%d). '.' et '#' : points identiques (fond, autre) ; sinon premier"
                      " chiffre hexadécimal de la valeur.\n%-34s%s" % (e["nom"], zx, zy, "attendu", "obtenu"))
                for a, o in zip(grille(att, obt), grille(obt, att)):
                    print(a + "  " + o)
    n = sum(1 for e in entrees if e["statut"] in (1, 2))
    print("\n%d vérifications, %d conformes, %d écarts%s" % (
        n, n - len(ecarts), len(ecarts), "" if etat == 1 else " ; LE PROGRAMME N'A PAS TERMINÉ"))
    if tsv:
        with open(tsv, "w") as f:
            for e in entrees:
                f.write("%d\t%s\t%s\t%s\t%X\t%X\n" % (e["section"], e["nom"], e["ref"], STATUTS[e["statut"]], e["attendu"], e["obtenu"]))
    return 0 if etat == 1 else 3


if __name__ == "__main__":
    sys.exit(main())
