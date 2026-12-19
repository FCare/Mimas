#!/usr/bin/env python3
"""Convertit une sauvegarde d'état d'avant le renommage en Janus (.kss, magie KRONOSST, fin KSSE)
en sauvegarde Janus (.jss, magie JANUS_ST, fin JSSE). Seuls la magie, la fin et les deux sommes de
contrôle qui les couvrent changent : l'état lui-même (sections, empreinte) est identique.

    outils/kss2jss.py <ancien.kss>... [--supprimer]

Écrit <ancien>.jss à côté de chaque fichier ; --supprimer retire le .kss une fois le .jss écrit.
"""
import struct
import sys
import zlib
from pathlib import Path


def convertir(d):
    if d[:8] == b"JANUS_ST":
        return d
    if d[:8] != b"KRONOSST":
        raise ValueError("ni KRONOSST ni JANUS_ST")
    if zlib.crc32(d[:156]) != struct.unpack_from("<I", d, 156)[0]:
        raise ValueError("somme de contrôle de l'en-tête fausse")
    pos = len(d) - 8
    if d[pos:pos + 4] != b"KSSE" or zlib.crc32(d[:pos]) != struct.unpack_from("<I", d, pos + 4)[0]:
        raise ValueError("fin KSSE absente ou somme globale fausse")
    h = bytearray(d[:pos])
    h[:8] = b"JANUS_ST"
    struct.pack_into("<I", h, 156, zlib.crc32(bytes(h[:156])))
    return bytes(h) + b"JSSE" + struct.pack("<I", zlib.crc32(bytes(h)))


def main():
    args = [a for a in sys.argv[1:] if a != "--supprimer"]
    supprimer = "--supprimer" in sys.argv[1:]
    if not args:
        sys.exit(__doc__)
    code = 0
    for a in args:
        src = Path(a)
        try:
            out = convertir(src.read_bytes())
        except ValueError as e:
            print(f"{src} : {e}", file=sys.stderr)
            code = 1
            continue
        dst = src.with_suffix(".jss")
        dst.write_bytes(out)
        if supprimer and dst != src:
            src.unlink()
    sys.exit(code)


if __name__ == "__main__":
    main()
