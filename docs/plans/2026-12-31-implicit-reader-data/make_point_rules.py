"""Writes <data>/point_rules.txt: small programs with sdf(p) and their values at 50 points each."""
import os

import numpy as np

import point_cases as cases
from common import OUT, S, TEXT_FORMAT, good_points, hx, pool, pool_lines, prototype_check, python_check, text_lines, value_lines, write

HEAD = r"""# Values of sdf(p) for small programs, one or more for each function, operator and form of indexing on p.
#
#   points <n>, then n lines "x y z"            once, before the first case. Points that the cases refer to, from 0
#   case <name>
#   overlap <h>                                 EPS of the prototype. It reaches cut and smooth_cut
#   from prototype | numpy | rewritten          where the values come from, see below
#   |<a line of the program>                    one or more
#   at <first> <count> <first> <count> ...      the points of the case: runs of neighboring numbers, from 0
#   values <n>, then n lines "<value>"          sdf(p) at these points, in that order, as the program returns it. The graph's
#                                               root is sdf(p) - overlap
#   end
#
{text}
#
# All numbers with a point are hexadecimal floats. Compare to 1e-12*max(1, |value|).
# The points of a case aren't on a jump, and small errors in the coordinates or in functions such as sine don't show in the
# value. Where the program is continuous there, points with x = 0, y = 0 or z = 0 are used, and the origin.
#
# from prototype: codelang.py ran it. Where NumPy can run the same text, too, both agree, except for the cases with a comment.
# from numpy: the plan allows more here than the prototype. Real Python ran it, with NumPy and the shapes of the prototype.
# from rewritten: neither can run it (or NumPy calculates with half precision). Python ran another program that says the same,
#   which stands above the case as a comment.
# Cases whose name begins with open_ use forms that the plan neither allows nor refuses.
# Written by docs/plans/2026-12-31-implicit-reader-data/make_point_rules.py."""

COUNT = 50


def same(a, b):
    with np.errstate(invalid='ignore'):
        return np.all((np.abs(a - b) <= 1e-13*np.maximum(1, np.abs(a))) | (np.isnan(a) & np.isnan(b)) | (a == b))


def runs(make, points):
    """The function that calculates a text, if there is one."""
    try:
        f, jitter = make()
        return f, jitter, f(points)
    except Exception as e:
        return None, None, f'{type(e).__name__}: {e}'


def all_cases():
    for group, text in cases.EXPRESSIONS.items():
        for i, s in enumerate(text.strip('\n').split('\n')):
            yield f'{group}_{i + 1}', f'{cases.HEAD}    return {s}\n', None, 0.
    for name, text in cases.PROGRAMS:
        yield name, text, None, 0.
    for name, text, other in cases.BEYOND:
        yield name, text, other or text, 0.
    for name, text in cases.WITH_OVERLAP:
        yield name, text, None, cases.OVERLAP


def main():
    points = pool(31, 170, 42)
    lines = HEAD.format(text='\n'.join(TEXT_FORMAT)).split('\n') + [''] + pool_lines(points)
    seen, tally, planes, failed = set(), {}, 0, 0
    for number, (name, text, other, overlap) in enumerate(all_cases()):
        assert name not in seen, name
        seen.add(name)
        S.EPS = overlap
        f, jitter, v = runs(lambda: prototype_check(text), points)
        g, shaken, w = runs(lambda: python_check(text), points)
        comment = []
        if other and other != text:
            source = 'rewritten'
            comment = ['# The values come from this program:'] + ['#   ' + s for s in other.rstrip('\n').split('\n')]
            for h, u in ((f, v), (g, w)):
                if h:
                    print('  it runs, but the plan wants another value:', name)
                    assert not same(u, python_check(other)[0](points)), name
            f, jitter, v = runs(lambda: python_check(other), points)
        elif f:
            source = 'prototype'
            if g and not same(v, w):
                if name not in cases.FOLLOWS_PROTOTYPE:
                    print('DIFFERENT', name, repr(text.split('return')[-1]), v[60:64], w[60:64])
                    failed += 1
                else:
                    comment = ['# NumPy gives something else: ' + cases.FOLLOWS_PROTOTYPE[name]]
            elif not g:
                tally['  not in NumPy'] = tally.get('  not in NumPy', 0) + 1
                print('  only the prototype:', name, repr(text.replace(cases.HEAD, '')), w[:90])
        else:
            source, f, jitter = 'numpy', g, shaken
            print('  only NumPy:', name, repr(text.replace(cases.HEAD, ''))[:150], v)
        if f is None:
            print('NOBODY RUNS', name, repr(text), v, w)
            failed += 1
            continue
        v = f(points)
        ok = np.flatnonzero(good_points(f, points, number, 1., jitter))
        chosen = np.concatenate([ok[ok < 42][:18], ok[ok >= 42]])[:COUNT]
        if len(chosen) < COUNT:
            chosen = np.concatenate([ok[ok < 42], ok[ok >= 42]])[-COUNT:]
        if len(chosen) < COUNT or len(np.unique(v[chosen])) < 5:
            print('TOO FEW', name, repr(text), len(chosen), np.unique(v[chosen])[:9])
            failed += 1
            continue
        planes += int((chosen < 42).any())
        tally[source] = tally.get(source, 0) + 1
        lines += comment + [f'case {name}', f'overlap {hx(overlap)}', f'from {source}', *text_lines(text), *value_lines(chosen, v)]
    S.EPS = 0.
    lines.pop()
    write(os.path.join(OUT, 'point_rules.txt'), lines)
    print(len(seen), 'cases,', tally, planes, 'of them with points in the planes,', failed, 'failed')


if __name__ == '__main__':
    main()
