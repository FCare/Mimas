import sys, subprocess, collections
core=sys.argv[2]
rows=[l.split() for l in open(sys.argv[1])]
by_obj=collections.defaultdict(list)
for m,obj,off in rows:
    if 'kronos_libretro' in obj: obj=core
    by_obj[obj].append((int(m),off))
res=collections.Counter()
for obj,lst in by_obj.items():
    if obj=='?':
        for m,o in lst: res[(m,'?','?')]+=1
        continue
    offs=sorted(set(o for _,o in lst)); names={}
    for i in range(0,len(offs),2000):
        chunk=offs[i:i+2000]
        out=subprocess.run(['addr2line','-f','-e',obj]+['0x'+o for o in chunk],capture_output=True,text=True).stdout.split('\n')
        for k,o in enumerate(chunk): names[o]=out[2*k] if 2*k<len(out) else '?'
    for m,o in lst: res[(m,names[o],obj.split('/')[-1])]+=1
tot=len(rows); main=sum(1 for r in rows if r[0]=='1')
print(f"{tot} échantillons (1 ms de CPU), fil principal {main}")
for title,mm,den in (("fil principal",1,main),("autres fils",0,tot)):
    print("---",title,"---")
    for (m,n,o),c in sorted(((k,v) for k,v in res.items() if k[0]==mm), key=lambda x:-x[1])[:int(sys.argv[3]) if len(sys.argv)>3 else 25]:
        print(f"{100*c/den:5.1f}%  {n} [{o}]")
