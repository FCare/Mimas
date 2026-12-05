#!/usr/bin/env python3
"""Compare les résultats d'une passe à la référence enregistrée, ou enregistre la référence.

Une ligne de référence dont la dernière colonne vaut « ~ » est instable : Kronos n'y rend pas deux
fois la même image (voir ECARTS.md, « Scènes instables »). On n'y compare que le statut, pas le
nombre de points en écart ; à l'enregistrement, ce marqueur est gardé.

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
    return ligne.rsplit("\t", 1)[0]


def main():
    action, obtenu, reference = sys.argv[1:4]
    obt, ref = lignes(obtenu), lignes(reference)
    instables = {cle(l) for l in ref if l.endswith("\t~")}
    if action == "enregistrer":
        with open(reference, "w", encoding="utf-8") as f:
            for l in obt:
                f.write((cle(l) + "\t~" if cle(l) in instables else l) + "\n")
        return 0
    vue = [cle(l) + "\t~" if cle(l) in instables else l for l in obt]
    if vue == ref:
        return 0
    import difflib
    for d in difflib.unified_diff(ref, vue, lineterm="", n=0):
        if d[:1] in "<>+-" and not d.startswith(("+++", "---")):
            print(("< " if d[0] == "-" else "> ") + d[1:])
    return 1


sys.exit(main())
