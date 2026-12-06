#!/usr/bin/env python3
"""Compare les résultats d'une passe à la référence enregistrée, ou enregistre la référence.

Une ligne de référence dont la dernière colonne vaut « ~ » est instable : Kronos n'y donne pas deux
fois le même résultat (voir ECARTS.md, « Scènes instables », et le relevé du FRT). On n'y compare
que le statut, pas la dernière valeur ; à l'enregistrement, ce marqueur est gardé. Avec « ~* », même le
statut n'est pas comparé (verdict qui change d'un lancement à l'autre, comme les minuteries du SCSP).

  reference.py comparer <obtenu.tsv> <reference.tsv>     code 0 identique, 1 différent
  reference.py enregistrer <obtenu.tsv> <reference.tsv>
"""
import sys


def lignes(chemin):
    try:
        return open(chemin, encoding="utf-8").read().splitlines()
    except FileNotFoundError:
        return []


def cle(ligne):
    """Ce qui désigne la vérification : nom et référence (et section) ; pour une scène, sans son
    numéro, qui bouge quand on en ajoute. Ni le statut ni les valeurs."""
    t = ligne.split("\t")
    return "\t".join(t[1:3] if t[0].startswith("scène ") else t[0:3])


def instable(ligne, libre=False):
    if libre:
        t = ligne.split("\t")
        t[3] = "*"
        return "\t".join(t[:-1]) + "\t~*"
    return ligne.rsplit("\t", 1)[0] + "\t~"


def main():
    action, obtenu, reference = sys.argv[1:4]
    obt, ref = lignes(obtenu), lignes(reference)
    instables = {cle(l) for l in ref if l.endswith("\t~")}
    libres = {cle(l) for l in ref if l.endswith("\t~*")}
    if action == "enregistrer":
        with open(reference, "w", encoding="utf-8") as f:
            for l in obt:
                f.write((instable(l, True) if cle(l) in libres else instable(l) if cle(l) in instables else l) + "\n")
        return 0
    vue = [instable(l, True) if cle(l) in libres else instable(l) if cle(l) in instables else l for l in obt]
    if vue == ref:
        return 0
    import difflib
    for d in difflib.unified_diff(ref, vue, lineterm="", n=0):
        if d[:1] in "<>+-" and not d.startswith(("+++", "---")):
            print(("< " if d[0] == "-" else "> ") + d[1:])
    return 1


sys.exit(main())
