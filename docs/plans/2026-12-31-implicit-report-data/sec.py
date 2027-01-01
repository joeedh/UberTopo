# a section cut from the finished mesh at a half step of its grid, against the program sampled in the same plane
import sys,os,subprocess,time,numpy as np
from go import md,worker
from scipy import ndimage
from concurrent.futures import ThreadPoolExecutor
TOOL=os.path.abspath('measure_tool.exe')
def cut(R,F,c,at):
    "R in half steps (even numbers), at odd. Loops as lists of 2D points, exact up to the division"
    s=R[:,c]>at;f=F[(s[F].any(1))&(~s[F].all(1))]
    nxt={}
    i,j=[(1,2),(2,0),(0,1)][c]
    for t in f:
        up=[s[v] for v in t];a=b=None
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
        E=np.array(L);P,Q=R[E[:,0]].astype(float),R[E[:,1]].astype(float);u=(at-P[:,c])/(Q[:,c]-P[:,c]);Z=P+u[:,None]*(Q-P);loops.append(Z[:,[i,j]])
    return loops
area=lambda L:.5*float((L[:,0]*np.roll(L[:,1],-1)-np.roll(L[:,0],-1)*L[:,1]).sum())
def one(k):
    X,F,_=worker.read_mesh(k+'.bin');sp=md.T[k.split('_')[0]]['space'];h=worker.cell(sp);u={'m':1,'cm':.01,'mm':.001}[sp['unit']];G=8192*u
    R=np.rint(X*G*2).astype(np.int64);out=[];worst=0;n=0;dif=0;T=0;nl=[]
    for c in range(3):
        lo,hi=R[:,c].min(),R[:,c].max()
        for z in(.07,.31,.5,.77,.93):
            at=int(lo+z*(hi-lo))|1;t=time.time();L=cut(R,F,c,at);T+=time.time()-t;a=[area(l) for l in L];A=sum(a)/(2*G)**2;n+=1;nl.append(len(L))
            i,j=[(1,2),(2,0),(0,1)][c];N=700;g=[np.linspace(X[:,q].min()-h,X[:,q].max()+h,N+1) for q in(i,j)];g=[(q[1:]+q[:-1])/2 for q in g]
            P=np.zeros((N,N,3));P[...,c]=at/(2*G);P[...,i]=g[0][:,None];P[...,j]=g[1][None];P.tofile(k+'.p');subprocess.run([TOOL,'eval',md.D+k+'.py',k+'.p',k+'.v','0'],check=True)
            v=np.fromfile(k+'.v').reshape(N,N)<0;da=(g[0][1]-g[0][0])*(g[1][1]-g[1][0]);B=v.sum()*da;nr=ndimage.label(v)[1]
            per=sum(np.linalg.norm(l-np.roll(l,1,0),axis=1).sum() for l in L)/(2*G);e=abs(A-B)/max(per*h,1e-9);worst=max(worst,e);pos=sum(x>0 for x in a);dif+=pos!=nr
    for x in('.p','.v'):os.remove(k+x)
    return f'{k:12s} {n} sections, all closed; loops {min(nl)} to {max(nl)}; area off by at most {worst:.3f} cells of the outline; other number of regions in {dif}; cutting {T/n*1000:.0f} ms each in Python'
if __name__=="__main__":
  with ThreadPoolExecutor(2) as P:
    for r in P.map(one,[k[:-3] for k in sorted(os.listdir(md.D))]):print(r,flush=True)
