#!/usr/bin/env python3
"""Vérification automatique des issues GitHub ouvertes de Kronos (tests/issues/LISEZMOI.md).

Pour chaque scénario de scenarios.tsv : kronos-run sans fenêtre (et Mednafen patché en référence,
outils/mednafen-ak) avec des appuis programmés et des captures régulières, puis une planche
Kronos / Mednafen et un verdict automatique (démarrage, blocage) ou « à juger » (écran).
Chaque émulateur tourne sous kronos-verrou (un emplacement de campagne, mémoire plafonnée).

  tests/issues/verifier.py [--sortie D] [--parallele N] [--sans-mednafen] [numéro ...]

Sortie par défaut : ~/.cache/kronos-issues/<date> (lien ~/.cache/kronos-issues/dernier) :
<numéro>/planche.png, <numéro>/kronos/*.png, <numéro>/mednafen/*.png, resultats.tsv, rapport.html.
"""
import argparse
import concurrent.futures as cf
import datetime
import hashlib
import html
import os
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

ICI = Path(__file__).resolve().parent
DEPOT = ICI.parent.parent
SATURN = Path(os.environ.get("SATURN_DIR", "/run/media/francois/Archives/Saturn"))
BIOS = SATURN / "Sega Saturn BIOS v1.01 (multinorm).bin"
MEDNAFEN = Path(os.environ.get("MEDNAFEN_AK", Path.home() / ".cache/mednafen-ak/build/src/mednafen"))
CACHE = Path.home() / ".cache/kronos-issues"
FIN_BIOS = 900          # images : au-delà, on est sorti de l'animation du BIOS et de l'écran de licence
NB_CAPTURES = 36


def lire_scenarios():
    sc = []
    for ligne in (ICI / "scenarios.tsv").read_text().splitlines():
        if not ligne.strip() or ligne.startswith("#"):
            continue
        c = ligne.split("\t")
        c += [""] * (7 - len(c))
        vus = sum(1 for x in sc if x["numero"] == c[0])
        sc.append({"id": c[0] + ("abcdefgh"[vus] if vus else ""), "numero": c[0], "critere": c[1], "disque": c[2], "images": int(c[3]),
                   "appuis": c[4].split(), "options": c[5].split(), "note": c[6]})
    return sc


def verrou():
    return ["kronos-verrou"] if shutil.which("kronos-verrou") else ["flock", str(Path.home() / ".cache/kronos-campagne.lock")]


def figer_binaires(sortie):
    b = sortie / "bin"
    b.mkdir(parents=True, exist_ok=True)
    # KRONOS_BUILD : dossier de build à prendre (défaut : build/ du dépôt) ; les binaires sont figés.
    build = Path(os.environ.get("KRONOS_BUILD", DEPOT / "build"))
    for f in ("frontend/kronos-run", "yabause/src/libretro/kronos_libretro.so"):
        shutil.copy2(build / f, b)
    if os.environ.get("KRONOS_RUN"):         # kronos-run d'un autre build (outil de test plus récent)
        shutil.copy2(os.environ["KRONOS_RUN"], b / "kronos-run")
    commit = subprocess.run(["git", "-C", str(build.parent), "describe", "--always", "--dirty"],
                            capture_output=True, text=True).stdout.strip()
    (b / "commit.txt").write_text(commit + "\n")
    return b, commit


def lancer_kronos(s, d, binaires):
    d.mkdir(parents=True, exist_ok=True)
    pas = max(1, s["images"] // NB_CAPTURES)
    cmd = verrou() + [str(binaires / "kronos-run"), "--quiet", "--core", str(binaires / "kronos_libretro.so"),
                      "--bios", str(BIOS), "--disc", str(SATURN / s["disque"]), "--frames", str(s["images"]),
                      "--screenshot", str(d / "k"), "--screenshot-every", str(pas)]
    if s["disque"].startswith("stv/"):      # ST-V : --disc est le zip du jeu, BIOS à côté
        cmd += ["--stv-bios", str(SATURN / "stv/games/stvbios.zip")]
    for a in s["appuis"]:
        cmd += ["--tap", a]
    for o in s["options"]:
        cmd += ["--option", o]
    env = dict(os.environ, KRONOS_RTC=os.environ.get("KRONOS_RTC", "915148800"),
               KRONOS_MEM=os.environ.get("KRONOS_MEM", "4G"))
    with open(d / "kronos-run.log", "w") as log:
        r = subprocess.run(cmd, stdout=log, stderr=subprocess.STDOUT, env=env, timeout=3600)
    (d / "code.txt").write_text(f"{r.returncode}\n")
    return r.returncode


def disque_cue(s, travail):
    """Image .cue pour Mednafen : extraite du zip dans un dossier de travail (effacé ensuite)."""
    p = SATURN / s["disque"]
    if p.is_dir():
        cues = sorted(p.glob("*.cue"))
        return cues[0] if cues else None
    if p.suffix.lower() == ".cue":
        return p
    if p.suffix.lower() != ".zip":
        return None
    with zipfile.ZipFile(p) as z:
        noms = z.namelist()
        if not any(n.lower().endswith(".cue") for n in noms):
            return None
        z.extractall(travail)
    cues = sorted(travail.rglob("*.cue"))
    return cues[0] if cues else None


# Une image extraite pèse 0,6 à 1 Go : deux Mednafen au plus à la fois pour ne pas remplir /home.
import threading
EXTRACTIONS = threading.Semaphore(int(os.environ.get("ISSUES_EXTRACTIONS", "2")))


def lancer_mednafen(s, d):
    with EXTRACTIONS:
        return _lancer_mednafen(s, d)


def _lancer_mednafen(s, d):
    if not MEDNAFEN.exists():
        return "absent"
    if s["disque"].startswith("stv/"):
        return "ST-V"                        # Mednafen n'émule pas le ST-V
    d.mkdir(parents=True, exist_ok=True)
    travail = CACHE / "disques" / hashlib.sha1(s["disque"].encode()).hexdigest()[:12]
    shutil.rmtree(travail, ignore_errors=True)
    travail.mkdir(parents=True)
    try:
        cue = disque_cue(s, travail)
        if cue is None:
            return "format"
        pas = max(1, s["images"] // NB_CAPTURES)
        maison = d / "home"
        maison.mkdir(exist_ok=True)
        # Boutons connus du correctif kak : start, a, b, c (les autres appuis sont ignorés).
        taps = ",".join(a for a in s["appuis"] if a.split(":")[0] in ("start", "a", "b", "c"))
        cart = "auto" if any(o.startswith("kronos_addon_cartridge=") for o in s["options"]) else "none"
        env = dict(os.environ, MEDNAFEN_HOME=str(maison), KAK_TAPS=taps,
                   KAK_SNAP=f"{d / 'm'}:{pas}:{pas}:{s['images']}", SDL_VIDEODRIVER="offscreen",
                   KRONOS_MEM=os.environ.get("KRONOS_MEM", "4G"))
        cmd = verrou() + [str(MEDNAFEN), "-sound", "0", "-video.driver", "softfb", "-fps.autoenable", "0",
                          "-ss.cart", cart, "-ss.bios_jp", str(BIOS), "-ss.bios_na_eu", str(BIOS),
                          "-ss.bios_sanity", "0", str(cue)]
        with open(d / "mednafen.log", "w") as log:
            r = subprocess.run(cmd, stdout=log, stderr=subprocess.STDOUT, env=env, timeout=3600)
        shutil.rmtree(maison, ignore_errors=True)
        return "ok" if r.returncode == 0 else f"code {r.returncode}"
    finally:
        shutil.rmtree(travail, ignore_errors=True)


def captures(d, prefixe):
    """Convertit les PPM en PNG (place) et rend [(image, chemin png)] triés."""
    res = []
    for f in d.glob(prefixe + ".*.ppm"):
        n = int(f.name.split(".")[1])
        png = f.with_suffix(".png")
        try:
            Image.open(f).convert("RGB").save(png, optimize=True)
        except (OSError, ValueError):
            # Mednafen en entrelacé écrit une capture vide (largeur 0) une image sur deux : on l'oublie.
            f.unlink()
            continue
        f.unlink()
        res.append((n, png))
    for f in d.glob(prefixe + ".*.png"):
        n = int(f.name.split(".")[1])
        if all(n != x for x, _ in res):
            res.append((n, f))
    return sorted(res)


def signature(png):
    im = Image.open(png).convert("L").resize((32, 24), Image.BILINEAR)
    return np.asarray(im, dtype=np.float32)


def mesures(caps):
    """actives : images distinctes non noires après le BIOS ; fin : distinctes parmi les 8 dernières."""
    sig = [(n, signature(p)) for n, p in caps]

    def distinctes(liste):
        vues = []
        for _, a in liste:
            if a.mean() < 6 and (a > 40).mean() < 0.01:
                continue          # noire
            if all(np.abs(a - b).mean() > 4 for b in vues):
                vues.append(a)
        return len(vues)

    apres = [x for x in sig if x[0] >= FIN_BIOS]
    return {"actives": distinctes(apres), "fin": distinctes(sig[-8:]) if sig else 0,
            "noire_fin": bool(sig) and all(a.mean() < 6 for _, a in sig[-4:])}


def verdict(s, mk, mm, code, derniere):
    if code != 0 and derniere < s["images"]:
        return "plantage"          # arrêté avant la fin ; un plantage à la fermeture ne compte pas ici
    if s["critere"] == "ecran":
        return "à juger"
    if s["critere"] == "demarrage":
        ok = mk["actives"] >= 3 and (mm is None or mk["actives"] >= 0.4 * mm["actives"])
        return "démarre" if ok else "bloqué"
    if s["critere"] == "blocage":
        ok = mk["fin"] >= 2 or (mm is not None and mm["fin"] <= 1 and not mk["noire_fin"])
        return "avance" if ok else "figé"
    return "?"


def police():
    for f in ("/usr/share/fonts/TTF/DejaVuSans.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
              "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf"):
        if Path(f).exists():
            return ImageFont.truetype(f, 11)
    return ImageFont.load_default()


def planche(d, ck, cm, titre):
    W, H, COLS = 160, 120, 6
    fonte = police()

    def grille(caps, nom):
        rows = max(1, (len(caps) + COLS - 1) // COLS)
        g = Image.new("RGB", (COLS * W, 16 + rows * (H + 12)), (30, 30, 30))
        dr = ImageDraw.Draw(g)
        dr.text((4, 2), nom, fill=(255, 255, 255), font=fonte)
        for k, (n, p) in enumerate(caps):
            x, y = (k % COLS) * W, 16 + (k // COLS) * (H + 12)
            g.paste(Image.open(p).convert("RGB").resize((W - 2, H)), (x, y + 12))
            dr.text((x + 2, y), str(n), fill=(255, 220, 0), font=fonte)
        return g

    parts = [grille(ck, "Kronos : " + titre)]
    if cm:
        parts.append(grille(cm, "Mednafen (référence) : " + titre))
    out = Image.new("RGB", (COLS * W, sum(p.height for p in parts)), (0, 0, 0))
    y = 0
    for p in parts:
        out.paste(p, (0, y))
        y += p.height
    out.save(d / "planche.png", optimize=True)


def traiter(s, sortie, binaires, avec_mednafen, reanalyser=False):
    d = sortie / s["id"]
    if not (SATURN / s["disque"]).exists():
        return {**s, "verdict": "jeu absent", "kronos": None, "mednafen": None}
    if reanalyser:
        f = d / "kronos" / "code.txt"
        code = int(f.read_text()) if f.exists() else 0
        etat_m = "déjà lancé"
    else:
        shutil.rmtree(d, ignore_errors=True)
        with cf.ThreadPoolExecutor(2) as ex:
            fk = ex.submit(lancer_kronos, s, d / "kronos", binaires)
            fm = ex.submit(lancer_mednafen, s, d / "mednafen") if avec_mednafen else None
            code = fk.result()
            etat_m = fm.result() if fm else "non lancé"
    ck = captures(d / "kronos", "k")
    cm = captures(d / "mednafen", "m") if (d / "mednafen").exists() else []
    mk = mesures(ck)
    mm = mesures(cm) if cm else None
    planche(d, ck, cm, f"#{s['numero']} {Path(s['disque']).stem}")
    derniere = ck[-1][0] if ck else 0
    v = verdict(s, mk, mm, code, derniere)
    if code != 0 and derniere >= s["images"]:
        v += " (plantage à la fermeture)"
    return {**s, "verdict": v, "kronos": mk, "mednafen": mm, "etat_m": etat_m, "code": code}


def rapport(sortie, res, commit):
    lignes = ["numero\tcritere\tverdict\tkronos_actives\tkronos_fin\tmednafen_actives\tmednafen_fin\tdisque"]
    for r in res:
        mk, mm = r.get("kronos") or {}, r.get("mednafen") or {}
        lignes.append("\t".join([r["id"], r["critere"], r["verdict"], str(mk.get("actives", "")),
                                 str(mk.get("fin", "")), str(mm.get("actives", "")), str(mm.get("fin", "")),
                                 r["disque"]]))
    (sortie / "resultats.tsv").write_text("\n".join(lignes) + "\n")
    h = [f"<html><meta charset='utf-8'><title>Issues Kronos ({commit})</title><body style='font-family:sans-serif'>",
         f"<h1>Vérification des issues ouvertes — Kronos {html.escape(commit)}</h1><table border=1 cellpadding=4>",
         "<tr><th>Issue</th><th>Critère</th><th>Verdict auto</th><th>Kronos (actives/fin)</th>"
         "<th>Mednafen (actives/fin)</th><th>Disque</th><th>Note</th></tr>"]
    for r in res:
        mk, mm = r.get("kronos") or {}, r.get("mednafen") or {}
        lien = f"<a href='{r['id']}/planche.png'>#{r['id']}</a>"
        h.append(f"<tr><td>{lien}</td><td>{r['critere']}</td><td>{html.escape(r['verdict'])}</td>"
                 f"<td>{mk.get('actives', '')}/{mk.get('fin', '')}</td><td>{mm.get('actives', '')}/{mm.get('fin', '')}</td>"
                 f"<td>{html.escape(Path(r['disque']).stem)}</td><td>{html.escape(r['note'])}</td></tr>")
    h.append("</table></body></html>")
    (sortie / "rapport.html").write_text("\n".join(h))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--sortie")
    ap.add_argument("--parallele", type=int, default=4)
    ap.add_argument("--sans-mednafen", action="store_true")
    ap.add_argument("--reanalyser", action="store_true", help="refait planches et verdicts de --sortie sans relancer")
    ap.add_argument("numeros", nargs="*")
    a = ap.parse_args()
    sortie = Path(a.sortie) if a.sortie else CACHE / datetime.datetime.now().strftime("%Y%m%d-%H%M%S")
    sortie.mkdir(parents=True, exist_ok=True)
    if not a.sortie and not a.reanalyser:
        lien = CACHE / "dernier"
        if lien.is_symlink() or lien.exists():
            lien.unlink()
        lien.symlink_to(sortie)
    scen = [s for s in lire_scenarios() if not a.numeros or (s["numero"] in a.numeros or s["id"] in a.numeros)]
    if a.reanalyser:
        binaires = sortie / "bin"
        commit = (binaires / "commit.txt").read_text().strip()
    else:
        binaires, commit = figer_binaires(sortie)
    print(f"{len(scen)} scénarios, Kronos {commit}, sortie {sortie}", flush=True)
    res = []
    with cf.ThreadPoolExecutor(a.parallele) as ex:
        futs = {ex.submit(traiter, s, sortie, binaires, not a.sans_mednafen, a.reanalyser): s for s in scen}
        for f in cf.as_completed(futs):
            try:
                r = f.result()
            except Exception as e:      # un scénario cassé ne doit pas arrêter la campagne
                s = futs[f]
                r = {**s, "verdict": f"erreur : {e}"}
            res.append(r)
            print(f"#{r['id']:>5} {r['critere']:<10} {r['verdict']:<10} {Path(r['disque']).stem}", flush=True)
    res.sort(key=lambda r: int(r["numero"]))
    rapport(sortie, res, commit)
    print(f"rapport : {sortie / 'rapport.html'}")


if __name__ == "__main__":
    sys.exit(main())
