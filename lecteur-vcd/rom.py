#!/usr/bin/env python3
"""Assemble la ROM du lecteur Video CD de Kronos (contenu à partir de 5000H de la ROM de la carte).

  rom.py <module.bin> <lecteur.bin> <sortie.bin> <sortie.h>

Pages de 2048 octets, comme la commande E2H de la carte les lit (page n = octet 5000H + 2048 n) :
  pages 0-1 : en-tête comme celui d'un disque (00H-FFH), bloc de sécurité (100H-DFFH) et codes de
              zone (E00H-E7FH) laissés à zéro (recopiés du BIOS par Kronos), reste à zéro ;
  pages 2-3 : module appelé par le lecteur CD du BIOS (chargé en 00200000H) ;
  pages 4-  : lecteur (chargé en 06040000H par le module).
"""
import sys

module, lecteur, sortie, entete_c = sys.argv[1:5]
m = open(module, "rb").read()
l = open(lecteur, "rb").read()
assert len(m) <= 4096, "module : 4 Ko au plus"

e = bytearray(4096)
def champ(o, n, v):
    v = v.encode() if isinstance(v, str) else v
    e[o:o + n] = v.ljust(n, b" ")[:n]
champ(0x00, 16, "SEGA SEGASATURN ")
champ(0x10, 16, "KRONOS")
champ(0x20, 10, "KRONOS-VCD")
champ(0x2A, 6, "V1.000")
champ(0x30, 8, "20261207")
champ(0x38, 8, "MPEG4M")
champ(0x40, 10, "JTUE")
champ(0x50, 16, "J")
champ(0x60, 112, "VIDEO CD PLAYER (KRONOS, GPL)")
e[0xE0:0xE4] = (0x1000).to_bytes(4, "big")       # taille de la zone (pages 0 et 1)
e[0xF0:0xF4] = (0x200000).to_bytes(4, "big")     # module en 00200000H (pages 2 et 3)

rom = bytes(e) + m.ljust(4096, b"\0") + l.ljust((len(l) + 2047) // 2048 * 2048, b"\0")
open(sortie, "wb").write(rom)
with open(entete_c, "w") as f:
    f.write("/* Lecteur Video CD de Kronos : contenu de la ROM de la carte MPEG à partir de 5000H.\n"
            "   Fichier produit par lecteur-vcd/construire.sh (sources dans lecteur-vcd/, GPL v2 ou plus) ;\n"
            "   sans le bloc de sécurité ni les codes de zone, recopiés du BIOS par mpeg_carte.c. */\n")
    f.write("static const unsigned char lecteur_vcd_rom[%d] = {\n" % len(rom))
    for i in range(0, len(rom), 16):
        f.write("  " + ",".join("0x%02x" % b for b in rom[i:i + 16]) + ",\n")
    f.write("};\n")
print("%s : %d octets (module %d, lecteur %d)" % (sortie, len(rom), len(m), len(l)))
