#!/usr/bin/env python3
"""Parties de départ par appuis programmés (en attendant des parties jouées par Francois).

    tests/parties/programmer.py            réécrit partie.txt des jeux ci-dessous (pas les attendus)

Chaque partie part de l'allumage (horloge fixée) : Start toutes les 300 images pour passer le BIOS,
les logos et l'écran titre, A et C pour valider les menus, puis une séquence fixe qui fait bouger le
jeu (directions tenues tour à tour, A, B et C tapés ; dans les jeux de course, B tenu et volant).
Le format écrit est celui de frontend/host/partie.h.
"""
from pathlib import Path

ICI = Path(__file__).resolve().parent

JEUX = {
    "nights": "NiGHTS into Dreams. (USA, Brazil)",
    "daytona": "Daytona USA (USA)",
    "guardian-heroes": "Guardian Heroes (USA)",
    "virtua-fighter-2": "Virtua Fighter 2 (USA)",
    "sega-rally": "Sega Rally Championship (USA)",
    "virtual-hydlide": "Virtual Hydlide (USA) (P5H)",
    "alone-in-the-dark": "Alone in the Dark - One-Eyed Jack's Revenge (USA)",
    "3d-baseball": "3D Baseball (USA)",
}
IMAGES = 6000


COURSE = {"daytona", "sega-rally"}
# Jeux où A et C sans Start font revenir au titre : Start toutes les 600 images et le mélange dès 1800
# (NiGHTS arrive ainsi en jeu, 3D Baseball au menu des parties).
START_LONG = {"nights", "3d-baseball"}


def boutons(nom, f):
    """Boutons tenus à l'image f (comptée à partir de 1)."""
    b = set()
    if f < 1800:   # BIOS, logos, écran titre : Start toutes les 300 images
        if f >= 300 and f % 300 < 4:
            b.add("start")
        return b
    t = f - 1800
    if nom in START_LONG:
        if t % 600 < 4:
            b.add("start")
    elif f < 3000:   # menus : A et C pour valider, sans direction ni Start (pause en jeu)
        if t % 30 < 4:
            b.add("a" if (t // 30) % 2 else "c")
        return b
    t = f - (1800 if nom in START_LONG else 3000)
    if nom in COURSE:   # accélérateur tenu, volant de part et d'autre
        b.add("b")
        b.add(("gauche", "droite")[(t // 120) % 2])
        return b
    b.add(("droite", "haut", "gauche", "bas")[(t // 90) % 4])
    if t % 20 < 4:
        b.add("a")
    if t % 45 < 4:
        b.add("b")
    if t % 70 < 4:
        b.add("c")
    return b


ORDRE = ["a", "b", "c", "x", "y", "z", "l", "r", "start", "haut", "bas", "gauche", "droite"]


def ecrire(nom, disque):
    lignes = ["# partie Kronos 1 (format : frontend/host/partie.h)",
              "# partie de départ par appuis programmés : tests/parties/programmer.py",
              f"disque {disque}", "depart allumage", "rtc 915148800", "port 0 pad", "port 1 pad",
              f"images {IMAGES}", "cle 60", "capture 900 1800 3000 4500 6000", "appuis"]
    avant = None
    for f in range(1, IMAGES + 1):
        b = boutons(nom, f)
        if b != avant:
            lignes.append(f"{f} 0 {'+'.join(x for x in ORDRE if x in b) or '-'}")
            avant = b
    d = ICI / nom
    d.mkdir(exist_ok=True)
    (d / "partie.txt").write_text("\n".join(lignes) + "\n")


if __name__ == "__main__":
    for nom, disque in JEUX.items():
        ecrire(nom, disque)
        print(ICI / nom / "partie.txt")
