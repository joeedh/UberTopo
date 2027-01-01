import numpy as np,sys
from shapes import shape,worker
from scipy.sparse import coo_matrix
from scipy.sparse.csgraph import dijkstra,minimum_spanning_tree
def loops(X,F,root):
    E=np.concatenate([F[:,[0,1]],F[:,[1,2]],F[:,[2,0]]]);f=np.tile(np.arange(len(F)),3);s=np.sort(E,1);o=np.lexsort((s[:,1],s[:,0]));s=s[o];f=f[o];e=s[::2];ff=np.stack([f[::2],f[1::2]],1)
    w=np.linalg.norm(X[e[:,0]]-X[e[:,1]],axis=1);n=len(X);g=coo_matrix((w,(e[:,0],e[:,1])),(n,n)).tocsr();d,pr=dijkstra(g,False,root,return_predecessors=True)
    tree=(pr[e[:,0]]==e[:,1])|(pr[e[:,1]]==e[:,0]);q=~tree;c=d[e].sum(1)+w
    m=len(F);M=c.max()+1;a=np.flatnonzero(q);D=coo_matrix((M-c[a]+1,(ff[a,0],ff[a,1])),(m,m)).tocsr();T=minimum_spanning_tree(D).tocoo();used=set(zip(np.minimum(T.row,T.col).tolist(),np.maximum(T.row,T.col).tolist()))
    out=[]
    for k in a:
        t=(min(ff[k]),max(ff[k]))
        if t in used:used.discard(t);continue
        u,v=e[k];pu=[u]
        while pr[pu[-1]]>=0:pu.append(pr[pu[-1]])
        S={x:i for i,x in enumerate(pu)};y=v;
        pv=[v]
        while y not in S:y=pr[y];pv.append(y)
        out.append((d[u]+d[v]-2*d[y]+w[k],X[pu[:S[y]+1]+pv].mean(0)))
    return sorted(out,key=lambda r:r[0])
if __name__=='__main__':
    def go(name,holes,t,size,turned=0,roots=3):
        q='    q=turn(p,(1,2,.5),33)\n' if turned else '    q=p\n';b=f'    d=box(q,{size[0]},{size[1]},{t})\n'+''.join(f'    d=cut(d,cylinder(move(q,({x},{y},0)),{r/2},99))\n' for x,y,r in holes);o=shape(name,q+b+'    return d\n',[-60]*3,[60]*3)
        if isinstance(o,str):return print(name,o)
        X,F,_=o;g=(2-(len(X)-len(F)//2))//2;print(f'{name}: plate {size} x {t}, hole widths {[r for *_,r in holes]}, turned {turned}: genus {g}')
        rng=np.random.default_rng(1)
        for root in rng.integers(0,len(X),roots):L=loops(X,F,root);print('   loop/pi in cells:',' '.join(f'{l/np.pi:.2f}' for l,_ in L))
    go('one20',[(0,0,20)],2,(100,100));go('one20t',[(0,0,20)],2,(100,100),1)
    go('one6t',[(0,0,6)],2,(100,100),1);go('one2t',[(0,0,2.5)],2,(60,60),1)
    go('edge',[(0,0,20)],2,(100,28));go('thick10',[(0,0,6)],20,(60,60))
    go('five',[(-30,0,20),(0,0,10),(20,0,6),(32,0,3),(40,0,3)],3,(100,60));go('fivet',[(-30,0,20),(0,0,10),(20,0,6),(32,0,3),(40,0,3)],3,(100,60),1)
