#!/usr/bin/env python3
"""Relève les issues ouvertes de FCare/Kronos (lecture seule, gh) et les compare à catalogue.tsv.

  tests/issues/lister.py

Écrit ~/.cache/kronos-issues/issues.json et affiche les issues ouvertes absentes du catalogue (à classer
à la main) et celles du catalogue qui ne sont plus ouvertes. Ne commente, ne ferme et ne modifie rien.
"""
import json
import subprocess
from pathlib import Path

ICI = Path(__file__).resolve().parent
CACHE = Path.home() / ".cache/kronos-issues"


def main():
    CACHE.mkdir(parents=True, exist_ok=True)
    brut = subprocess.run(["gh", "issue", "list", "-R", "FCare/Kronos", "--state", "open", "--limit", "2000",
                           "--json", "number,title,body,labels,createdAt,comments"],
                          check=True, capture_output=True, text=True).stdout
    (CACHE / "issues.json").write_text(brut)
    ouvertes = {i["number"]: i["title"] for i in json.loads(brut)}
    catalogue = set()
    for ligne in (ICI / "catalogue.tsv").read_text().splitlines():
        if ligne and not ligne.startswith("#"):
            catalogue.add(int(ligne.split("\t")[0]))
    print(f"{len(ouvertes)} issues ouvertes, {len(catalogue)} au catalogue")
    for n in sorted(set(ouvertes) - catalogue):
        print(f"  à classer : #{n} {ouvertes[n]}")
    for n in sorted(catalogue - set(ouvertes)):
        print(f"  plus ouverte : #{n}")


if __name__ == "__main__":
    main()
