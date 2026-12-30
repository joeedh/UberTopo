"""Condition "code": reads a small subset of Python and carries it out itself. Nothing is ever passed to exec or eval."""
import ast,difflib,operator as op,numpy as np,shapes as S
class CodeError(Exception):pass
MAXEL=4_000_000;MAXSTEP=60_000;MAXLIST=5_000;CHUNK=20_000
def _axis0(f):
    def g(x,axis=None):return f(np.asarray(x,float),axis=None if axis is None else int(axis))
    return g
def _stack(xs,axis=0):return np.stack(np.broadcast_arrays(*[np.asarray(x,float) for x in xs]),int(axis))
NP={k:getattr(np,k) for k in 'sin cos tan arctan2 arcsin arccos sqrt abs exp log floor ceil sign hypot minimum maximum where radians degrees mod'.split()}
NP.update(clip=lambda x,a,b:np.clip(x,a,b),array=lambda x:np.array(x,float),stack=_stack,dot=lambda a,b:np.dot(np.asarray(a,float),np.asarray(b,float)),
 cross=lambda a,b:np.cross(np.asarray(a,float),np.asarray(b,float)),norm=lambda x,axis=None:np.linalg.norm(np.asarray(x,float),axis=None if axis is None else int(axis)),
 sum=_axis0(np.sum),min=_axis0(np.min),max=_axis0(np.max),mean=_axis0(np.mean))
SH={k:getattr(S,k) for k in 'move turn mirror sphere ellipsoid box cylinder cone sweep extrude union intersect cut smooth_union smooth_cut'.split()}
def fade(p,point,k,radius):
    "a blend size that is k near `point` (within radius) and falls to 0 over a further distance k; pass it to smooth_union"
    return k*np.clip(1-np.maximum(np.linalg.norm(p-np.asarray(point,float),axis=1)-radius,0)/k,0,1)
SH['fade']=fade
def _range(*a):
    r=range(*[int(x) for x in a])
    if len(r)>MAXLIST:raise CodeError('a range is too long')
    return r
BI={'range':_range,'len':len,'float':float,'int':lambda x:int(x),'abs':abs,'enumerate':lambda x:list(enumerate(x)),'zip':lambda *a:list(zip(*a)),
 'min':lambda *a:(np.min(a[0]) if len(a)==1 else min(a)),'max':lambda *a:(np.max(a[0]) if len(a)==1 else max(a))}
BIN={ast.Add:op.add,ast.Sub:op.sub,ast.Mult:op.mul,ast.Div:op.truediv,ast.Mod:op.mod,ast.FloorDiv:op.floordiv,ast.Pow:op.pow,ast.BitAnd:op.and_,ast.BitOr:op.or_}
CMP={ast.Lt:op.lt,ast.LtE:op.le,ast.Gt:op.gt,ast.GtE:op.ge,ast.Eq:op.eq,ast.NotEq:op.ne}
class Ret(Exception):
    def __init__(s,v):s.v=v
class Fun:
    def __init__(s,node,defaults):s.n=node;s.d=defaults
def size(x):return x.size if isinstance(x,np.ndarray) else 1
class Program:
    def __init__(s,text):
        if len(text)>40_000:raise CodeError('the text is too long')
        try:s.tree=ast.parse(text)
        except (SyntaxError,ValueError,RecursionError,MemoryError) as e:raise CodeError(f'line {getattr(e,"lineno",0)}: this isn\'t valid Python syntax')
        s.G={};s.steps=0;s.depth=0;s.line=0;s.guard(lambda:s.block(s.tree.body,s.G))
        if not isinstance(s.G.get('sdf'),Fun):raise CodeError('define a function sdf(p) that returns the distance of each point')
        if len(s.G['sdf'].n.args.args)!=1:raise CodeError('sdf takes one argument, p')
    def guard(s,f):
        s.steps=0;s.depth=0
        try:
            with np.errstate(all='ignore'):return f()
        except CodeError:raise
        except Ret:raise CodeError(f'line {s.line}: return outside a function')
        except RecursionError:raise CodeError(f'line {s.line}: calls are nested too deep')
        except MemoryError:raise CodeError(f'line {s.line}: too much memory')
        except Exception as e:   # the message may hold computed values, so only its type is told
            t={'ValueError':'values or shapes that don\'t fit','TypeError':'a wrong type or number of arguments','IndexError':'an index out of range','ZeroDivisionError':'a division by zero','UnboundLocalError':'an unknown name'}.get(type(e).__name__,'an operation failed')
            raise CodeError(f'line {s.line}: {t}')
    def f(s,P):
        out=[]
        for i in range(0,len(P),CHUNK):
            q=P[i:i+CHUNK].copy();v=s.guard(lambda:s.call(s.G['sdf'],[q],{}))
            v=np.asarray(v,float)
            if v.ndim==0:v=np.full(len(q),float(v))
            if v.shape!=(len(q),):raise CodeError('sdf has to return one number for each point, an array of shape (n,)')
            if not np.isfinite(v).all():raise CodeError('sdf returned a value that isn\'t a finite number')
            out.append(v)
        return np.concatenate(out) if out else np.zeros(0)
    def err(s,n,t):raise CodeError(f'line {getattr(n,"lineno",s.line)}: {t}')
    def tick(s,n):
        s.steps+=1;s.line=getattr(n,'lineno',s.line)
        if s.steps>MAXSTEP:s.err(n,'the code takes too many steps')
    def block(s,b,E):
        for n in b:
            s.tick(n);t=type(n)
            if t is ast.FunctionDef:
                a=n.args
                if n.decorator_list or a.vararg or a.kwarg or a.kwonlyargs or a.posonlyargs:s.err(n,'only plain arguments are supported in functions')
                E[n.name]=Fun(n,[s.ev(d,E) for d in a.defaults])
            elif t is ast.Return:raise Ret(s.ev(n.value,E) if n.value else None)
            elif t is ast.Assign:
                v=s.ev(n.value,E)
                for g in n.targets:s.bind(g,v,E)
            elif t is ast.AugAssign:
                if not isinstance(n.target,ast.Name):s.err(n,'only a name can be changed with this operator')
                E[n.target.id]=s.bin(n,n.op,s.name(n.target,E),s.ev(n.value,E))
            elif t is ast.If:s.block(n.body if s.truth(n,s.ev(n.test,E)) else n.orelse,E)
            elif t is ast.For:
                it=s.ev(n.iter,E)
                if not isinstance(it,(range,list,tuple)):s.err(n,'a loop goes over a range, a list or a tuple')
                for v in it:s.tick(n);s.bind(n.target,v,E);s.block(n.body,E)
            elif t is ast.Expr:
                if not isinstance(n.value,ast.Constant):s.ev(n.value,E)
            elif t is ast.Pass:pass
            elif t in(ast.Import,ast.ImportFrom):
                if [getattr(x,'name','') for x in n.names]!=['numpy']:s.err(n,'imports aren\'t available; the shapes and np are already there')
            else:s.err(n,f'{t.__name__} isn\'t supported')
    def bind(s,g,v,E):
        if isinstance(g,ast.Name):E[g.id]=v
        elif isinstance(g,(ast.Tuple,ast.List)):
            v=list(v)
            if len(v)!=len(g.elts):s.err(g,'the number of names doesn\'t fit')
            for a,b in zip(g.elts,v):s.bind(a,b,E)
        else:s.err(g,'only names can be assigned; build a new array with np.stack')
    def truth(s,n,v):
        if isinstance(v,np.ndarray) and v.size>1:s.err(n,'a condition on all points needs np.where')
        return bool(v)
    def name(s,n,E):
        for d in(E,s.G,SH,BI):
            if n.id in d:return d[n.id]
        if n.id=='pi':return np.pi
        c=difflib.get_close_matches(n.id,[*E,*s.G,*SH,*BI],1);s.err(n,f'unknown name `{n.id}`'+(f'. Did you mean `{c[0]}`?' if c else ''))
    def fit(s,n,*xs):
        sh=[x.shape for x in xs if isinstance(x,np.ndarray)]
        if len(sh)>1 and np.prod(np.broadcast_shapes(*sh),dtype=float)>MAXEL:s.err(n,'an array is too large')
    def bin(s,n,o,a,b):
        if type(o) is ast.MatMult:
            a,b=np.asarray(a,float),np.asarray(b,float)
            if size(a)*(b.shape[-1] if b.ndim>1 else 1)>MAXEL*3:s.err(n,'an array is too large')
            return a@b
        if type(o) not in BIN:s.err(n,'this operator isn\'t supported')
        L=(list,tuple)
        if isinstance(a,str) or isinstance(b,str):s.err(n,'text can\'t be used in calculations')
        if isinstance(a,L) or isinstance(b,L):
            if type(o) is ast.Add and isinstance(a,L) and isinstance(b,L):
                if len(a)+len(b)>MAXLIST:s.err(n,'a list is too long')
                return list(a)+list(b)
            if isinstance(a,np.ndarray) or isinstance(b,np.ndarray):a,b=[np.array(x,float) if isinstance(x,L) else x for x in(a,b)]
            else:s.err(n,'use np.array(...) to calculate with a list')
        if type(o) not in(ast.BitAnd,ast.BitOr):a,b=[float(x) if isinstance(x,int) and (type(o) is ast.Pow or abs(x)>10**9) else x for x in(a,b)]
        s.fit(n,a,b);return BIN[type(o)](a,b)
    def call(s,f,a,k):
        s.depth+=1
        if s.depth>40:raise CodeError(f'line {s.line}: calls are nested too deep')
        ps=[x.arg for x in f.n.args.args];E=dict(zip(ps[len(ps)-len(f.d):],f.d))
        if len(a)>len(ps) or any(x not in ps for x in k):raise CodeError(f'line {s.line}: {f.n.name} has other arguments')
        E.update(zip(ps,a));E.update(k)
        if len(E)<len(ps):raise CodeError(f'line {s.line}: {f.n.name} needs more arguments')
        try:s.block(f.n.body,E);r=None
        except Ret as e:r=e.v
        s.depth-=1;return r
    def ev(s,n,E):
        s.tick(n);t=type(n)
        if t is ast.Constant:
            if isinstance(n.value,(bool,int,float,str)) or n.value is None:
                if isinstance(n.value,int) and abs(n.value)>10**15:s.err(n,'this number is too large')
                return n.value
            s.err(n,'this constant isn\'t supported')
        if t is ast.Name:return s.name(n,E)
        if t is ast.BinOp:return s.bin(n,n.op,s.ev(n.left,E),s.ev(n.right,E))
        if t is ast.UnaryOp:
            v=s.ev(n.operand,E)
            if isinstance(v,(list,tuple,str,Fun)):s.err(n,'use np.array(...) to calculate with a list')
            return {ast.USub:op.neg,ast.UAdd:op.pos,ast.Not:lambda x:not s.truth(n,x),ast.Invert:lambda x:np.logical_not(x)}[type(n.op)](v)
        if t is ast.Compare:
            a=s.ev(n.left,E);r=None
            for o,c in zip(n.ops,n.comparators):
                if type(o) not in CMP:s.err(n,'this comparison isn\'t supported')
                b=s.ev(c,E);s.fit(n,a,b);x=CMP[type(o)](a,b);r=x if r is None else np.logical_and(r,x);a=b
            return r
        if t is ast.BoolOp:
            for x in n.values:
                v=s.ev(x,E)
                if s.truth(n,v)==(type(n.op) is ast.Or):return v
            return v
        if t is ast.IfExp:return s.ev(n.body if s.truth(n,s.ev(n.test,E)) else n.orelse,E)
        if t in(ast.Tuple,ast.List):return [s.ev(x,E) for x in n.elts] if t is ast.List else tuple(s.ev(x,E) for x in n.elts)
        if t in(ast.ListComp,ast.GeneratorExp):
            out=[]
            def go(i,E2):
                if i==len(n.generators):
                    out.append(s.ev(n.elt,E2))
                    if len(out)>MAXLIST:s.err(n,'a list is too long')
                    return
                g=n.generators[i];it=s.ev(g.iter,E2)
                if not isinstance(it,(range,list,tuple)):s.err(n,'a loop goes over a range, a list or a tuple')
                for v in it:
                    s.tick(n);E3=dict(E2);s.bind(g.target,v,E3)
                    if all(s.truth(n,s.ev(c,E3)) for c in g.ifs):go(i+1,E3)
            go(0,dict(E));return out
        if t is ast.Subscript:
            v=s.ev(n.value,E)
            if not isinstance(v,(np.ndarray,list,tuple)):s.err(n,'only arrays and lists can be indexed')
            def ix(x):
                if isinstance(x,ast.Slice):return slice(*[None if y is None else int(s.ev(y,E)) for y in(x.lower,x.upper,x.step)])
                if isinstance(x,ast.Tuple):return tuple(ix(y) for y in x.elts)
                w=s.ev(x,E);return [int(i) for i in w] if isinstance(w,list) else w
            r=v[ix(n.slice)]
            if size(r)>MAXEL:s.err(n,'an array is too large')
            return r
        if t is ast.Call:
            if any(isinstance(x,ast.Starred) and not isinstance(s.ev(x.value,E),(list,tuple)) for x in n.args) or any(k.arg is None for k in n.keywords):s.err(n,'these arguments aren\'t supported')
            a=[]
            for x in n.args:a+= list(s.ev(x.value,E)) if isinstance(x,ast.Starred) else [s.ev(x,E)]
            k={x.arg:s.ev(x.value,E) for x in n.keywords};s.line=n.lineno;f=n.func
            if isinstance(f,ast.Attribute):
                path=[];b=f
                while isinstance(b,ast.Attribute):path.append(b.attr);b=b.value
                if isinstance(b,ast.Name) and b.id=='np' and (len(path)==1 or path==['norm','linalg']) and path[0] in NP:g=NP[path[0]];lib=1
                elif path==['append'] and isinstance(b,ast.Name) and isinstance(s.name(b,E),list) and len(a)==1:
                    l=s.name(b,E)
                    if len(l)>=MAXLIST:s.err(n,'a list is too long')
                    l.append(a[0]);return None
                else:s.err(n,f'`{ast.unparse(f)[:40]}` isn\'t available. np has: '+' '.join(sorted(NP)))
            elif isinstance(f,ast.Name):
                g=s.name(f,E);lib=0
                if isinstance(g,Fun):return s.call(g,a,k)
                if not callable(g):s.err(n,f'`{f.id}` isn\'t a function')
            else:s.err(n,'this call isn\'t supported')
            if any(isinstance(x,Fun) or callable(x) for x in [*a,*k.values()]):s.err(n,'a function can\'t be passed on')
            if any(isinstance(x,str) and x not in('x','y','z') for x in [*a,*k.values()]):s.err(n,'the only texts are the axes \'x\', \'y\' and \'z\'')
            s.fit(n,*[x for x in a if isinstance(x,np.ndarray)] if lib and f.attr not in('dot','cross') else ())
            r=g(*a,**k)
            if size(r)>MAXEL:s.err(n,'an array is too large')
            return r
        if t is ast.Attribute and isinstance(n.value,ast.Name) and n.value.id=='np' and n.attr in('pi','inf') and n.attr=='pi':return np.pi
        s.err(n,f'{t.__name__} isn\'t supported')
