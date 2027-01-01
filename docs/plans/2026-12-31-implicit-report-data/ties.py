# sections exactly at planes through many vertices: a vertex in the plane counts as above it, or as below it. No grid is needed.
import os,sys,numpy as np
from go import run,md,worker
from concurrent.futures import ThreadPoolExecutor
def cut(X,F,nrm,at,rule):
    d=X@nrm-at;s=d>=0 if rule=='below' else d>0;f=F[(s[F].any(1))&(~s[F].all(1))];nxt={}
    for t in f:
        for k in range(3):
            p,q=t[k],t[(k+1)%3]
            if s[p]!=s[q]:
                e=(min(p,q),max(p,q))
                if s[p]:a=e
                else:b=e
        assert a not in nxt;nxt[a]=b
    loops=[]
    while nxt:
        st,e=next(iter(nxt.items()));L=[st];del nxt[st]
        while e!=st:L.append(e);e=nxt.pop(e)
        E=np.array(L);P,Q=X[E[:,0]],X[E[:,1]];u=d[E[:,0]]/(d[E[:,0]]-d[E[:,1]]);loops.append(P+u[:,None]*(Q-P))
    return loops
def area(L,nrm):
    P=L-L[0];return .5*float(np.cross(P[1:-1],P[2:]).sum(0)@nrm) if len(L)>2 else 0.
def one(k):
    o,h,sp=run(k,k+'.bin');X,F,_=worker.read_mesh(k+'.bin');rng=np.random.default_rng(3);n=0;diff=0;on=0;rel=0
    th=.7;c,s=np.cos(th),np.sin(th);a=np.array([1,2,.5]);a/=np.linalg.norm(a);K=np.array([[0,-a[2],a[1]],[a[2],0,-a[0]],[-a[1],a[0],0]]);Rm=np.eye(3)+s*K+(1-c)*K@K
    Y=X@Rm.T+[1000,-500,70]
    for ax in range(3):
        v,m=np.unique(X[:,ax],return_counts=True)
        for z in [*v[np.argsort(-m)[:4]],*rng.choice(v,4)]:
            e=np.eye(3)[ax];A=[sum(area(l,e) for l in cut(X,F,e,z,r)) for r in('below','above')]
            # the same plane, with the model turned and moved far away: every vertex on it now rounds to one side or the other
            e2=Rm@e;B=sum(area(l,e2) for l in cut(Y,F,e2,z+float(e2@[1000,-500,70]),'above'));n+=1;on+=int((X[:,ax]==z).sum()>50)
            lo,hi=sorted(A);w=max(lo-B,B-hi,0)/h/h;rel=max(rel,w);diff+=abs(A[0]-A[1])>h*h
    os.remove(k+'.bin');os.path.exists(k+'.bin.rays') and os.remove(k+'.bin.rays')
    return f'{k}: {n} planes through vertices, {on} with more than 50 in the plane; all outlines close with both rules and when turned; the two rules differ by over a cell2 in {diff}; turned area outside the two by at most {rel:.3f} cells2'
with ThreadPoolExecutor(2) as P:
    for r in P.map(one,[k[:-3] for k in sorted(os.listdir(md.D))]):print(r,flush=True)
