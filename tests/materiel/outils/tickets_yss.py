#!/usr/bin/env python3
"""Tire des sauvegardes d'état (.yss) jointes aux tickets de Kronos les réglages du VDP2
que le banc matériel sait rejouer : fenêtres (positions, tables par ligne, réglage de chaque
écran), type de sprites, priorités.

  tickets_yss.py <dossier des archives> [--c fichier.h]

Les archives s'appellent <ticket>_<n>.zip (pièces jointes téléchargées des tickets GitHub de
FCare/Kronos). Elles ne sont pas dans le dépôt. --c écrit la table C incluse par
rom/scenes.c (rom/tickets.h) : c'est elle qui est dans le dépôt.

Format .yss : blocs « nom (4 octets), version, taille », le bloc VDP2 commence par la
structure des registres de Kronos (yabause/src/sys/vdp2/include/vdp2.h), puis la VRAM.
Les décalages ci-dessous sont ceux de cette structure (registres de 0xC0 à 0xFC à leur
adresse ; les autres deux octets plus bas).
"""
import glob
import os
import struct
import sys
import zipfile

TAILLE_REGS = 288


def reg(r, adresse):
    d = adresse if 0xC0 <= adresse <= 0xFC or adresse < 0x0C else adresse - 2
    return struct.unpack_from("<H", r, d)[0]


def lire_yss(d):
    """Rend (registres, vram) ou None."""
    p = 0
    while True:
        p = d.find(b"VDP2", p)
        if p < 0:
            return None
        version, taille = struct.unpack_from("<ii", d, p + 4)
        if 0 <= version < 100 and taille >= TAILLE_REGS + 0x80000 and p + 12 + taille <= len(d) + 16:
            r = d[p + 12: p + 12 + TAILLE_REGS]
            vram = d[p + 12 + TAILLE_REGS: p + 12 + TAILLE_REGS + 0x80000]
            return r, vram
        p += 4


def extraire(dossier):
    cas = []
    for z in sorted(glob.glob(os.path.join(dossier, "*.zip")), key=lambda f: [int(v) for v in os.path.basename(f)[:-4].split("_")]):
        ticket = int(os.path.basename(z).split("_")[0])
        try:
            archive = zipfile.ZipFile(z)
        except Exception:
            continue
        for m in archive.infolist():
            if not m.filename.lower().endswith(".yss") or m.file_size > 64 << 20:
                continue
            try:
                y = lire_yss(archive.read(m))
            except Exception:
                y = None
            if not y:
                continue
            r, vram = y
            c = dict(ticket=ticket, fichier=m.filename, tvmd=reg(r, 0x00), bgon=reg(r, 0x20),
                     wp=[reg(r, 0xC0 + i * 2) for i in range(8)],
                     wctl=[reg(r, 0xD0 + i * 2) for i in range(4)],
                     lwta=[(reg(r, 0xD8 + n * 4), reg(r, 0xDA + n * 4)) for n in range(2)],
                     spctl=reg(r, 0xE0), sdctl=reg(r, 0xE2), ccctl=reg(r, 0xEC),
                     pris=[reg(r, 0xF0 + i * 2) for i in range(4)], prin=[reg(r, 0xF8), reg(r, 0xFA), reg(r, 0xFC)],
                     clofen=reg(r, 0x110), tables=[None, None])
            # LWTA dans la structure de Kronos : union de 32 bits, mot bas d'abord en petit-boutiste
            for n in range(2):
                tout = struct.unpack_from("<I", r, 0xD8 + n * 4)[0]
                c["lwta"][n] = (tout >> 16, tout & 0xFFFF)
                if tout & 0x80000000:
                    adr = ((tout & 0x7FFFE) << 1) & 0x7FFFF
                    t = vram[adr: adr + 224 * 4]
                    if len(t) == 224 * 4:
                        c["tables"][n] = struct.unpack(">448H", t)
            cas.append(c)
    return cas


def fenetres_utilisees(c):
    """Octets de réglage de NBG0 à NBG3 et des sprites, s'ils utilisent une fenêtre."""
    r = [c["wctl"][0] & 0xFF, c["wctl"][0] >> 8, c["wctl"][1] & 0xFF, c["wctl"][1] >> 8, c["wctl"][2] >> 8]
    return r, any(v & 0x2A for v in r)


def main():
    args = sys.argv[1:]
    if not args:
        sys.exit(__doc__)
    cas = extraire(args[0])
    print("%d sauvegardes lues, %d tickets" % (len(cas), len({c["ticket"] for c in cas})))
    vus, retenus = set(), []
    for c in cas:
        r, utilise = fenetres_utilisees(c)
        if not utilise:
            continue
        haute = bool(c["tvmd"] & 6)
        cle = (tuple(r), tuple(c["wp"]), c["spctl"] & 0x1F, tuple(c["tables"][0] or ()), tuple(c["tables"][1] or ()))
        print("ticket %4d  TVMD %04X %s WCTL %s  W0 (%d,%d)-(%d,%d) W1 (%d,%d)-(%d,%d)  LWTA %04X%04X %04X%04X  SPCTL %04X  %s" % (
            c["ticket"], c["tvmd"], "haute résolution" if haute else "", " ".join("%02X" % v for v in r),
            c["wp"][0], c["wp"][1], c["wp"][2], c["wp"][3], c["wp"][4], c["wp"][5], c["wp"][6], c["wp"][7],
            c["lwta"][0][0], c["lwta"][0][1], c["lwta"][1][0], c["lwta"][1][1], c["spctl"],
            "(déjà vu)" if cle in vus else ""))
        if cle in vus or haute:
            continue
        vus.add(cle)
        retenus.append((c, r))
    print("%d réglages de fenêtres distincts en résolution normale" % len(retenus))
    if "--c" in args:
        with open(args[args.index("--c") + 1], "w") as f:
            f.write("// Réglages de fenêtres du VDP2 relevés dans les sauvegardes d'état jointes aux tickets de\n"
                    "// FCare/Kronos. Fichier produit par outils/tickets_yss.py : ne pas modifier à la main.\n"
                    "struct ticket_table { u16 lignes[224][2]; };\n")
            tables = []
            for c, r in retenus:
                for n in range(2):
                    if c["tables"][n] and c["tables"][n] not in tables:
                        tables.append(c["tables"][n])
            f.write("static const struct ticket_table ticket_tables[%d] = {\n" % max(1, len(tables)))
            for t in tables or [tuple([0] * 448)]:
                f.write("  {{" + ",".join("{%d,%d}" % (t[i * 2], t[i * 2 + 1]) for i in range(224)) + "}},\n")
            f.write("};\nstatic const struct { u16 ticket; u8 r[5]; u8 spwinen; u16 wp[8]; s16 table[2]; } tickets[] = {\n")
            for c, r in retenus:
                tb = [tables.index(c["tables"][n]) if c["tables"][n] else -1 for n in range(2)]
                f.write("  {%d, {%s}, %d, {%s}, {%d, %d}},\n" % (c["ticket"], ",".join("0x%02X" % v for v in r), (c["spctl"] >> 4) & 1,
                                                              ",".join(str(v) for v in c["wp"]), tb[0], tb[1]))
            f.write("};\n")


if __name__ == "__main__":
    main()
