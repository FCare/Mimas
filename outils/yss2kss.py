#!/usr/bin/env python3
"""Convertit une ancienne sauvegarde d'état .yss (format hérité de Yabause, que Kronos ne lit
plus) en sauvegarde .kss (docs/SAVESTATE.md). Outil à part : l'émulateur ne lit pas les .yss.

  outils/yss2kss.py <ancien.yss> <modele.kss> <sortie.kss>
  outils/yss2kss.py --essai <dossier des archives des tickets> <dossier de modèles>

Le .yss écrivait des structures C brutes dont la disposition a changé d'une version de
Kronos à l'autre : on n'en reprend que ce qui se lit sans ambiguïté, par-dessus un modèle,
c'est-à-dire une vraie sauvegarde .kss du MÊME jeu faite par kronos-run (qui fournit
l'en-tête, le jeu, et tout l'état non converti) :

  - RAM haute et RAM basse (bloc OTHR) ;
  - VDP2 : registres, VRAM, CRAM, mode de couleur ;
  - VDP1 : registres, VRAM ; tampons d'image remis à zéro (non relus) ;
  - SH-2 maître et esclave : registres du processeur (R0-R15, SR, GBR, VBR, MACH, MACL, PR, PC).

Ne sont PAS convertis (repris du modèle) : modules internes des SH-2, cache, SCU, SMPC,
SCSP et 68000, bloc CD, cartouche, ligne de temps. Le résultat sert à examiner un
affichage (VDP1, VDP2, mémoire) ; la suite de l'émulation n'est pas garantie. Le champ
réservé de l'en-tête (décalage 148) porte « YSS » pour signaler une conversion.

--essai : convertit chaque .yss des archives <ticket>_<n>.zip dont le jeu a un modèle
<dossier de modèles>/<numéro de produit>.kss, et dit pour chaque bloc ce qui a été repris.
"""
import os
import struct
import sys
import zipfile
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kss  # noqa: E402

# Disposition de la structure Vdp2 (yabause/src/sys/vdp2/include/vdp2.h, 288 octets) et de
# Vdp1 (48 octets), dans l'ordre où la section KSS les écrit : nom:largeur:décalage.
VDP2_REGS = [(n, int(w), int(o)) for n, w, o in (c.split(":") for c in "TVMD:16:0 EXTEN:16:2 TVSTAT:16:4 VRSIZE:16:6 HCNT:16:8 VCNT:16:10 RAMCTL:16:12 CYCA0L:16:14 CYCA0U:16:16 CYCA1L:16:18 CYCA1U:16:20 CYCB0L:16:22 CYCB0U:16:24 CYCB1L:16:26 CYCB1U:16:28 BGON:16:30 MZCTL:16:32 SFSEL:16:34 SFCODE:16:36 CHCTLA:16:38 CHCTLB:16:40 BMPNA:16:42 BMPNB:16:44 PNCN0:16:46 PNCN1:16:48 PNCN2:16:50 PNCN3:16:52 PNCR:16:54 PLSZ:16:56 MPOFN:16:58 MPOFR:16:60 MPABN0:16:62 MPCDN0:16:64 MPABN1:16:66 MPCDN1:16:68 MPABN2:16:70 MPCDN2:16:72 MPABN3:16:74 MPCDN3:16:76 MPABRA:16:78 MPCDRA:16:80 MPEFRA:16:82 MPGHRA:16:84 MPIJRA:16:86 MPKLRA:16:88 MPMNRA:16:90 MPOPRA:16:92 MPABRB:16:94 MPCDRB:16:96 MPEFRB:16:98 MPGHRB:16:100 MPIJRB:16:102 MPKLRB:16:104 MPMNRB:16:106 MPOPRB:16:108 SCXIN0:16:110 SCXDN0:16:112 SCYIN0:16:114 SCYDN0:16:116 ZMXN0.all:32:120 ZMYN0.all:32:124 SCXIN1:16:128 SCXDN1:16:130 SCYIN1:16:132 SCYDN1:16:134 ZMXN1.all:32:136 ZMYN1.all:32:140 SCXN2:16:144 SCYN2:16:146 SCXN3:16:148 SCYN3:16:150 ZMCTL:16:152 SCRCTL:16:154 VCSTA.all:32:156 LSTA0.all:32:160 LSTA1.all:32:164 LCTA.all:32:168 BKTAU:16:172 BKTAL:16:174 RPMD:16:176 RPRCTL:16:178 KTCTL:16:180 KTAOF:16:182 OVPNRA:16:184 OVPNRB:16:186 RPTA.all:32:188 WPSX0:16:192 WPSY0:16:194 WPEX0:16:196 WPEY0:16:198 WPSX1:16:200 WPSY1:16:202 WPEX1:16:204 WPEY1:16:206 WCTLA:16:208 WCTLB:16:210 WCTLC:16:212 WCTLD:16:214 LWTA0.all:32:216 LWTA1.all:32:220 SPCTL:16:224 SDCTL:16:226 CRAOFA:16:228 CRAOFB:16:230 LNCLEN:16:232 SFPRMD:16:234 CCCTL:16:236 SFCCMD:16:238 PRISA:16:240 PRISB:16:242 PRISC:16:244 PRISD:16:246 PRINA:16:248 PRINB:16:250 PRIR:16:252 CCRSA:16:254 CCRSB:16:256 CCRSC:16:258 CCRSD:16:260 CCRNA:16:262 CCRNB:16:264 CCRR:16:266 CCRLB:16:268 CLOFEN:16:270 CLOFSL:16:272 COAR:16:274 COAG:16:276 COAB:16:278 COBR:16:280 COBG:16:282 COBB:16:284 ".split())]
VDP1_REGS = [(n, int(w), int(o)) for n, w, o in (c.split(":") for c in "TVMR:16:0 FBCR:16:2 PTMR:16:4 EWDR:16:6 EWLR:16:8 EWRR:16:10 ENDR:16:12 EDSR:16:14 LOPR:16:16 COPR:16:18 MODR:16:20 lCOPR:16:22 addr:32:24 localX:16:28 localY:16:30 systemclipX1:16:32 systemclipY1:16:34 systemclipX2:16:36 systemclipY2:16:38 userclipX1:16:40 userclipY1:16:42 userclipX2:16:44 userclipY2:16:46 ".split())]
TAILLE_VDP2 = 288
TAILLE_VDP1 = 48


def lire_yss(d):
    """Rend (version d'en-tête, {nom de bloc: (version, charge)})."""
    if d[:3] != b"YSS":
        raise ValueError("pas un .yss")
    if d[3] != 1:
        raise ValueError("fichier gros-boutiste")
    version, taille = struct.unpack_from("<ii", d, 4)
    p = 0xC if version == 1 else 0x14
    if version not in (1, 2, 3):
        raise ValueError(f"version d'en-tête {version} inconnue")
    blocs = {}
    for nom in ("CART", "CS2 ", "MSH2", "SSH2", "SCSP", "SCU ", "SMPC", "VDP1", "VDP2", "OTHR"):
        if d[p:p + 4] != nom.encode():
            raise ValueError(f"bloc {nom} attendu à {p:#x}, trouvé {d[p:p + 4]!r}")
        v, n = struct.unpack_from("<ii", d, p + 4)
        if n < 0 or p + 12 + n > len(d):
            raise ValueError(f"bloc {nom} tronqué")
        blocs[nom] = (v, d[p + 12:p + 12 + n])
        p += 12 + n
    return version, blocs


def regs_kss(ancien, table):
    """Registres dans l'ordre et la largeur de la section KSS, lus dans la structure brute."""
    out = bytearray()
    for _nom, w, o in table:
        out += ancien[o:o + w // 8]
    return bytes(out)


def taille_regs(table):
    return sum(w // 8 for _n, w, _o in table)


def convertir(yss, modele):
    """Rend (octets du .kss, liste de ce qui a été repris ou laissé)."""
    _v, blocs = lire_yss(yss)
    entete, sections = kss.lire_brut(modele)
    sec = {nom: bytearray(charge) for nom, _ver, _dr, _st, charge in sections}
    notes = []

    autre = blocs["OTHR"][1]
    if len(autre) >= 0x200000 and "MEM " in sec:
        sec["MEM "][0:0x200000] = autre[0:0x200000]
        notes.append("RAM haute et basse")

    v2 = blocs["VDP2"][1]
    if "VDP2" in sec and len(v2) >= TAILLE_VDP2 + 0x100000 + 0x1000:
        r = regs_kss(v2[:TAILLE_VDP2], VDP2_REGS)
        n = len(r)
        s = sec["VDP2"]
        s[0:n] = r
        s[n:n + 0x100000] = v2[TAILLE_VDP2:TAILLE_VDP2 + 0x100000]
        s[n + 0x100000:n + 0x101000] = v2[TAILLE_VDP2 + 0x100000:TAILLE_VDP2 + 0x101000]
        if len(v2) >= TAILLE_VDP2 + 0x101000 + 4:
            s[n + 0x101000:n + 0x101004] = v2[TAILLE_VDP2 + 0x101000:TAILLE_VDP2 + 0x101004]
        notes.append("VDP2 (registres, VRAM, CRAM)")
    else:
        notes.append(f"VDP2 NON repris (bloc de {len(v2)} octets)")

    v1 = blocs["VDP1"][1]
    if "VDP1" in sec and len(v1) >= TAILLE_VDP1 + 0x80000:
        r = regs_kss(v1[:TAILLE_VDP1], VDP1_REGS)
        n = len(r)
        s = sec["VDP1"]
        s[0:n] = r
        s[n:n + 0x80000] = v1[TAILLE_VDP1:TAILLE_VDP1 + 0x80000]
        # tampons d'image (fin de section : 2 x 0x40000 puis 8 entiers) : remis à zéro
        fin = len(s) - 32
        s[fin - 0x80000:fin] = bytes(0x80000)
        notes.append("VDP1 (registres, VRAM)")
    else:
        notes.append(f"VDP1 NON repris (bloc de {len(v1)} octets)")

    for nom, decal in (("MSH2", 0), ("SSH2", 1)):
        b = blocs[nom][1]
        if nom in sec and len(b) >= decal + 23 * 4:
            sec[nom][0:23 * 4] = b[decal:decal + 23 * 4]
            notes.append(f"{nom} (registres du processeur)")

    nouvelles = [(nom, ver, bytes(sec[nom])) for nom, ver, _dr, _st, _c in sections]
    return kss.ecrire(entete, nouvelles, reserve=b"YSS"), notes


def essai(dossier, modeles):
    n_ok = n_err = n_sans = 0
    for z in sorted(os.listdir(dossier)):
        if not z.endswith(".zip"):
            continue
        try:
            archive = zipfile.ZipFile(os.path.join(dossier, z))
        except Exception:
            continue
        for m in archive.infolist():
            if not m.filename.lower().endswith(".yss") or m.file_size > 64 << 20:
                continue
            d = archive.read(m)
            try:
                lire_yss(d)
            except Exception as e:
                print(f"{z}/{m.filename} : illisible ({e})")
                n_err += 1
                continue
            n_sans += 1
            for f in sorted(os.listdir(modeles)):
                if f.endswith(".kss"):
                    try:
                        _o, notes = convertir(d, os.path.join(modeles, f))
                    except Exception as e:
                        print(f"{z}/{m.filename} avec {f} : échec ({e})")
                        continue
                    print(f"{z}/{m.filename} avec {f} : {', '.join(notes)}")
                    n_ok += 1
                    break
    print(f"{n_sans} .yss lisibles, {n_err} illisibles, {n_ok} convertis (avec un modèle quelconque : essai du format)")


if __name__ == "__main__":
    if len(sys.argv) == 4 and sys.argv[1] == "--essai":
        essai(sys.argv[2], sys.argv[3])
    elif len(sys.argv) == 4:
        donnees, notes = convertir(open(sys.argv[1], "rb").read(), sys.argv[2])
        open(sys.argv[3], "wb").write(donnees)
        print("repris : " + ", ".join(notes))
        print("le reste vient du modèle " + sys.argv[2])
    else:
        sys.exit(__doc__)
