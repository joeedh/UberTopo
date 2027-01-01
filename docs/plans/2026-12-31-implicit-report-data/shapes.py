import numpy as np,subprocess,os,sys
from scipy.spatial import cKDTree
from go import worker,md
E_=os.path.abspath('measure_tool.exe')
def patch(X,F,q,h,need=1.0,opp=-.5,minA=.1):
    n=np.cross(X[F[:,1]]-X[F[:,0]],X[F[:,2]]-X[F[:,0]]);A=np.linalg.norm(n,axis=1)/2;n=n/np.maximum(2*A,1e-300)[:,None];c=cKDTree(X[F].mean(1))
    a=c.query(q[:,:3])[1];b=c.query(q[:,4:7])[1];ok=(q[:,8]>=0)&((n[a]*n[b]).sum(1)<opp)&(A[a]>minA*h*h)&(A[b]>minA*h*h)
    T=np.full(len(F),np.inf);np.minimum.at(T,a[ok],q[ok,3]/h)
    e={};nb=[[] for _ in F]
    for t,f in enumerate(F):
        for k in range(3):
            s=(min(f[k],f[(k+1)%3]),max(f[k],f[(k+1)%3]))
            if s in e:o=e[s];nb[t].append(o);nb[o].append(t)
            else:e[s]=t
    par=list(range(len(F)));ar=A/(h*h)
    def r(x):
        while par[x]!=x:par[x]=par[par[x]];x=par[x]
        return x
    ar=ar.copy();on=np.zeros(len(F),bool)
    for t in np.argsort(T):
        if not np.isfinite(T[t]):return None,T
        on[t]=True
        for o in nb[t]:
            if on[o]:
                i,j=r(t),r(o)
                if i!=j:par[j]=i;ar[i]+=ar[j]
        if ar[r(t)]>=need:return (T[t],X[F[t]].mean(0)),T
    return None,T
def shape(name,body,lo,hi,h=1.,u=.01):
    f='t/'+name;open(f+'.py','w').write('def sdf(p):\n'+body);p=subprocess.run([E_,f+'.py',f+'.bin',*[repr(float(x)) for x in[*lo,*hi,h,u]],'4'],capture_output=True,text=True)
    if not os.path.exists(f+'.bin') or 'refused' in p.stdout:return p.stdout[-300:]
    X,F,_=worker.read_mesh(f+'.bin');q=np.fromfile(f+'.bin.rays').reshape(-1,9);return X,F,q
if __name__=='__main__':
    R='    q=turn(p,(1,2,.5),33)\n'
    B=[-45]*3,[45]*3
    for w in(1.2,2,3.3,5,10):
        for tn in(0,1):
            o=shape(f'plate{w}{tn}',(R if tn else '    q=p\n')+f'    return box(q,40,30,{w})\n',*B)
            if isinstance(o,str):print('plate',w,tn,o);continue
            r,T=patch(*o,1.);print('plate',w,'turned' if tn else 'flat','->',r and round(float(r[0]),3),'least',T.min().round(3),flush=True)
    for w in(2,3.3,5):
        o=shape(f'tube{w}',R+f'    return cut(cylinder(q,15,40),cylinder(q,15-{w},60))\n',*B);r,T=patch(*o,1.) if not isinstance(o,str) else (o,None);print('tube',w,'->',r)
        o=shape(f'bowl{w}',R+f'    return np.maximum(cut(sphere(q,20),sphere(q,20-{w})),q[:,2])\n',*B);r,T=patch(*o,1.) if not isinstance(o,str) else (o,None);print('bowl',w,'->',r)
    for ang in(75,62,59,55,45,30):
        for L in(10,80):
            a=np.radians(ang/2);o=shape(f'wedge{ang}{L}',R+f'    d=np.maximum(np.abs(q[:,0])*{np.cos(a)}+q[:,2]*{np.sin(a)},-20-q[:,2])\n    return np.maximum(d,np.abs(q[:,1])-{L/2})\n',*B)
            if isinstance(o,str):print('wedge',ang,o);continue
            r,T=patch(*o,1.);print('wedge',ang,'length',L,'->',r and round(float(r[0]),3),'least',T.min().round(3),flush=True)
