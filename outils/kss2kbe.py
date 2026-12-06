#!/usr/bin/env python3
"""État de scène KBE1 (banc matériel : vdp2sim, vdp2ref, tests/oracle/scene) tiré d'une sauvegarde
d'état KSS : registres du VDP2, VRAM, CRAM ; le tampon du VDP1 est laissé vide (pas de sprites).

    outils/kss2kbe.py <sauvegarde.kss> <état.kbe>

Sert à confronter le VDP2 de MiSTer simulé à l'oracle et au rendu Vulkan sur une image de jeu
(registres de l'instant de la sauvegarde : convient à une image sans changement en cours d'image).
"""
import struct
import sys

sys.path.insert(0, __import__("os").path.dirname(__file__))
import kss  # noqa: E402

# Ordre de Vdp2RegsStateSync (vdp2.c) : (adresse, taille en mots)
ORDRE = [(0x00, 1), (0x02, 1), (0x04, 1), (0x06, 1), (0x08, 1), (0x0A, 1), (0x0E, 1)]
ORDRE += [(a, 1) for a in range(0x10, 0x78, 2)]
ORDRE += [(0x78, 2), (0x7C, 2), (0x80, 1), (0x82, 1), (0x84, 1), (0x86, 1), (0x88, 2), (0x8C, 2)]
ORDRE += [(a, 1) for a in range(0x90, 0x9C, 2)]
ORDRE += [(0x9C, 2), (0xA0, 2), (0xA4, 2), (0xA8, 2)]
ORDRE += [(a, 1) for a in range(0xAC, 0xBC, 2)]
ORDRE += [(0xBC, 2)]
ORDRE += [(a, 1) for a in range(0xC0, 0xD8, 2)]
ORDRE += [(0xD8, 2), (0xDC, 2)]
ORDRE += [(a, 1) for a in range(0xE0, 0xFE, 2)]
ORDRE += [(a, 1) for a in range(0x100, 0x120, 2)]

O_REGS, O_CRAM, O_TAMPON, O_VRAM, TAILLE = 4, 0x200, 0x2000, 0x42000, 0xC2000


def main():
    sections = {s[0].strip(): s[4] for s in kss.lire(sys.argv[1])[1]}
    v = sections["VDP2"]
    e = bytearray(TAILLE)
    e[0:4] = b"KBE1"
    p = 0
    for adr, mots in ORDRE:
        if mots == 1:
            val = struct.unpack_from("<H", v, p)[0]
            p += 2
            e[O_REGS + adr:O_REGS + adr + 2] = struct.pack(">H", val)
        else:
            val = struct.unpack_from("<I", v, p)[0]
            p += 4
            e[O_REGS + adr:O_REGS + adr + 4] = struct.pack(">I", val)
    e[O_VRAM:O_VRAM + 0x80000] = v[p:p + 0x80000]   # VRAM de Kronos : octets dans l'ordre de la Saturn
    p += 0x100000
    cram = v[p:p + 0x1000]   # disposition de Kronos (mots de 16 bits natifs)
    for i in range(0x800):
        w = cram[i * 2] | (cram[i * 2 + 1] << 8)
        e[O_CRAM + i * 2] = w >> 8
        e[O_CRAM + i * 2 + 1] = w & 0xFF
    open(sys.argv[2], "wb").write(e)


if __name__ == "__main__":
    main()
