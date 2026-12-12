#!/usr/bin/env python3
"""Lit une mémoire de sauvegarde Saturn telle que Kronos l'écrit sur disque.

Fichiers : mémoire interne (<jeu>.ram, 32 Ko, blocs de 64 octets), cartouches (<jeu>-ext512K.ram ...,
blocs de 512 octets pour 512 Ko, 1024 au-delà), format Beetle (.bkr, .bcr). Kronos range un octet
de données par octet du fichier (les octets impairs du bus, sans les octets pairs relus FFH).

Disposition (celle de la bibliothèque de sauvegarde du BIOS, comme bios.c de Kronos et bup.c de
libyaul) : blocs 0 et 1 réservés, l'en-tête « BackUpRam Format » répété dans le bloc 0 ; un fichier
commence par un bloc dont le premier mot vaut 80000000H, suivi du nom (11 octets + 0), de la langue
(1), du commentaire (10), de la date (4, minutes depuis 1980), de la taille (4), de la table des blocs
suivants (mots de 16 bits finis par 0), puis des données ; les blocs suivants commencent par un mot nul.
Un fichier supprimé garde son bloc de tête, premier mot à 0.

  outils/bup.py liste <fichier>...         fichiers présents (et supprimés avec --tout)
  outils/bup.py extraire <fichier> <nom> <sortie>   données d'un fichier
  outils/bup.py diff <fichier A> <fichier B>        fichiers ajoutés, retirés ou changés
"""
import datetime
import struct
import sys

ENTETE = b"BackUpRam Format"


def taille_bloc(n):
    if n <= 0x8000:
        return 64
    if n <= 0x80000:
        return 512
    return 1024


def lire(chemin):
    d = open(chemin, "rb").read()
    bs = taille_bloc(len(d))
    formate = d[:16] == ENTETE
    fichiers = []
    for b in range(2, len(d) // bs):
        o = b * bs
        tete = struct.unpack(">I", d[o:o + 4])[0]
        nom = d[o + 4:o + 15]
        if nom[:1] in (b"\0", b"\xff") or tete not in (0x80000000, 0):
            continue
        if tete == 0 and not all(32 <= c < 127 or c == 0 for c in nom):
            continue
        langue = d[o + 15]
        commentaire = d[o + 16:o + 26]
        date, taille = struct.unpack(">II", d[o + 26:o + 34])
        if tete == 0 and (taille == 0 or taille > len(d)):
            continue
        # table des blocs suivants : mots de 16 bits finis par 0, à partir de o + 34 ; elle peut
        # déborder sur les blocs suivants (qu'elle désigne elle-même), dont on saute le premier mot nul
        flux = bytearray(d[o + 34:o + bs])
        table, k = [], 0
        while len(table) <= len(d) // bs:
            if 2 * len(table) + 2 > len(flux):
                if k >= len(table) or (table[k] + 1) * bs > len(d):
                    break
                flux += d[table[k] * bs + 4:(table[k] + 1) * bs]
                k += 1
                continue
            v = struct.unpack(">H", flux[2 * len(table):2 * len(table) + 2])[0]
            if v == 0:
                break
            table.append(v)
        # données : après la table dans le flux reconstruit (bloc de tête puis blocs suivants)
        flux = bytearray(d[o + 34:o + bs])
        for nb in table:
            if nb * bs + bs <= len(d):
                flux += d[nb * bs + 4:nb * bs + bs]
        debut = 2 * (len(table) + 1)
        donnees = bytes(flux[debut:debut + taille])
        fichiers.append({
            "nom": nom.rstrip(b"\0").decode("latin-1"),
            "actif": tete == 0x80000000,
            "langue": langue,
            "commentaire": commentaire.rstrip(b"\0").decode("shift_jis", "replace"),
            "date": date,
            "taille": taille,
            "blocs": [b] + table,
            "donnees": donnees,
        })
    return {"taille": len(d), "bloc": bs, "formate": formate, "fichiers": fichiers}


def date_texte(minutes):
    try:
        return (datetime.datetime(1980, 1, 1) + datetime.timedelta(minutes=minutes)).strftime("%Y-%m-%d %H:%M")
    except OverflowError:
        return "?"


def liste(chemins, tout):
    for c in chemins:
        m = lire(c)
        actifs = [f for f in m["fichiers"] if f["actif"]]
        print(f"{c} : {m['taille']} octets, blocs de {m['bloc']}, {'formatée' if m['formate'] else 'NON FORMATÉE'}, "
              f"{len(actifs)} fichier(s)")
        for f in m["fichiers"]:
            if not f["actif"] and not tout:
                continue
            print(f"  {'  ' if f['actif'] else 'S '}{f['nom']:<11} {f['taille']:>7} o  {len(f['blocs']):>4} blocs  "
                  f"{date_texte(f['date'])}  « {f['commentaire']} »")


def main():
    a = sys.argv[1:]
    if not a or a[0] in ("-h", "--help"):
        print(__doc__)
        return 0
    if a[0] == "liste":
        tout = "--tout" in a
        liste([x for x in a[1:] if x != "--tout"], tout)
    elif a[0] == "extraire":
        for f in lire(a[1])["fichiers"]:
            if f["actif"] and f["nom"] == a[2]:
                open(a[3], "wb").write(f["donnees"])
                return 0
        print("fichier absent", file=sys.stderr)
        return 1
    elif a[0] == "diff":
        fa = {f["nom"]: f for f in lire(a[1])["fichiers"] if f["actif"]}
        fb = {f["nom"]: f for f in lire(a[2])["fichiers"] if f["actif"]}
        for n in sorted(set(fa) | set(fb)):
            if n not in fb:
                print(f"- {n}")
            elif n not in fa:
                print(f"+ {n} ({fb[n]['taille']} o)")
            elif fa[n]["donnees"] != fb[n]["donnees"]:
                print(f"~ {n}")
    else:
        print(__doc__)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
