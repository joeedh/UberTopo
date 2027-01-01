from holes import *
def go(name,holes,t,size,turned=0):
    q='    q=turn(p,(1,2,.5),33)\n' if turned else '    q=p\n';b=f'    d=box(q,{size[0]},{size[1]},{t})\n'+''.join(f'    d=cut(d,cylinder(move(q,({x},{y},0)),{r/2},99))\n' for x,y,r in holes)
    X,F,_=shape(name,q+b+'    return d\n',[-60]*3,[60]*3)
    print(f'{name}: {size}x{t} holes {[r for *_,r in holes]} turned {turned}')
    rng=np.random.default_rng(1);seen=[]
    # re-root 6 times at the vertex nearest to the middle of a loop, keep the shortest loops of each place
    best={}
    todo=list(rng.integers(0,len(X),2));n=0
    while todo and n<14:
        r=todo.pop(0);n+=1
        for l,c in loops(X,F,int(r)):
            k=tuple(np.round(c/6).astype(int))
            if k not in best or l<best[k]-1e-6:
                best[k]=l;todo.append(int(np.argmin(((X-c)**2).sum(1))))
    v=sorted(best.items(),key=lambda x:x[1])[:3*len(holes)+2];print('   after re-rooting, shortest loops/pi (place/6):',' '.join(f'{l/np.pi:.2f}@{k}' for k,l in v))
    for x,y,r in holes:  # the best possible: a root on the rim of each hole
        from math import radians
        p=np.array([x+r/2,y,0.]);
        if turned:
            a=np.array([1,2,.5]);a/=np.linalg.norm(a);w=np.radians(33);p=p*np.cos(w)+np.cross(a,p)*np.sin(w)+a*(a@p)*(1-np.cos(w))
        L=loops(X,F,int(np.argmin(((X-p)**2).sum(1))));print('   hole',r,'root on its own rim:',' '.join(f'{l/np.pi:.2f}' for l,_ in L[:6]))
go('one20',[(0,0,20)],2,(100,100));go('one20t',[(0,0,20)],2,(100,100),1);go('one6t',[(0,0,6)],2,(100,100),1);go('one2t',[(0,0,2.5)],2,(60,60),1);go('edge',[(0,0,20)],2,(100,28));go('thick10',[(0,0,6)],20,(60,60));go('fivet',[(-30,0,20),(0,0,10),(20,0,6),(32,0,3),(40,0,3)],3,(100,60),1)
