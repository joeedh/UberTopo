"""Random programs with sdf(p) and their values from the prototype.

    python random_programs.py                         the 60 programs of <data>/random_programs.txt
    python random_programs.py <count> <seed> <file>   others, for example 2000 7 C:/tmp/random.txt

Program i of a seed is the same for every count."""
import ast
import os
import sys

import numpy as np

from common import (C, OUT, S, TEXT_FORMAT, good_points, hx, loose_f, pool, pool_lines, prototype_check, python_sdf, text_lines,
                    value_lines, write)

HEAD = r"""# Random programs and their sdf(p) at 20 points each, from the prototype (codelang.py and shapes.py).
#
#   points <n>, then n lines "x y z"            once, before the first case. Points that the cases refer to, from 0
#   case <name>
#   overlap <h>                                 EPS of the prototype. It reaches cut and smooth_cut
#   |<a line of the program>                    one or more
#   at <first> <count> <first> <count> ...      the points of the case: runs of neighboring numbers, from 0
#   values <n>, then n lines "<value>"          sdf(p) at these points, in that order, as the program returns it. The graph's
#                                               root is sdf(p) - overlap
#   end
#
{text}
#
# All numbers with a point are hexadecimal floats. Compare to 1e-11*max(1, |value|).
# Real Python with NumPy and the shapes of the prototype gives the same values, if `a += b` is read as `a = a + b` (NumPy
# would change the array for all its names, the prototype doesn't). The points aren't on a jump, small errors in
# functions such as sine don't show in the values, and nothing that is calculated on the way is infinite or not a number.
# Written by docs/plans/2026-12-31-implicit-reader-data/random_programs.py, seed {seed}."""


class Reject(Exception):
    pass


class Strict(C.Program):
    """The prototype, but it stops at values that are too large or not finite, and at NumPy's half precision."""
    def ev(s, n, E):
        v = super().ev(n, E)
        if isinstance(v, (float, int, np.ndarray, np.generic)):
            a = np.asarray(v)
            if a.dtype.kind not in 'fib' or a.dtype.kind == 'f' and a.dtype.itemsize != 8 or a.dtype == np.int8:
                raise Reject(str(a.dtype))
            if a.size and not (np.abs(a.astype(float)) < 1e7).all():
                raise Reject('too large')
        return v


class Writer:
    def __init__(s, rng):
        s.rng = rng
        s.count = 0
        s.known = []        # (name, parameters with defaults, kind of the result) of functions without points
        s.fields = []       # the same for functions that take points: kinds 'field' and 'points'
        s.top = {}

    # ---------------------------------------------------------------- small helpers
    def pick(s, *options):
        return options[s.rng.integers(len(options))]

    def chance(s, q):
        return s.rng.random() < q

    def name(s, base):
        s.count += 1
        return f'{base}{s.count}'

    def of(s, env, kind):
        return [n for n, k in env.items() if k == kind]

    def literal(s):
        if s.chance(0.45):
            return str(s.rng.integers(0, 6))
        return s.pick(f'{s.rng.uniform(0.1, 3):.2f}', f'{s.rng.uniform(0.1, 3):.1f}', f'.{s.rng.integers(1, 99)}',
                      f'{s.rng.integers(1, 30)}e-1', f'{s.rng.integers(1, 4)}.')

    def positive(s, env, d=1):
        """A size between about 0.2 and 2."""
        c = s.rng.integers(6)
        numbers = s.of(env, 'number')
        if c < 3 or not numbers or d <= 0:
            return f'{s.rng.uniform(0.2, 1.8):.2f}'
        n = s.pick(*numbers)
        return s.pick(f'np.clip({n}, 0.3, 1.5)', f'(abs({n}) % 1.3 + 0.25)', f'max(0.3, min({s.number(env, d - 1)}, 1.6))',
                      f'(0.4 + 0.3*np.sin({n})**2)')

    # ---------------------------------------------------------------- known values
    def number(s, env, d):
        numbers, lists = s.of(env, 'number'), s.of(env, 'list')
        if d <= 0 or s.chance(0.15):
            return s.pick(*numbers) if numbers and s.chance(0.65) else s.literal()
        n = lambda: s.number(env, d - 1)  # noqa: E731
        c = s.rng.integers(22)
        if c < 6:
            return f'({n()} {s.pick("+", "-", "*", "+", "-")} {n()})'
        if c == 6:
            return f'({n()}/(abs({n()}) + {s.pick("1", "0.5", "2")}))'
        if c == 7:
            return f'({n()} {s.pick("//", "%")} {s.pick("2", "3", "0.7", "(-2)", "(-0.6)", "1.5")})'
        if c == 8:
            return s.pick(f'({n()})**2', f'(-{n()}**2)', f'(abs({n()}) + 0.5)**{s.pick("(-1)", "0.5", "1.5", "(-2)")}')
        if c == 9:
            return f'(-{n()})'
        if c == 10:
            return f'np.{s.pick("sin", "cos", "floor", "ceil", "abs", "radians", "sign", "arctan2")}({n()})'.replace(
                'arctan2(', f'arctan2({n()}, 1 + ')
        if c == 11:
            return s.pick(f'np.hypot({n()}, {n()})', f'np.minimum({n()}, {n()})', f'np.maximum({n()}, {n()})',
                          f'np.clip({n()}, -1, {s.literal()})', f'np.sqrt(abs({n()}))', f'np.exp(-abs({n()}))', f'np.mod({n()}, 1.7)')
        if c == 12:
            return s.pick(f'min({n()}, {n()})', f'max({n()}, {n()}, {n()})', f'abs({n()})', f'float({n()})', f'int({n()})')
        if c == 13:
            return f'({n()} if {s.condition(env, d - 1)} else {n()})'
        if c in (14, 15) and lists:
            v = s.pick(*lists)
            whole = s.of(env, 'whole')
            i = s.pick('0', '1', '-1', '2', '-3') if not whole or s.chance(0.4) else f'{s.pick(*whole)} % {s.pick("2", "3")}'
            return s.pick(f'{v}[{i}]', f'{v}[{i}]', f'len({v})', f'np.{s.pick("sum", "min", "max", "mean")}({v})', f'max({v})',
                          f'np.sum({v}[{s.pick("1:", ":2", "::2", "::-1", "-2:")}])')
        if c == 16:
            i = s.name('k')
            e = s.number({**env, i: 'number'}, d - 1)
            return f'np.sum([{e} for {i} in {s.loop_list(env)}])'
        if c == 17:
            i = s.name('k')
            e = s.number({**env, i: 'number'}, d - 1)
            return f'{s.pick("min", "max")}({e} for {i} in range({s.pick("2", "3", "1, 4")}))'
        if c == 18 and s.known:
            return s.call_known(env, d, 'number') or n()
        if c == 19:
            return s.pick(f'np.linalg.norm({s.vector(env, d - 1)})', f'np.dot({s.vector(env, d - 1)}, {s.vector(env, d - 1)})',
                          f'{s.array(env, d - 1)}[{s.pick("0", "1", "-1")}]', f'({s.array(env, d - 1)} @ {s.array(env, d - 1)})')
        whole = s.of(env, 'whole')
        return s.pick(*whole) if whole else n()

    def loop_list(s, env):
        lists = s.of(env, 'list')
        if lists and s.chance(0.5):
            return s.pick(*lists)
        return s.pick('range(3)', '(1, 2.5)', '[0.5, 1, 2]', 'range(3, 0, -1)', 'range(1, 6, 2)')

    def condition(s, env, d):
        n = lambda: s.number(env, d - 1)  # noqa: E731
        c = s.rng.integers(8)
        if d <= 0 or c < 3:
            return f'({s.number(env, 0)} {s.pick("<", ">", "<=", ">=", "==", "!=")} {n()})'
        if c == 3:
            return f'({n()} < {n()} <= {n()})'
        if c == 4:
            return f'(not {s.condition(env, d - 1)})'
        if c == 5:
            return f'({s.condition(env, d - 1)} and {s.condition(env, d - 1)})'
        if c == 6:
            return f'({s.condition(env, d - 1)} or {s.condition(env, d - 1)})'
        whole = s.of(env, 'whole')
        return f'({s.pick(*whole)} % 2 == {s.pick("0", "1")})' if whole else 'True'

    def vector(s, env, d):
        """Three numbers: a tuple, a list or an array."""
        if d > 0 and s.chance(0.4):
            return s.array(env, d)
        points = s.of(env, 'point list')
        if points and s.chance(0.35):
            return f'{s.pick(*points)}[{s.pick("0", "1", "-1")}]'
        n = [s.number(env, min(d - 1, 1)) for _ in range(3)]
        return s.pick('({}, {}, {})', '({}, {}, {})', '[{}, {}, {}]').format(*n)

    def array(s, env, d):
        arrays = s.of(env, 'array')
        if arrays and s.chance(0.4):
            return s.pick(*arrays)
        c = s.rng.integers(6)
        if d <= 0 or c < 2:
            return 'np.array([{}, {}, {}])'.format(*[s.number(env, min(d - 1, 1)) for _ in range(3)])
        a = lambda: s.array(env, d - 1)  # noqa: E731
        if c == 2:
            return f'({a()} {s.pick("+", "-", "*")} {s.pick(s.vector, s.array)(env, d - 1)})'
        if c == 3:
            return f'({s.number(env, d - 1)}*{a()})'
        if c == 4:
            return s.pick(f'np.cross({a()}, {a()})', f'np.{s.pick("cos", "abs", "floor")}({a()})', f'{a()}[::-1]', f'(-{a()})',
                          f'({a()}/2)')
        return s.call_known(env, d, 'array') or a()

    def arguments(s, env, d, parameters):
        out, keyword = [], False
        for name, default in parameters:
            if default is not None and s.chance(0.4):
                keyword = True
                continue
            e = s.number(env, d - 1)
            keyword = keyword or s.chance(0.2)
            out.append(f'{name}={e}' if keyword else e)
        return out

    def call_known(s, env, d, kind):
        options = [f for f in s.known if f[2] == kind]
        if not options:
            return None
        name, parameters, _ = s.pick(*options)
        return f'{name}({", ".join(s.arguments(env, d, parameters))})'

    # ---------------------------------------------------------------- values for each point
    def points(s, env, d):
        own = s.of(env, 'points')
        if d <= 0 or s.chance(0.35):
            return s.pick(*own)
        q = lambda: s.points(env, d - 1)  # noqa: E731
        c = s.rng.integers(9)
        if c < 3:
            return f'move({q()}, {s.vector(env, d - 1)})'
        if c < 5:
            axis = s.pick("'x'", "'y'", "'z'", "(1, 2, 0.5)", "[0, -1, 1]")
            return f'turn({q()}, {axis}, {s.pick("30", "-50", "90", "20*" + s.number(env, d - 1), s.number(env, d - 1))})'
        if c == 5:
            return s.pick("mirror({}, 'x')", "mirror({}, 'y')", "mirror({}, 'z')", 'np.abs({})', '({}*1.2)', '({}/(2, 1, 1.5))').format(q())
        if c == 6:
            return 'np.stack([{}, {}, {}], axis=1)'.format(*[s.field(env, 1) for _ in range(3)])
        if c == 7:
            return f'({q()} {s.pick("-", "+")} {s.array(env, d - 1)})'
        options = [f for f in s.fields if f[2] == 'points']
        if not options:
            return q()
        name, parameters, _ = s.pick(*options)
        return f'{name}({", ".join([q(), *s.arguments(env, d, parameters)])})'

    def shape(s, env, d):
        q, r = s.points(env, d), lambda: s.positive(env, d)
        c = s.rng.integers(11)
        if c == 0:
            return f'sphere({q}, {r()})'
        if c == 1:
            return f'ellipsoid({q}, {r()}, {r()}, {r()})'
        if c in (2, 3):
            extra = s.pick('', '', ', round=0.1', ', 0.05', ', chamfer=0.1', ', 0.02, 0.08', ', chamfer=0.1, round=0.05')
            return f'box({q}, {r()}, {r()}, {r()}{extra})'
        if c in (4, 5):
            return f'cylinder({q}, {r()}, {s.pick(r(), "h=" + r())}{s.pick("", ", round=0.1", ", chamfer=0.1")})'
        if c == 6:
            return f'cone({q}, {s.vector(env, d)}, {s.vector(env, d)}, {r()}, {r()})'
        if c == 7:
            n = s.rng.integers(2, 5)
            return f'sweep({q}, [{", ".join(s.vector(env, 1) for _ in range(n))}], [{", ".join(r() for _ in range(n))}])'
        if c == 8:
            i, n = s.name('k'), s.pick('5', '6', '7')
            return (f'extrude({q}, [({r()}*np.cos(2*np.pi*{i}/{n}), (1 + 0.2*({i} % 2))*np.sin(2*np.pi*{i}/{n})) '
                    f'for {i} in range({n})], {r()})')
        if c == 9:
            corners = [(-1, -1), (1.2, -1), (1.2, 0), (0.1, 0.2), (0.3, 1.4), (-1, 1)][:s.rng.integers(3, 7)]
            return f'extrude({q}, {corners[::s.pick(1, -1)]}, {r()})'
        options = [f for f in s.fields if f[2] == 'field']
        if not options:
            return f'sphere({q}, {r()})'
        name, parameters, _ = s.pick(*options)
        return f'{name}({", ".join([q, *s.arguments(env, d, parameters)])})'

    def field(s, env, d):
        own = s.of(env, 'field')
        if d <= 0 or s.chance(0.15):
            if own and s.chance(0.7):
                return s.pick(*own)
            return f'{s.pick(*s.of(env, "points"))}[:,{s.pick("0", "1", "2", "-1")}]'
        f, n = lambda: s.field(env, d - 1), lambda: s.number(env, d - 1)
        c = s.rng.integers(28)
        if c < 5:
            return f'({f()} {s.pick("+", "-", "*", "+", "-")} {s.pick(f, n)()})'
        if c == 5:
            return f'({n()} {s.pick("+", "-", "*")} {f()})'
        if c == 6:
            return s.pick(f'({f()}/(abs({f()}) + 1))', f'({f()}/(abs({n()}) + 0.5))', f'({n()}/({f()}**2 + 1))')
        if c == 7:
            return s.pick(f'({f()} % {s.pick("1.5", "0.8", "(-2)")})', f'({f()} // {s.pick("1", "0.6", "(-1.5)")})',
                          f'np.mod({f()}, {s.pick("2", "1.1", "-1.3")})')
        if c == 8:
            return s.pick(f'({f()})**2', f'(np.clip({f()}, -3, 3)**3)', f'abs({f()})**{s.pick("1.5", "0.5", "2.5")}',
                          f'(abs({f()}) + 1)**{s.pick("(-1)", "(-0.5)", "0.75")}')
        if c in (9, 10):
            return f'np.{s.pick("sin", "cos", "abs", "floor", "sign", "ceil", "radians")}({f()})'
        if c == 11:
            return s.pick(f'np.sqrt(abs({f()}))', f'np.exp(-abs({f()}))', f'np.log(abs({f()}) + 1)', f'np.arctan2({f()}, {f()})',
                          f'np.hypot({f()}, {s.pick(f, n)()})', f'np.arcsin(np.clip({f()}, -0.9, 0.9))', f'np.tan(np.clip({f()}, -1, 1))')
        if c == 12:
            return s.pick(f'np.minimum({f()}, {s.pick(f, n)()})', f'np.maximum({s.pick(f, n)()}, {f()})',
                          f'np.clip({f()}, {s.pick("-1", "0")}, {s.pick("1", "2.5", f())})')
        if c in (13, 14, 24, 25, 26):
            return f'np.where({s.mask(env, d - 1)}, {s.pick(f, n)()}, {f()})'
        if c in (15, 27):
            return s.pick(f'({s.mask(env, d - 1)}*{f()})', f'({f()} + {s.pick("1", "0.5")}*{s.mask(env, d - 1)})')
        if c == 16:
            q = s.points(env, d - 1)
            return s.pick(f'np.linalg.norm({q}, axis=1)', f'np.linalg.norm({q}[:,:2], axis=1)', f'np.linalg.norm({q}[:,[0, 2]], axis=-1)',
                          f'np.{s.pick("sum", "min", "max", "mean")}({q}, axis=1)', f'np.sum({q}**2, axis=1)')
        if c == 17:
            q = s.points(env, d - 1)
            return s.pick(f'({q} @ {s.array(env, d - 1)})', f'np.dot({q}, {s.vector(env, d - 1)})',
                          f'np.linalg.norm(np.cross({q}, {s.vector(env, d - 1)}), axis=1)',
                          f'np.sum({f()}[:,None]*{s.array(env, d - 1)}, axis=1)')
        if c == 18:
            i = s.name('k')
            e = s.field({**env, i: 'number'}, d - 1)
            return f'np.{s.pick("min", "max", "sum", "mean")}([{e} for {i} in {s.loop_list(env)}], axis=0)'
        if c == 19:
            return f'np.{s.pick("min", "max", "sum")}(np.stack([{f()}, {f()}, {f()}], axis={s.pick("1", "-1")}), axis=1)'
        if c == 20:
            return f'({f()} if {s.condition(env, d - 1)} else {f()})'
        if c == 21:
            return s.pick(f'fade({s.points(env, 1)}, {s.vector(env, 1)}, {s.positive(env)}, {s.positive(env)})', f'(-{f()})')
        return s.shape(env, d - 1)

    def mask(s, env, d):
        f = lambda: s.field(env, d - 1)  # noqa: E731
        c = s.rng.integers(9)
        if d < 0 or c < 3:
            return f'({s.field(env, 0)} {s.pick("<", ">", "<=", ">=")} {s.pick(f, lambda: s.number(env, d - 1))()})'
        if c < 6:
            return f'({s.mask(env, d - 1)} {s.pick("&", "|")} {s.mask(env, d - 1)})'
        if c == 6:
            return f'(~{s.mask(env, d - 1)})'
        if c == 7:
            return f'({s.mask(env, d - 1)} {s.pick("&", "|")} {s.condition(env, 0)})'
        return f'({s.mask(env, d - 1)}*{s.mask(env, d - 1)})'

    # ---------------------------------------------------------------- layout
    def e(s, text):
        """An expression, usually with only the brackets that it needs, sometimes over several lines."""
        if s.chance(0.85):
            text = ast.unparse(ast.parse(text, mode='eval'))
        if s.chance(0.3):
            text = text.replace(' * ', '*').replace(' / ', '/')
        if len(text) > 90 or s.chance(0.05):
            out, depth = '', 0
            for c in text:
                depth += (c in '([') - (c in ')]')
                out += c
                if c == ',' and depth and len(out.split('\n')[-1]) > 60:
                    out += s.pick('\n', '  # more\n') + ' '*s.rng.integers(0, 12)
            text = out
        return text

    def block(s, lines):
        step = s.pick('    ', '    ', '    ', '  ')
        return [step + line for line in lines]

    def note(s):
        return s.pick('', '', '', '', '  # a note: (', "  # it's here", ' #')

    def put(s, name, text):
        return f'{name} = {s.e(text)}' + s.note()

    # ---------------------------------------------------------------- statements
    def known_function(s):
        name = s.name('f')
        n = s.rng.integers(1, 4)
        parameters = [(f'{chr(97 + i)}', None if i < n - s.rng.integers(0, n) or i == 0 else s.literal()) for i in range(n)]
        for i in range(1, n):  # nothing without a default after one with a default
            if parameters[i - 1][1] is not None and parameters[i][1] is None:
                parameters[i] = (parameters[i][0], s.literal())
        env = {**s.top, **{a: 'number' for a, _ in parameters}}
        kind = s.pick('number', 'number', 'array')
        body = []
        if s.chance(0.2):
            body.append(s.pick('"""Known values only"""', "'text'"))
        total = s.name('t')
        body.append(s.put(total, s.number(env, 1)))
        env[total] = 'number'
        c = s.rng.integers(4)
        if c == 0:
            i = s.name('i')
            inner = {**env, i: 'number'}
            body.append(f'for {i} in range({s.pick("2", "3", "4")}):')
            body += s.block([s.pick(f'{total} += {s.e(s.number(inner, 1))}', s.put(total, f'0.5*{total} + {s.number(inner, 2)}'))])
        elif c == 1:
            body.append(f'if {s.e(s.condition(env, 1))}:')
            body += s.block([f'return {s.e(s.number(env, 1) if kind == "number" else s.array(env, 1))}'])
        elif c == 2:
            body.append(f'if {s.condition(env, 1)}: {total} = {s.number(env, 1)}')
            body.append(f'elif {s.condition(env, 1)}: {total} -= {s.number(env, 0)}')
            body.append(f'else: {total} *= 0.5; {total} += 1')
        body.append(f'return {s.e(s.number(env, 2) if kind == "number" else s.array(env, 2))}')
        s.known.append((name, parameters, kind))
        plain = [a if v is None else f'{a}={v}' for a, v in parameters]
        return [f'def {name}({", ".join(plain)}):'] + s.block(body)

    def point_function(s):
        name, kind = s.name('g'), s.pick('field', 'field', 'points')
        parameters = [('r', None if s.chance(0.5) else s.literal())]
        if s.chance(0.5):
            parameters.append(('s', s.literal()))
        q = s.pick('p', 'q')
        env = {**s.top, q: 'points', **{a: 'number' for a, _ in parameters}}
        body = []
        if s.chance(0.6):
            body.append(s.pick(f'x, y, z = {q}[:,0], {q}[:,1], {q}[:,2]', f'x = {q}[:,0]; y = {q}[:,1]; z = {q}[:,2]',
                               f'(x, y), z = ({q}[:,0], {q}[:,1]), {q}[:,2]'))
            env.update(x='field', y='field', z='field')
        if s.chance(0.6):
            body.append(s.put('w', s.field(env, 2)))
            env['w'] = 'field'
        if kind == 'field':
            body.append(f'return {s.e(s.shape(env, 1))}' if s.chance(0.6) else f'return {s.e(s.field(env, 2))}')
        else:
            body.append(f'return {s.e("np.stack([{}, {}, {}], axis=1)".format(*[s.field(env, 1) for _ in range(3)]))}')
        s.fields.append((name, parameters, kind))
        plain = [q] + [a if v is None else f'{a}={v}' for a, v in parameters]
        return [f'def {name}({", ".join(plain)}):'] + s.block(body)

    def join(s, env, tool):
        k = s.pick(s.positive(env, 0), f'fade({s.points(env, 0)}, {s.vector(env, 1)}, {s.positive(env, 0)}, 0.5)')
        return s.pick(f'union(d, {tool})', f'union({tool}, d)', f'smooth_union(d, {tool}, {k})', f'cut(d, {tool})', f'cut(d, {tool})',
                      f'smooth_cut(d, {tool}, {s.positive(env, 0)})', f'np.minimum(d, {tool})', f'intersect(d, {tool} - 1)')

    def update(s, env):
        """Statements that change d."""
        c = s.rng.integers(8)
        if c < 2:
            i = s.name('i')
            inner = {**env, i: 'whole'}
            whole = s.pick('range(3)', 'range(1, 4)', 'range(4, 0, -2)')
            body = []
            if s.chance(0.5):
                at = s.name('a')
                body.append(s.put(at, f'{s.pick("40", "72", "0.7")}*{i} + {s.number(env, 1)}'))
                inner[at] = 'number'
            if s.chance(0.3):
                body.append(f'if {s.e(s.condition(inner, 1))}:')
                body += s.block([s.put('d', s.join(inner, s.shape(inner, 2)))])
                if s.chance(0.5):
                    body.append('else:')
                    body += s.block([s.put('d', s.join(inner, s.shape(inner, 1)))])
            else:
                body.append(s.put('d', s.join(inner, s.shape(inner, 2))))
            return [f'for {i} in {whole}:'] + s.block(body)
        if c == 2:
            i, a, b = s.name('i'), s.name('a'), s.name('b')
            rows = ', '.join(f'({s.number(env, 1)}, {s.number(env, 1)})' for _ in range(s.rng.integers(2, 4)))
            inner = {**env, i: 'whole', a: 'number', b: 'number'}
            return [f'for {i}, ({a}, {b}) in enumerate([{rows}]):'] + s.block([s.put('d', s.join(inner, s.shape(inner, 2)))])
        if c == 3:
            a, b = s.name('a'), s.name('b')
            inner = {**env, a: 'number', b: 'number'}
            return [f'for {a}, {b} in zip({s.loop_list(env)}, {s.loop_list(env)}):'] + s.block([s.put('d', s.join(inner, s.shape(inner, 2)))])
        if c == 4:
            points, radii, i = s.name('path'), s.name('radii'), s.name('i')
            inner = {**env, i: 'whole'}
            env[points], env[radii] = 'point list', 'list'
            n = s.pick('3', '4', '5')
            return [f'{points} = []; {radii} = []', f'for {i} in range({n}):'] + s.block(
                [f'{points}.append({s.vector(inner, 1)})', f'{radii}.append({s.positive(inner)})']) + [
                s.put('d', s.join(env, f'sweep({s.points(env, 1)}, {points}, {radii})'))]
        if c == 5:
            parts, i = s.name('parts'), s.name('i')
            inner = {**env, i: 'number'}
            return [s.put(parts, f'[{s.shape(inner, 2)} for {i} in {s.loop_list(env)}]'),
                    s.put('d', s.join(env, s.pick(f'np.min({parts}, axis=0)', f'union(*{parts})', f'{parts}[-1]')))]
        if c == 6:
            return [s.put('d', f'd + 0.1*{s.field(env, 3)}')] if s.chance(0.6) else [f'd {s.pick("+=", "-=")} 0.1*{s.field(env, 1)}']
        return [f'if {s.e(s.condition(env, 2))}:'] + s.block([s.put('d', s.join(env, s.shape(env, 2)))]) + [
            f'elif {s.e(s.condition(env, 1))}:'] + s.block([s.put('d', f'd*{s.positive(env, 0)}')]) + ['else:'] + s.block(
            [s.put('d', s.join(env, s.shape(env, 1)))])

    def program(s):
        lines = []
        for _ in range(s.rng.integers(1, 4)):
            c = s.rng.integers(5)
            if c < 2:
                n = s.name(s.pick('A', 'B', 'Size_'))
                lines.append(s.put(n, s.number(s.top, 2)))
                s.top[n] = 'number'
            elif c == 2:
                n = s.name('L')
                lines.append(s.put(n, f'[{", ".join(s.number(s.top, 1) for _ in range(s.rng.integers(3, 6)))}]'))
                s.top[n] = 'list'
            elif c == 3:
                n, i = s.name('L'), s.name('k')
                e = s.number({**s.top, i: 'whole'}, 2)
                lines.append(s.put(n, f'[{e} for {i} in range({s.pick("3", "4", "5")})]'))
                s.top[n] = 'list'
            else:
                n = s.name('V')
                lines.append(s.put(n, s.array(s.top, 2)))
                s.top[n] = 'array'
        for _ in range(s.rng.integers(0, 3)):
            lines += s.known_function()
        if s.known and s.chance(0.5):
            n = s.name('C')
            lines.append(s.put(n, s.number(s.top, 2)))
            s.top[n] = 'number'
        for _ in range(s.rng.integers(0, 3)):
            lines += s.point_function()
        env = {**s.top, 'p': 'points'}
        body = []
        if s.chance(0.6):
            body.append('x, y, z = p[:,0], p[:,1], p[:,2]')
            env.update(x='field', y='field', z='field')
        for _ in range(s.rng.integers(0, 3)):
            c = s.rng.integers(3)
            n = s.name('uvw'[c])
            body.append(s.put(n, [s.field, s.points, s.number][c](env, 2)))
            env[n] = ['field', 'points', 'number'][c]
        body.append(s.put('d', s.shape(env, 2)))
        env['d'] = 'field'
        for _ in range(s.rng.integers(1, 5)):
            body += s.update(env)
            if s.chance(0.1):
                body.append(s.pick('', '# next', '        # deep'))
        body.append(s.pick('return d', 'return d', 'return np.maximum(d, -p[:,2] - 1)', 'return 0.8*d', f'return d + {s.literal()}'))
        lines += ['def sdf(p):'] + s.block(body)
        if s.chance(0.3):
            lines.insert(0, '# made by random_programs.py')
        return '\n'.join(lines) + s.pick('\n', '\n', '')


def rebinding(text):
    """The text with `a = a + b` for `a += b`. In NumPy `a += b` changes the array that a stands for, also under its other
    names, and even p if a is p[:,0]. The prototype gives a a new value, so only that can be compared."""
    class Change(ast.NodeTransformer):
        def visit_AugAssign(s, n):
            value = ast.BinOp(ast.Name(n.target.id, ast.Load()), n.op, n.value)
            return ast.fix_missing_locations(ast.copy_location(ast.Assign([n.target], value), n))
    return ast.unparse(Change().visit(ast.parse(text)))


def make(seed, number, points):
    """The program with this number, its overlap, and the points and values."""
    refused = {}
    for attempt in range(400):
        rng = np.random.default_rng([seed, number, attempt])
        S.EPS = overlap = float(rng.choice([0., 0., 1e-6, 0.0078125]))
        text = Writer(rng).program()
        order = rng.permutation(len(points))[:40]
        order.sort()
        q = points[order]
        try:
            if len(text) > 1700 or max(map(len, text.split('\n'))) > 260:
                raise Reject('too long')
            v = loose_f(Strict(text), q)
            if not np.isfinite(v).all() or np.abs(v).max() > 1e4 or np.unique(v).size < 12:
                raise Reject('dull or large values')
            f, jitter = prototype_check(text)
            ok = good_points(f, q, number, 1., jitter)
            if ok.sum() < 20:
                raise Reject('too few good points')
        except (Reject, C.CodeError) as e:
            why = str(e).split(': ')[-1]
            refused[why] = refused.get(why, 0) + 1
            continue
        chosen = order[ok][:20]
        v = loose_f(C.Program(text), points[chosen])
        w = python_sdf(rebinding(text), points[chosen])
        if not np.all(np.abs(v - w) <= 1e-13*np.maximum(1, np.abs(v))):
            raise ValueError(f'Python and the prototype differ in program {number}:\n{text}\n{v}\n{w}')
        return text, overlap, chosen, v, refused
    raise ValueError(f'no program for {number}: {refused}')


def main():
    count, seed = (int(sys.argv[1]), int(sys.argv[2])) if len(sys.argv) > 2 else (60, 20261231)
    path = sys.argv[3] if len(sys.argv) > 3 else os.path.join(OUT, 'random_programs.txt')
    points = pool(seed, 100, 20)
    lines = HEAD.format(text='\n'.join(TEXT_FORMAT), seed=seed).split('\n') + [''] + pool_lines(points)
    reasons = {}
    for i in range(count):
        text, overlap, chosen, values, refused = make(seed, i, points)
        for k, n in refused.items():
            reasons[k] = reasons.get(k, 0) + n
        lines += [f'case random_{i}', f'overlap {hx(overlap)}', *text_lines(text), *value_lines(chosen, dict(zip(chosen, values)))]
    S.EPS = 0.
    lines.pop()
    write(path, lines)
    print(count, 'programs. Texts thrown away:', dict(sorted(reasons.items(), key=lambda t: -t[1])[:12]))


if __name__ == '__main__':
    main()
