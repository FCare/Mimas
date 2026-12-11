#!/usr/bin/env python3
"""Programmes du 68000 pour le banc du bus du son (tests/scsp-bus).

Chaque scénario règle le SCSP (voix qui lisent la mémoire, programme du DSP qui y lit ou écrit,
DMA), attend, puis exécute une longue suite d'accès du 68000 (lectures et écritures de la
mémoire du son et des registres). Le programme est écrit en langage machine par les fonctions
ci-dessous (pas d'assembleur sur la machine).

  programme.py <scénario> <sortie.bin>     (scénarios : programme.py --liste)
"""
import struct, sys

class Prog:
    def __init__(self):
        self.mots = []
    def w(self, *mots):
        for m in mots:
            self.mots.append(m & 0xFFFF)
    def ici(self):
        return 0x400 + 2 * len(self.mots)
    # --- instructions ---
    def move_w_imm_abs(self, imm, adr):      # MOVE.W #imm,(adr).L
        self.w(0x33FC, imm, adr >> 16, adr)
    def movea_l_imm(self, n, imm):           # MOVEA.L #imm,An
        self.w(0x207C | n << 9, imm >> 16, imm)
    def move_l_imm_d(self, n, imm):          # MOVE.L #imm,Dn
        self.w(0x203C | n << 9, imm >> 16, imm)
    def lit_w(self, an, dn=0):               # MOVE.W (An),Dn
        self.w(0x3010 | dn << 9 | an)
    def lit_b(self, an, dn=0):               # MOVE.B (An),Dn
        self.w(0x1010 | dn << 9 | an)
    def lit_l(self, an, dn=0):               # MOVE.L (An),Dn
        self.w(0x2010 | dn << 9 | an)
    def ecrit_w(self, an, dn=0):             # MOVE.W Dn,(An)
        self.w(0x3080 | an << 9 | dn)
    def ecrit_l(self, an, dn=0):             # MOVE.L Dn,(An)
        self.w(0x2080 | an << 9 | dn)
    def copie_w(self, src, dst):             # MOVE.W (As),(Ad)
        self.w(0x3090 | dst << 9 | src)
    def nop(self):
        self.w(0x4E71)
    def attente(self, n):                    # MOVE.W #n,D7 ; DBRA D7,*
        self.w(0x3E3C, n, 0x51CF, 0xFFFE)
    def stop(self):                          # STOP #$2700 ; BRA *
        self.w(0x4E72, 0x2700, 0x60FE)

REG = 0x100000

def voix(p, slots, sa=0x8000, lea=0x40, pcm8=0):
    for s in slots:
        b = REG + 0x20 * s
        p.move_w_imm_abs(sa & 0xFFFF, b + 0x02)
        p.move_w_imm_abs(0, b + 0x04)
        p.move_w_imm_abs(lea, b + 0x06)
        p.move_w_imm_abs(0x001F, b + 0x08)          # AR = 31 : attaque immédiate, pas de déclin
        p.move_w_imm_abs(0x001F, b + 0x0A)
        p.move_w_imm_abs(0x0000, b + 0x0C)
        p.move_w_imm_abs(0x0000, b + 0x10)          # pas : 1 échantillon par échantillon
        p.move_w_imm_abs(0x0820 | pcm8 << 4 | (sa >> 16), b + 0x00)   # KYONB, boucle normale
    if slots:
        p.move_w_imm_abs(0x1820 | pcm8 << 4 | (sa >> 16), REG + 0x20 * slots[0])   # KYONEX

def dsp(p, lectures=(), ecritures=()):
    p.move_w_imm_abs(0x0010, REG + 0x402)            # RBP : tampon du DSP à 20000H, loin du programme
    for pas in sorted(set(lectures) | set(ecritures)):
        w2 = (0x2000 if pas in lectures else 0) | (0x4000 if pas in ecritures else 0)
        b = REG + 0x800 + 8 * pas
        for k, v in enumerate((0, 0, w2, 0)):
            p.move_w_imm_abs(v, b + 2 * k)

def dma(p, mots, drga=0xC00, sens=0):
    p.move_w_imm_abs(0x0000 if not sens else 0x0400, REG + 0x412)   # DMEAL : mémoire 10000H (10400H vers la mémoire)
    p.move_w_imm_abs(0x1000 | drga, REG + 0x414)     # DMEAH = 1, DRGA
    p.move_w_imm_abs(0x1000 | sens << 13 | (mots << 1), REG + 0x416)   # DEXE ; DDIR : 0 mémoire -> registres

def acces(p, motif, n):
    p.movea_l_imm(0, 0x10000)      # A0 : mémoire du son
    p.movea_l_imm(1, 0x10100)      # A1 : mémoire du son (écritures)
    p.movea_l_imm(2, REG + 0x408)  # A2 : registre (CR3, lecture sans effet)
    p.movea_l_imm(3, REG + 0x41E)  # A3 : registre (SCIEB) pour les écritures
    p.move_l_imm_d(0, 0)
    for _ in range(n):
        for m in motif:
            {"lw": lambda: p.lit_w(0), "lb": lambda: p.lit_b(0), "ll": lambda: p.lit_l(0),
             "ew": lambda: p.ecrit_w(1), "el": lambda: p.ecrit_l(1), "cw": lambda: p.copie_w(0, 1),
             "rw": lambda: p.lit_w(2), "xw": lambda: p.ecrit_w(3), "n": p.nop}[m]()

MOTIFS = {"lw": ["lw"], "mix": ["lw", "ew", "lb", "n", "ll", "el", "cw", "rw", "xw", "lw", "n", "n"],
          "ecr": ["ew", "ew", "el", "cw"], "reg": ["rw", "xw", "rw", "lw"]}

def scenario(nom):
    """nom : <voix>-<dsp>-<dma>-<motif>, par exemple 16-mrd8-0-mix : voix 0 à 15, 8 lectures du DSP ;
    dma : nombre de mots, mémoire vers registres, ou r<mots> : registres vers mémoire."""
    v, d, a, m = nom.split("-")
    p = Prog()
    # Le SCSP efface MPRO, MADRS... pendant le premier échantillon après sa remise à zéro (RST de
    # SCSP.sv) : une écriture du 68000 à ce moment est perdue. On attend d'abord.
    p.attente(300)
    slots = list(range(int(v))) if not v.startswith("s") else [int(x) for x in v[1:].split("+")]
    voix(p, slots)
    if d.startswith("mrd"):
        k = int(d[3:]); dsp(p, lectures=range(1, 2 * k, 2) if k <= 64 else range(1, 128, 2))
    elif d.startswith("mwt"):
        k = int(d[3:]); dsp(p, ecritures=range(1, 2 * k, 2))
    elif d.startswith("pas"):   # pas<n> : une lecture du DSP au pas n seul (place des créneaux du DSP)
        dsp(p, lectures=[int(d[3:])])
    p.attente(200)
    if a.startswith("r"): dma(p, int(a[1:]), sens=1)
    elif int(a): dma(p, int(a))
    acces(p, MOTIFS[m], 50 if m == "mix" else 150)
    p.stop()
    img = bytearray(0x10800)
    struct.pack_into(">II", img, 0, 0x1000, 0x400)   # SSP, PC
    for i, m in enumerate(p.mots):
        struct.pack_into(">H", img, 0x400 + 2 * i, m)
    for i in range(0x10000, 0x10800, 2):
        struct.pack_into(">H", img, i, i & 0xFFFF)
    return bytes(img)

# --- programmes de débit : boucle sans fin qui compte ses tours en 1000H (banc matériel) ---
MOTIFS_DEBIT = {
    "lw8": ["lw"] * 8,                      # lectures de la mémoire
    "ew8": ["ew"] * 8,                      # écritures postées
    "rw8": ["rw"] * 8,                      # lectures de registre
    "cw4": ["cw"] * 4,                      # lecture puis écriture
}

def programme_debit(nom):
    """nom : <voix>-<dsp>-<motif de débit>. Rend les mots du programme (chargé en 400H)."""
    v, d, m = nom.split("-")
    p = Prog()
    p.attente(300)
    slots = list(range(int(v))) if not v.startswith("s") else [int(x) for x in v[1:].split("+")]
    voix(p, slots)
    if d.startswith("mrd"):
        k = int(d[3:]); dsp(p, lectures=range(1, 2 * k, 2))
    p.movea_l_imm(0, 0x10000); p.movea_l_imm(1, 0x10100); p.movea_l_imm(2, REG + 0x408)
    p.movea_l_imm(4, 0x1000)
    p.w(0x4294)                                    # CLR.L (A4)
    boucle = len(p.mots)
    for x in MOTIFS_DEBIT[m]:
        {"lw": lambda: p.lit_w(0), "ew": lambda: p.ecrit_w(1), "rw": lambda: p.lit_w(2), "cw": lambda: p.copie_w(0, 1)}[x]()
    p.w(0x5294)                                    # ADDQ.L #1,(A4)
    dep = (boucle - len(p.mots) - 1) * 2
    p.w(0x6000 | (dep & 0xFF))                     # BRA.S boucle
    return p.mots

def image_debit(nom):
    img = bytearray(0x10800)
    struct.pack_into(">II", img, 0, 0x7F000, 0x400)
    for i, m in enumerate(programme_debit(nom)):
        struct.pack_into(">H", img, 0x400 + 2 * i, m)
    for i in range(0x10000, 0x10800, 2):
        struct.pack_into(">H", img, i, i & 0xFFFF)
    return bytes(img)

if __name__ == "__main__":
    if sys.argv[1] == "--liste":
        print("voix (nombre, ou s<n>+<n>...) - dsp (0, mrd<k>, mwt<k>, pas<n>) - dma (mots, r<mots>) - motif (" + ", ".join(MOTIFS) + ")")
        sys.exit(0)
    if sys.argv[1].count("-") == 2:
        open(sys.argv[2], "wb").write(image_debit(sys.argv[1]))
    else:
        open(sys.argv[2], "wb").write(scenario(sys.argv[1]))


def occupation_prevue(nom):
    """Cycles de la mémoire pris par le générateur et le DSP dans un échantillon, d'après le
    scénario : voix s aux cycles 4 (s + 2) + 1 et + 3 ; pas impair k du DSP qui lit ou écrit au
    cycle k + 25 (modulo 128). Relevé sur SCSP.sv ; c'est ce que Kronos calcule (scsp.c)."""
    v, d, a, m = nom.split("-")
    slots = list(range(int(v))) if not v.startswith("s") else [int(x) for x in v[1:].split("+")]
    pcm = set()
    for s in slots:
        pcm |= {(4 * (s + 2) + 1) % 128, (4 * (s + 2) + 3) % 128}
    pas = set()
    if d.startswith("mrd"):
        k = int(d[3:]); pas = set(range(1, 2 * k, 2)) if k <= 64 else set(range(1, 128, 2))
    elif d.startswith("mwt"):
        pas = set(range(1, 2 * int(d[3:]), 2))
    elif d.startswith("pas"):
        pas = {int(d[3:])}
    dsp = {(k + 25) % 128 for k in pas if k % 2 == 1}
    return pcm, dsp
