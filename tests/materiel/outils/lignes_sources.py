#!/usr/bin/env python3
"""Pour trier un écart de scène à modèle : dit quelles lignes et quelles colonnes du plan la
capture affiche réellement, en faisant rendre au modèle le même état un axe à la fois.
Usage : lignes_sources.py "<nom de scène>" ... (après un passage de lancer.sh en OpenGL)."""
import sys,re,glob,subprocess
sys.path.insert(0,'tests/materiel/outils')
from rapport import lire_ppm,chaine
B='banc-materiel-build/banc-materiel/opengl.scene-'
import tempfile
S=tempfile.mkdtemp()+'/'
noms={}
for f in glob.glob(B+'*.att'):
    a=open(f,'rb').read(); noms[chaine(a[:28])]=int(re.search(r'scene-(\d+)',f).group(1))
def rendu(e):
    open(S+'e.etat','wb').write(e); subprocess.run(['banc-materiel-build/banc-materiel/vdp2ref',S+'e.etat',S+'e.ppm'],check=True); return lire_ppm(S+'e.ppm')[2]
def setreg(e,a,v): e[4+a]=(v>>8)&255; e[5+a]=v&255
def ligne(d,y): return bytes(v>>3 for v in d[y*960:(y+1)*960])
def colonne(d,x): return bytes(v>>3 for y in range(224) for v in d[(y*320+x)*3:(y*320+x)*3+3])
for nom in sys.argv[1:]:
    n=noms[nom]; e=bytearray(open(B+'%d.etat'%n,'rb').read()); c=lire_ppm(B+'%d.ppm'%n)[2]
    reg=lambda a:(e[4+a]<<8)|e[5+a]
    zx=(reg(0x78)<<8)|(reg(0x7A)>>8); zy=(reg(0x7C)<<8)|(reg(0x7E)>>8); sy=(reg(0x74)<<8)|(reg(0x76)>>8); sx=(reg(0x70)<<8)|(reg(0x72)>>8)
    # lignes : même réglage horizontal, vertical à 1 sans mosaïque verticale, on balaie le plan
    e2=bytearray(e); setreg(e2,0x7C,1); setreg(e2,0x7E,0); setreg(e2,0x76,0); setreg(e2,0x22,reg(0x22)&0x0FFF)
    src={}
    for oy in range(0,2048,224):
        setreg(e2,0x74,oy&0x7FF); m=rendu(e2)
        for y in range(224): src.setdefault(ligne(m,y),(oy+y)&0x7FF)
    lig=[src.get(ligne(c,y)) for y in range(12)]
    att=[((sy+zy*(y-(y%(((reg(0x22)>>12)&15)+1) if reg(0x22)&1 else 0)))>>8)&0x7FF for y in range(12)]
    print(nom,'\n  lignes sources Kronos',lig,'\n  lignes sources modèle',att)
    e3=bytearray(e); setreg(e3,0x78,1); setreg(e3,0x7A,0); setreg(e3,0x72,0); setreg(e3,0x22,reg(0x22)&0xF0FF)
    srcx={}
    for ox in range(0,2048,320):
        setreg(e3,0x70,ox&0x7FF); m=rendu(e3)
        for x in range(320): srcx.setdefault(colonne(m,x),(ox+x)&0x7FF)
    col=[srcx.get(colonne(c,x)) for x in range(12)]
    attx=[((sx+zx*x)>>8)&0x7FF for x in range(12)]
    print('  colonnes sources Kronos',col,'\n  colonnes sources modèle',attx)
