"""Reads the files back as a test in C++ would, and calculates every program again with real Python and NumPy, also where the
values come from the prototype. `python check.py [<file of random programs>]`"""
import glob
import os
import sys
import warnings

import numpy as np

import point_cases
from common import OUT, S, python_sdf, read_text, run_python
from make_python_rules import same, tree
from random_programs import rebinding


def number(word):
    return float.fromhex(word)


def read_cases(path):
    points, case, cases = [], None, []
    with open(path, 'rb') as f:
        data = f.read()
    assert b'\r' not in data and data.endswith(b'end\n') and data.isascii(), path
    lines = iter(data.decode('ascii').split('\n'))
    for line in lines:
        if line[:1] in '|>' and line:
            case['text'].append(line)
            continue
        words = line.split(' ')
        if words[0] == 'points':
            points = np.array([[number(w) for w in next(lines).split(' ')] for _ in range(int(words[1]))])
        elif words[0] == 'case':
            case = {'name': words[1], 'text': [], 'overlap': 0.}
        elif words[0] == 'overlap':
            case['overlap'] = number(words[1])
        elif words[0] in ('from', 'value'):
            case[words[0]] = words[1:]
        elif words[0] == 'at':
            runs = list(map(int, words[1:]))
            case['at'] = [i for a, n in zip(runs[::2], runs[1::2]) for i in range(a, a + n)]
        elif words[0] == 'values':
            case['values'] = np.array([number(next(lines)) for _ in range(int(words[1]))])
            assert len(case['values']) == len(case['at'])
        elif words[0] == 'end':
            cases.append(case)
        else:
            assert not line or line[0] == '#', line
    return points, cases


def compare_points(path, change=lambda text: text):
    points, cases = read_cases(path)
    worst, refused, other = 0., [], []
    for case in cases:
        text = change(read_text(case['text']))
        S.EPS = case['overlap']
        try:
            v = python_sdf(text, points[case['at']])
        except Exception as e:
            refused.append(f'{case["name"]} ({type(e).__name__})')
            continue
        d = float(np.max(np.abs(v - case['values'])/np.maximum(1, np.abs(v))))
        if d > 1e-13:
            other.append(case['name'])
        else:
            worst = max(worst, d)
    S.EPS = 0.
    print(os.path.basename(path), len(cases), 'cases, largest difference', worst, '\n  another value in Python:', other,
          '\n  refused by Python:', refused)


def main():
    warnings.simplefilter('ignore')
    if len(sys.argv) > 1:
        return compare_points(sys.argv[1], rebinding)
    _, cases = read_cases(os.path.join(OUT, 'python_rules.txt'))
    for case in cases:
        value = tree(run_python(read_text(case['text']))['result'])
        assert same(value, case['value'], 0, True), case['name']
    print('python_rules.txt', len(cases), 'cases')
    compare_points(os.path.join(OUT, 'point_rules.txt'))
    others = {name: text for name, _, text in point_cases.BEYOND}
    points, cases = read_cases(os.path.join(OUT, 'point_rules.txt'))
    for case in cases:
        if case['name'] in others:
            assert np.array_equal(python_sdf(others[case['name']], points[case['at']]), case['values'])
    compare_points(os.path.join(OUT, 'random_programs.txt'), rebinding)
    worst = 0.
    for path in sorted(glob.glob(os.path.join(OUT, 'programs', '*.txt'))):
        with open(path, 'rb') as f:
            data = f.read()
        assert b'\r' not in data
        lines = [s for s in data.decode('ascii').split('\n') if s and s[0] != '#']
        head = {s.split(' ')[0]: s.split(' ')[1:] for s in lines[:5]}
        rows = np.array([[number(w) for w in s.split(' ')] for s in lines[5:]])
        assert len(rows) == int(head['points'][0]) == 100
        S.EPS = number(head['overlap'][0])
        assert S.EPS == 1e-6*number(head['cell'][0])
        with open(path[:-3] + 'py', encoding='utf8', newline='') as f:
            v = python_sdf(rebinding(f.read()), rows[:, :3])
        lo, hi = np.split(np.array([number(w) for w in head['space']]), 2)
        d = float(np.max(np.abs(v - rows[:, 3])))/float(np.max(hi - lo))
        assert d < 1e-14, path
        worst = max(worst, d)
    S.EPS = 0.
    print('programs: largest difference', worst, 'of the size of the box')
    size = sum(os.path.getsize(p) for p in glob.glob(os.path.join(OUT, '**'), recursive=True) if os.path.isfile(p))
    print(size, 'bytes in all')
    assert size < 900_000


if __name__ == '__main__':
    main()
