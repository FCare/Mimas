#!/usr/bin/env python3
"""Multiplexeur Video CD (MPEG-1 système, paquets de 2324 octets), calqué sur un vrai Video CD.

Usage : vcdmux.py <video.m1v> <son.mp2> <sortie.mpg> <images/s : 25 ou 29.97>

Pourquoi : le flux multiplexé par ffmpeg (-target pal-vcd) est refusé par la carte MPEG sur console
(VDERR, vidéo en reprise), alors que le même flux élémentaire multiplexé comme sur le Video CD
« Crocodile Dundee II » joue (relevés du 19 décembre, docs/modernisation/MPEG_LOGICIELS.md). Ce que
fait ce multiplexeur, comme le disque réel :
- deux paquets d'en-tête au début : en-tête système de la vidéo (E0H, tampon 46 Ko), puis du son
  (C0H, tampon 4 Ko), chacun complété par un paquet de bourrage ;
- charge utile vidéo toujours paire (la carte la transfère par mots de 16 bits) ;
- premier paquet de son et premier paquet vidéo avec la taille du tampon STD (P-STD), puis PTS (et DTS
  pour les images I et P) sur chaque paquet où commence une unité d'accès ;
- 75 paquets par seconde (SCR + 1/75 s à chaque paquet), départ à SCR 0,4 s, première image
  affichée vers 0,8 s ;
- un paquet n'est envoyé que si le tampon STD du décodeur peut le recevoir (modèle : une unité
  d'accès quitte le tampon à son DTS) ; sinon le secteur reste vide (2324 octets nuls, que
  construire.sh range en sous-mode 60H, canal 0, comme le disque réel).
"""
import sys

PAQUET = 2324
PAQUET_SON = 2304                  # paquets du son : 2304 octets, puis 20 octets nuls dans le secteur
MUX_RATE = 3528                    # en unités de 50 octets/s, comme le disque réel
SCR0 = 0.4
PAR_S = 75.0
TAMPON_V, TAMPON_A = 46 * 1024, 32 * 128


def horloge(v):                    # 33 bits sur 5 octets, avec les bits de marquage
    v = int(round(v * 90000)) & ((1 << 33) - 1)
    return v


def champ_ts(marque, t):
    v = horloge(t)
    return bytes([(marque << 4) | (((v >> 30) & 7) << 1) | 1, (v >> 22) & 0xFF, (((v >> 15) & 0x7F) << 1) | 1,
                  (v >> 7) & 0xFF, ((v & 0x7F) << 1) | 1])


def entete_pack(scr):
    v = horloge(scr)
    return bytes([0, 0, 1, 0xBA, 0x21 | (((v >> 30) & 7) << 1), (v >> 22) & 0xFF, (((v >> 15) & 0x7F) << 1) | 1,
                  (v >> 7) & 0xFF, ((v & 0x7F) << 1) | 1, 0x80 | (MUX_RATE >> 15), (MUX_RATE >> 7) & 0xFF,
                  ((MUX_RATE & 0x7F) << 1) | 1])


def bourrage(n):                   # paquet de bourrage de n octets au total (n >= 6)
    return bytes([0, 0, 1, 0xBE, (n - 6) >> 8, (n - 6) & 0xFF]) + b'\xff' * (n - 6)


def images_video(es, ips):
    """Unités d'accès : (début, fin, type, DTS relatif, PTS relatif) ; en-têtes de séquence et de GOP
    rattachés à l'image qui les suit."""
    pos, i = [], 0
    while True:
        i = es.find(b'\x00\x00\x01', i)
        if i < 0:
            break
        c = es[i + 3]
        if c in (0x00, 0xB3, 0xB8):
            pos.append((i, c))
        i += 3
    aus, debut, base_gop, max_ref = [], 0, 0, -1
    for k, (p, c) in enumerate(pos):
        if c != 0x00:
            continue
        # début de l'unité : premier en-tête de séquence/GOP qui précède directement l'image
        d = p
        j = k - 1
        while j >= 0 and pos[j][1] in (0xB3, 0xB8):
            d = pos[j][0]
            if pos[j][1] == 0xB8 and aus:
                base_gop = max_ref + 1
            j -= 1
        tr = (es[p + 4] << 2) | (es[p + 5] >> 6)
        typ = (es[p + 5] >> 3) & 7
        aff = base_gop + tr
        max_ref = max(max_ref, aff)
        aus.append([d, None, typ, len(aus) / ips, (aff + 1) / ips])
    for k in range(len(aus)):
        aus[k][1] = aus[k + 1][0] if k + 1 < len(aus) else len(es)
    aus[0][0] = 0
    return aus


def trames_son(es):
    debits = [0, 32, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 384]
    freqs = [44100, 48000, 32000]
    aus, i, t = [], 0, 0.0
    while i + 4 <= len(es):
        if es[i] != 0xFF or (es[i + 1] & 0xF0) != 0xF0:
            i += 1
            continue
        br = debits[es[i + 2] >> 4] * 1000
        sr = freqs[(es[i + 2] >> 2) & 3]
        n = 144 * br // sr + ((es[i + 2] >> 1) & 1)
        aus.append([i, i + n, 0, t, t])
        t += 1152 / sr
        i += n
    return aus


def main():
    v = open(sys.argv[1], 'rb').read()
    if len(v) % 2:
        # flux vidéo de longueur impaire (ffmpeg) : avec la charge vidéo paire, le dernier octet ne partait
        # jamais et la boucle ajoutait des paquets vides sans fin (15,7 Go de mémoire, puis l'OOM, le
        # 19 décembre 2026 sur l'intro de WipeoutSaturn) ; un octet nul après le dernier code est permis
        # (bourrage avant un code de début)
        v += b'\x00'
    a = open(sys.argv[2], 'rb').read()
    ips = float(sys.argv[4])
    av, aa = images_video(v, ips), trames_son(a)
    retard = SCR0 + 0.37                   # DTS de la première image (Crocodile Dundee : 0,77 s)
    for u in av:
        u[3] += retard; u[4] += retard
    for u in aa:
        u[3] += retard + 1 / ips; u[4] += retard + 1 / ips   # son calé sur la première image affichée
    out = bytearray()
    scr = SCR0
    # deux paquets d'en-tête système, comme le disque réel
    # (paquet du son : 2304 octets, le secteur finit par 20 octets nuls, comme sur le disque réel)
    for sh, taille in ((bytes.fromhex('000001bb0009801b9101e1ffe0e02e'), PAQUET),
                       (bytes.fromhex('000001bb0009801b9105e0ffc0c020'), PAQUET_SON)):
        p = entete_pack(scr) + sh
        out += p + bourrage(taille - len(p)) + bytes(PAQUET - taille)
        scr += 1 / PAR_S
    flux = {0xE0: [v, av, 0, 0, TAMPON_V, True], 0xC0: [a, aa, 0, 0, TAMPON_A, True]}   # es, aus, envoyé, iau, taille, 1er
    limite = int((len(v) + len(a)) / 2000) + 75 * 60     # garde-fou : au plus une minute de paquets vides de plus
    while flux[0xE0][2] < len(v) or flux[0xC0][2] < len(a):
        if len(out) // PAQUET > limite:
            sys.exit(f"vcdmux : multiplexage bloqué (vidéo {flux[0xE0][2]}/{len(v)}, son {flux[0xC0][2]}/{len(a)})")
        choix, echeance = None, None
        if flux[0xC0][5] and flux[0xC0][2] < len(a):
            flux_ordre = [(0xC0, flux[0xC0])]            # premier paquet : le son, comme le disque réel
        else:
            flux_ordre = list(flux.items())
        for sid, f in flux_ordre:
            es, aus, env, _, taille, prem = f
            if env >= len(es):
                continue
            # occupation du tampon au temps du paquet : octets envoyés moins unités déjà décodées
            sorti = 0
            for u in aus:
                if u[3] <= scr:
                    sorti = u[1]
                else:
                    break
            charge = 2306 - 12 if sid == 0xE0 else 2286 - 7   # charge utile d'un paquet
            if env - sorti + charge > taille:
                continue
            k = next(i for i, u in enumerate(aus) if u[1] > env)
            if echeance is None or aus[k][3] < echeance:
                choix, echeance = sid, aus[k][3]
        if choix is None:
            out += bytes(PAQUET)
            scr += 1 / PAR_S
            continue
        es, aus, env, _, taille, prem = flux[choix]
        p = bytearray(entete_pack(scr))
        lg = PAQUET if choix == 0xE0 else PAQUET_SON
        place = lg - len(p) - 6
        tete = bytearray()
        if prem:
            tete += bytes([0x40 | (0x20 if choix == 0xE0 else 0), 46 if choix == 0xE0 else 32])
        # unité d'accès qui commence dans ce paquet : son PTS (et DTS pour une image I ou P)
        debut = next((u for u in aus if env <= u[0] < env + place - len(tete) - 10), None)
        if debut is not None and (choix == 0xC0 or debut[2] == 3):
            tete += champ_ts(2, debut[4])
        elif debut is not None:
            tete += champ_ts(3, debut[4]) + champ_ts(1, debut[3])
        else:
            tete += b'\x0f'
        n = min(place - len(tete), len(es) - env)
        if choix == 0xE0 and n % 2:
            # charge vidéo paire, comme le disque réel (2296 octets avec PTS/DTS, 2304 sans : un octet de
            # bourrage FFH avant 0FH) : la carte envoie la vidéo au décodeur par mots de 16 bits (DMA
            # vers 0A10001EH) ; une charge impaire décale tout le flux qui suit d'un octet
            tete = bytearray(b'\xff') + tete
            n = min(place - len(tete), len(es) - env)
            if n % 2:
                n -= 1
        pes = bytes([0, 0, 1, choix, (len(tete) + n) >> 8, (len(tete) + n) & 0xFF]) + bytes(tete) + es[env:env + n]
        p += pes
        if len(p) < lg:
            p += bourrage(lg - len(p)) if lg - len(p) >= 6 else b'\xff' * 0   # (fin de flux)
        out += p + bytes(PAQUET - len(p))
        flux[choix][2] = env + n
        flux[choix][5] = False
        scr += 1 / PAR_S
    open(sys.argv[3], 'wb').write(out)
    print(len(out) // PAQUET)


if __name__ == '__main__':
    main()
