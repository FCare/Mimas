#!/usr/bin/env python3
# Modèle des attentes de la VRAM du VDP2 (le même que Vdp2VramReadWait, vdp2.c), comparé aux mesures
# du VDP2 de MiSTer simulé : outils/temps-sh7604/bbus/modele.py obj/bbus.txt
import collections,sys
scen = {
 "aucun":(0x0000,0x0000,[0xFFFF]*8),
 "a0_plein":(0x0001,0x0000,[0x0444,0x4444]+[0xFFFF]*6),
 "a0_2":(0x0001,0x0000,[0x04FF,0xFFFF]+[0xFFFF]*6),
 "a0_4e":(0x0001,0x0000,[0x0444,0xEEEE]+[0xFFFF]*6),
 "a0_6":(0x0001,0x0000,[0x044F,0x44F4]+[0xFFFF]*6),
 "a0_6_part":(0x0001,0x0100,[0x044F,0x44F4]+[0xFFFF]*6),
 "a01_part":(0x0001,0x0100,[0x044F,0x44F4,0x44FF,0xFFFF]+[0xFFFF]*4),
 "a0_n1off":(0x0001,0x0000,[0x0145,0xFFFF]+[0xFFFF]*6),
 "a0_t7":(0x0001,0x0000,[0x0444,0x444F]+[0xFFFF]*6),
}
def slot(d): return ((d-3)&7) if d>=397 else (d&7)
def code(cyc,b,s,ramctl,bank):
    part = (ramctl>>(8+bank))&1
    bb = b if (b%2==0 or part) else b-1
    w = cyc[bb*2+(s>>2)]
    return (w>>(12-4*(s&3)))&0xF
def busy(bgon,ramctl,cyc,bank,d):
    if 320<=d<=323 or 400<=d<=402 or d==392: return True
    part=(ramctl>>(8+bank))&1
    s=slot(d)
    for b in (bank*2,bank*2+1):
        c=code(cyc,b,s,ramctl,bank)
        if c<=3: k=c; win=(d>=403 or d<304)
        elif c<=7: k=c&3; win=(d>=407 or d<308)
        elif c in (0xC,0xD): k=c-0xC; win=(d>=403 or d<304)
        else:
            if part and c==0xF and (d>=403 or d<320): return 2
            continue
        if win and (bgon>>k)&1: return True
    return False
def free(bgon,ramctl,cyc,bank,d):
    if busy(bgon,ramctl,cyc,bank,d): return False
    part=(ramctl>>(8+bank))&1
    if part and (d>=403 or d<304):
        p=d-1 if d>0 else 426
        if busy(bgon,ramctl,cyc,bank,p) is True: return False   # F (2) avant est permis
    return True
def wait(sc,k):
    bgon,ramctl,cyc=scen[sc]
    d=k//4; n=0
    while not free(bgon,ramctl,cyc,0,d) and n<600:
        n+=1; d+=1
        if d>=427: d=0
    return 10-(k%4)+4*n
ok=bad=0; ex=collections.defaultdict(list)
for l in open(sys.argv[1]):
    sc,g,k,h,n=l.split(); k=int(k); n=int(n)
    w=wait(sc,k)
    if w==n: ok+=1
    else: bad+=1; ex[sc].append((k//4,(n-10+k%4)//4,(w-10+k%4)//4))
print("conformes",ok,"écarts",bad)
for sc,v in ex.items(): print(sc,len(v),v[:12])
