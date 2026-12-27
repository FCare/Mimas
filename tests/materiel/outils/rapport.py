#!/usr/bin/env python3
"""Lit le bloc de résultats du banc matériel (fichier .bin écrit par mimas-run --banc).

  rapport.py <bloc.bin> [--tsv fichier] [--releves] [--scenes préfixe] [--modele vdp2ref]

Affiche les vérifications par section, puis les écarts. --tsv écrit une ligne par
vérification (section, nom, référence doc, statut, attendu, obtenu), pour la comparaison
à la référence enregistrée. --releves affiche, pour les écarts de zone du tampon d'image,
la zone attendue et la zone obtenue.
--scenes compare chaque capture <préfixe>.scene-N.ppm à l'image attendue
<préfixe>.scene-N.att que le programme de test a calculée (rom/scenes.c) ; une image des
points en écart est écrite dans <préfixe>.scene-N.ecarts.ppm.
Le format du bloc est décrit dans tests/materiel/rom/banc.h.
"""
import struct
import sys

STATUTS = {1: "conforme", 2: "ECART", 3: "relevé"}
ZL, ZH = 32, 24


def chaine(b):
    return b.split(b"\0")[0].decode("ascii", "replace")


def lire(chemin):
    d = open(chemin, "rb").read()
    magie, etat, n, _scene, n_releves = struct.unpack(">4sIIII", d[:20])
    if magie != b"KBM1":
        sys.exit("bloc de résultats absent (le programme de test n'a pas démarré)")
    entrees = []
    for i in range(n):
        e = d[0x40 + i * 64: 0x40 + (i + 1) * 64]
        nom, ref, attendu, obtenu, aux0, aux1, statut, drapeaux, section = struct.unpack(">28s12sIIIIBBH", e[:60])
        entrees.append(dict(i=i, nom=chaine(nom), ref=chaine(ref), attendu=attendu, obtenu=obtenu, aux0=aux0,
                            aux1=aux1, statut=statut, provisoire=bool(drapeaux & 1), section=section))
    releves = {}
    taille = 8 + 4 * ZL * ZH
    for i in range(n_releves):
        r = d[0x1DF00 + i * taille: 0x1DF00 + (i + 1) * taille]
        entree, origine = struct.unpack(">II", r[:8])
        mots = struct.unpack(">%dH" % (2 * ZL * ZH), r[8:])
        releves[entree] = (origine >> 16, origine & 0xFFFF, mots[:ZL * ZH], mots[ZL * ZH:])
    return etat, entrees, releves


def lire_ppm(chemin):
    """(largeur, hauteur, points) d'un PPM binaire ; ValueError s'il est vide ou tronqué (un fichier
    vide faisait tourner la lecture de l'en-tête sans fin : 9 décembre 2026)."""
    d = open(chemin, "rb").read()
    champs, pos = [], 0
    while len(champs) < 4:
        fin = pos
        while fin < len(d) and d[fin:fin + 1] not in (b" ", b"\n"):
            fin += 1
        if fin >= len(d):
            raise ValueError("PPM vide ou tronqué : %s (%d octets)" % (chemin, len(d)))
        champs.append(d[pos:fin])
        pos = fin + 1
    l, h = int(champs[1]), int(champs[2])
    if len(d) - pos < 3 * l * h:
        raise ValueError("PPM tronqué : %s" % chemin)
    return l, h, d[pos:]


def ppm_valide(chemin):
    try:
        lire_ppm(chemin)
        return True
    except (OSError, ValueError):
        return False


_empreintes = {}


def lance_modele(prog, etat, sortie):
    """Lance un modèle (vdp2ref, vdp2sim, vdp1ref) sur un état de scène, à travers un cache : l'attendu est
    rangé sous l'empreinte du programme et de l'état, et ne se recalcule que si l'un des deux change.
    Rend (code de retour, sortie standard, erreur)."""
    import hashlib
    import os
    import shutil
    import subprocess
    if prog not in _empreintes:
        _empreintes[prog] = hashlib.sha256(open(prog, "rb").read()).hexdigest()
    cle = hashlib.sha256((_empreintes[prog] + hashlib.sha256(open(etat, "rb").read()).hexdigest()).encode()).hexdigest()
    # cache commun à toutes les copies du dépôt (les clés sont des empreintes de contenu)
    cache = os.environ.get("BANC_CACHE") or os.path.expanduser("~/.cache/mimas-banc-attendus")
    ppm, txt = os.path.join(cache, cle + ".ppm"), os.path.join(cache, cle + ".txt")
    # une entrée vide ou tronquée (écriture interrompue) est refaite, jamais reprise
    if os.path.exists(ppm) and os.path.exists(txt) and ppm_valide(ppm):
        shutil.copyfile(ppm, sortie)
        return 0, open(txt).read(), ""
    m = subprocess.run([prog, etat, sortie], capture_output=True, text=True)
    if m.returncode == 0 and not ppm_valide(sortie):
        return 1, m.stdout, "le modèle n'a pas écrit d'image complète (%s)" % sortie
    if m.returncode == 0:
        os.makedirs(cache, exist_ok=True)
        tmp = "%s.%d" % (ppm, os.getpid())
        shutil.copyfile(sortie, tmp)
        with open(txt + ".%d" % os.getpid(), "w") as f:
            f.write(m.stdout)
        os.replace(txt + ".%d" % os.getpid(), txt)
        os.replace(tmp, ppm)
    return m.returncode, m.stdout, m.stderr


def comparer_une_scene(prefixe, modele, n):
    """Compare une scène capturée à son attendu ; rend son dictionnaire de résultat. Une image illisible
    (vide, tronquée) donne un écart avec sa raison, sans arrêter le rapport."""
    try:
        return _comparer_une_scene(prefixe, modele, n)
    except ValueError as e:
        return dict(n=n, nom="scène %d" % n, ref="", aux="", provisoire=False, ecarts=-1, detail=str(e))


def duree_vdp1(v1, base, etat):
    """Durée attendue d'une liste : (cycles, {COPR: instant où la commande devient la commande en cours}), d'après
    le VDP1 de MiSTer simulé (total et lignes « C cycle adresse » du journal de vdp1ref). Un quadrilatère avec
    Gouraud, texturé ou non, dure un tiers du polygone sans texture de même forme en plus de sa durée sans Gouraud :
    mesure de Sega (DevelopMental, avril 1996, DTS) et décisions de Francois (27 décembre 2026), qui priment ici
    sur MiSTer. La liste est donc simulée deux fois, ces quadrilatères sans Gouraud puis en polygones."""
    import os
    import subprocess

    def simule(e, suffixe):
        f, journal = base + suffixe + ".etat", base + suffixe + ".txt"
        open(f, "wb").write(e)
        m = subprocess.run([v1, f, base + suffixe + ".ppm"], env=dict(os.environ, VDP1REF_JOURNAL=journal), capture_output=True, text=True)
        lus = [(int(c), int(a, 16)) for t, c, a in (x.split() for x in open(journal) if x.startswith("C "))]
        for x in (f, journal, base + suffixe + ".ppm"):
            os.remove(x)
        return int(m.stdout.split()[1]) if m.stdout.startswith("cycles") else 0, lus

    total, lus = simule(etat, ".duree")
    sans, poly, quads = bytearray(etat), bytearray(etat), set()
    for adr in {a for _, a in lus}:
        o = 0x2000 + adr * 2
        m = list(struct.unpack(">16H", etat[o:o + 32]))
        if m[0] & 0xC000 or m[0] & 15 > 4 or not m[2] & 4:
            continue
        quads.add(adr)
        sans[o + 4:o + 6] = struct.pack(">H", m[2] & ~4)
        if m[0] & 15 == 0:                                 # sprite normal : point A et taille du motif
            x, y, l, h = m[6], m[7], max((m[5] >> 8 & 63) * 8, 1) - 1, max(m[5] & 255, 1) - 1
            m[8:14] = [v & 0xFFFF for v in (x + l, y, x + l, y + h, x, y + h)]
        elif m[0] & 15 == 1:
            raise ValueError("scène de durée avec un sprite agrandi et Gouraud : polygone de même forme à écrire")
        m[0], m[2] = m[0] & 0x3000 | 4, m[2] & 0x0F00 | 0xC0
        poly[o:o + 32] = struct.pack(">16H", *m)
    debut, retard = {}, 0
    if quads:
        total, lus = simule(bytes(sans), ".duree")
        _, lus_poly = simule(bytes(poly), ".duree")
        if [a for _, a in lus] != [a for _, a in lus_poly]:
            raise ValueError("parcours de la liste différent en polygones")
    for k, (cyc, adr) in enumerate(lus):
        debut.setdefault(adr // 4, cyc + retard)           # adresse en mots -> COPR (adresse / 8)
        if adr in quads and k + 1 < len(lus):
            retard += round((lus_poly[k + 1][0] - lus_poly[k][0]) / 3)
    return total + retard, debut


def _comparer_une_scene(prefixe, modele, n):
    import os
    import subprocess
    base = "%s.scene-%d" % (prefixe, n)
    a = open(base + ".att", "rb").read()
    nom, ref, plages, tolerance = struct.unpack(">28s12sII", a[:48])
    aux, provisoire = a[48:56], struct.unpack(">I", a[56:60])[0]
    r = dict(n=n, nom=chaine(nom), ref=chaine(ref), aux=aux.hex(), provisoire=bool(provisoire), ecarts=-1, detail="capture absente")
    if not os.path.exists(base + ".ppm"):
        return r
    attendu = []
    for i in range(plages):
        longueur, couleur = struct.unpack(">HH", a[60 + i * 4: 64 + i * 4])
        attendu.extend([couleur] * longueur)
    if plages == 0:
        # scène à modèle : l'image attendue est rendue par le modèle de référence à partir de l'état livré
        import subprocess
        if not modele or not os.path.exists(base + ".etat"):
            r["detail"] = "état de scène ou modèle absent"
            return r
        etat = open(base + ".etat", "rb").read()
        if etat[:4] == b"KBV1":
            # tracé du VDP1 : attendu rendu par le VDP1 du cœur MiSTer simulé (modele/vdp1_mister),
            # comparé mot à mot au tampon relu après le tracé, sur la zone de 320 x 224
            v1 = os.path.join(os.path.dirname(modele), "vdp1ref")
            if not os.path.exists(v1):
                r["detail"] = "modèle du VDP1 absent (modele/vdp1_mister/construire.sh)"
                return r
            code, sortie_std, erreur = lance_modele(v1, base + ".etat", base + ".modele.ppm")
            if code != 0:
                r["detail"] = erreur.strip() or "échec du modèle du VDP1"
                return r
            if etat[0x10:0x14] == b"DUR1":
                # scène de durée (V1-5) : durée mesurée (tics du FRT / tics par image) contre cycles du VDP1
                # simulé / cycles par image ; écart admis : 10 %
                mesure, image, par_image = struct.unpack(">III", etat[0x14:0x20])
                cycles, debut = duree_vdp1(v1, base, etat)
                mesure_i = mesure / image if image else 0.0       # en images
                # cycles du VDP1 par image rangés par le disque (norme et horloge) ; sinon 263 lignes de 3416
                par_image = par_image or 898408
                attendu_i = cycles / float(par_image)
                r["ecarts"] = 0 if attendu_i and abs(mesure_i - attendu_i) <= 0.1 * attendu_i else 1
                r["detail"] = "" if r["ecarts"] == 0 else "durée mesurée %.3f image, attendu %.3f (%d cycles du VDP1)" % (mesure_i, attendu_i, cycles)
                # avancée de COPR : instant où chaque commande devient la commande en cours, contre l'instant où le
                # VDP1 de MiSTer simulé lit sa table (journal « C cycle adresse » de vdp1ref) ; 10 % de la durée
                # totale près (sondage du processeur, attente de la VRAM)
                n_copr = struct.unpack(">I", etat[0x20:0x24])[0]
                if 0 < n_copr <= 64 and image:
                    pire = None
                    for k in range(n_copr):
                        t, copr = struct.unpack(">II", etat[0x24 + k * 8:0x2C + k * 8])
                        if copr not in debut:
                            continue
                        mes = t / float(image) * par_image
                        att = debut[copr]
                        if abs(mes - att) > 0.1 * max(cycles, 1) + 2000 and (pire is None or abs(mes - att) > abs(pire[1] - pire[2])):
                            pire = (copr, mes, att)
                    r["copr"] = n_copr
                    if pire is not None:
                        r["ecarts"] += 1
                        r["detail"] = (r["detail"] + " ; " if r["detail"] else "") + "COPR %X en cours à %d cycles, attendu %d" % (pire[0], pire[1], pire[2])
                return r
            _, _, pm = lire_ppm(base + ".modele.ppm")
            ecarts, premier, x0, y0, x1, y1, quart = 0, None, 320, 224, -1, -1, 0
            image = bytearray(320 * 224 * 3)
            for y in range(224):
                for x in range(320):
                    i = y * 512 + x
                    att = (pm[i * 3] << 8) | pm[i * 3 + 1]
                    obt = (etat[0x82000 + i * 2] << 8) | etat[0x82001 + i * 2]
                    j = (y * 320 + x) * 3
                    if att != obt:
                        ecarts += 1
                        quart += x < 160 and y < 112
                        x0, y0, x1, y1 = min(x0, x), min(y0, y), max(x1, x), max(y1, y)
                        if premier is None:
                            premier = (x, y, "%04X" % att, "%04X" % obt)
                        image[j:j + 3] = b"\xff\x00\x00"
                    else:
                        image[j:j + 3] = bytes(((obt & 31) << 3 // 3, ((obt >> 5) & 31) << 3 // 3, ((obt >> 10) & 31) << 3 // 3))
            r["ecarts"] = ecarts
            if ecarts:
                r["detail"] = "%d mots du tampon (dont %d dans le quart haut gauche), de (%d,%d) à (%d,%d) ; premier en (%d,%d) : attendu %s, obtenu %s" % (
                    (ecarts, quart, x0, y0, x1, y1) + premier)
                with open(base + ".ecarts.ppm", "wb") as f:
                    f.write(b"P6\n320 224\n255\n" + bytes(image))
            else:
                r["detail"] = ""
            return r
        prog = modele
        if etat[0x124:0x128] == b"SIM2":
            # attendu du VDP2 du cœur MiSTer simulé (modele/vdp2_mister)
            prog = os.path.join(os.path.dirname(modele), "vdp2sim")
            if not os.path.exists(prog):
                r["detail"] = "simulation du VDP2 absente (modele/vdp2_mister/construire.sh)"
                return r
        elif etat[0x124:0x128] == b"ORA1":
            # attendu de l'oracle du rendu (tests/oracle/scene.c, construit par construire.sh)
            prog = os.path.join(os.path.dirname(modele), "vdp2oracle")
            if not os.path.exists(prog):
                r["detail"] = "oracle du rendu absent (construire.sh)"
                return r
        code, sortie_std, erreur = lance_modele(prog, base + ".etat", base + ".modele.ppm")
        if code != 0:
            r["detail"] = erreur.strip() or "échec du modèle"
            return r
        _, _, pm = lire_ppm(base + ".modele.ppm")
        attendu = [(pm[i] >> 3) | ((pm[i + 1] >> 3) << 5) | ((pm[i + 2] >> 3) << 10) for i in range(0, len(pm), 3)]
    l, h, points = lire_ppm(base + ".ppm")
    if l * h != len(attendu):
        r["detail"] = "capture %dx%d pour %d points attendus" % (l, h, len(attendu))
        return r
    ecarts, premier, x0, y0, x1, y1, quart = 0, None, l, h, -1, -1, 0
    image = bytearray(l * h * 3)
    for i, c in enumerate(attendu):
        att = (c & 31, (c >> 5) & 31, (c >> 10) & 31)
        obt = (points[i * 3] >> 3, points[i * 3 + 1] >> 3, points[i * 3 + 2] >> 3)
        if any(abs(att[k] - obt[k]) > tolerance for k in range(3)):
            x, y = i % l, i // l
            ecarts += 1
            quart += x < l // 2 and y < h // 2
            x0, y0, x1, y1 = min(x0, x), min(y0, y), max(x1, x), max(y1, y)
            if premier is None:
                premier = (x, y, att, obt)
            image[i * 3: i * 3 + 3] = b"\xff\x00\x00"
        else:
            image[i * 3: i * 3 + 3] = bytes(v // 3 for v in points[i * 3: i * 3 + 3])
    r["ecarts"] = ecarts
    if ecarts:
        # le quart haut gauche est donné à part : RBG0 de Mimas perd un point passé le milieu de l'écran,
        # ce qui masque tout autre écart dans les trois autres quarts
        r["detail"] = "%d points (dont %d dans le quart haut gauche), de (%d,%d) à (%d,%d) ; premier en (%d,%d) : attendu %s, obtenu %s" % (
            (ecarts, quart, x0, y0, x1, y1) + premier)
        with open(base + ".ecarts.ppm", "wb") as f:
            f.write(b"P6\n%d %d\n255\n" % (l, h) + bytes(image))
    else:
        r["detail"] = ""
    return r


def comparer_scenes(prefixe, modele=None):
    """Rend une liste de dictionnaires, un par scène capturée. Les scènes sont comparées en parallèle,
    un processus par scène (modèles simulés et comparaison point à point), BANC_TRAVAUX à la fois
    (2 par défaut, soit le poids d'un mimas : lancer.sh fait tourner ce rapport dans un emplacement
    de mimas-verrou, pour qu'il compte dans le quota du projet)."""
    import concurrent.futures
    import glob
    import os
    import re
    numeros = sorted(int(re.search(r"scene-(\d+)\.att$", f).group(1)) for f in glob.glob(prefixe + ".scene-*.att"))
    with concurrent.futures.ProcessPoolExecutor(max_workers=max(1, int(os.environ.get("BANC_TRAVAUX", "2")))) as ex:
        return list(ex.map(comparer_une_scene, [prefixe] * len(numeros), [modele] * len(numeros), numeros, chunksize=1))


def grille(mots, autres):
    """Une lettre par valeur distincte ; '.' pour la valeur la plus fréquente (le fond)."""
    lignes = []
    for y in range(ZH):
        l = ""
        for x in range(ZL):
            v = mots[y * ZL + x]
            l += ("%04X" % v)[0] if v != autres[y * ZL + x] else ("." if v == mots[0] else "#")
        lignes.append(l)
    return lignes


def main():
    args = sys.argv[1:]
    if not args:
        sys.exit(__doc__)
    etat, entrees, releves = lire(args[0])
    tsv = args[args.index("--tsv") + 1] if "--tsv" in args else None
    section = None
    ecarts = [e for e in entrees if e["statut"] == 2]
    for e in entrees:
        if e["section"] != section:
            section = e["section"]
            print("\n== section %d ==" % section)
        note = " (provisoire)" if e["provisoire"] else ""
        if e["statut"] == 2:
            detail = "attendu %X, obtenu %X" % (e["attendu"], e["obtenu"])
            if e["i"] in releves or e["aux1"]:
                detail = "%d points en écart ; premier en (%d,%d) : attendu %04X, obtenu %04X" % (
                    e["obtenu"], e["aux0"] >> 16, e["aux0"] & 0xFFFF, e["aux1"] >> 16, e["aux1"] & 0xFFFF)
            print("  ECART     %-28s [%s] %s%s" % (e["nom"], e["ref"], detail, note))
        elif e["statut"] == 3:
            print("  relevé    %-28s [%s] %X" % (e["nom"], e["ref"], e["obtenu"]))
        else:
            print("  conforme  %-28s [%s]%s" % (e["nom"], e["ref"], note))
    if "--releves" in args:
        for e in ecarts:
            if e["i"] in releves:
                zx, zy, att, obt = releves[e["i"]]
                print("\n%s : zone en (%d,%d). '.' et '#' : points identiques (fond, autre) ; sinon premier"
                      " chiffre hexadécimal de la valeur.\n%-34s%s" % (e["nom"], zx, zy, "attendu", "obtenu"))
                for a, o in zip(grille(att, obt), grille(obt, att)):
                    print(a + "  " + o)
    modele = args[args.index("--modele") + 1] if "--modele" in args else None
    scenes = comparer_scenes(args[args.index("--scenes") + 1], modele) if "--scenes" in args else []
    if scenes:
        print("\n== scènes ==")
    for r in scenes:
        note = " (provisoire)" if r["provisoire"] else ""
        if r["ecarts"]:
            print("  ECART     %-28s [%s] scène %d, réglages %s : %s%s" % (r["nom"], r["ref"], r["n"], r["aux"], r["detail"], note))
        else:
            print("  conforme  %-28s [%s]%s" % (r["nom"], r["ref"], note))
    n = sum(1 for e in entrees if e["statut"] in (1, 2)) + len(scenes)
    n_ecarts = len(ecarts) + sum(1 for r in scenes if r["ecarts"])
    print("\n%d vérifications, %d conformes, %d écarts%s" % (
        n, n - n_ecarts, n_ecarts, "" if etat == 1 else " ; LE PROGRAMME N'A PAS TERMINÉ"))
    if tsv:
        with open(tsv, "w") as f:
            for e in entrees:
                f.write("%d\t%s\t%s\t%s\t%X\t%X\n" % (e["section"], e["nom"], e["ref"], STATUTS[e["statut"]], e["attendu"], e["obtenu"]))
            for r in scenes:
                f.write("scène %d\t%s\t%s\t%s\t0\t%X\n" % (r["n"], r["nom"], r["ref"], "ECART" if r["ecarts"] else "conforme", r["ecarts"] & 0xFFFFFFFF))
    return 0 if etat == 1 else 3


if __name__ == "__main__":
    sys.exit(main())
