#!/usr/bin/env python3
"""Binaires canoniques : un seul jeu de binaires (kronos-run, kronos_libretro.so) par état des sources.

Deux compilations des mêmes sources dans deux worktrees ne donnent pas les mêmes octets (chemins dans
les infos de débogage) : sans précaution, un résultat de test noté pour l'un ne servirait jamais à
l'autre. On range donc les binaires par « clé des sources » (arbre git de CMakeLists.txt, yabause/ et
frontend/, plus les réglages de compilation de CMakeCache.txt) dans ~/.cache/kronos-campagne/binaires/
src-<clé>, et les scripts de test utilisent cette copie quand elle existe. Les résultats sont ensuite
gardés par empreinte (sha256) de ces binaires : tests/parties/campagne.py et tests/materiel/lancer.sh.

    tests/parties/binaires.py <commit ou branche>   dossier des binaires de ce commit (construits au besoin,
                                                    dans ~/.cache/kronos-campagne/reference-src) ; ex. l'« avant »
                                                    d'une comparaison : KRONOS_BIN=$(tests/parties/binaires.py modernisation)
    tests/parties/binaires.py --adopter <racine>    après compilation de <racine>/build : dossier canonique
                                                    (créé à partir de build s'il manque) ; rien si les sources
                                                    ont des modifications non commitées
    tests/parties/binaires.py --empreinte <dossier> empreinte des binaires d'un dossier
"""
import fcntl
import hashlib
import os
import shutil
import subprocess
import sys
from pathlib import Path

CACHE = Path.home() / ".cache" / "kronos-campagne"
BINAIRES = CACHE / "binaires"
# Ce qui entre dans les binaires. Le reste (tests/, docs/, outils/) peut changer sans recompiler.
SOURCES = ["CMakeLists.txt", "yabause", "frontend"]
# Réglages de CMakeCache.txt qui changent le code produit.
REGLAGES = ("CMAKE_BUILD_TYPE", "CMAKE_C_FLAGS", "CMAKE_CXX_FLAGS", "CMAKE_C_COMPILER", "CMAKE_CXX_COMPILER")
GARDER = 40   # dossiers canoniques gardés (les plus récemment utilisés), ~70 Mo chacun


def git(depot, *args):
    r = subprocess.run(["git", "-C", str(depot), *args], capture_output=True, text=True)
    return r.stdout.strip() if r.returncode == 0 else None


def reglages(build):
    """Lignes de CMakeCache.txt qui comptent (vide si pas encore configuré)."""
    f = Path(build) / "CMakeCache.txt"
    if not f.exists():
        return ""
    garde = []
    for ligne in f.read_text(errors="replace").splitlines():
        nom = ligne.split(":", 1)[0]
        if nom in REGLAGES:
            garde.append(ligne)
    return "\n".join(sorted(garde))


def cle_sources(depot, rev, build):
    arbre = git(depot, "ls-tree", rev, "--", *SOURCES)
    if not arbre:
        return None
    return hashlib.sha256((arbre + "\n" + reglages(build)).encode()).hexdigest()[:16]


def sources_propres(depot):
    """Vrai si les fichiers suivis des sources n'ont pas de modification (les non suivis sont ignorés)."""
    etat = git(depot, "status", "--porcelain", "--untracked-files=no", "--", *SOURCES)
    return etat == ""


def empreinte(dossier):
    """sha256 de kronos-run et kronos_libretro.so, notée dans <dossier>/empreinte pour un dossier canonique."""
    d = Path(dossier)
    note = d / "empreinte"
    if note.exists() and note.stat().st_mtime >= max((d / f).stat().st_mtime for f in ("kronos-run", "kronos_libretro.so")):
        return note.read_text().strip()
    h = hashlib.sha256()
    for f in ("kronos-run", "kronos_libretro.so"):
        with open(d / f, "rb") as fh:
            for bloc in iter(lambda: fh.read(1 << 20), b""):
                h.update(bloc)
    e = h.hexdigest()[:16]
    if d.parent == BINAIRES:
        try:
            note.write_text(e + "\n")
        except OSError:
            pass
    return e


def canonique(cle):
    d = BINAIRES / f"src-{cle}"
    if (d / "kronos-run").exists() and (d / "kronos_libretro.so").exists():
        os.utime(d)   # utilisé : gardé par l'élagage
        return d
    return None


def ranger(cle, run, so):
    """Copie les binaires dans le dossier canonique (sans écraser si un autre fil l'a fait entre-temps)."""
    d = BINAIRES / f"src-{cle}"
    tmp = BINAIRES / f".src-{cle}.{os.getpid()}"
    tmp.mkdir(parents=True, exist_ok=True)
    shutil.copy2(run, tmp / "kronos-run")
    shutil.copy2(so, tmp / "kronos_libretro.so")
    try:
        tmp.rename(d)
    except OSError:
        shutil.rmtree(tmp, ignore_errors=True)
    elaguer()
    return canonique(cle)


def elaguer():
    ds = sorted((d for d in BINAIRES.glob("src-*") if d.is_dir()), key=lambda d: d.stat().st_mtime)
    for d in ds[:-GARDER]:
        shutil.rmtree(d, ignore_errors=True)


def adopter(racine):
    """Binaires canoniques des sources de <racine> (compilées dans <racine>/build), ou None si modifiées."""
    racine = Path(racine)
    build = racine / "build"
    run, so = build / "frontend" / "kronos-run", build / "yabause/src/libretro/kronos_libretro.so"
    if not run.exists() or not so.exists() or not sources_propres(racine):
        return None
    cle = cle_sources(racine, "HEAD", build)
    if not cle:
        return None
    return canonique(cle) or ranger(cle, run, so)


def construire(rev, depot=None):
    """Binaires canoniques d'un commit : cache, sinon compilés dans reference-src (un seul fil à la fois)."""
    depot = Path(depot or Path(__file__).resolve().parent.parent.parent)
    commit = git(depot, "rev-parse", "--verify", f"{rev}^{{commit}}")
    if not commit:
        return None, f"{rev} introuvable"
    src = CACHE / "reference-src"
    build = src / "build"
    cle = cle_sources(depot, commit, build)
    d = cle and canonique(cle)
    if d:
        return d, "cache"
    CACHE.mkdir(parents=True, exist_ok=True)
    with open(CACHE / "reference-src.lock", "w") as verrou:
        fcntl.flock(verrou, fcntl.LOCK_EX)
        cle = cle_sources(depot, commit, build)   # un autre fil a pu le faire pendant l'attente
        d = cle and canonique(cle)
        if d:
            return d, "cache"
        if not src.exists():
            subprocess.run(["git", "-C", str(depot), "worktree", "add", "--detach", str(src), commit], capture_output=True)
        elif subprocess.run(["git", "-C", str(src), "checkout", "--detach", "--force", commit], capture_output=True).returncode:
            return None, f"commit {commit[:12]} introuvable"
        if not src.exists():
            return None, f"impossible de préparer les sources du commit {commit[:12]}"
        if not (build / "build.ninja").exists():
            deps = depot / "build" / "_deps"
            defs = [f"-DFETCHCONTENT_SOURCE_DIR_{n.upper()}={deps}/{n}-src" for n in ("glslang", "imgui", "sdl3", "volk")
                    if (deps / f"{n}-src").exists()]
            subprocess.run(["cmake", "-S", str(src), "-B", str(build), "-G", "Ninja", *defs], capture_output=True)
        print(f"  construction des binaires du commit {commit[:12]}...", file=sys.stderr, flush=True)
        r = subprocess.run(["cmake", "--build", str(build)], capture_output=True, text=True)
        if r.returncode:
            journal = CACHE / f"construction-{commit[:12]}.log"
            journal.write_text(r.stdout + r.stderr)
            return None, f"construction du commit {commit[:12]} en échec ({journal})"
        cle = cle_sources(depot, commit, build)
        return ranger(cle, build / "frontend" / "kronos-run", build / "yabause/src/libretro/kronos_libretro.so"), "reconstruits"


def main(argv):
    if len(argv) == 2 and argv[0] == "--adopter":
        d = adopter(argv[1])
        if d:
            print(d)
        return 0
    if len(argv) == 2 and argv[0] == "--empreinte":
        print(empreinte(argv[1]))
        return 0
    if len(argv) == 1 and not argv[0].startswith("-"):
        d, info = construire(argv[0])
        if not d:
            print(f"erreur : {info}", file=sys.stderr)
            return 2
        print(d)
        return 0
    print(__doc__, file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
