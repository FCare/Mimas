#!/usr/bin/env python3
"""File de fusion commune : fusionner une branche dans master, puis une seule vérification
(campagne de parties rejouées + banc matériel NTSC et PAL) sur la tête de master, partagée par
toutes les fusions arrivées entre-temps. Voir docs/modernisation/VERIFICATION.md.

    outils/fusionner.sh <branche>     fusionne <branche> dans master (dépôt principal), puis attend
                                      la vérification commune qui couvre cette fusion et en donne le verdict
    outils/fusionner.sh --verifier    vérifie la tête de master sans rien fusionner (fusion faite à la main)
    outils/fusionner.sh --etat        dernier commit vérifié, fusions pas encore vérifiées, derniers verdicts

Une seule vérification à la fois (verrou ~/.cache/mimas-fusion/verification.lock). Un fil qui fusionne
pendant une vérification attend la suivante, qui prend la tête du moment et couvre donc toutes les
fusions faites pendant l'attente. En cas d'écart, les commits du lot (premier parent, depuis le dernier
commit vérifié) sont départagés par dichotomie, en ne rejouant que les parties et le banc en écart :
le verdict nomme la première fusion fautive. Les binaires et les résultats sont gardés par empreinte
(tests/parties/binaires.py) : rien n'est rejoué deux fois pour les mêmes sources.

Code de retour : 0 vérifié sans écart ; 1 écart (fusion fautive nommée) ; 2 erreur ou fusion refusée.
"""
import datetime
import fcntl
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

CIBLE = "master"
ETAT = Path.home() / ".cache" / "mimas-fusion"
SRC = ETAT / "src"              # worktree détaché où l'on compile et vérifie les têtes
VERDICTS = ETAT / "verdicts"     # <commit>.json
VERIFIE = ETAT / "verifie"       # dernier commit de master vérifié sans écart
JOURNAL = ETAT / "journal.txt"
GARDER_CAMPAGNES = 10


def git(*args, cwd, ok=False):
    r = subprocess.run(["git", "-C", str(cwd), *args], capture_output=True, text=True)
    if ok:
        return r.returncode == 0
    return r.stdout.strip() if r.returncode == 0 else None


def depot_principal():
    commun = git("rev-parse", "--path-format=absolute", "--git-common-dir", cwd=Path(__file__).resolve().parent)
    return Path(commun).parent


def dire(*m):
    print(*m, flush=True)


def journal(ligne):
    ETAT.mkdir(parents=True, exist_ok=True)
    with open(JOURNAL, "a") as f:
        f.write(f"{datetime.datetime.now():%Y-%m-%d %H:%M:%S} {ligne}\n")


# ---------------------------------------------------------------------------- fusion

def fusionner(depot, branche):
    if not git("rev-parse", "--verify", f"refs/heads/{branche}", cwd=depot):
        dire(f"refus : pas de branche {branche}")
        return None
    ETAT.mkdir(parents=True, exist_ok=True)
    with open(ETAT / "fusion.lock", "w") as v:
        fcntl.flock(v, fcntl.LOCK_EX)
        if git("symbolic-ref", "--short", "HEAD", cwd=depot) != CIBLE:
            dire(f"refus : le dépôt principal {depot} n'est pas sur {CIBLE}")
            return None
        if git("status", "--porcelain", "--untracked-files=no", cwd=depot):
            dire(f"refus : modifications non commitées dans le dépôt principal {depot} :")
            dire(git("status", "--short", "--untracked-files=no", cwd=depot))
            return None
        if git("merge-base", "--is-ancestor", branche, CIBLE, cwd=depot, ok=True):
            dire(f"{branche} est déjà dans {CIBLE} : rien à fusionner")
            return git("rev-parse", CIBLE, cwd=depot)
        r = subprocess.run(["git", "-C", str(depot), "merge", "--no-ff", "--no-edit", branche], capture_output=True, text=True)
        if r.returncode:
            subprocess.run(["git", "-C", str(depot), "merge", "--abort"], capture_output=True)
            dire(f"refus : conflit en fusionnant {branche} ; fusionner {CIBLE} dans la branche (ou la rebaser),")
            dire("résoudre, committer et relancer. Inutile de revérifier la branche : la vérification commune le fera.")
            dire(r.stdout + r.stderr)
            return None
        m = git("rev-parse", "HEAD", cwd=depot)
        dire(f"Fusionné : {branche} -> {CIBLE} ({m[:12]})")
        journal(f"fusion {branche} {m}")
        return m


# ---------------------------------------------------------------------------- vérification d'un commit

def preparer(depot, commit):
    if not SRC.exists():
        subprocess.run(["git", "-C", str(depot), "worktree", "add", "--detach", str(SRC), commit], capture_output=True)
    else:
        subprocess.run(["git", "-C", str(SRC), "checkout", "--detach", "--force", commit], capture_output=True)
    if git("rev-parse", "HEAD", cwd=SRC) != commit:
        return "impossible de préparer les sources"
    build = SRC / "build"
    if not (build / "build.ninja").exists():
        deps = depot / "build" / "_deps"
        defs = [f"-DFETCHCONTENT_SOURCE_DIR_{n.upper()}={deps}/{n}-src" for n in ("glslang", "imgui", "sdl3", "volk")
                if (deps / f"{n}-src").exists()]
        subprocess.run(["cmake", "-S", str(SRC), "-B", str(build), "-G", "Ninja", *defs], capture_output=True)
    dire(f"  compilation de {commit[:12]}...")
    r = subprocess.run(["cmake", "--build", str(build)], capture_output=True, text=True)
    if r.returncode:
        (ETAT / f"compilation-{commit[:12]}.log").write_text(r.stdout + r.stderr)
        return f"ne compile pas ({ETAT}/compilation-{commit[:12]}.log)"
    return None


def tester(depot, commit, parties=None, banc=True):
    """Campagne (toutes les parties, ou celles données qui existent à ce commit) et banc matériel.
    Rend {"ok", "parties": [en écart], "banc": code, "rapport", "erreur"}."""
    res = {"commit": commit, "ok": False, "parties": [], "banc": None, "rapport": None, "erreur": None}
    e = preparer(depot, commit)
    if e:
        res["erreur"] = e
        return res
    env = dict(os.environ, MIMAS_FIL="fusion")
    env.pop("MIMAS_BIN", None)
    existantes = sorted(p.parent.name for p in (SRC / "tests/parties").glob("*/partie.txt"))
    choix = existantes if parties is None else [p for p in parties if p in existantes]
    ok = True
    if choix:
        sortie = ETAT / "campagnes" / f"{datetime.datetime.now():%Y%m%d-%H%M%S}-{commit[:12]}"
        dire(f"  campagne sur {commit[:12]} ({len(choix)} parties)...")
        c = subprocess.run([str(SRC / "tests/campagne.sh"), "--sortie", str(sortie), *choix], env=env,
                           capture_output=True, text=True).returncode
        res["rapport"] = str(sortie / "rapport.html")
        js = sortie / "resultats.json"
        if js.exists():
            st = json.loads(js.read_text())["parties"]
            res["parties"] = sorted(n for n, v in st.items() if v["statut"] in ("divergence", "erreur"))
        elif c:
            res["parties"] = choix
        if c:
            ok = False
            if not res["parties"]:
                res["erreur"] = f"campagne en erreur (code {c}), voir {sortie}"
        anciennes = sorted((ETAT / "campagnes").glob("*"))
        for d in anciennes[:-GARDER_CAMPAGNES]:
            shutil.rmtree(d, ignore_errors=True)
    if banc and not (SRC / "banc-materiel-build" / SRC.name / "sauvegardes-vulkan").exists():
        # La mémoire de sauvegarde persiste d'une passe à l'autre et la toute première passe d'une
        # copie diffère de la référence (BUP PERSISTANCE) : une passe d'amorçage, résultat ignoré.
        dire("  première passe du banc dans cette copie : amorçage de la mémoire de sauvegarde...")
        subprocess.run([str(SRC / "tests/materiel/lancer.sh"), "--tout", str(SRC)], env=env, capture_output=True)
    if banc:
        dire(f"  banc matériel NTSC et PAL sur {commit[:12]}...")
        b = subprocess.run([str(SRC / "tests/materiel/lancer.sh"), "--tout", str(SRC)], env=env,
                           capture_output=True, text=True)
        (ETAT / f"banc-{commit[:12]}.txt").write_text(b.stdout + b.stderr)
        res["banc"] = b.returncode
        if b.returncode:
            ok = False
    res["ok"] = ok
    return res


def sujet(depot, c):
    return git("log", "-1", "--format=%s", c, cwd=depot)


def verifier(depot, tete):
    """Vérifie <tete> ; en cas d'écart, cherche la première fusion fautive du lot."""
    v = VERIFIE.read_text().strip() if VERIFIE.exists() else None
    if v and not git("merge-base", "--is-ancestor", v, tete, cwd=depot, ok=True):
        v = None
    lot = (git("rev-list", "--first-parent", "--reverse", f"{v}..{tete}", cwd=depot) or "").split() if v else [tete]
    dire(f"Vérification commune de {CIBLE} {tete[:12]} : {len(lot)} commit(s) depuis le dernier vérifié"
         f" ({v[:12] if v else 'aucun'})")
    for c in lot:
        dire(f"    {c[:12]} {sujet(depot, c)}")
    (ETAT / "en-cours").write_text(f"{tete}\n{os.getpid()}\n")
    debut = datetime.datetime.now()
    r = tester(depot, tete)
    verdict = {"tete": tete, "depuis": v, "lot": lot, "date": f"{debut:%Y-%m-%d %H:%M}",
               "rapport": r["rapport"], "parties": r["parties"], "banc": r["banc"]}
    if r["ok"]:
        verdict["statut"] = "ok"
        VERIFIE.write_text(tete + "\n")
    elif r["erreur"] and not r["parties"] and not r["banc"]:
        verdict["statut"] = "erreur"
        verdict["erreur"] = r["erreur"]
    else:
        verdict["statut"] = "ecart"
        # Dichotomie sur les commits du lot (premier parent), en ne rejouant que ce qui est en écart.
        bas, haut = -1, len(lot) - 1        # bas : bon connu (v), haut : mauvais connu (tete)
        while haut - bas > 1:
            mil = (bas + haut) // 2
            dire(f"  dichotomie : {lot[mil][:12]} ({sujet(depot, lot[mil])})")
            t = tester(depot, lot[mil], r["parties"], banc=bool(r["banc"]))
            if t["ok"]:
                bas = mil
            else:
                haut = mil
        coupable = lot[haut]
        verdict["coupable"] = coupable
        verdict["sujet"] = sujet(depot, coupable)
        verdict["dichotomie"] = v is not None   # sans commit vérifié de départ, pas de dichotomie possible
    verdict["duree"] = str(datetime.datetime.now() - debut).split(".")[0]
    VERDICTS.mkdir(parents=True, exist_ok=True)
    (VERDICTS / f"{tete}.json").write_text(json.dumps(verdict, indent=1, ensure_ascii=False) + "\n")
    (ETAT / "en-cours").unlink(missing_ok=True)
    journal(f"verification {tete} {verdict['statut']} {verdict.get('coupable', '')} {verdict.get('sujet', '')}")
    return verdict


def afficher(v):
    if v["statut"] == "ok":
        dire(f"VÉRIFIÉ sans écart : {CIBLE} {v['tete'][:12]} ({v['date']}) ; campagne et banc matériel identiques aux attendus.")
        return 0
    if v["statut"] == "erreur":
        dire(f"ERREUR de vérification sur {v['tete'][:12]} : {v.get('erreur')}")
        return 2
    dire(f"ÉCART sur {CIBLE} {v['tete'][:12]} ({v['date']}).")
    if v.get("parties"):
        dire(f"  parties en écart : {', '.join(v['parties'])}")
    if v.get("banc"):
        dire(f"  banc matériel différent de sa référence (code {v['banc']}) : {ETAT}/banc-{v['tete'][:12]}.txt")
    if v.get("rapport"):
        dire(f"  rapport de campagne : {v['rapport']}")
    if v.get("dichotomie"):
        dire(f"  première fusion fautive : {v['coupable'][:12]} {v['sujet']}")
    else:
        dire(f"  pas de commit vérifié avant ce lot : fautif à chercher dans {v['coupable'][:12]} et avant")
    return 1


def verdict_couvrant(depot, m):
    """Verdict le plus récent dont la tête contient le commit m."""
    meilleurs = []
    for f in VERDICTS.glob("*.json") if VERDICTS.exists() else []:
        v = json.loads(f.read_text())
        # une vérification qui n'a pas pu se faire (compilation impossible) ne couvre rien :
        # la relancer doit recompiler, pas répéter l'erreur
        if v.get("statut") == "erreur":
            continue
        if git("merge-base", "--is-ancestor", m, v["tete"], cwd=depot, ok=True):
            meilleurs.append((f.stat().st_mtime, v))
    return max(meilleurs, key=lambda x: x[0])[1] if meilleurs else None


def attendre_et_verifier(depot, m):
    ETAT.mkdir(parents=True, exist_ok=True)
    with open(ETAT / "verification.lock", "w") as verrou:
        try:
            fcntl.flock(verrou, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            en = (ETAT / "en-cours").read_text().split() if (ETAT / "en-cours").exists() else ["?"]
            dire(f"Une vérification commune est en cours ({CIBLE} {en[0][:12]}) ; j'attends la suivante, qui couvrira cette fusion.")
            fcntl.flock(verrou, fcntl.LOCK_EX)
        v = verdict_couvrant(depot, m) if m else None
        if v:
            dire("Cette fusion est couverte par une vérification déjà faite.")
            return afficher(v)
        tete = git("rev-parse", CIBLE, cwd=depot)
        return afficher(verifier(depot, tete))


def etat(depot):
    v = VERIFIE.read_text().strip() if VERIFIE.exists() else None
    dire(f"Dernier commit de {CIBLE} vérifié sans écart : {v[:12] + ' ' + sujet(depot, v) if v else 'aucun'}")
    if (ETAT / "en-cours").exists():
        dire(f"Vérification en cours : {(ETAT / 'en-cours').read_text().split()[0][:12]}")
    if v:
        reste = git("log", "--first-parent", "--format=%h %s", f"{v}..{CIBLE}", cwd=depot)
        dire("Pas encore vérifié :" + (("\n  " + reste.replace("\n", "\n  ")) if reste else " rien"))
    if VERDICTS.exists():
        dire("Derniers verdicts :")
        for f in sorted(VERDICTS.glob("*.json"), key=lambda f: f.stat().st_mtime)[-5:]:
            x = json.loads(f.read_text())
            dire(f"  {x['date']} {x['tete'][:12]} {x['statut']} {x.get('sujet', '')}")
    return 0


def main(argv):
    depot = depot_principal()
    if argv == ["--etat"]:
        return etat(depot)
    if argv == ["--verifier"]:
        return attendre_et_verifier(depot, git("rev-parse", CIBLE, cwd=depot))
    if len(argv) == 1 and not argv[0].startswith("-"):
        m = fusionner(depot, argv[0])
        if not m:
            return 2
        return attendre_et_verifier(depot, m)
    print(__doc__, file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
