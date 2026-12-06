#!/usr/bin/env python3
"""Outil de diagnostic des sauvegardes d'état de Kronos (docs/SAVESTATE.md).

  outils/kss.py info <fichier>                 en-tête et table des sections
  outils/kss.py extraire <fichier> <dossier>   une charge utile décompressée par section
  outils/kss.py diff <a> <b>                   sections qui diffèrent, avec les plages d'octets

Ne dépend pas de l'émulateur : sert à savoir quel commit a écrit un fichier et quelle
partie de l'état diffère entre deux sauvegardes.
"""
import struct
import sys
import zlib

MAGIC = b"KRONOSST"


def lire(chemin):
    d = open(chemin, "rb").read()
    if d[:8] != MAGIC:
        sys.exit(f"{chemin} : ce n'est pas une sauvegarde d'état Kronos")
    version, taille_entete = struct.unpack_from("<II", d, 8)
    if version != 1:
        sys.exit(f"{chemin} : format version {version}, cet outil lit la version 1")
    if zlib.crc32(d[:156]) != struct.unpack_from("<I", d, 156)[0]:
        sys.exit(f"{chemin} : somme de contrôle de l'en-tête fausse")
    e = {
        "format": version,
        "commit": d[16:36].hex(),
        "sale": d[36],
        "sh2": d[37],
        "pal": d[38],
        "abi": d[39],
        "diff": struct.unpack_from("<Q", d, 40)[0],
        "date": struct.unpack_from("<I", d, 48)[0],
        "jeu": d[52:64].rstrip(b"\0").decode("ascii", "replace"),
        "version_jeu": d[64:72].rstrip(b"\0").decode("ascii", "replace"),
        "crc_jeu": struct.unpack_from("<I", d, 72)[0],
        "crc_bios": struct.unpack_from("<I", d, 76)[0],
        "image": struct.unpack_from("<I", d, 80)[0],
        "sections": struct.unpack_from("<I", d, 84)[0],
        "cycles": struct.unpack_from("<Q", d, 88)[0],
        "branche": d[116:148].rstrip(b"\0").decode("ascii", "replace"),
        "empreinte": struct.unpack_from("<I", d, 112)[0],
    }
    pos = taille_entete
    sections = []
    for _ in range(e["sections"]):
        nom = d[pos:pos + 4].decode("ascii", "replace")
        ver, drapeaux, _r, stocke, brut, crc = struct.unpack_from("<HBBIII", d, pos + 4)
        charge = d[pos + 20:pos + 20 + stocke]
        if drapeaux & 1:
            charge = zlib.decompress(charge)
        if len(charge) != brut or zlib.crc32(charge) != crc:
            sys.exit(f"{chemin} : section {nom} abîmée")
        sections.append((nom, ver, drapeaux, stocke, charge))
        pos += 20 + stocke
    if d[pos:pos + 4] != b"KSSE" or zlib.crc32(d[:pos]) != struct.unpack_from("<I", d, pos + 4)[0]:
        sys.exit(f"{chemin} : somme de contrôle globale fausse")
    return e, sections


def lire_brut(chemin):
    """Rend (en-tête brut, sections) : pour réécrire un fichier (outils/yss2kss.py)."""
    e, sections = lire(chemin)
    d = open(chemin, "rb").read(160)
    return d, sections


# Sections hors de l'empreinte de l'état (affichage) : voir la table des unités de savestate.c
HORS_EMPREINTE = ("AFFI",)


def ecrire(entete, sections, reserve=b""):
    """Fichier .kss à partir d'un en-tête modèle et de (nom, version, charge brute)."""
    corps = bytearray()
    empreinte = 0
    for nom, ver, charge in sections:
        crc = zlib.crc32(charge)
        z = zlib.compress(charge, 6)
        drapeaux = 0
        stocke = charge
        if len(charge) > 64 and len(z) < len(charge):
            drapeaux, stocke = 1, z
        corps += nom.encode("ascii") + struct.pack("<HBBIII", ver, drapeaux, 0, len(stocke), len(charge), crc) + stocke
        if nom not in HORS_EMPREINTE:
            empreinte = zlib.crc32(nom.encode("ascii") + struct.pack("<I", crc), empreinte)
    h = bytearray(entete[:160])
    struct.pack_into("<I", h, 84, len(sections))
    struct.pack_into("<I", h, 108, 160 + len(corps) + 8)
    struct.pack_into("<I", h, 112, empreinte)
    h[148:156] = (reserve + bytes(8))[:8]
    struct.pack_into("<I", h, 156, zlib.crc32(bytes(h[:156])))
    out = bytes(h) + bytes(corps)
    return out + b"KSSE" + struct.pack("<I", zlib.crc32(out))


def info(chemin):
    e, sections = lire(chemin)
    print(f"format   : version {e['format']}")
    print(f"commit   : {e['commit']}" + (f" (arbre sale, modifications {e['diff']:016x})" if e["sale"] else ""))
    print(f"branche  : {e['branche']}")
    print(f"jeu      : {e['jeu']} {e['version_jeu']} (CRC {e['crc_jeu']:08X}), BIOS CRC {e['crc_bios']:08X}")
    print(f"SH-2     : {('interpréteur', 'recompilateur', 'interpréteur de débogage')[e['sh2']] if e['sh2'] < 3 else '?'}")
    print(f"instant  : image {e['image']}, cycle maître {e['cycles']}")
    print(f"empreinte: {e['empreinte']:08X}")
    for nom, ver, drapeaux, stocke, charge in sections:
        print(f"  {nom} v{ver:<2} {stocke:8d} octets ({len(charge):8d} décompressés)")
    print(f"pour reproduire : git checkout {e['commit']}" + ("  (puis réappliquer les modifications non commitées : arbre sale)" if e["sale"] else ""))


def extraire(chemin, dossier):
    import os
    os.makedirs(dossier, exist_ok=True)
    for nom, _ver, _dr, _st, charge in lire(chemin)[1]:
        open(os.path.join(dossier, nom.strip() + ".bin"), "wb").write(charge)


def diff(a, b):
    sa = {s[0]: s[4] for s in lire(a)[1]}
    sb = {s[0]: s[4] for s in lire(b)[1]}
    identique = True
    for nom in sorted(set(sa) | set(sb)):
        x, y = sa.get(nom), sb.get(nom)
        if x == y:
            continue
        identique = False
        if x is None or y is None:
            print(f"{nom} : absente d'un des deux fichiers")
            continue
        if len(x) != len(y):
            print(f"{nom} : tailles {len(x)} et {len(y)}")
        plages, debut, n = [], None, 0
        for i in range(min(len(x), len(y))):
            if x[i] != y[i]:
                n += 1
                if debut is None:
                    debut = i
            elif debut is not None:
                plages.append((debut, i))
                debut = None
        if debut is not None:
            plages.append((debut, min(len(x), len(y))))
        print(f"{nom} : {n} octets diffèrent en {len(plages)} plages")
        for p, q in plages[:40]:
            print(f"   0x{p:06X}-0x{q - 1:06X} ({q - p}) : {x[p:min(q, p + 16)].hex()} / {y[p:min(q, p + 16)].hex()}")
    if identique:
        print("états identiques")
    return 0 if identique else 1


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "info":
        info(sys.argv[2])
    elif len(sys.argv) == 4 and sys.argv[1] == "extraire":
        extraire(sys.argv[2], sys.argv[3])
    elif len(sys.argv) == 4 and sys.argv[1] == "diff":
        sys.exit(diff(sys.argv[2], sys.argv[3]))
    else:
        sys.exit(__doc__)
