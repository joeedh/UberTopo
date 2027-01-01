import os,sys,numpy as np
from go import md,worker
from sec import cut,area
from scipy.spatial import cKDTree
from scipy.sparse import coo_matrix
from scipy.sparse.csgraph import connected_components
for k in sorted(os.listdir(md.D)):
    k=k[:-3];X,F,_=worker.read_mesh(k+'.bin');sp=md.T[k.split('_')[0]]['space'];h=worker.cell(sp);u={'m':1,'cm':.01,'mm':.001}[sp['unit']];q=np.fromfile(k+'.bin.rays').reshape(-1,9)
    n=np.cross(X[F[:,1]]-X[F[:,0]],X[F[:,2]]-X[F[:,0]]);A=np.linalg.norm(n,axis=1)/2;n/=np.maximum(2*A,1e-300)[:,None];c=cKDTree(X[F].mean(1));a=c.query(q[:,:3])[1];b=c.query(q[:,4:7])[1];ok=q[:,8]>=0
    e=np.sort(np.concatenate([F[:,[0,1]],F[:,[1,2]],F[:,[2,0]]]),1);t=np.tile(np.arange(len(F)),3);o=np.lexsort((e[:,1],e[:,0]));t=t[o].reshape(-1,2);out=[]
    for ang in(60,45,30):
        w=ok&((n[a]*n[b]).sum(1)<-np.cos(np.radians(ang)));d=np.full(len(F),np.inf);np.minimum.at(d,a[w],q[w,3]/h)
        def patch(v):
            m=d<=v;g=t[m[t].all(1)];l=connected_components(coo_matrix((np.ones(len(g)),(g[:,0],g[:,1])),(len(F),)*2),False)[1];return np.bincount(l[m],weights=A[m]).max(initial=0)>=h*h
        s=np.unique(d[np.isfinite(d)]);i,j=0,len(s)-1
        while i<j:
            m=(i+j)//2
            if patch(s[m]):j=m
            else:i=m+1
        out.append(f'{ang} deg {s[i]:.2f}')
    R=np.rint(X*8192*u*2).astype(np.int64);z=[]
    for at in(-1,1):
        L=cut(R,F,2,at) if (R[:,2]>at).any() and (R[:,2]<at).any() else [];z.append(round(sum(area(l) for l in L)/(2*8192*u)**2/h/h,1))
    print(f'{k:12s} least patch in cells:',', '.join(out),'| section at z=0, cells2: below',z[0],'above',z[1],flush=True)
