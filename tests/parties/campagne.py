#!/usr/bin/env python3
"""Campagne de non-régression par parties rejouées (appelée par tests/campagne.sh).

Voir tests/parties/LISEZMOI.md. Une partie = un dossier de tests/parties/ avec partie.txt (format :
frontend/host/partie.h), éventuellement l'état de départ (depart.mss, hors du dépôt : voir ETATS) et les attendus (attendu.txt,
une ligne par image clé, écrite par mimas-run --empreintes et acceptée par --accepter).
"""
import argparse
import concurrent.futures
import datetime
import hashlib
import html
import os
import shutil
import subprocess
import sys
import wave
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import binaires  # noqa: E402  binaires canoniques par état des sources (binaires.py)

ICI = Path(__file__).resolve().parent
DEPOT = ICI.parent.parent
CACHE = Path.home() / ".cache" / "mimas-campagne"
SATURN = Path(os.environ.get("SATURN_DIR", "/run/media/francois/Archives/Saturn"))
BIOS = SATURN / "Sega Saturn BIOS v1.01 (multinorm).bin"
# États de départ des parties (<partie>/depart.mss) : ils contiennent la mémoire des jeux, donc jamais dans le dépôt.
ETATS = Path(os.environ.get("MIMAS_ETATS", Path.home() / "workspace" / "mimas-etats"))
REDUMP = SATURN / "Sega - Saturn - redump"
# Un mimas-run rejouant une partie monte à ~1 Go (mesuré le 8 décembre 2026 : 0,97 Go sur NiGHTS) :
# plafond par commande pour mimas-verrou, et marge pour choisir le parallélisme.
MEM_PAR_MIMAS = os.environ.get("MIMAS_MEM", "2G")
OCTETS_PAR_MIMAS = 2 * 1024**3
# Résultats gardés : <empreinte des binaires>/<partie>-<clé des entrées>/ (empreintes.txt, captures).
# Une partie déjà jouée en entier par les mêmes binaires n'est pas rejouée (voir LISEZMOI.md).
RESULTATS = CACHE / "resultats"
JOURS_RESULTATS = 21
# Variables d'environnement des scripts eux-mêmes, sans effet sur l'émulation.
ENV_SANS_EFFET = {"MIMAS_BIN", "MIMAS_ETATS", "MIMAS_MEM", "MIMAS_FIL", "MIMAS_EMPLACEMENTS", "MIMAS_COMPILE", "MIMAS_SANS_CACHE"}


def git(*args, cwd=DEPOT):
    return subprocess.run(["git", *args], cwd=cwd, capture_output=True, text=True).stdout.strip()


def identite_arbre():
    """Commit et état de l'arbre (hors attendus des parties) : nom des binaires de référence."""
    commit = git("rev-parse", "HEAD")
    exclus = [".", ":(exclude)tests/parties/*/attendu.txt"]
    sale = git("status", "--porcelain", "--untracked-files=no", "--", *exclus) != ""
    if not sale:
        return commit, commit[:12], False
    diff = subprocess.run(["git", "diff", "HEAD", "--", *exclus], cwd=DEPOT, capture_output=True).stdout
    return commit, f"{commit[:12]}-sale-{hashlib.sha1(diff).hexdigest()[:8]}", True


def lire_partie(chemin):
    """En-tête d'une partie : ce dont la campagne a besoin (mimas-run lit le reste)."""
    p = {"disque": "", "images": 0, "cle": 60, "captures": [], "depart": "allumage"}
    for ligne in chemin.read_text().splitlines():
        if not ligne or ligne.startswith("#"):
            continue
        if ligne == "appuis":
            break
        cle, _, reste = ligne.partition(" ")
        if cle == "disque":
            p["disque"] = reste.strip()
        elif cle == "depart":
            p["depart"] = reste.strip()
        elif cle in ("images", "cle"):
            p[cle] = int(reste)
        elif cle == "capture":
            p["captures"] = [int(x) for x in reste.split()]
    return p


def lire_empreintes(chemin):
    """{image clé: reste de la ligne} et lignes d'en-tête (#)."""
    cles, entete = {}, []
    if chemin.exists():
        for ligne in chemin.read_text().splitlines():
            if ligne.startswith("#"):
                entete.append(ligne)
            elif ligne.strip():
                n, _, reste = ligne.partition(" ")
                cles[int(n)] = reste
    return cles, entete


def champs(reste):
    """« image=.. son=.. SYS =.. » -> {nom: valeur} (les étiquettes d'unité ont 4 caractères, espace compris)."""
    out, mots = {}, reste.replace(" =", "=").split()
    for m in mots:
        k, _, v = m.partition("=")
        out[k] = v
    return out


def mimas_run(binaires, disque, partie, *extra, log):
    cmd = ["mimas-verrou"] if shutil.which("mimas-verrou") else []
    cmd += [str(binaires / "mimas-run"), "--quiet", "--core", str(binaires / "mimas_libretro.so"), "--bios", str(BIOS),
            "--disc", str(disque), "--partie", str(partie), *map(str, extra)]
    env = dict(os.environ, MIMAS_MEM=MEM_PAR_MIMAS)
    with open(log, "w") as f:
        f.write(" ".join(cmd) + "\n")
        f.flush()
        return subprocess.run(cmd, stdout=f, stderr=subprocess.STDOUT, env=env).returncode


def png(ppm, dest, largeur=None):
    from PIL import Image
    im = Image.open(ppm).convert("RGB")
    if largeur:
        im = im.resize((largeur, im.height * largeur // im.width))
    im.save(dest)


# ---------------------------------------------------------------------------- binaires de référence

def binaires_reference(ident, commit):
    """Binaires qui ont produit les attendus : cache, sinon reconstruits depuis le commit (arbre propre)."""
    d = CACHE / "binaires" / ident
    if (d / "mimas-run").exists():
        return d, "cache"
    if "-sale-" in ident or not commit:
        return None, "attendus acceptés sur un arbre modifié : binaires de référence absents du cache"
    return binaires.construire(commit, DEPOT)


def ranger_binaires(run, so, d):
    d.mkdir(parents=True, exist_ok=True)
    shutil.copy2(run, d / "mimas-run")
    shutil.copy2(so, d / "mimas_libretro.so")


# ---------------------------------------------------------------------------- analyse d'un écart

def lire_trace(chemin):
    out = {}
    if chemin.exists():
        for ligne in chemin.read_text().splitlines():
            n, _, reste = ligne.partition(" ")
            out[int(n)] = champs(reste)
    return out


def extrait_wav(src, dest, debut, n):
    if not src.exists():
        return False
    with wave.open(str(src)) as w:
        params = w.getparams()
        w.setpos(min(max(0, debut), w.getnframes()))
        data = w.readframes(n)
    with wave.open(str(dest), "wb") as o:
        o.setparams(params)
        o.writeframes(data)
    return True


def planche(dossier, ref, act, images, dest):
    """Lignes : référence, actuel, différence (en rouge), une colonne par image."""
    from PIL import Image, ImageChops, ImageDraw
    cols = []
    for n in images:
        a = ref / f"{n}.ppm" if ref else None
        b = act / f"{n}.ppm"
        ia = Image.open(a).convert("RGB") if a and a.exists() else None
        ib = Image.open(b).convert("RGB") if b.exists() else None
        if ia is None and ib is None:
            continue
        w = max(i.width for i in (ia, ib) if i)
        h = max(i.height for i in (ia, ib) if i)
        vide = Image.new("RGB", (w, h), (40, 40, 40))
        ia2, ib2 = ia or vide, ib or vide
        if ia and ib and ia.size == ib.size:
            d = ImageChops.difference(ia, ib).convert("L").point(lambda v: 255 if v else 0)
            diff = Image.composite(Image.new("RGB", ia.size, (255, 0, 0)), ib.point(lambda v: v // 3), d)
        else:
            diff = vide
        cols.append((n, [ia2, ib2, diff], w, h))
    if not cols:
        return False
    W = sum(c[2] for c in cols) + 8 * (len(cols) - 1)
    H = max(c[3] for c in cols)
    im = Image.new("RGB", (W, 3 * H + 16 + 18), (20, 20, 20))
    dr = ImageDraw.Draw(im)
    x = 0
    for n, trio, w, h in cols:
        dr.text((x + 4, 2), f"image {n}", fill=(255, 255, 255))
        for k, i in enumerate(trio):
            im.paste(i, (x, 18 + k * (H + 8)))
        x += w + 8
    im.save(dest)
    return True


def analyser(r, sortie, bin_actuel, refs):
    """Rejoue la fenêtre de la première image clé en écart, avec l'actuel et la référence."""
    nom, d = r["nom"], sortie / r["nom"]
    k = r["cle_ecart"]
    k0 = max(c for c in [0] + list(r["attendus"]) if c < k)
    a, b = k0 + 1, k
    ref_bin, ref_info = refs.get(r["ident_ref"], (None, "attendus sans identité"))
    r["reference"] = ref_info
    jobs = [("actuel", bin_actuel)] + ([("reference", ref_bin)] if ref_bin else [])
    # MSS de la dernière image clé identique (même état pour les deux binaires : point de départ du débogage).
    mss_k0 = lambda q: ["--state-save", d / f"etat-{k0}-{q}.mss", "--state-save-at", k0] if k0 else []
    with concurrent.futures.ThreadPoolExecutor(len(jobs)) as ex:
        list(ex.map(lambda j: mimas_run(j[1], r["disque_chemin"], r["partie"], "--fenetre", a, b, d / f"fenetre-{j[0]}",
                                         *mss_k0(j[0]), log=d / f"fenetre-{j[0]}.log"), jobs))
    act, ref = d / "fenetre-actuel", (d / "fenetre-reference" if ref_bin else None)
    ta = lire_trace(act / "trace.txt")
    tr = lire_trace(ref / "trace.txt") if ref else {}
    premiere = None
    if tr:
        for n in range(a, b + 1):
            x, y = tr.get(n), ta.get(n)
            if x != y:
                premiere = n
                if x and y:
                    r["differe"] = sorted(c for c in set(x) | set(y) if c not in ("total", "n") and x.get(c) != y.get(c))
                else:
                    r["differe"] = ["image absente"]
                break
        if premiere is None:
            r["note"] = "la fenêtre rejouée ne diverge plus : écart non reproductible (non-déterminisme ?)"
    else:
        # Sans référence : sections en écart à l'image clé seulement.
        x, y = champs(r["attendus"][k]), champs(r["empreintes"].get(k, ""))
        r["differe"] = sorted(c for c in set(x) | set(y) if c != "total" and x.get(c) != y.get(c))
    r["premiere"] = premiere
    # MSS à la première image en écart, avec chacun des deux binaires (mimas-run --state-load, outils/mss.py diff).
    if premiere:
        with concurrent.futures.ThreadPoolExecutor(len(jobs)) as ex:
            list(ex.map(lambda j: mimas_run(j[1], r["disque_chemin"], r["partie"], "--fenetre", premiere, premiere,
                                             d / f"mss-{j[0]}", "--state-save", d / f"etat-{premiere}-{j[0]}.mss",
                                             "--state-save-at", premiere, log=d / f"mss-{j[0]}.log"), jobs))
        for j in jobs:
            shutil.rmtree(d / f"mss-{j[0]}", ignore_errors=True)
    r["mss"] = [f"{nom}/{f.name}" for f in sorted(d.glob("etat-*.mss"), key=lambda f: int(f.name.split("-")[1]))]
    # Première image où l'écran lui-même diffère (l'état peut diverger plus tôt sans se voir).
    visible = next((n for n in range(premiere or a, b + 1) if tr.get(n, {}).get("image") != ta.get(n, {}).get("image")), None) if tr else None
    r["premiere_visible"] = visible
    vues = [premiere, visible, min(b, (visible or premiere) + 10), b] if premiere else [b]
    vues = sorted(set(v for v in vues if v))
    if planche(d, ref, act, vues, d / "planche.png"):
        r["planche"] = f"{nom}/planche.png"
    # Extraits WAV : une demi-seconde avant la première image en écart, une seconde après.
    if premiere:
        avant = sum(int(ta[n].get("n", 0)) for n in range(a, premiere) if n in ta)
        for qui, dos in (("actuel", act), ("reference", ref)):
            if dos and extrait_wav(dos / "son.wav", d / f"extrait-{qui}.wav", avant - 22050, 22050 + 44100):
                r[f"wav_{qui}"] = f"{nom}/extrait-{qui}.wav"
    # Les images et le son de toute la fenêtre ne servent plus (planche et extraits faits) : place disque.
    for dos in (act, ref):
        if dos:
            for f in list(dos.glob("*.ppm")) + [dos / "son.wav"]:
                f.unlink(missing_ok=True)


# ---------------------------------------------------------------------------- résultats gardés

def cle_entrees(dossier, disque):
    """Tout ce qui décide d'un rejeu, hors binaires et hors attendus : fichiers de la partie, disque, BIOS, environnement."""
    h = hashlib.sha256()
    for f in sorted(x for x in dossier.rglob("*") if x.is_file() and x.name != "attendu.txt"):
        h.update(str(f.relative_to(dossier)).encode() + b"\0" + f.read_bytes() + b"\0")
    h.update(f"{disque}\0{BIOS}\0".encode())
    for k in sorted(os.environ):
        if (k.startswith("MIMAS_") or k.startswith("V1X_")) and k not in ENV_SANS_EFFET:
            h.update(f"{k}={os.environ[k]}\0".encode())
    return h.hexdigest()[:16]


def resultat_garde(emp, nom, cle):
    return RESULTATS / emp / f"{nom}-{cle}" if emp else None


def garder(entree, d):
    """Range empreintes.txt et les captures d'un rejeu complet (écriture atomique : plusieurs fils à la fois)."""
    tmp = entree.parent / f".{entree.name}.{os.getpid()}"
    shutil.rmtree(tmp, ignore_errors=True)
    tmp.mkdir(parents=True)
    for f in [d / "empreintes.txt", *d.glob("capture.*.png")]:
        shutil.copy2(f, tmp / f.name)
    try:
        tmp.rename(entree)
    except OSError:
        shutil.rmtree(tmp, ignore_errors=True)


def elaguer_resultats():
    import time
    limite = time.time() - JOURS_RESULTATS * 86400
    for d in RESULTATS.glob("*"):
        if d.is_dir() and d.stat().st_mtime < limite:
            shutil.rmtree(d, ignore_errors=True)


# ---------------------------------------------------------------------------- une partie

def placer_depart(dossier, depart):
    """État de départ à côté de partie.txt : lien vers ETATS. Un nouvel état (F9) est d'abord rangé dans ETATS."""
    if depart == "allumage" or Path(depart).is_absolute():
        return ""
    local, garde = dossier / depart, ETATS / dossier.name / depart
    if local.is_file() and not local.is_symlink():
        if not garde.exists():
            garde.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(local, garde)
        return ""
    if not garde.is_file():
        return f"état de départ absent : {garde} (hors du dépôt, voir tests/parties/LISEZMOI.md)"
    if not (local.is_symlink() and local.resolve() == garde.resolve()):
        local.unlink(missing_ok=True)
        local.symlink_to(garde)
    return ""


def jouer(nom, sortie, bin_actuel, accepter, emp=None):
    dossier = ICI / nom
    partie = dossier / "partie.txt"
    d = sortie / nom
    shutil.rmtree(d, ignore_errors=True)
    d.mkdir(parents=True)
    r = {"nom": nom, "partie": partie, "statut": "erreur", "note": ""}
    try:
        p = lire_partie(partie)
    except (OSError, ValueError) as e:
        r["note"] = f"partie illisible : {e}"
        return r
    r.update(disque=p["disque"], images=p["images"], cle=p["cle"])
    # chemin absolu (noté par F9 : le disque peut être n'importe où), sinon nom dans l'archive redump
    disque = Path(p["disque"]) if Path(p["disque"]).is_absolute() else REDUMP / f"{p['disque']}.zip"
    if not disque.exists():
        r["note"] = f"disque introuvable : {disque}"
        return r
    r["disque_chemin"] = disque
    r["note"] = placer_depart(dossier, p["depart"])
    if r["note"]:
        return r
    attendu = dossier / "attendu.txt"
    r["attendus"], entete = lire_empreintes(attendu)
    r["ident_ref"], r["commit_ref"] = "", ""
    for ligne in entete:
        if ligne.startswith("# binaires "):
            mots = ligne.split()
            r["ident_ref"], r["commit_ref"] = mots[2], mots[4] if len(mots) > 4 else ""
    # Même binaires, mêmes entrées, déjà joués en entier : on reprend le résultat sans rejouer.
    entree = resultat_garde(emp, nom, cle_entrees(dossier, disque))
    r["cache"] = bool(entree and (entree / "empreintes.txt").exists())
    if r["cache"]:
        os.utime(entree.parent)
        for f in entree.iterdir():
            shutil.copy2(f, d / f.name)
        (d / "mimas-run.log").write_text(f"résultat repris de {entree} (mêmes binaires, mêmes entrées)\n")
        code = 0
    else:
        extra = ["--empreintes", d / "empreintes.txt", "--screenshot", d / "capture"]
        if r["attendus"] and not accepter:
            extra += ["--attendus", attendu]
        code = mimas_run(bin_actuel, disque, partie, *extra, log=d / "mimas-run.log")
    r["empreintes"], _ = lire_empreintes(d / "empreintes.txt")
    r["jouees"] = max(r["empreintes"], default=0)
    r["captures"] = []
    for c in p["captures"]:
        f = d / f"capture.{c}.ppm"
        if f.exists():
            png(f, d / f"capture.{c}.png")
            f.unlink()
        if (d / f"capture.{c}.png").exists():
            r["captures"].append((c, f"{nom}/capture.{c}.png"))
    r["statut"] = statut_rejeu(r, code, accepter)
    # Rejeu allé au bout (accepté, nouveau ou identique) : gardé pour les prochaines campagnes.
    if entree and not r["cache"] and code == 0 and r["statut"] in ("identique", "accepte", "nouveau"):
        garder(entree, d)
    if r["cache"]:
        r["note"] = (r["note"] + " " if r["note"] else "") + "(résultat gardé : non rejoué)"
    return r


def statut_rejeu(r, code, accepter):
    nom = r["nom"]
    if code not in (0, 3):
        r["note"] = f"mimas-run a échoué (code {code}, journal {nom}/mimas-run.log)"
        return "erreur"
    if accepter:
        return "accepte"
    if not r["attendus"]:
        r["note"] = "pas encore d'attendus : lancer tests/campagne.sh --accepter " + nom
        return "nouveau"
    for k in sorted(r["attendus"]):
        if r["empreintes"].get(k) != r["attendus"][k]:
            r["cle_ecart"] = k
            return "divergence"
    if max(r["empreintes"], default=0) < max(r["attendus"]):
        r["cle_ecart"] = min(k for k in r["attendus"] if k not in r["empreintes"])
        return "divergence"
    return "identique"


# ---------------------------------------------------------------------------- rapport

COULEURS = {"identique": "#2e7d32", "divergence": "#c62828", "erreur": "#ef6c00", "nouveau": "#1565c0", "accepte": "#6a1b9a"}


def rapport(resultats, sortie, ident, accepter):
    e = html.escape
    lignes = []
    for r in resultats:
        st = r["statut"]
        det = []
        if st == "divergence":
            if r.get("premiere"):
                det.append(f"<b>première image en écart : {r['premiere']}</b> (image clé {r['cle_ecart']})")
                det.append("premier écran différent : " + (str(r["premiere_visible"]) if r.get("premiere_visible") else f"aucun jusqu'à {r['cle_ecart']}"))
            else:
                det.append(f"écart à l'image clé {r['cle_ecart']} (entre {max([0] + [c for c in r['attendus'] if c < r['cle_ecart']]) + 1} et {r['cle_ecart']})")
            if r.get("differe"):
                det.append("diffère : " + e(", ".join(r["differe"])))
            det.append("référence : " + e(r.get("reference", "")))
            if r.get("mss"):
                det.append("états : " + ", ".join(f'<a href="{k}">{e(k.split("/")[-1])}</a>' for k in r["mss"]))
        if r.get("note"):
            det.append(e(r["note"]))
        medias = ""
        if r.get("planche"):
            medias += f'<p>Référence (haut), actuel (milieu), différence en rouge (bas)</p><a href="{r["planche"]}"><img class="planche" src="{r["planche"]}"></a>'
        for qui in ("reference", "actuel"):
            if r.get(f"wav_{qui}"):
                medias += f'<div>Son {"de référence" if qui == "reference" else "actuel"} : <audio controls src="{r[f"wav_{qui}"]}"></audio></div>'
        caps = "".join(f'<figure><a href="{c}"><img src="{c}"></a><figcaption>{n}</figcaption></figure>' for n, c in r.get("captures", []))
        lignes.append(f"""<tr><td><b>{e(r['nom'])}</b><br><small>{e(r.get('disque', ''))}</small></td>
<td><span class="st" style="background:{COULEURS.get(st, '#555')}">{e(st)}</span></td>
<td>{r.get('jouees', 0)} / {r.get('images', '?')}</td><td>{'<br>'.join(det)}{medias}</td><td class="caps">{caps}</td></tr>""")
    n = {s: sum(1 for r in resultats if r["statut"] == s) for s in COULEURS}
    resume = " ; ".join(f"{v} {k}" for k, v in n.items() if v)
    page = f"""<!doctype html><html lang="fr"><meta charset="utf-8"><title>Campagne Mimas {e(ident)}</title>
<style>body{{font-family:sans-serif;margin:1.5em;background:#fafafa}}table{{border-collapse:collapse;width:100%}}
td,th{{border:1px solid #ccc;padding:.5em;vertical-align:top;text-align:left}}.st{{color:#fff;padding:.2em .6em;border-radius:.3em}}
.caps img{{width:160px;image-rendering:pixelated}}figure{{display:inline-block;margin:.2em}}figcaption{{font-size:.8em;text-align:center}}
img.planche{{max-width:900px;width:100%}}</style>
<h1>Campagne de non-régression {'(acceptation) ' if accepter else ''}— {e(ident)}</h1>
<p>{datetime.datetime.now():%d/%m/%Y %H:%M} ; {len(resultats)} parties : {e(resume)}</p>
<table><tr><th>Partie</th><th>Statut</th><th>Images</th><th>Détail</th><th>Captures</th></tr>{''.join(lignes)}</table></html>"""
    (sortie / "rapport.html").write_text(page)


# ---------------------------------------------------------------------------- campagne

def main():
    ap = argparse.ArgumentParser(description="Campagne de non-régression par parties rejouées")
    ap.add_argument("--accepter", action="store_true", help="rejouer en entier et remplacer les attendus")
    ap.add_argument("--sortie", type=Path)
    ap.add_argument("--parallele", type=int, default=0, help="parties en même temps (défaut : selon la mémoire libre)")
    ap.add_argument("--sans-cache", action="store_true", help="rejouer même si ces binaires ont déjà joué la partie (aussi MIMAS_SANS_CACHE=1)")
    ap.add_argument("parties", nargs="*")
    a = ap.parse_args()

    toutes = sorted(p.parent.name for p in ICI.glob("*/partie.txt"))
    noms = a.parties or toutes
    inconnues = [n for n in noms if n not in toutes]
    if inconnues:
        print("erreur : parties inconnues : " + ", ".join(inconnues), file=sys.stderr)
        return 2
    commit, ident, sale = identite_arbre()
    sortie = a.sortie or CACHE / datetime.datetime.now().strftime("%Y%m%d-%H%M%S")
    sortie.mkdir(parents=True, exist_ok=True)
    src = Path(os.environ["MIMAS_BIN"]) if os.environ.get("MIMAS_BIN") else None
    # Compilé par tests/campagne.sh sur des sources sans modification : binaires canoniques de ces
    # sources (mêmes octets d'un worktree à l'autre, donc mêmes résultats gardés).
    if not src and os.environ.get("MIMAS_COMPILE"):
        src = binaires.adopter(DEPOT)
        if src:
            print(f"Binaires canoniques des sources : {src}", flush=True)
    bin_actuel = sortie / "bin"
    ranger_binaires((src or DEPOT / "build/frontend") / "mimas-run",
                    (src or DEPOT / "build/yabause/src/libretro") / "mimas_libretro.so", bin_actuel)
    if a.parallele <= 0:
        dispo = next(int(l.split()[1]) * 1024 for l in open("/proc/meminfo") if l.startswith("MemAvailable"))
        a.parallele = max(1, min(8, len(noms), dispo // 2 // OCTETS_PAR_MIMAS))
    emp = None if (a.sans_cache or os.environ.get("MIMAS_SANS_CACHE")) else binaires.empreinte(bin_actuel)
    print(f"Campagne {ident} : {len(noms)} parties, {a.parallele} en parallèle, binaires {emp or '(sans cache)'}, sortie {sortie}", flush=True)

    with concurrent.futures.ThreadPoolExecutor(a.parallele) as ex:
        futurs = {ex.submit(jouer, n, sortie, bin_actuel, a.accepter, emp): n for n in noms}
        resultats = []
        for f in concurrent.futures.as_completed(futurs):
            r = f.result()
            print(f"  {r['nom']} : {r['statut']} {r.get('note', '')}", flush=True)
            resultats.append(r)
    resultats.sort(key=lambda r: r["nom"])

    if a.accepter:
        if sale:
            print("note : arbre modifié ; les binaires sont gardés dans le cache, mais ne pourront pas être reconstruits")
        if not (CACHE / "binaires" / ident / "mimas-run").exists():
            ranger_binaires(bin_actuel / "mimas-run", bin_actuel / "mimas_libretro.so", CACHE / "binaires" / ident)
        for r in resultats:
            if r["statut"] != "accepte":
                continue
            lignes = (sortie / r["nom"] / "empreintes.txt").read_text().splitlines()
            corps = [l for l in lignes if not l.startswith("#")]
            (ICI / r["nom"] / "attendu.txt").write_text(
                f"# attendus de la partie {r['nom']} (tests/parties/LISEZMOI.md), acceptés le {datetime.date.today()}\n"
                f"# binaires {ident} commit {commit}{' (arbre modifié)' if sale else ''}\n" + "\n".join(corps) + "\n")
        print("Attendus remplacés : penser à les committer (git add tests/parties).")
    else:
        ecarts = [r for r in resultats if r["statut"] == "divergence"]
        refs = {}
        for i in sorted(set(r["ident_ref"] for r in ecarts)):
            c = next(r["commit_ref"] for r in ecarts if r["ident_ref"] == i)
            refs[i] = binaires_reference(i, c) if i else (None, "attendus sans identité")
        if ecarts:
            print(f"Analyse de {len(ecarts)} écart(s)...", flush=True)
            with concurrent.futures.ThreadPoolExecutor(max(1, a.parallele // 2)) as ex:
                list(ex.map(lambda r: analyser(r, sortie, bin_actuel, refs), ecarts))
            for r in ecarts:
                print(f"  {r['nom']} : première image en écart {r.get('premiere') or '?'} (écran : {r.get('premiere_visible') or '-'}) ;"
                      f" diffère : {', '.join(r.get('differe', []))}")

    rapport(resultats, sortie, ident, a.accepter)
    # Verdicts lisibles par un script (outils/fusionner.sh : parties à rejouer pour trouver la fusion fautive).
    import json
    (sortie / "resultats.json").write_text(json.dumps(
        {"binaires": emp, "ident": ident, "parties": {r["nom"]: {"statut": r["statut"], "cache": r.get("cache", False)} for r in resultats}},
        indent=1, ensure_ascii=False) + "\n")
    n_cache = sum(1 for r in resultats if r.get("cache"))
    if n_cache:
        print(f"{n_cache} partie(s) sur {len(resultats)} reprises du cache (mêmes binaires déjà joués en entier)")
    elaguer_resultats()
    # On garde les 10 dernières campagnes (dossiers datés du cache).
    datees = sorted(d for d in CACHE.glob("20??????-??????") if d.is_dir())
    for vieux in datees[:-10]:
        if vieux != sortie:
            shutil.rmtree(vieux, ignore_errors=True)
    lien = CACHE / "dernier"
    if lien.is_symlink() or lien.exists():
        lien.unlink()
    lien.symlink_to(sortie)
    print(f"Rapport : {sortie / 'rapport.html'}")
    if any(r["statut"] == "erreur" for r in resultats):
        return 2
    if any(r["statut"] == "divergence" for r in resultats):
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
