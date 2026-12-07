#!/usr/bin/env python3
"""Analyse d'une mesure de latence de l'interface autonome (frontend/test/latence.sh).

usage : latence_analyse.py <dossier> [<dossier>...]

Pour chaque dossier (images.csv, presentations.csv, appuis.csv écrits par KRONOS_LATENCE) :
  - étapes d'une image : sondage SDL -> état remis au cœur -> lecture INTBACK -> image rendue
    (video_cb, au VBLANK-IN) -> fin de retro_run -> vkQueuePresentKHR -> affichage (VK_KHR_present_wait) ;
  - appuis injectés : appui -> état remis au cœur -> lecture INTBACK -> affichage de l'image suivante
    (jeu le plus rapide possible : il lit la manette au VBLANK de l'image N et change l'image N+1) ;
  - console de référence pour ce même jeu le plus rapide : attente de l'INTBACK (0 à 1 image),
    puis 39 lignes jusqu'à la ligne 0 de l'image suivante (263 lignes NTSC, image affichée en haut d'écran).
Les temps sont en ms. « médiane / moyenne / 5 % / 95 % / min / max ».
"""
import csv
import statistics
import sys



def lire(chemin):
    with open(chemin, newline="") as f:
        return [{k: (int(v) if v.lstrip("-").isdigit() else v) for k, v in r.items()} for r in csv.DictReader(f)]


def resume(nom, xs):
    xs = sorted(x for x in xs if x is not None)
    if not xs:
        print(f"  {nom:52s} (aucune donnée)")
        return
    q = lambda p: xs[min(len(xs) - 1, int(p * len(xs)))]
    print(f"  {nom:52s} {statistics.median(xs):7.2f} / {statistics.fmean(xs):7.2f} / {q(0.05):7.2f} / {q(0.95):7.2f}"
          f" / {xs[0]:7.2f} / {xs[-1]:7.2f}   (n={len(xs)})")


def analyser(d):
    images = lire(f"{d}/images.csv")
    presents = lire(f"{d}/presentations.csv")
    appuis = lire(f"{d}/appuis.csv")
    ms = lambda ns: ns / 1e6
    # Ignorer le démarrage (chargement du jeu) : les 120 premières images.
    images = images[120:]
    debut = images[0]["t_debut"] if images else 0
    presents = [p for p in presents if p["t_avant"] >= debut]
    modes = sorted({p["mode"] for p in presents})
    print(f"\n== {d} : {len(images)} images émulées, {len(presents)} présentations, mode {', '.join(modes)}")

    # Rythme
    tours = {}
    for i in images:
        tours.setdefault(i["boucle"], []).append(i)
    n_par_tour = [len(v) for v in tours.values()]
    periodes = [ms(b["t_debut"] - a["t_debut"]) for a, b in zip(images, images[1:])]
    resume("intervalle entre deux images émulées", periodes)
    print(f"  tours de boucle à 1 image : {n_par_tour.count(1)}, à 2 images ou plus : {sum(1 for n in n_par_tour if n > 1)}"
          f" (la première image de ces tours n'est jamais affichée)")

    # Étapes d'une image
    print("  étape (ms)                                            médiane / moyenne /     5 % /    95 % /     min /     max")
    resume("sondage SDL -> état remis au cœur", [ms(i["t_debut"] - i["t_sondage"]) for i in images])
    intback = [i for i in images if i["lectures"] >= 2]
    resume("état remis -> lecture INTBACK (dernière lecture)", [ms(i["t_lecture_n"] - i["t_debut"]) for i in intback])
    resume("état remis -> image rendue (video_cb, VBLANK-IN)", [ms(i["t_video"] - i["t_debut"]) for i in images if i["t_video"]])
    resume("état remis -> fin de retro_run", [ms(i["t_fin"] - i["t_debut"]) for i in images])
    resume("  (images avec INTBACK) état remis -> image rendue", [ms(i["t_video"] - i["t_debut"]) for i in intback if i["t_video"]])
    resume("  (images avec INTBACK) état remis -> fin de retro_run", [ms(i["t_fin"] - i["t_debut"]) for i in intback])

    # Présentation : la dernière image émulée du tour est celle présentée à la fin du tour.
    derniere = {b: v[-1] for b, v in tours.items()}
    lignes = []
    for p in presents:
        i = derniere.get(p["boucle"])
        if not i:
            continue
        lignes.append((i, p))
    resume("fin de retro_run -> appel vkQueuePresentKHR", [ms(p["t_avant"] - i["t_fin"]) for i, p in lignes])
    resume("durée de vkQueuePresentKHR", [ms(p["t_apres"] - p["t_avant"]) for i, p in lignes])
    aff = [(i, p) for i, p in lignes if p["t_affiche"]]
    resume("vkQueuePresentKHR -> affiché (present_wait)", [ms(p["t_affiche"] - p["t_avant"]) for i, p in aff])
    resume("image rendue (video_cb) -> affichée", [ms(p["t_affiche"] - i["t_video"]) for i, p in aff if i["t_video"]])
    resume("état remis au cœur -> image de cette image affichée", [ms(p["t_affiche"] - i["t_debut"]) for i, p in aff])
    print(f"  présentations sans retour de present_wait : {len(lignes) - len(aff)}")

    # Appuis injectés
    if not appuis:
        return
    idx = {id(i): k for k, i in enumerate(images)}
    affiche_de = {}  # indice d'image -> première présentation affichée qui la montre
    for i, p in aff:
        affiche_de.setdefault(idx[id(i)], p["t_affiche"])
    vu, smpc, total = [], [], []
    for a in appuis:
        t = a["t_appui"]
        if t < debut:
            continue
        # Première image où le cœur voit l'appui (colonne t_lecture_appui : toute lecture, début
        # de retro_run ou INTBACK ; anciens relevés : état remis au début de l'image).
        if "t_lecture_appui" in images[0]:
            k = next((k for k, i in enumerate(images) if i["t_lecture_appui"] > t and i["lectures"] >= 2), None)
        else:
            k = next((k for k, i in enumerate(images) if i["t_debut"] > t and i["boutons"]), None)
        if k is None or images[k]["t_debut"] - t > 200e6:
            continue
        i = images[k]
        if i["boutons"]:
            vu.append(ms(i["t_debut"] - t))
        smpc.append(ms((i.get("t_lecture_appui") or i["t_lecture_n"]) - t))
        # image suivante (k + 1) ou la première affichée après elle
        k2 = next((j for j in range(k + 1, min(k + 6, len(images))) if j in affiche_de), None)
        if k2 is not None:
            total.append(ms(affiche_de[k2] - t))
    resume("appui -> état remis au cœur (début de retro_run)", vu)
    resume("appui -> vu par le cœur (image dont l'INTBACK le lit)", smpc)
    resume("appui -> image suivante affichée (jeu le plus rapide)", total)
    T = 1000.0 / 59.94
    hw = T / 2 + 39 / 263 * T
    print(f"  console, même jeu le plus rapide (haut de l'image) : {39 / 263 * T:.1f} ms au mieux, {hw:.1f} ms en moyenne,"
          f" {T + 39 / 263 * T:.1f} ms au pire")
    if total:
        m = statistics.fmean(total)
        print(f"  surcoût moyen de l'émulateur sur la console : {m - hw:.1f} ms = {(m - hw) / T:.2f} image"
              f" (total moyen {m:.1f} ms = {m / T:.2f} image)")


if __name__ == "__main__":
    for d in sys.argv[1:]:
        analyser(d)
