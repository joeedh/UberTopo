"""Writes <data>/python_rules.txt: small programs and the `result` that real Python 3 and NumPy calculate for them.

`python make_python_rules.py report` also lists where the prototype gives something else."""
import os
import sys
import warnings

import numpy as np

from common import INEXACT, OUT, TEXT_FORMAT, Top, hx, jittered, limited_np, run_python, text_lines, write
from python_cases import EXPRESSIONS, PROGRAMS

HEAD = r"""# Rules of Python: small programs and the value of the name `result` after them, from real Python 3 and NumPy.
#
#   case <name>
#   |<a line of the program>        one or more
#   value <value>                   on one line
#   end
#
{text}
#
# A value is one of these, with single spaces between the words:
#   none, true, false
#   whole <n>                       a whole number of Python
#   np_whole <n>                    a whole number that NumPy made. In the prototype and in the plan arrays hold decimal
#                                   numbers only, so there it is a decimal number of the same size. Accept both.
#   decimal <hexadecimal float>
#   tuple <count> <values...>, list <count> <values...>
#   array 1 <n> <kind> <n numbers>, array 2 <rows> <columns> <kind> <numbers, row by row>
#                                   kind is decimal, np_whole (see above) or truth (1 or 0). Numbers are hexadecimal floats.
#
# Compare whole numbers and truth values exactly, decimal numbers to 1e-13*max(1, |value|). The sign of a zero doesn't matter.
# The names np, pi and the library are there, as in every program.
# Cases whose name begins with open_ use forms that the plan neither allows nor refuses. A reader may refuse them, but if it
# gives a value, it has to be this one.
# Written by docs/plans/2026-12-31-implicit-reader-data/make_python_rules.py."""


def tree(v):
    if v is None:
        return ['none']
    if isinstance(v, (bool, np.bool_)):
        return ['true' if v else 'false']
    if isinstance(v, int):
        return ['whole', str(v)]
    if isinstance(v, np.ndarray) and v.ndim == 0:
        return tree(v[()])
    if isinstance(v, np.integer):
        return ['np_whole', str(int(v))]
    if isinstance(v, float):  # np.float64 is one
        assert np.isfinite(v)
        return ['decimal', hx(v)]
    if isinstance(v, np.ndarray):
        kind = {'f': 'decimal', 'i': 'np_whole', 'b': 'truth'}[v.dtype.kind]
        assert v.ndim <= 2 and np.isfinite(v).all() and v.dtype.itemsize in (1, 8)
        return ['array', str(v.ndim), *map(str, v.shape), kind, *map(hx, v.ravel())]
    if isinstance(v, (tuple, list)):
        return [type(v).__name__, str(len(v))] + [w for x in v for w in tree(x)]
    raise TypeError(type(v).__name__)


def same(a, b, tolerance, kinds):
    """Are two trees equal? With kinds, whole and decimal numbers must agree, too, except those that NumPy made."""
    i = j = 0
    if not kinds:
        def plain(t):
            return [{'whole': 'number', 'np_whole': 'number', 'decimal': 'number', 'truth': 'number'}.get(w, w) for w in t]
        a, b = plain(a), plain(b)
    if len(a) != len(b):
        return False
    for i in range(len(a)):
        if a[i] == b[i] or {a[i], b[i]} == {'np_whole', 'decimal'}:
            continue
        try:
            x, y = [float.fromhex(w) if '0x' in w else float(w) for w in (a[i], b[i])]
        except ValueError:
            return False
        if not abs(x - y) <= tolerance*max(1, abs(x)):
            return False
    return True


def cases():
    for group, text in EXPRESSIONS.items():
        items = whole_expressions(text.strip('\n'))
        for i, s in enumerate(items):
            yield f'{group}_{i + 1}', f'result = {s}\n'
    yield from PROGRAMS


def whole_expressions(text):
    """One expression a line, except where Python needs more lines to finish it."""
    out, part = [], []
    for line in text.split('\n'):
        part.append(line)
        try:
            compile('result = ' + '\n'.join(part), 'case', 'exec')
        except SyntaxError:
            continue
        out.append('\n'.join(part))
        part = []
    assert not part, part
    return out


def jittered_np(seed):
    rng, n = np.random.default_rng(seed), limited_np()
    for k in INEXACT:
        setattr(n, k, jittered(getattr(n, k), rng))
    return n


def main():
    warnings.simplefilter('ignore', SyntaxWarning)  # such as `0 is not None`
    report = 'report' in sys.argv
    lines, seen, count = HEAD.format(text='\n'.join(TEXT_FORMAT)).split('\n') + [''], set(), 0
    tally = {}
    for name, text in cases():
        assert name not in seen, name
        seen.add(name)
        value = tree(run_python(text)['result'])
        try:
            decimal = tree(run_python(text, limited_np(decimal=True))['result'])
        except TypeError as e:
            decimal = [str(e)]
        if not same(value, decimal, 1e-15, False):
            print('WRONG IF ARRAYS HOLD ONLY DECIMAL NUMBERS', name, repr(text), value, decimal)
            assert name.startswith('open_')
        for seed in range(4):
            shaken = tree(run_python(text, jittered_np(seed))['result'])
            if not same(value, shaken, 5e-15, True):
                raise ValueError(f'{name} depends on the last places: {value} {shaken}')
        try:
            old = tree(Top(text).G['result'])
            state = 'same' if same(value, old, 0, True) else 'nearly the same' if same(value, old, 1e-14, True) else \
                'another type' if same(value, old, 1e-14, False) else 'ANOTHER VALUE'
        except Exception as e:
            old, state = [str(e)], 'refused'
        tally[state] = tally.get(state, 0) + 1
        if report and state not in ('same', 'nearly the same'):
            print(f'{state}: {name}: {text!r}\n     Python: {" ".join(value)[:150]}\n     prototype: {" ".join(old)[:150]}')
        lines += [f'case {name}', *text_lines(text), 'value ' + ' '.join(value), 'end', '']
        count += 1
    lines.pop()
    write(os.path.join(OUT, 'python_rules.txt'), lines)
    print(count, 'cases. The prototype gives:', tally)


if __name__ == '__main__':
    main()
