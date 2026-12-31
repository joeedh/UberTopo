"""Prints what real Python with NumPy and the prototype give for forms where they differ, or where the plan's rules give something
else. These forms aren't in the data. README.md says what each one means for the reader."""
import warnings

import numpy as np

from common import C, Top, prototype_check, python_sdf, run_python

KNOWN = r"""
10**16
int(1e20)
10**15*10 // 3
~True
~(1 < 2)
~0
~5
(1 < 2) + (2 < 3)
(np.array([1, 2])[0] < 5) + (np.array([1, 2])[1] < 5)
(np.sum([1, 2]) > 0)*1 + (np.sum([1, 2]) > 1)*1
np.array([1, 2])**-1
np.array([2])[0]**-1
2**-np.array([1, 2])
[4, 5, 6][np.array([1, 2])[0]]
[4, 5, 6][np.floor(1.5)]
[4, 5, 6][1.0]
[i for i in range(3.0)]
[i for i in range(2.7)]
[i for i in range(np.ceil(2.5))]
[4, 5, 6][0.5:2.5]
np.array([1, 2, 3]).shape
(-8)**(1/3)
(-8.0)**0.5
np.array([-8.0])**0.5
1/np.array([0, 1])
0**-1
np.array([True, False]) + np.array([True, True])
np.array([1 > 0, 2 > 0])[0]
np.max([1 > 0, 2 > 0])
[1, 2]*2
[1, 2] == [1, 2]
np.array([1, 2]) == [1, 2]
[1, 2] < [1, 3]
sum([1e16, 1, -1e16])
sum([0.1 for i in range(10)]) == 1
np.sum([0.1 for i in range(10)]) == 1
0 < np.array([1, 5, 3]) < 4
np.mod(1, 0)
5 % 0.0
round(2.5)
np.stack([1, [1, 2]])
np.array([[1, 2], [3]])
np.sum(x for x in [1, 2])
np.where([1, 0])
np.array([1.5, 2.5])[1.0]
np.array([1, 2, 3])[(0, 1),]
np.cross([1, 2], [3, 4])
np.array([[1, 2], [3, 4]])*[[1], [2]]
np.minimum(1 < 2, 3 < 2) + (1 < 2)
max([[1, 5], [2, 3]])
min([1, 2], [0, 5])
abs([1, -2])
-(1 < 2)
6 & 2.0
np.inf > 5
np.e
1 < 2 is True
'a' + 'b'
np.clip(2, None, 1)
not np.array([1, 2])
not np.array([0])
[1, 2, 3][True]
np.array([5, 6, 7])[True]
np.array([5, 6, 7])[[True, False, True]]
"""

KNOWN_TEXTS = [
    'x = 1\ndef f():\n    x += 1\n    return x\nresult = (f(), x)',
    'x = 1\ndef f():\n    y = x\n    x = 2\n    return (x, y)\nresult = f()',
    'x = 1\ndef f():\n    if 1 > 2:\n        x = 5\n    return x\nresult = f()',
    'a = np.array([1.0, 2])\nb = a\nb += 1\nresult = (a, b)',
    'a = np.array([1.0, 2])\nb = a[1:]\nb *= 5\nresult = (a, b)',
    'a = np.array([1, 2])\na += 0.5\nresult = a',
    'a = [1]\ndef f(l):\n    l += [2]\nf(a)\nresult = a',
    'a = [1]\na += np.array([5])\nresult = a',
    'for i in [1, 2]:\n    pass\nelse:\n    i = 9\nresult = i',
    'def f(a, a):\n    return a\nresult = f(1, 2)',
    'def f(a=1, b):\n    return a\nresult = f(1, 2)',
    'def f(a):\n    return a\nresult = f(1, a=2)',
    'result = 1\nreturn result',
    'del_ = 1\nresult = [x for x in [1, 2, 3] if x > 1 if y] if 0 else 2',
    'def f(a):\n    return a\nresult = max(f, 1)',
    'a, b = {1: 2, 3: 4}\nresult = a',
    'def len(x):\n    return 7\nresult = len([1])',
]

POINTS = r"""
(x > 0) & 1
(x > 0) & 2
(x > 0) | 2
(x > 0) & x
np.maximum(x > 0, y > 0) + (z > 0)
np.where(x > 0, y > 0, z > 0) + (y > 0)
np.max([x > 0, y > 0], axis=0) + (z > 0)
np.sum([x > 0, y > 0], axis=0) + (z > 0)
np.abs(x > 0) + (y > 0)
np.clip(x > 0, 0, 1) + (y > 0)
(x > 0)**2 + (y > 0)
np.sin(x > 0)
(x > 0) - (y > 0)
-(x > 0)
(x > 0)//(y > -9)
x > 0
~x
0 < x < 1
2**x
np.abs(x)**p[:,1]
x % (abs(y) + 1)
np.sum(x)
np.linalg.norm(p)
np.stack([x, 1, z], axis=1)[:,1]
np.stack([x[:,None], y[:,None]], axis=1)[:,0][:,0]
np.array([x, y, z])*2
2*np.array([x, y, z])[0]
np.stack([x, y])[0]
np.min([x, y, 3.0], axis=0)
np.max([x, 1], axis=0)
union(x, 3)
p[:, (0, 2)][:,0]
p[:, [True, False, True]][:,1]
p[:, np.array([0, 2])][:,1]
p[:, None, 0][:,0]
p[:, 1.0]
x[None,:][0]
p[0:5][:,0]
np.where(x > 0)[0]
x[x > 0]
p[:,0:2] @ [1, 2]
[1, 2, 3] @ np.stack([x, y, z])
np.cross(p[:,:2], [1, 2])
move(p, 1)[:,0]
move(p, x[:,None])[:,1]
box(p, 1, 2, x)
sphere(p, abs(x))
sphere(p, (1, 2, 3))
box(p, (1, 2, 3))
np.linalg.norm(p, axis=1, keepdims=True)[:,0]
min(x, 0)
min([x, y])
max(np.max([1, 2]), 0) + x
abs(p)[:,0]
[x, y] == [x, y]
x if len(p) else y
1 and x
x and 1
(None or x)
x is None
np.sign(x)*0.0 + np.arctan2(0*x, x)
np.arctan2(0*y - 0.0, -1 - x*x)
np.arctan2(-0.0*abs(x), -1 - x*x)
5
np.dot(p, p[0])
np.minimum(p, 0)
turn(p, 'w', 5)[:,0]
smooth_union(x, y, -1)
ellipsoid(p, 1, 1, 0)
ellipsoid(p, -1, 1, 2)
sweep(p, [(0, 0, 0), (1, 1, 1)], [1, 2, 3])
sweep(p, [(0, 0, 0)], [1])
extrude(p, [(0, 0), (1, 1)], 1)
extrude(p, [(0, 0), (0, 0), (1, 0), (1, 1), (0, 0)], 1)
"""

POINT_TEXTS = [
    'def sdf(p):\n    x = p[:,0]\n    x += 1\n    return p[:,0] + 0',
    'def sdf(p):\n    q = p\n    q *= 2\n    return p[:,0]',
    'def sdf(p):\n    d = p[:,0]\n    e = d\n    e -= 1\n    return d + e',
    'def sdf(p):\n    box = box(p, 1, 1, 1)\n    return box',
    'def sdf(p):\n    d = 0\n    for q in p[:,0:1]:\n        d = d + 1\n    return p[:,0]*0 + d',
    'def sdf(p):\n    d = 0\n    for q in [p[:,0], p[:,1]]:\n        d += q\n    return d',
    'def sdf(p, k=2):\n    return p[:,0]*k',
    'def sdf(p):\n    x, y, z = p.T\n    return x',
]


def show(v):
    if isinstance(v, np.ndarray):
        return f'{v.dtype} {np.array2string(v, precision=4, separator=",").replace(chr(10), "")[:80]}'
    return f'{type(v).__name__} {str(v)[:80]}'


def attempt(f):
    try:
        with np.errstate(all='ignore'):
            return show(f())
    except Exception as e:
        return f'{type(e).__name__}: {str(e)[:110]}'.replace('CodeError: ', 'refused: ')


def main():
    warnings.simplefilter('ignore')
    points = np.array([[-1.5, 0.25, 2], [0.5, -0.75, 1], [1.25, 2.5, -1], [2.5, 1, 0.5]])
    for text in ['result = ' + s for s in KNOWN.strip().split('\n')] + KNOWN_TEXTS:
        python, prototype = attempt(lambda: run_python(text)['result']), attempt(lambda: Top(text).G['result'])
        print(f'{text}\n    Python     {python}\n    prototype  {prototype}')
    head = 'def sdf(p):\n    x, y, z = p[:,0], p[:,1], p[:,2]\n    return '
    for text in [head + s for s in POINTS.strip().split('\n')] + POINT_TEXTS:
        python = attempt(lambda: python_sdf(text, points))

        def prototype():
            program = C.Program(text)
            return program.guard(lambda: program.call(program.G['sdf'], [points.copy()], {}))
        print(f'{text.removeprefix(head)}\n    Python     {python}\n    prototype  {attempt(prototype)}')


if __name__ == '__main__':
    main()
