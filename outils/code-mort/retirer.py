#!/usr/bin/env python3
"""Retire des définitions C de premier niveau et leurs prototypes.

  outils/code-mort/retirer.py <fichier.c> <nom>... [--entetes <fichier.h>...]

Pour chaque nom : la définition (fonction ou variable globale, avec les lignes de type qui
la précèdent et le commentaire collé au-dessus) est retirée du fichier .c ; les prototypes
`... nom(...);` et déclarations `extern ... nom...;` sont retirés des en-têtes donnés.
Outil d'édition mécanique : relire le diff et recompiler ensuite (les candidats viennent
d'analyse.sh et ont été vérifiés à la main).
"""
import re
import sys


def niveau_zero(lignes):
    """Profondeur d'accolades au début de chaque ligne (commentaires et chaînes ignorés grossièrement)."""
    prof, res, dans_com, cpp = 0, [], False, False
    for l in lignes:
        res.append(prof)
        t = l.strip()
        if t.startswith('#if') and '__cplusplus' in t:
            cpp = True     # « extern "C" { » et « } » des en-têtes : ne comptent pas
        elif cpp and t.startswith('#endif'):
            cpp = False
        if cpp or t.startswith('#'):
            continue
        i = 0
        while i < len(l):
            if dans_com:
                j = l.find('*/', i)
                if j < 0:
                    break
                dans_com, i = False, j + 2
                continue
            c = l[i]
            if l.startswith('//', i):
                break
            if l.startswith('/*', i):
                dans_com, i = True, i + 2
                continue
            if c in '"\'':
                j = i + 1
                while j < len(l) and l[j] != c:
                    j += 2 if l[j] == '\\' else 1
                i = j + 1
                continue
            if c == '{':
                prof += 1
            elif c == '}':
                prof -= 1
            i += 1
    return res


def code(l):
    """La ligne sans ses commentaires de fin (// ... ou /* ... */)."""
    l = re.sub(r'/\*.*?\*/', '', l)
    k = l.find('//')
    return (l if k < 0 else l[:k]).rstrip()


def debut_bloc(lignes, i):
    """Remonte sur les lignes de type (« static u32 FASTCALL ») et le commentaire collé."""
    while i > 0:
        p = code(lignes[i - 1]).strip()
        if p and not p.endswith((';', '}', '{', '*/')) and not p.startswith(('#', '//', '/*', '*')):
            i -= 1
        else:
            break
    while i > 0 and lignes[i - 1].strip().startswith(('//', '/*', '*')) and not lignes[i - 1].strip().startswith('////'):
        i -= 1
    return i


def retirer_definition(lignes, nom):
    prof = niveau_zero(lignes)
    motif = re.compile(r'(^|[\s\*])' + re.escape(nom) + r'\s*(\(|\[|=|;)')
    for i, l in enumerate(lignes):
        if prof[i] != 0 or l.lstrip().startswith(('#', '//', '*', '/*')) or not motif.search(l):
            continue
        if l.lstrip().startswith(('return', 'if', 'else')) or 'extern' in l:
            continue
        # fin : accolade fermante qui ramène au niveau 0, ou point-virgule au niveau 0
        j = i
        while j < len(lignes):
            fin_prof = prof[j + 1] if j + 1 < len(prof) else 0
            if '{' in ''.join(lignes[i:j + 1]):
                if fin_prof == 0 and '}' in lignes[j]:
                    break
            elif code(lignes[j]).endswith(';') and fin_prof == 0:
                break
            j += 1
        if j >= len(lignes):
            print(f'{nom} : fin de définition introuvable (accolades déséquilibrées par le préprocesseur ?), rien retiré',
                  file=sys.stderr)
            return False
        if '(' in code(l) and code(lignes[j]).endswith(';') and '{' not in ''.join(lignes[i:j + 1]) and '=' not in code(l):
            continue   # prototype dans le .c : laissé, traité comme dans un en-tête
        d = debut_bloc(lignes, i)
        del lignes[d:j + 1]
        while d < len(lignes) and d > 0 and not lignes[d].strip() and not lignes[d - 1].strip():
            del lignes[d]
        return True
    return False


def retirer_prototypes(lignes, nom):
    # prototypes de fonction, ou déclarations extern de variables (jamais un membre de structure)
    motif = re.compile(r'(^|[\s\*])' + re.escape(nom) + r'\s*\(')
    motif_var = re.compile(r'^\s*extern\b.*[\s\*]' + re.escape(nom) + r'\s*(\[[^]]*\])*\s*;')
    n, i = 0, 0
    prof = niveau_zero(lignes)   # au niveau 0 seulement : jamais un appel dans un corps de fonction
    while i < len(lignes):
        l = lignes[i]
        if prof[i] == 0 and (motif.search(l) or motif_var.search(l)) and not l.lstrip().startswith(('#', '//', '*', 'return')) and '{' not in l:
            j = i
            while not code(lignes[j]).endswith(';') and j + 1 < len(lignes) and j - i < 6:
                j += 1
            if code(lignes[j]).endswith(';'):
                del lignes[i:j + 1]
                del prof[i:j + 1]
                n += 1
                continue
        i += 1
    return n


def lire(chemin):
    # latin-1 et newline='' : relecture octet pour octet (fichiers en ISO-8859-1, fins de ligne CRLF)
    with open(chemin, encoding='latin-1', newline='') as f:
        return f.read().split('\n')


def ecrire(chemin, lignes):
    with open(chemin, 'w', encoding='latin-1', newline='') as f:
        f.write('\n'.join(lignes))


def main():
    args = sys.argv[1:]
    entetes = []
    if '--entetes' in args:
        k = args.index('--entetes')
        args, entetes = args[:k], args[k + 1:]
    src, noms = args[0], args[1:]
    lignes = lire(src)
    for nom in noms:
        if not retirer_definition(lignes, nom):
            print(f'{src}: définition de {nom} introuvable', file=sys.stderr)
        retirer_prototypes(lignes, nom)
    ecrire(src, lignes)
    for h in entetes:
        hl = lire(h)
        for nom in noms:
            retirer_prototypes(hl, nom)
        ecrire(h, hl)


if __name__ == '__main__':
    main()
