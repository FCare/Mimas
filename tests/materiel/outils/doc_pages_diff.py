#!/usr/bin/env python3
"""Montre, page par page, ce que la doc corrigée (Kronos Team Fixes) change par rapport à la
traduction d'origine. Usage : doc_pages_diff.py <origine.pdf> <corrigée.pdf> <pages,séparées,par,des,virgules>
(numéros imprimés des pages ; il faut pdftotext et pdfinfo)."""
import subprocess,sys,difflib,re
orig,fixe,pages=sys.argv[1],sys.argv[2],[int(v) for v in sys.argv[3].split(',')]
def npages(f): return int(re.search(r'Pages:\s+(\d+)',subprocess.run(['pdfinfo',f],capture_output=True,text=True).stdout).group(1))
def page(f,n):
    t=subprocess.run(['pdftotext','-f',str(n),'-l',str(n),f,'-'],capture_output=True,text=True).stdout
    return [w for w in t.split() if w.lower() not in ('sega','confidential','ktf')]
no=npages(orig); cache={}
def o(n):
    if n not in cache: cache[n]=page(orig,n)
    return cache[n]
# retrouve la page d'origine dont le numéro imprimé correspond : même décalage pour tout le document, cherché une fois
def numero(mots,p): return str(p) in mots[-12:] or str(p) in mots[:12]
dec_f=next(d for d in range(0,40) if sum(numero(page(fixe,p+d),p) for p in (60,61,62))>=2)
dec_o=next(d for d in range(0,40) if sum(numero(o(p+d),p) for p in (60,61,62))>=2)
print('décalages',dec_o,dec_f)
for p in pages:
    a,b=o(p+dec_o),page(fixe,p+dec_f)
    sm=difflib.SequenceMatcher(None,a,b,autojunk=False)
    for tag,i1,i2,j1,j2 in sm.get_opcodes():
        if tag!='equal':
            print('p.%d  -[%s]  +[%s]   (contexte : %s)'%(p,' '.join(a[i1:i2])[:160],' '.join(b[j1:j2])[:260],' '.join(b[max(0,j1-8):j1])))
