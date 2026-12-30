"""Distance functions used by both conditions. p is an (n,3) array in metres, results are (n,). Negative is inside."""
import numpy as np
def _v(x):return np.asarray(x,float)
def move(p,by):
    "p for a shape that is moved by the vector `by`"
    return p-_v(by)
def _R(axis,deg):
    a={'x':(1,0,0),'y':(0,1,0),'z':(0,0,1)}.get(axis,axis) if isinstance(axis,str) else axis
    a=_v(a)/np.linalg.norm(_v(a));t=np.radians(deg);K=np.array([[0,-a[2],a[1]],[a[2],0,-a[0]],[-a[1],a[0],0]])
    return np.eye(3)+np.sin(t)*K+(1-np.cos(t))*K@K
def turn(p,axis,degrees):
    "p for a shape that is turned about 'x', 'y', 'z' or a vector through the origin, counterclockwise"
    return p@_R(axis,degrees)
def mirror(p,axis):
    "p for a shape that is mirrored in the plane x=0, y=0 or z=0"
    q=p.copy();i='xyz'.index(axis);q[:,i]=-q[:,i];return q
def sphere(p,r):return np.linalg.norm(p,axis=1)-r
def ellipsoid(p,a,b,c):
    "half axes a, b, c along x, y, z"
    r=_v([a,b,c]);y=np.abs(p);m=r.min();t=np.maximum((r*y-r*r).max(1),-m*m*(1-1e-12))   # Newton from the left on a falling convex function, so it never overshoots
    for _ in range(14):
        w=np.maximum(t[:,None]+r*r,1e-18*m*m);q=(r*y/w)**2;g=q.sum(1)-1;dt=g/np.maximum(2*(q/w).sum(1),1e-300);t=t+np.where(g>0,dt,0)
        if (np.where(g>0,dt,0)<=1e-13*m*m).all():break
    x=r*r*y/np.maximum(t[:,None]+r*r,1e-18*m*m)
    d=np.linalg.norm(x-y,axis=1);ins=((y/r)**2).sum(1)<1
    # near the middle plane of the shortest axis the nearest point leaves that plane
    k=int(np.argmin(r));rest=1-((np.delete(x,k,1)/np.delete(r,k))**2).sum(1);xk=r[k]*np.sqrt(np.maximum(rest,0))
    x2=x.copy();x2[:,k]=np.maximum(x[:,k],xk);d=np.where(ins,np.minimum(np.linalg.norm(x2-y,axis=1),np.where(rest<1e-6,d,np.inf)),d)
    return np.where(ins,-d,d)
def _edge(q,round,chamfer):
    # q: (n,k) signed distances to k perpendicular sides
    q=q+round;d=np.linalg.norm(np.maximum(q,0),axis=1)+np.minimum(q.max(1),0)-round
    if chamfer:
        k=q.shape[1]
        for i in range(k):
            for j in range(i):d=np.maximum(d,(q[:,i]+q[:,j]+chamfer)/np.sqrt(2))
    return d
def box(p,sx,sy,sz,round=0.,chamfer=0.):
    "full sizes along x, y, z, centred on the origin"
    return _edge(np.abs(p)-_v([sx,sy,sz])/2,round,chamfer)
def cylinder(p,r,h,round=0.,chamfer=0.):
    "axis z, centred on the origin, h is the full height"
    return _edge(np.stack([np.hypot(p[:,0],p[:,1])-r,np.abs(p[:,2])-h/2],1),round,chamfer)
def cone(p,a,b,ra,rb):
    "from point a with radius ra to point b with radius rb, with round ends"
    a,b=_v(a),_v(b);ba=b-a;l2=ba@ba;rr=ra-rb;a2=l2-rr*rr
    if a2<=0:return sphere(p-a,ra) if ra>rb else sphere(p-b,rb)
    pa=p-a;y=pa@ba;z=y-l2;x2=sum((pa[:,i]*l2-y*ba[i])**2 for i in range(3));y2=y*y*l2;z2=z*z*l2;k=np.sign(rr)*rr*rr*x2
    o=(np.sqrt(x2*a2/l2)+y*rr)/l2-ra
    o=np.where(np.sign(y)*a2*y2<k,np.sqrt(x2+y2)/l2-ra,o);return np.where(np.sign(z)*a2*z2>k,np.sqrt(x2+z2)/l2-rb,o)
def sweep(p,points,radii):
    "a chain of cones through the points"
    return np.min([cone(p,points[i],points[i+1],radii[i],radii[i+1]) for i in range(len(points)-1)],axis=0)
def extrude(p,outline,h):
    "a closed outline [(x,y),...] from z=0 to z=h"
    V=_v(outline);d=np.full(len(p),np.inf);s=np.ones(len(p));x=p[:,:2]
    for i in range(len(V)):
        a,b=V[i],V[i-1];e=b-a;w=x-a;t=np.clip(w@e/(e@e),0,1);d=np.minimum(d,((w-t[:,None]*e)**2).sum(1))
        c=np.stack([x[:,1]>=a[1],x[:,1]<b[1],e[0]*w[:,1]>e[1]*w[:,0]]);s=np.where(c.all(0)|(~c).all(0),-s,s)
    return _edge(np.stack([s*np.sqrt(d),np.abs(p[:,2]-h/2)-h/2],1),0,0)
def union(*d):return np.min(d,axis=0)
def intersect(*d):return np.max(d,axis=0)
EPS=0.   # a millionth of a cell, set by worker.py. The solid grows by it, so parts that touch are joined; cutters grow by twice that, so flush cuts leave no film
def cut(d,tool):return np.maximum(d,2*EPS-tool)
def smooth_union(a,b,k):
    "k: distance from the corner at which the blend begins, for surfaces that meet at a right angle. k may be an array"
    k=np.maximum(k,1e-12);h=np.maximum(k-np.abs(a-b),0);return np.minimum(a,b)-h*h/(4*k)
def smooth_cut(d,tool,k):return -smooth_union(-d,tool-2*EPS,k)
