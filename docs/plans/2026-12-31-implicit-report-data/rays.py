import sys,os,numpy as np
from go import run,md,worker
from concurrent.futures import ThreadPoolExecutor
K=[k[:-3] for k in sorted(os.listdir(md.D))]
def one(k):
    o,h,sp=run(k,k+'.bin');t=[l for l in o.splitlines() if 'rays' in l];X,F,_=worker.read_mesh(k+'.bin');q=np.fromfile(k+'.bin.rays').reshape(-1,9)
    n=np.cross(X[F[:,1]]-X[F[:,0]],X[F[:,2]]-X[F[:,0]]);A=np.linalg.norm(n,axis=1)/2;n/=np.maximum(2*A,1e-300)[:,None]
    # faces of the body may be in another order than the mesh: find them by the nearest centre
    from scipy.spatial import cKDTree
    c=cKDTree(X[F].mean(1));d1,a=c.query(q[:,:3]);g=(q[:,6+0]>-1e99)
    ok=q[:,8]>=0;d2,b=c.query(q[:,4:7]);op=(n[a]*n[b]).sum(1)<-.5;big=(A[a]>.1*h*h)&(A[b]>.1*h*h)
    w=ok&op&big;v=q[:,3]/h
    s=lambda m:f'{v[m].min():.3f}' if m.any() else '-';i=np.where(w)[0][v[w].argmin()]
    wt=A[a[w]];o_=np.argsort(v[w]);cu=np.cumsum(wt[o_])/wt.sum();p=lambda z:v[w][o_][np.searchsorted(cu,z)]
    return f'{k:12s} {t} samples {len(q)} min all {s(ok)} opposed {s(ok&op)} opposed+area {s(w)} cells = {q[i,3]:.4g} {sp["unit"]} at {np.round(q[i,:3],2)}; area 0.1 % {p(.001):.2f} 1 % {p(.01):.2f} cells'
with ThreadPoolExecutor(2) as P:
    for r in P.map(one,K):print(r,flush=True)
