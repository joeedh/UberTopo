"""Writes the 24 saved programs and their values at 100 points each to <data>/programs/."""
import json
import os

import numpy as np

from common import C, EXPERIMENT, OUT, S, good_points, hx, loose_f, prototype_check, short, write

# The box in which the model lies and the smallest detail, in the program's unit: mm for p1 to p3, m for q2 and q6, cm for the rest.
SPACES = {
    'p1': ((-75, -65, -15), (75, 75, 35), 8), 'p2': ((-15, -30, -30), (145, 30, 30), 4), 'p3': ((-35, -45, -25), (185, 45, 30), 4),
    'q1': ((-130, -130, -12), (130, 130, 150), 3.7), 'q2': ((-1.6, -1.6, -0.2), (1.6, 1.6, 2.8), 0.05),
    'q3': ((-27, -27, -3), (27, 27, 45), 0.8), 'q4': ((-58, -58, -6), (62, 58, 112), 1.6),
    'q5': ((-14, -17, -1.5), (17, 17, 16), 0.5), 'q6': ((-1.7, -1.9, -0.15), (1.7, 1.5, 2.95), 0.045)}

HEAD = """\
# Reference values of {name}.py, from the prototype (codelang.py and shapes.py), with its EPS set to the overlap.
# space: the lowest and the highest corner of the box in which the model lies. cell: the size of a cell.
# points: x y z and sdf(p), as the program returns it. The graph's root is sdf(p) - overlap.
# The first 50 points are spread over the box, the last 50 are within a cell of the surface.
# Numbers are hexadecimal floats. Written by docs/plans/2026-12-31-implicit-reader-data/make_programs.py.""".split('\n')


def cell(lo, hi, detail):
    return min(detail/3, float(((hi - lo).prod()/2e5)**(1/3)))


def programs():
    for name in ('results-pilot-1.json', 'results-pilot-2.json'):
        with open(os.path.join(EXPERIMENT, name), encoding='utf8') as f:
            for run in json.load(f):
                if run['cond'] in 'CD':
                    rep = str(run['rep']) if name.endswith('1.json') else ''
                    yield run['task'] + run['cond'] + rep, run['task'], run['final_text']


def with_number(text):
    """q1D measures its own volume on a grid of points. Those 41 lines are replaced by the number that they give."""
    lines = text.split('\n')
    assert lines[83].startswith('# ---- the flare') and lines[123].startswith('    none[1]')
    return '\n'.join(lines[:83] + ['FLARE = 13.207100591715976'] + lines[124:])


def write_program(name, text):
    os.makedirs(os.path.join(OUT, 'programs'), exist_ok=True)
    with open(os.path.join(OUT, 'programs', name + '.py'), 'w', encoding='utf8', newline='') as f:
        f.write(text)


def main():
    for number, (name, task, text) in enumerate(programs()):
        if name == 'q1D':
            write_program('q1D_original', text)
            text = with_number(text)
        write_program(name, text)
        lo, hi, detail = SPACES[task]
        lo, hi = np.array(lo, float), np.array(hi, float)
        h = cell(lo, hi, detail)
        S.EPS = overlap = 1e-6*h
        rng = np.random.default_rng([2026, number])
        f, jitter = prototype_check(text)
        size = float(np.max(hi - lo))
        far = rng.uniform(lo - h, hi + h, (80, 3))
        near = rng.uniform(lo, hi, (400_000, 3))
        near = near[np.abs(C.Program(text).f(near)) < h]
        near = near[rng.permutation(len(near))[:80]]
        chosen = []
        for part in (short(far), short(near)):
            ok = good_points(f, part, number, size, jitter)
            print(name, 'cell', h, 'points refused', int((~ok).sum()), end='; ')
            assert ok.sum() >= 50, name
            chosen.append(part[ok][:50])
        points = np.concatenate(chosen)
        values = C.Program(text).f(points)
        assert np.array_equal(values, loose_f(C.Program(text), points))
        lines = [s.format(name=name) for s in HEAD]
        lines += [f'program {name}', 'space ' + ' '.join(map(hx, [*lo, *hi])), f'cell {hx(h)}', f'overlap {hx(overlap)}',
                  f'points {len(points)}']
        lines += [' '.join(map(hx, [*q, v])) for q, v in zip(points, values)]
        write(os.path.join(OUT, 'programs', name + '.txt'), lines)
        print(int((values[:50] < 0).sum()), int((values[50:] < 0).sum()), 'inside')
    S.EPS = 0.


if __name__ == '__main__':
    main()
