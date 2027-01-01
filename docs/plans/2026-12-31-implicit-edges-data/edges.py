import numpy as np,subprocess,os,sys
from scipy.spatial import cKDTree
from concurrent.futures import ThreadPoolExecutor
def read_mesh(path):
    b=open(path,'rb').read();n,m=np.frombuffer(b,np.int64,2);X=np.frombuffer(b,float,3*n,16).reshape(-1,3)
    return X,np.frombuffer(b,np.uint32,3*m,16+24*n).reshape(-1,3).astype(np.int64),None
E=os.path.abspath('model_tool.exe');H=1.0
def rot(r):
    q=r.normal(size=4);q/=np.linalg.norm(q);w,x,y,z=q
    return np.array([[1-2*(y*y+z*z),2*(x*y-z*w),2*(x*z+y*w)],[2*(x*y+z*w),1-2*(x*x+z*z),2*(y*z-x*w)],[2*(x*z-y*w),2*(y*z+x*w),1-2*(x*x+y*y)]])
def prism(O,hh):
    O=np.array(O,float);n=len(O);L=[]
    for i in range(n):
        a,b=O[i],O[(i+1)%n];L+=[([*a,-hh],[*b,-hh]),([*a,hh],[*b,hh]),([*a,-hh],[*a,hh])]
    return f'extrude(move(q, (0, 0, {-hh})), {[tuple(map(float,o)) for o in O]}, {2*hh})',L
def tri(deg,l=16):
    a=np.radians(deg)/2;c=l*np.cos(a)/2;s=l*np.sin(a);return [(-c,0),(c,-s),(c,s)]
S={'box':prism([(-9,-6),(9,-6),(9,6),(-9,6)],7),'wedge 62':prism(tri(62),8),'wedge 40':prism(tri(40),8),'wedge 20':prism(tri(20),8),'L (hollow edge)':prism([(-8,-8),(8,-8),(8,0),(0,0),(0,8),(-8,8)],7),'plate 1.5 cells':prism([(-9,-.75),(9,-.75),(9,.75),(-9,.75)],8),'star':prism([(np.cos(i*np.pi/7)*(11 if i%2 else 5),np.sin(i*np.pi/7)*(11 if i%2 else 5)) for i in range(14)],5)}
def tridist(P,T):  # P (n,3), T (n,k,3,3)
    a,b,c=T[:,:,0],T[:,:,1],T[:,:,2];p=P[:,None];best=np.full(T.shape[:2],9e9)
    for u,v in((a,b),(b,c),(c,a)):
        e=v-u;t=np.clip(((p-u)*e).sum(-1)/np.maximum((e*e).sum(-1),1e-30),0,1);best=np.minimum(best,np.linalg.norm(p-u-t[...,None]*e,axis=-1))
    n=np.cross(b-a,c-a);N=np.maximum(np.linalg.norm(n,axis=-1),1e-30);n=n/N[...,None];ins=np.ones(T.shape[:2],bool)
    for u,v in((a,b),(b,c),(c,a)):ins&=(np.cross(v-u,p-u)*n).sum(-1)>=0
    return np.where(ins,np.abs(((p-a)*n).sum(-1)),best).min(1)
def run(k,seed,L,back,cut=.05):
    r=np.random.default_rng(seed*100+7);R=rot(r);o=r.uniform(-.5,.5,3);e,lines=S[k];f=f'ed_{k[:3]}{k[-2:].strip(")")}_{seed}_{L}_{int(back)}_{cut}'.replace(' ','')
    rows=', '.join(' + '.join(f'{float(R[j,i])!r}*(p[:, {j}] - {float(o[j])!r})' for j in range(3)) for i in range(3))
    open(f+'.py','w').write(f'def sdf(p):\n    q = np.stack([{rows}], axis=1)\n    return {e}\n')
    env=dict(os.environ);env.pop('UT_LEAVE',0);env.pop('UT_BACK',0)
    if L is not None:env['UT_LEAVE']=str(L)
    if back:env['UT_BACK']=str(back)
    env['UT_CUT']=str(cut)
    p=subprocess.run([E,f+'.py',f+'.bin',*['-20']*3,*['20']*3,str(H),'.01','1'],capture_output=True,text=True,env=env)
    I=[l.split() for l in p.stdout.splitlines() if l.startswith('leave')][0];rep=[int(l.split()[1]) for l in p.stdout.splitlines() if l.startswith('repairs')]
    out=dict(out=int(I[2]),back=int(I[6]),first=int(I[10]),then=int(I[12]),rep=rep[0] if rep else -1,ok=p.returncode==0)
    if p.returncode==0:
        X,F,_=read_mesh(f+'.bin');T=X[F];P=np.concatenate([np.array(a)+(np.array(b)-a)*np.linspace(0,1,400)[:,None] for a,b in lines])@R.T+o
        _,i=cKDTree(T.mean(1)).query(P,k=min(50,len(T)));out['edge']=tridist(P,T[i])/H
        W=np.random.default_rng(1).dirichlet([1,1,1],3);Q=np.concatenate([X]+[np.einsum('j,ijk->ik',w,T) for w in W]);Q.tofile(f+'.p')
        subprocess.run([E,'eval',f+'.py',f+'.p',f+'.v','0'],check=True,env=env);out['surf']=np.abs(np.fromfile(f+'.v'))/H
        n=np.cross(T[:,1]-T[:,0],T[:,2]-T[:,0]);A=np.linalg.norm(n,axis=1);V=np.einsum('ij,ij->i',T[:,0],n).sum()/6;out['vol']=V
    for x in('.py','.bin','.p','.v'):
        if os.path.exists(f+x):os.remove(f+x)
    return out
if __name__=='__main__':
    N=12;print(f'{"shape":17s}{"variant":23s}| edge: 50%  95%  99%  max | mesh off surface: 99%  max | left  back | faults, after back | repairs | failed')
    with ThreadPoolExecutor(4) as P:
        for k in S:
            for L,b,c in((None,0,.05),(1,1,.05),(1,2,.05),(1,3,.05),(1,3,.02),(1,3,.01),(2,3,.02)):
                R=list(P.map(lambda s:run(k,s,L,b,c),range(N)));G=[r for r in R if r['ok']];e=np.concatenate([r['edge'] for r in G]);s=np.concatenate([r['surf'] for r in G]);z=lambda x:sum(r[x] for r in R)
                print(f'{k:17s}{"now" if L is None else f"{L} "+(["free","back","halves","repair,halves"][b]+f" {c}"):23s}|      {np.median(e):.2f} {np.quantile(e,.95):.2f} {np.quantile(e,.99):.2f} {e.max():.2f} |                 {np.quantile(s,.99):.2f} {s.max():.2f} | {z("out"):5d} {z("back"):4d} | {z("first"):5d} {z("then"):4d} | {z("rep"):5d} | {N-len(G)}',flush=True)
