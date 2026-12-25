#!/usr/bin/env python3
"""Reçoit les rapports d'erreur de Mimas pour Android et les range, un fichier par rapport.

Seul programme exposé à Internet : il n'a aucune clé, ne lit rien du contenu et ne rend jamais un rapport.
  POST /rapport   {"type": "plantage" | "demande", "telephone": "3f9a...", "commentaire": "...", "texte": "..."}  ->  {"id": "..."}
  GET  /          état du service
Le même rapport envoyé deux fois (commentaire mis à part) garde le même identifiant et n'est rangé qu'une fois.
"""
import hashlib
import json
import os
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

RECUS = Path(os.environ.get("RECUS", "/donnees/recus"))
TAILLE_MAX = 2 * 1024 * 1024
PAR_JOUR = int(os.environ.get("RAPPORTS_PAR_JOUR", "200"))
TYPES = ("plantage", "demande")


class Refus(Exception):
    def __init__(self, code, raison):
        super().__init__(raison)
        self.code = code


def ranger(corps):
    try:
        r = json.loads(corps)
        propre = {"type": r["type"], "telephone": r.get("telephone", ""), "commentaire": r.get("commentaire", ""), "texte": r["texte"]}
    except (ValueError, KeyError, TypeError, AttributeError):
        raise Refus(400, "rapport illisible")
    if propre["type"] not in TYPES or not all(isinstance(v, str) for v in propre.values()) or not propre["texte"] \
            or len(propre["telephone"]) > 32 or not (propre["telephone"] + "0").isalnum():
        raise Refus(400, "rapport illisible")
    ident = hashlib.sha256((propre["telephone"] + propre["texte"]).encode()).hexdigest()[:16]
    fichier = RECUS / f"{ident}.json"
    if not fichier.exists():
        depuis = time.time() - 86400
        if sum(f.stat().st_mtime > depuis for f in RECUS.glob("*.json")) >= PAR_JOUR:
            raise Refus(429, "trop de rapports aujourd'hui")
        propre["recu"] = time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime())
        provisoire = RECUS / f"{ident}.{time.monotonic_ns()}.tmp"
        provisoire.write_text(json.dumps(propre, ensure_ascii=False), encoding="utf-8")
        provisoire.rename(fichier)
    return ident


class Service(BaseHTTPRequestHandler):
    timeout = 30
    server_version = "mimas-rapports"
    sys_version = ""

    def rendre(self, code, objet):
        b = json.dumps(objet, ensure_ascii=False).encode()
        self.send_response(code)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(b)))
        self.send_header("Connection", "close")
        self.end_headers()
        self.wfile.write(b)
        self.close_connection = True

    def do_GET(self):
        self.rendre(*((200, {"service": "rapports d'erreur de Mimas"}) if self.path == "/" else (404, {"erreur": "inconnu"})))

    def do_POST(self):
        try:
            if self.path != "/rapport":
                raise Refus(404, "inconnu")
            taille = self.headers.get("Content-Length", "")
            if not taille.isdecimal():
                raise Refus(411, "taille absente")
            if int(taille) > TAILLE_MAX:
                raise Refus(413, "rapport trop gros")
            ident = ranger(self.rfile.read(int(taille)))
            self.log_message("rapport %s", ident)
            self.rendre(200, {"id": ident})
        except Refus as e:
            self.rendre(e.code, {"erreur": str(e)})


if __name__ == "__main__":
    RECUS.mkdir(parents=True, exist_ok=True)
    ThreadingHTTPServer(("", int(os.environ.get("PORT", "8000"))), Service).serve_forever()
