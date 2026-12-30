"""Contouring after Manson & Schaefer 2010 on a uniform grid, restricted to cells near the surface.
Prototype, thrown away after the experiment. f(P)->values takes an (n,3) array."""
import numpy as np
EPS=0.02          # free vertices keep this share of a cell away from its border

def _grad(f,P,h):
    G=np.empty_like(P)
    for a in range(3):
        e=np.zeros(3);e[a]=h
        G[:,a]=(f(P+e)-f(P-e))/(2*h)
    return G

def _place(X,V,G,lo,hi,free):
    """The point in the box lo..hi (free axes only) nearest to the tangent planes w=v+g.(x-p) of its corners.
    X (n,m,3), V (n,m), G (n,m,3). Unknowns are x on the free axes and w."""
    n,m,_=X.shape;k=len(free);c=X.mean(1)
    N=np.concatenate([G[:,:,free],-np.ones((n,m,1))],2)
    d=np.einsum('nmk,nmk->nm',G[:,:,free],(X-c[:,None])[:,:,free])-V
    s=1/np.sqrt((N**2).sum(2));N=N*s[:,:,None];d=d*s
    w0=V.mean(1)
    # solve about (c,w0): N.(y-(0,w0)) = d - N.(0,w0)
    r=d-N[:,:,k]*w0[:,None]
    A=np.einsum('nmi,nmj->nij',N,N);b=np.einsum('nmi,nm->ni',N,r)
    ev,U=np.linalg.eigh(A);inv=np.where(ev>1e-2*ev[:,-1:],1/np.maximum(ev,1e-30),0)
    y=np.einsum('nij,nj,nkj,nk->ni',U,inv,U,b)
    out=c.copy()
    out[:,free]=np.clip(c[:,free]+y[:,:k],lo[:,free],hi[:,free])
    return out

def near_surface(f,lo,n,h,slack=1.5):
    """cells that may hold surface, judged by samples at all grid corners only, so it needs no steepness"""
    m=n+1;out=[];prev=None;ij=np.stack(np.meshgrid(np.arange(m[0]),np.arange(m[1]),indexing='ij'),-1).reshape(-1,2)
    for k0 in range(0,m[2],8):
        ks=np.arange(k0,min(k0+8,m[2]));P=np.empty((len(ij)*len(ks),3))
        P[:,:2]=np.repeat(ij,len(ks),0);P[:,2]=np.tile(ks,len(ij));V=f(lo+P*h).reshape(m[0],m[1],len(ks))
        W=V if prev is None else np.concatenate([prev,V],2);z0=k0 if prev is None else k0-1;prev=V[:,:,-1:]
        a=np.full([x-1 for x in W.shape],np.inf);b=-a;c=a.copy()
        for i in(0,1):
            for j in(0,1):
                for k in(0,1):
                    w=W[i:W.shape[0]-1+i,j:W.shape[1]-1+j,k:W.shape[2]-1+k];a=np.minimum(a,w);b=np.maximum(b,w);c=np.minimum(c,np.abs(w))
        q=np.argwhere(((a<0)&(b>=0))|(c<=slack*(b-a)));q[:,2]+=z0;out.append(q)
    return np.concatenate(out)
BATCH=300000
def contour(f,lo,hi,h,lipschitz=None,coarse=4,refine=1,slack=2.):
    """Triangles of f=0 in the box. Returns vertices and faces, normals pointing out of f<0."""
    lo=np.asarray(lo,float)-1.5037*h;n=np.ceil((np.asarray(hi,float)+1.5*h-lo)/h).astype(int)+1
    n=((n+coarse-1)//coarse)*coarse
    if n.prod(dtype=float)/coarse**3>4e6:raise ValueError(f'the model is {np.round((n-3)*h,3)} m large, too much for cells of {h:g} m')
    if lipschitz:
        B=n//coarse;g=np.stack(np.meshgrid(*[np.arange(b) for b in B],indexing='ij'),-1).reshape(-1,3)
        g=g[np.abs(f(lo+(g+.5)*coarse*h))<=lipschitz*np.sqrt(3)/2*coarse*h*1.02+1e-9]
        off=np.stack(np.meshgrid(*[np.arange(coarse)]*3,indexing='ij'),-1).reshape(-1,3);cells=(g[:,None]*coarse+off).reshape(-1,3)
        if len(cells):cells=cells[np.abs(f(lo+(cells+.5)*h))<=lipschitz*np.sqrt(3)/2*h*1.05+1e-9]
    else:
        # with refine = r, blocks of r cells are chosen by samples at their corners, then all cells in and beside them are used
        nb=n//refine
        if nb.prod(dtype=float)>2.5e7:raise ValueError(f'the model space is too large for cells of {h:g} m')
        cells=near_surface(f,lo,nb,h*refine,slack)
        if refine>1 and len(cells):
            off=np.stack(np.meshgrid(*[np.arange(refine)]*3,indexing='ij'),-1).reshape(-1,3);cells=(cells[:,None]*refine+off).reshape(-1,3)
    if len(cells)==0:return np.zeros((0,3)),np.zeros((0,3),int)
    if len(cells)>1.2e6*refine**3:raise ValueError(f'too many cells: the surface is too large for cells of {h:g} m')
    R=[]
    for i in range(0,len(cells),BATCH):   # in batches, to save memory. Neighbouring batches share vertices, which carry the names of the ends of their edge
        r=_mesh(f,lo,n,h,cells[i:i+BATCH])
        if len(r[1]):R.append(r)
    if not R:return np.zeros((0,3)),np.zeros((0,3),int)
    if len(R)==1:return R[0][:2]
    X=np.concatenate([r[0] for r in R]);o=np.cumsum([0]+[len(r[0]) for r in R]);F=np.concatenate([r[1]+k for r,k in zip(R,o)])
    A=np.concatenate([r[2] for r in R]);B=np.concatenate([r[3] for r in R]);del R
    q=np.lexsort((B,A));new=np.r_[True,(A[q][1:]!=A[q][:-1])|(B[q][1:]!=B[q][:-1])];g=np.empty(len(q),int);g[q]=np.cumsum(new)-1
    return X[q[new]],g[F]
def _mesh(f,lo,n,h,cells):
    # doubled coordinates name vertices (even), edges, faces and cells (odd) of the grid
    D=np.stack(np.meshgrid(*[np.arange(3)]*3,indexing='ij'),-1).reshape(-1,3)
    S=2*n+3
    key=lambda q:(q[...,0]*S[1]+q[...,1])*S[2]+q[...,2]
    Q=2*cells[:,None]+D                       # n,27,3
    uk,first,inv=np.unique(key(Q).ravel(),return_index=True,return_inverse=True)
    q=Q.reshape(-1,3)[first];inv=inv.reshape(len(cells),27)
    P=lo+q*(h/2);odd=q%2;dim=odd.sum(1)
    c=dim==0;Pc=P[c];Vc=f(Pc);Gc=_grad(f,Pc,1e-4*h)
    idx=np.full(len(q),-1);idx[c]=np.arange(c.sum())
    pos=P.copy()
    for d in (1,2,3):
        for free in [a for a in ([0],[1],[2],[0,1],[0,2],[1,2],[0,1,2]) if len(a)==d]:
            m=np.zeros(3,int);m[free]=1
            sel=np.where((odd==m).all(1))[0]
            if len(sel)==0:continue
            sg=np.array(np.meshgrid(*[[-1,1]]*d,indexing='ij')).reshape(d,-1).T
            dd=np.zeros((len(sg),3),int);dd[:,free]=sg
            ci=idx[np.searchsorted(uk,key(q[sel][:,None]+dd))]
            pos[sel]=_place(Pc[ci],Vc[ci],Gc[ci],P[sel]-h/2*(1-EPS),P[sel]+h/2*(1-EPS),free)
    val=f(pos);val=np.where(val==0,1e-13*h,val)
    # 48 tetrahedra of each cell: corner, edge, face, cell
    T=[]
    I=lambda t:t[0]*9+t[1]*3+t[2]
    for ax in range(3):
        for s in (0,2):
            face=[1,1,1];face[ax]=s
            oth=[a for a in range(3) if a!=ax]
            for e in range(2):
                for t in (0,2):
                    ed=list(face);ed[oth[e]]=t
                    for u in (0,2):
                        co=list(ed);co[oth[1-e]]=u
                        T.append([I(co),I(ed),I(face),13])
    T=np.array(T)
    neg=val<0;w=neg[inv];w=np.where(w.any(1)&~w.all(1))[0]   # only cells with a change of sign have triangles
    tet=[]
    for i in range(0,len(w),50000):
        x=inv[w[i:i+50000]][:,T].reshape(-1,4);k=neg[x].sum(1);tet.append(x[(k>0)&(k<4)])
    tet=np.concatenate(tet) if tet else np.zeros((0,4),int)
    ins=neg[tet];cnt=ins.sum(1)
    tris=[]
    def edge(a,b):return np.stack([np.minimum(a,b),np.maximum(a,b)],-1)
    order=np.argsort(~ins,axis=1,kind='stable');tet=np.take_along_axis(tet,order,1)   # inside first
    t=tet[cnt==1];tris.append(np.stack([edge(t[:,0],t[:,1]),edge(t[:,0],t[:,2]),edge(t[:,0],t[:,3])],1))
    t=tet[cnt==3];tris.append(np.stack([edge(t[:,3],t[:,0]),edge(t[:,3],t[:,1]),edge(t[:,3],t[:,2])],1))
    t=tet[cnt==2];a,b,c_,d_=t.T
    e=[edge(a,c_),edge(a,d_),edge(b,d_),edge(b,c_)]
    tris+= [np.stack([e[0],e[1],e[2]],1),np.stack([e[0],e[2],e[3]],1)]
    ref=np.concatenate([pos[tet[cnt==1][:,0]],pos[tet[cnt==3][:,:3]].mean(1),pos[tet[cnt==2][:,:2]].mean(1),pos[tet[cnt==2][:,:2]].mean(1)])
    E=np.concatenate(tris)                    # m,3,2
    ek=E[...,0].astype(np.int64)*len(pos)+E[...,1]
    ue,fi,iv=np.unique(ek.ravel(),return_index=True,return_inverse=True)
    ed=E.reshape(-1,2)[fi];F=iv.reshape(-1,3)
    va,vb=val[ed[:,0]],val[ed[:,1]];A,Bp=pos[ed[:,0]].copy(),pos[ed[:,1]].copy()
    # regula falsi with bisection keeps the vertex on its edge, so nothing can cross
    ta=np.zeros(len(ed));tb=np.ones(len(ed));fa,fb=va.copy(),vb.copy()
    t=fa/(fa-fb)
    act=np.arange(len(ed));tol=1e-7*(np.abs(va)+np.abs(vb))   # edges leave the search as soon as they have converged
    for i in range(30):
        if not len(act):break
        T_=t[act];fm=f(A[act]+T_[:,None]*(Bp[act]-A[act]));go=np.abs(fm)>tol[act];act=act[go];fm=fm[go];T_=T_[go]
        s=(fm<0)==(va[act]<0);ta[act]=np.where(s,T_,ta[act]);fa[act]=np.where(s,fm,fa[act]);tb[act]=np.where(s,tb[act],T_);fb[act]=np.where(s,fb[act],fm)
        x,y=ta[act],tb[act];go=(y-x)>1e-9;act=act[go];x=x[go];y=y[go];u,v=fa[act],fb[act];den=u-v
        t[act]=np.where((i%2==0)|(den==0),(x+y)/2,x+(y-x)*u/np.where(den==0,1,den))
    t=np.clip(t,1e-6,1-1e-6)
    X=A+t[:,None]*(Bp-A)
    nrm=np.cross(X[F[:,1]]-X[F[:,0]],X[F[:,2]]-X[F[:,0]])
    # orient by the tetrahedron's inside corner(s)
    flip=np.einsum('ij,ij->i',nrm,X[F].mean(1)-ref)<0
    F[flip]=F[flip][:,::-1]
    return X,F,uk[ed[:,0]],uk[ed[:,1]]
