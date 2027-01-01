import json,os,subprocess,time,numpy as np
from concurrent.futures import ThreadPoolExecutor
def cell(sp):
    L=np.array(sp['hi'],float)-sp['lo'];return float(min(sp['detail']/3,(L.prod()/2e6)**(1/3)))
def read_mesh(path):
    b=open(path,'rb').read();n,m=np.frombuffer(b,np.int64,2);X=np.frombuffer(b,float,3*n,16).reshape(-1,3)
    return X,np.frombuffer(b,np.uint32,3*m,16+24*n).reshape(-1,3).astype(np.int64),None
T={t['id']:t for t in json.load(open('tasks.json',encoding='utf8'))};E=os.path.abspath('model_tool.exe');D='../2026-12-31-implicit-language-trial-data/programs/'
V=[('now',None,0,.05),('free',1,0,.05),('repair,halves',1,3,.05),('repair,halves .02',1,3,.02)]
def go(a):
    k,(name,L,b,c)=a;sp=T[k.split('_')[0]]['space'];h=cell(sp);u={'m':1,'cm':.01,'mm':.001}[sp['unit']]
    env=dict(os.environ,UT_CUT=str(c));env.pop('UT_LEAVE',0);env.pop('UT_BACK',0)
    if L:env['UT_LEAVE']=str(L)
    if b:env['UT_BACK']=str(b)
    f='md_'+k+name.replace(' ','').replace(',','');t=time.time();p=subprocess.run([E,D+k+'.py',f+'.bin',*[repr(float(x)) for x in[*sp['lo'],*sp['hi'],h,u]],'2'],capture_output=True,text=True,env=env);t=time.time()-t
    O=p.stdout.splitlines();I=next((l.split() for l in O if l.startswith('leave')),None);g=lambda w:next((l.split()[1:] for l in O if l.startswith(w)),['-'])
    r=f'{k:10s} {name:18s} left {100*int(I[2])/int(I[4]):5.2f}% of {I[4]:>7s} back {I[6]:>5s} faults {I[10]:>5s} then {I[12]:>5s} repairs {g("repairs")[0]:>5s} dropped {g("dropped")[0]} pieces {"/".join(g("pieces"))} {t:5.2f} s '
    if p.returncode:r+=' REFUSED '+str(g('refused'))[:160]
    else:
        X,F,_=read_mesh(f+'.bin');P=np.concatenate([X,X[F].mean(1)]);e=1e-4*h;N=len(P);Q=np.concatenate([P]+[P+s*e*np.eye(3)[i] for i in range(3) for s in(1,-1)]);Q.tofile(f+'.p');subprocess.run([E,'eval',D+k+'.py',f+'.p',f+'.v','0'],check=True,env=env);v=np.fromfile(f+'.v').reshape(7,N)
        G=np.stack([(v[1+2*i]-v[2+2*i])/(2*e) for i in range(3)],1);q=np.abs(v[0])/np.maximum(np.linalg.norm(G,axis=1),.3)/h;n=np.cross(X[F[:,1]]-X[F[:,0]],X[F[:,2]]-X[F[:,0]]);folded=((n*G[len(X):]).sum(1)<-.3*np.linalg.norm(n,axis=1)*np.linalg.norm(G[len(X):],axis=1)).sum()
        r+=f' off surface > 0.1 cell {100*(q>.1).mean():5.2f}%  > 0.3 {100*(q>.3).mean():6.3f}%  99.9% {np.quantile(q,.999):.2f} max {q.max():.2f} folded {folded}'
    for x in('.bin','.p','.v'):
        if os.path.exists(f+x):os.remove(f+x)
    return r
with ThreadPoolExecutor(3) as P:
    for r in P.map(go,[(k[:-3],v) for k in sorted(os.listdir(D)) for v in V]):print(r,flush=True)
