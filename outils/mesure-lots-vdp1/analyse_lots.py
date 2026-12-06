import sys, collections
f=sys.argv[1]; lo,hi=int(sys.argv[2]),int(sys.argv[3])
KIND={0:'lignes',1:'cmd agrandi',2:'effacement',3:'écriture CPU',5:'copie VRAM',6:'texture accès',9:'reste (RBG)',10:'copies lot',11:'remplissages',12:'compte',13:'somme1',14:'somme2',15:'somme3',16:'dépôt',17:'résolution',18:'copie comptes (analyse)'}
TYPE={0:'polygone',1:'quad poly',2:'polyligne',3:'ligne',4:'déformé',5:'quad',-1:'-'}
lots=[]; cur=[]; stats={}
for ln in open(f):
    p=ln.split()
    if p[1]=='S':
        stats[int(p[0])]=tuple(int(x) for x in p[2:]); continue
    if p[1]=='T':
        lots.append((int(p[0]),float(p[2]),cur)); cur=[]; continue
    seq,fr,kind,typ,prog,dx,dy,n,ns=p
    cur.append((int(fr),int(kind),int(typ),int(dx),int(dy),int(n),float(ns)))
sel=[l for l in lots if l[2] and lo<=l[2][0][0]<=hi]
nfr=hi-lo+1
tot=sum(l[1] for l in sel)
print(f"lots {len(sel)} sur {nfr} images ; GPU total {tot/1e6:.1f} ms soit {tot/1e6/nfr:.3f} ms/image ; par lot moy {tot/1e6/max(1,len(sel)):.3f} ms, max {max(l[1] for l in sel)/1e6:.2f} ms")
agg=collections.defaultdict(lambda:[0,0.0,0,0])
for _,_,c in sel:
    for fr,kind,typ,dx,dy,n,ns in c:
        k=(KIND.get(kind,kind), TYPE.get(typ,typ) if kind==0 else '')
        a=agg[k]; a[0]+=1; a[1]+=ns; a[2]+=dx*dy; a[3]+=n
for k,a in sorted(agg.items(), key=lambda x:-x[1][1]):
    print(f"  {k[0]:13s} {k[1]:10s} n={a[0]:7d} ({a[0]/nfr:6.1f}/image) GPU {a[1]/1e6:9.1f} ms ({100*a[1]/tot:5.1f} %) moy {a[1]/a[0]/1e3:7.1f} µs  boîte moy {a[2]/a[0]:8.0f} pts  lignes moy {a[3]/a[0]:6.1f}")
# lignes : coût selon boîte*lignes, et part des petites commandes
L=[(dx*dy,n,ns) for _,_,c in sel for fr,kind,typ,dx,dy,n,ns in c if kind==0]
if L:
    L.sort(key=lambda x:x[2])
    import statistics
    print(f"  dispatchs lignes : médiane {statistics.median(x[2] for x in L)/1e3:.1f} µs, 1er décile {L[len(L)//10][2]/1e3:.1f} µs")
    small=[x for x in L if x[0]*max(1,x[1])<2000]
    print(f"  petites (boîte×lignes<2000) : {len(small)} ({100*len(small)/len(L):.0f} %), {sum(x[2] for x in small)/1e6:.1f} ms, moy {sum(x[2] for x in small)/max(1,len(small))/1e3:.1f} µs (coût fixe dispatch+barrière)")
    for lo_,hi_ in [(0,1e4),(1e4,1e5),(1e5,1e6),(1e6,1e7),(1e7,1e12)]:
        b=[x for x in L if lo_<=x[0]*max(1,x[1])<hi_]
        if b: print(f"  boîte×lignes [{lo_:.0e},{hi_:.0e}) : {len(b):6d} dispatchs, {sum(x[2] for x in b)/1e6:8.1f} ms, moy {sum(x[2] for x in b)/len(b)/1e3:8.1f} µs")
if stats:
    ss=[stats[l[0]] for l in sel if l[0] in stats]
    import statistics
    print(f"  recouvrement par lot : max sur un mot médiane {statistics.median(x[0] for x in ss)}, max {max(x[0] for x in ss)} ; écritures par lot moy {sum(x[1] for x in ss)/len(ss):.0f}")
    res={l[0]:sum(x[6] for x in l[2] if x[1]==17) for l in sel}
    pairs=sorted((stats[k][3],res[k]) for k in res if k in stats)
    n=len(pairs)
    for a,b in [(0,n//2),(n//2,9*n//10),(9*n//10,n)]:
        g=pairs[a:b]
        if g: print(f"  résolution, lots {a}-{b} classés par itérations du tri : itérations moy {sum(x[0] for x in g)/len(g):.0f}, temps moy {sum(x[1] for x in g)/len(g)/1e3:.0f} µs")
print("pires lots :")
for seq,t,c in sorted(sel,key=lambda l:-l[1])[:6]:
    fr=c[0][0]; byk=collections.Counter(); cnt=collections.Counter()
    for x in c: byk[KIND.get(x[1],x[1])]+=x[6]; cnt[KIND.get(x[1],x[1])]+=1
    big=max(c,key=lambda x:x[6])
    st=stats.get(seq)
    if st: print(f"     recouvrement : max {st[0]} écritures sur un mot, {st[1]} écritures sur {st[2]} mots touchés (moy {st[1]/max(1,st[2]):.1f}, 99e centile {st[4]}), itérations du tri {st[3]}")
    print(f"  lot {seq} image {fr} : {t/1e6:.2f} ms, {len(c)} répartitions ; " + ", ".join(f"{k} {cnt[k]}× {v/1e6:.2f} ms" for k,v in byk.most_common(4)) + f" ; plus chère : {KIND.get(big[1])} {TYPE.get(big[2],'')} boîte {big[3]}x{big[4]} lignes {big[5]} {big[6]/1e6:.2f} ms")
