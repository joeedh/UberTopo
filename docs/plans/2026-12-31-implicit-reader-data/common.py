"""What the scripts here share: the prototype, real Python with a limited `np`, checks of points, and the text format."""
import os
import sys
import types

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.dont_write_bytecode = True
EXPERIMENT = os.path.join(HERE, '..', '2026-12-29-implicit-experiment-data')
sys.path.insert(0, os.path.join(EXPERIMENT, 'prototype'))
import codelang as C  # noqa: E402  the reader of the prototype
import shapes as S  # noqa: E402  its library

OUT = os.path.join(HERE, '..', '..', '..', 'source', 'ubertopo', 'tests', 'data', 'implicit_lang')


def hx(v):
    """A hexadecimal float as in C, without the zeros at the end of its digits."""
    digits, power = float(v).hex().split('p')
    return (digits.rstrip('0').rstrip('.') if '.' in digits else digits) + 'p' + power


def short(points):
    """Coordinates with 24 bits, which take less room in the files."""
    return np.asarray(points, np.float32).astype(float)


def write(path, lines):
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    with open(path, 'w', encoding='ascii', newline='\n') as f:
        f.write('\n'.join(lines) + '\n')


# ---------------------------------------------------------------- program texts in a file of cases

def text_lines(text, mark='|'):
    """The text with a mark before each line. Only printable ASCII is written, everything else as an escape."""
    def escape(s):
        o = []
        for b in s.encode('utf8'):
            o.append({92: '\\\\', 9: '\\t', 13: '\\r'}.get(b) or (chr(b) if 32 <= b < 127 else f'\\x{b:02x}'))
        return ''.join(o)
    parts = text.split('\n')
    last = parts.pop()
    out = [mark + escape(s) for s in parts]
    if last:
        out.append('>' + escape(last))
    return out


def read_text(lines):
    out = b''
    for s in lines:
        i, body = 0, s[1:]
        while i < len(body):
            if body[i] != '\\':
                out += body[i].encode()
                i += 1
            elif body[i + 1] == 'x':
                out += bytes([int(body[i + 2:i + 4], 16)])
                i += 4
            else:
                out += {'\\': b'\\', 't': b'\t', 'r': b'\r'}[body[i + 1]]
                i += 2
        if s[0] != '>':
            out += b'\n'
    return out.decode('utf8')


TEXT_FORMAT = """\
# The program is the lines that begin with '|' or '>'. A line with '|' ends with a line feed, a line with '>' doesn't
# (only the last line of a program can be one). In them \\\\ is a backslash, \\t a tab, \\r a carriage return and
# \\xHH the byte HH. Everything else is itself. Lines that begin with '#' and empty lines are comments.""".split('\n')


# ---------------------------------------------------------------- values that real Python calculates

NP_NAMES = ('sin cos tan arctan2 arcsin arccos sqrt abs exp log floor ceil sign hypot minimum maximum where radians degrees mod '
            'clip interp array stack dot cross sum min max mean pi').split()


def limited_np(decimal=False):
    """NumPy's own functions, and only those that the plan allows. With decimal, arrays never hold whole numbers."""
    n = types.SimpleNamespace(**{k: getattr(np, k) for k in NP_NAMES})
    n.linalg = types.SimpleNamespace(norm=np.linalg.norm)
    n.norm = np.linalg.norm  # not in NumPy, but the manual of the language promises it
    if decimal:
        n.array = lambda x: np.array(x, float)
    return n


def jittered(f, rng, size=4.5e-16):
    """f with an error of about 2 units in the last place, as another library of functions would have."""
    def g(*a, **k):
        r = f(*a, **k)
        r = np.asarray(r, float)
        r = r*(1 + size*rng.uniform(-1, 1, r.shape))
        return r if r.ndim else np.float64(r)
    return g


INEXACT = 'sin cos tan arctan2 arcsin arccos exp log hypot'.split()


def python_names(n):
    """The names that a program finds in real Python: the built-in functions, np, the library of the prototype."""
    allowed = {k: __builtins__[k] if isinstance(__builtins__, dict) else getattr(__builtins__, k)
               for k in 'range len float int abs min max enumerate zip sum'.split()}

    def importer(name, *_):
        if name != 'numpy':
            raise ImportError(name)
        return n
    allowed['__import__'] = importer
    return {'__builtins__': allowed, '__name__': 'case', 'np': n, 'pi': np.pi, **C.SH}


def run_python(text, n=None):
    names = python_names(n or limited_np())
    with np.errstate(all='ignore'):
        exec(compile(text, 'case', 'exec', dont_inherit=True), names)
    return names


def python_sdf(text, points, n=None):
    names = run_python(text, n)
    with np.errstate(all='ignore'):
        v = np.asarray(names['sdf'](points.copy()))
    if v.shape != (len(points),):
        raise ValueError(f'the result has shape {v.shape}')
    return np.asarray(v, float)


# ---------------------------------------------------------------- values that the prototype calculates

class Top(C.Program):
    """Runs only the top level of a program, also without sdf."""
    def __init__(s, text):
        import ast
        s.tree = ast.parse(text)
        s.G = {}
        s.steps = s.depth = s.line = 0
        s.guard(lambda: s.block(s.tree.body, s.G))


class Jitter:
    """While active, the prototype's inexact functions have small errors."""
    def __init__(s, seed):
        s.rng = np.random.default_rng(seed)

    def __enter__(s):
        import ast
        s.old = dict(C.NP), C.BIN[ast.Pow], dict(C.SH)
        for k in INEXACT + ['norm']:
            C.NP[k] = jittered(C.NP[k], s.rng)
        power = C.BIN[ast.Pow]
        C.BIN[ast.Pow] = lambda a, b: jittered(power, s.rng)(a, b)
        for k in 'sphere ellipsoid box cylinder cone sweep extrude smooth_union smooth_cut fade turn'.split():
            C.SH[k] = jittered(C.SH[k], s.rng)

    def __exit__(s, *_):
        import ast
        C.NP.update(s.old[0])
        C.BIN[ast.Pow] = s.old[1]
        C.SH.update(s.old[2])


def loose_f(program, points):
    """The prototype's Program.f, but values that aren't finite stay in the result instead of stopping it."""
    v = np.asarray(program.guard(lambda: program.call(program.G['sdf'], [points.copy()], {})))
    if v.shape != (len(points),):
        raise C.CodeError(f'the result has shape {v.shape}')
    return np.asarray(v, float)


# ---------------------------------------------------------------- which points can be compared

STEPS = np.array([(i, j, k) for i in (-1, 0, 1) for j in (-1, 0, 1) for k in (-1, 0, 1) if (i, j, k) != (0, 0, 0)], float)


def good_points(f, points, seed, scale=1., jitter=None, tolerance=2e-13):
    """True for the points whose value every correct reader has to give, to about 1e-12 of the scale.

    f maps points (n, 3) to values. Refused are values that aren't finite, points on a jump or close to one, and points
    where the last places of a coordinate or of a function's result already make a visible difference.
    """
    v = f(points)
    ok = np.isfinite(v)
    v = np.where(ok, v, 0)
    size = tolerance*np.maximum(np.abs(v), scale)
    # A jump: the difference to the neighbors doesn't shrink with their distance.
    around = STEPS*(1, 0.83, 0.71)
    rng = np.random.default_rng(seed)
    moved = [points + scale*h*s for h in (1e-7, 1e-10, 1e-9, 1e-13) for s in around]
    moved += [points*(1 + 2.2e-16*rng.integers(-2, 3, points.shape)) for _ in range(6)]  # a coordinate that is 0 stays 0
    with np.errstate(invalid='ignore'):
        difference = np.abs(f(np.concatenate(moved)).reshape(len(moved), len(points)) - v)
        n = len(around)
        for big, small in ((difference[:n], difference[n:2*n]), (difference[2*n:3*n], difference[3*n:4*n])):
            ok &= (~((small > 0.5*big) & (small > 1e-8*scale)) & np.isfinite(small)).all(0)
        ok &= (difference[4*n:] <= size).all(0)
    if jitter:
        for i in range(6):
            with np.errstate(invalid='ignore'):
                ok &= np.abs(jitter(points, seed + i) - v) <= size
    return ok


def prototype_check(text):
    """f and jitter for good_points, from the prototype."""
    program = C.Program(text)

    def jitter(points, seed):
        with Jitter(seed):
            return loose_f(C.Program(text), points)
    return (lambda points: loose_f(program, points)), jitter


def python_check(text):
    """The same from real Python."""
    def jitter(points, seed):
        rng = np.random.default_rng(seed)
        n = limited_np()
        for k in INEXACT:
            setattr(n, k, jittered(getattr(n, k), rng))
        return python_sdf(text, points, n)
    return (lambda points: python_sdf(text, points)), jitter


def pool(seed, generic, special, size=3.):
    """Points that several cases share. The special ones lie in the planes x = 0, y = 0 and z = 0, and one is the origin."""
    rng = np.random.default_rng(seed)
    a = rng.uniform(-size, size, (special, 3))
    masks = [(0, 1, 1), (1, 0, 1), (1, 1, 0), (0, 0, 1), (0, 1, 0), (1, 0, 0)]
    for i in range(special):
        a[i] = np.where(np.array(masks[i % 6]) == 0, 0., a[i])
    a[special - 1] = 0
    return short(np.concatenate([a, rng.uniform(-size, size, (generic, 3))]))


def value_lines(chosen, values):
    """The points of a case as runs of neighboring numbers, then the values in the same order."""
    runs = []
    for i in chosen:
        if runs and runs[-1][0] + runs[-1][1] == i:
            runs[-1][1] += 1
        else:
            runs.append([i, 1])
    return ['at ' + ' '.join(f'{a} {n}' for a, n in runs), f'values {len(chosen)}'] + [hx(values[i]) for i in chosen] + ['end', '']


def pool_lines(points):
    return [f'points {len(points)}'] + [' '.join(map(hx, q)) for q in points] + ['']
