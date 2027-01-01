import os,sys,numpy as np
from sec import cut,area
from go import md,worker
from scipy.spatial import cKDTree
def dens(L,st):
    P=[];
    for p,q in zip(L,np.roll(L,-1,0)):
        n=int(np.linalg.norm(q-p)/st)+1;P.append(p+(q-p)*np.arange(n)[:,None]/n)
    return np.concatenate(P)
X,F,_=worker.read_mesh('m04_haiku.bin');G=8192;R=np.rint(X*G*2).astype(np.int64)
for c,name in((2,'z'),(1,'y'),(0,'x')):
    lo,hi=R[:,c].min(),R[:,c].max();row=[]
    for z in np.linspace(.03,.97,24):
        at=int(lo+z*(hi-lo))|1;L=[l for l in cut(R,F,c,at) if area(l)>0];D=[dens(l,20) for l in L];g=min((cKDTree(a).query(b)[0].min() for i,a in enumerate(D) for b in D[:i]),default=np.inf)/(2*G);row.append(f'{at/2/G:.2f}:{len(L)}/{g:.3f}')
    print(name,'place:regions/least gap in m',' '.join(row))
for k in sorted(os.listdir(md.D)):
    X,F,_=worker.read_mesh(k[:-3]+'.bin');V=len(X);print(k[:-3],'through-holes of all surfaces together: ',(2-(V-len(F)//2))//2,'(if one surface)')
