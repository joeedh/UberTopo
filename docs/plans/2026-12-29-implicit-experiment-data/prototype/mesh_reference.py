"""Writes the test shapes as graphs, and what mdc.py makes of them, for tests/test_implicit_mesh.cc in UberTopo.

python mesh_reference.py <folder>    writes <shape>.txt for each shape, and expected.txt
"""
import sys
from pathlib import Path

import numpy as np

import mdc
from common import ShapeModel
from test_shapes import CELL, SHAPES, TURN, Shape

VERTICES = 12  # so many vertices of each mesh are written out
EQUALLY_CLOSE = .01  # as in the C++ mesher
NOISE_WAVES = [((61, 13, 29), .3), ((-17, 67, 11), 1.1), ((23, -31, 59), 2.3), ((43, 41, -37), .7)]


def noise(p):
    """A pattern with waves of about two cells, so faces with four changes of sign are common. It has no border."""
    return sum(np.sin(p @ np.array(w, float) + shift) for w, shift in NOISE_WAVES) / 280


def closed(shape):
    """The shape cut off at its space, as the mesher does it."""
    return Shape(lambda p: np.maximum(shape.f(p), (np.abs(p) - shape.size).max(1)), shape.size)


class Graph:
    def __init__(self):
        self.lines = ['x', 'y', 'z']

    def add(self, op, *args, numbers=None):
        words = [op, *map(str, args)]
        if op == 'const':
            words = [op, float(numbers).hex()]
        elif numbers is not None:
            words += [str(len(numbers)), *(float(v).hex() for v in numbers)]
        self.lines.append(' '.join(words))
        return len(self.lines) - 1

    def const(self, v):
        return self.add('const', numbers=v)

    def plane(self, p, normal, offset):
        """normal . p + offset"""
        total = self.const(offset)
        for a, n in zip(p, normal):
            if n:
                total = self.add('add', total, self.add('mul', a, self.const(n)))
        return total

    def turned(self):
        return [self.plane((0, 1, 2), TURN[:, i], 0) for i in range(3)]

    def moved(self, p, center):
        return [self.add('sub', a, self.const(c)) if c else a for a, c in zip(p, center)]

    def box(self, p, half):
        return self.add('box', *p, numbers=[*(2 * np.array(half)), 0, 0])

    def absolute(self, a):
        return self.add('abs', a)


def graphs():
    g = Graph()
    q = g.turned()
    hole = g.add('sub', g.const(.12), g.add('norm2', q[0], q[1]))
    g.add('max', g.box(q, [.5, .3, .2]), hole)
    yield 'box with hole', g

    g = Graph()
    g.box(g.turned(), [.4, .4, .2 * CELL / 2])
    yield 'thin sheet', g

    g = Graph()
    side = g.add('add', g.add('mul', g.add('norm2', 0, 1), g.const(.8)), g.add('mul', g.add('sub', 2, g.const(.5)), g.const(.6)))
    g.add('max', side, g.add('sub', g.const(0), 2))
    yield 'cone', g

    g = Graph()
    a = g.add('sphere', *g.moved((0, 1, 2), (-.2, 0, 0)), numbers=[.25])
    b = g.add('sphere', *g.moved((0, 1, 2), (.2, 0, .05)), numbers=[.2])
    g.add('smooth_union', a, b, g.const(.1))
    yield 'blend', g

    g = Graph()
    g.box((0, 1, 2), [.5, .25, .125])
    yield 'aligned box', g

    g = Graph()
    q, a = g.turned(), np.radians(20)
    low = g.add('sub', g.const(0), q[2])
    top = g.plane((q[0], q[2]), (-np.sin(a), np.cos(a)), -.4 * np.sin(a))
    end = g.add('sub', q[0], g.const(.4))
    sides = g.add('sub', g.absolute(q[1]), g.const(.4))
    g.add('max', g.add('max', low, top), g.add('max', end, sides))
    yield 'wedge', g

    g = Graph()
    q = g.turned()
    g.add('min', *(g.box(g.moved(q, [s * .2, s * .2, 0]), [.2, .2, .3]) for s in (1, -1)))
    yield 'touching boxes', g

    g = Graph()
    total = None
    for w, shift in NOISE_WAVES:
        wave = g.add('sin', g.plane((0, 1, 2), w, shift))
        total = wave if total is None else g.add('add', total, wave)
    g.add('div', total, g.const(280))
    yield 'noise', g


def mixed(a):
    a = (a ^ a >> np.uint64(30)) * np.uint64(0xbf58476d1ce4e5b9)
    a = (a ^ a >> np.uint64(27)) * np.uint64(0x94d049bb133111eb)
    return a ^ a >> np.uint64(31)


def keyed_mesh(m, margin=mdc.MARGIN):
    """Vertices in cells from the grid's corner, a key for each, and triangles.

    A key is the cell, then the cycle: x, y, z with 20 bits each, and 2 bits."""
    seen, label_cycles = {}, mdc.label_cycles

    def watched(cell, *rest):
        seen['cell'], result = cell, label_cycles(cell, *rest)
        seen['count'] = result[0].max(1) + 1
        return result

    mdc.label_cycles = watched
    origin, n = m.grid(m.cell)
    info = {}
    X, F, _ = mdc.mesh(m, origin, n, m.cell, m.cells(origin, m.cell, n), info=info,
                       equally_close=EQUALLY_CLOSE, margin=margin)
    mdc.label_cycles = label_cycles
    count = seen['count']
    cell = np.repeat(seen['cell'], count, axis=0).astype(np.uint64)
    cycle = np.arange(len(cell)) - np.repeat(np.cumsum(count) - count, count)
    key = cell[:, 0] << np.uint64(42) | cell[:, 1] << np.uint64(22) | cell[:, 2] << np.uint64(2) | cycle.astype(np.uint64)
    return (X - origin) / m.cell, key, F, sum(info['corrected'])


def checksum(key, F):
    """Of the triangles as cycles of keys. Their order doesn't matter, and neither does the corner that is first."""
    K = key[F]
    at, first = np.arange(len(K)), K.argmin(1)
    total = np.zeros(len(K), np.uint64)
    for i in range(3):
        total = mixed(total + K[at, (first + i) % 3])
    return total.sum(dtype=np.uint64)


if __name__ == '__main__':
    folder = Path(sys.argv[1])
    shapes = dict(SHAPES, noise=closed(Shape(noise, .3)))
    expected = []
    for name, graph in graphs():
        m = ShapeModel(shapes[name], CELL)
        file = name.replace(' ', '_')
        space = ' '.join(float(v).hex() for v in (*m.lo, *m.hi))
        text = [f'graph 1 {file}', f'space {space}', f'cell {m.cell.hex()}',
                f'nodes {len(graph.lines)} root {len(graph.lines) - 1}', *graph.lines, 'points 0', 'cubes 32:0:0']
        (folder / f'{file}.txt').write_text('\n'.join(text) + '\n', newline='\n')
        # The C++ mesher makes two meshes: one whose vertices can lie a cell outside their own, and one where they can't
        X, key, F, corrected = keyed_mesh(m, -1)
        safe_X, _, safe_F, _ = keyed_mesh(m)
        expected.append(f'{file} {len(X)} {len(F)} {corrected} {checksum(key, F):016x} {checksum(key, safe_F):016x}')
        outside = np.flatnonzero((X != safe_X).any(1))  # half of the vertices are such ones, if there are any
        half = VERTICES // 2
        some = outside[np.linspace(0, len(outside) - 1, half).astype(int)] if len(outside) else np.zeros(half, int)
        for i in np.r_[some, np.linspace(0, len(X) - 1, VERTICES - half).astype(int)]:
            expected.append(f'{key[i]:016x} ' + ' '.join(f'{v:.9f}' for v in (*X[i], *safe_X[i])))
        print(expected[-VERTICES - 1])
    (folder / 'expected.txt').write_text('\n'.join(expected) + '\n', newline='\n')
