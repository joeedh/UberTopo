"""Manifold dual contouring (Schaefer, Ju & Warren 2007) on equal cells, as stated in
docs/plans/2026-12-30-implicit-mesher-comparison.md. Try it on a test shape: python mdc.py

Corners of a cell are numbered x + 2 y + 4 z. Its sides are numbered 4 * axis + place, its faces 2 * axis + side."""
from functools import lru_cache

import numpy as np

from common import CHUNK, MARGIN, TINY, Work, corner_table, evaluate, find_roots, pseudo_solve, slopes

CUTOFF = .05  # eigenvalues below this share of the largest are left out; chosen on the test shapes
FAULTS = 'rule differs between neighbors', 'one vertex per cell', 'no correction', 'one quad turned'

SIDES = [(axis, c) for axis in range(3) for c in range(8) if not c >> axis & 1]  # axis and lower corner
SIDE_NUMBER = {frozenset((c, c | 1 << axis)): i for i, (axis, c) in enumerate(SIDES)}


@lru_cache(None)
def cycles(signs, joined):
    """For a cell with these 8 signs (bit: inside): the cycle of each of its 12 sides, -1 for sides without a change
    of sign, and the faces that one cycle passes twice, as 6 bits.

    On a face with four changes of sign the two inside corners are kept apart, or joined if its bit is set."""
    parent = list(range(12))

    def root(x):
        while parent[x] != x:
            x = parent[x]
        return x

    crossed_twice = {}
    for face in range(6):
        axis, high = divmod(face, 2)
        u, v = [1 << a for a in range(3) if a != axis]
        ring = [(high << axis) + c for c in (0, u, u + v, v)]
        side = [SIDE_NUMBER[frozenset((ring[i], ring[(i + 1) % 4]))] for i in range(4)]
        inside = [signs >> c & 1 for c in ring]
        changes = [side[i] for i in range(4) if inside[i] != inside[(i + 1) % 4]]
        if len(changes) == 2:
            parent[root(changes[0])] = root(changes[1])
        elif len(changes) == 4:
            cut_off = 0 if joined >> face & 1 else 1  # corners with this sign are cut off, each by a line of its own
            lines = [(side[i - 1], side[i]) for i in range(4) if inside[i] == cut_off]
            for a, b in lines:
                parent[root(a)] = root(b)
            crossed_twice[face] = lines
    label, seen = [-1] * 12, {}
    for i, (axis, c) in enumerate(SIDES):
        if signs >> c & 1 != signs >> (c | 1 << axis) & 1:
            label[i] = seen.setdefault(root(i), len(seen))
    twice = sum(1 << face for face, (a, b) in crossed_twice.items() if label[a[0]] == label[b[0]])
    return label, twice


def _lookup(signs, joined):
    key, back = np.unique(signs * 64 + joined, return_inverse=True)
    found = [cycles(int(k) // 64, int(k) % 64) for k in key]
    return np.array([x[0] for x in found])[back], np.array([x[1] for x in found])[back]


def label_cycles(cell, size, signs, fault=None):
    """Labels of all sides (k, 12) for cells sorted by their key, and the number of corrected faces in each round."""
    weight = np.array([size[1] * size[2], size[2], 1])
    key, joined, rounds = cell @ weight, np.zeros(len(cell), int), []
    if fault == FAULTS[0]:
        joined[cell.sum(1) % 2 == 1] = 63
        return _lookup(signs, joined)[0], rounds
    while True:
        label, twice = _lookup(signs, joined)
        again = np.zeros(len(cell), int)
        for axis in range(3):
            at = np.minimum(np.searchsorted(key, key + weight[axis]), len(key) - 1)
            a = np.flatnonzero((key[at] == key + weight[axis]) & (twice >> 2 * axis + 1 & 1 == 1) & (twice[at] >> 2 * axis & 1 == 1))
            again[a] |= 1 << 2 * axis + 1
            again[at[a]] |= 1 << 2 * axis
        count = sum(int((again >> 2 * axis & 1).sum()) for axis in range(3))
        if not count or fault == FAULTS[2]:
            return label, rounds
        if len(rounds) > 20:
            raise RuntimeError('the correction of the 18 cases does not end')
        rounds.append(count)
        joined ^= again


def _unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=1), 1e-300)[:, None]


def _least_height(a, b, c, d):
    """The smaller height of the triangles abc and acd, each above its longest side."""
    def height(p, q, r):
        longest = np.sqrt(np.max([((u - v) ** 2).sum(1) for u, v in ((p, q), (q, r), (r, p))], 0))
        return np.linalg.norm(np.cross(q - p, r - p), axis=1) / np.maximum(longest, 1e-300)
    return np.minimum(height(a, b, c), height(a, c, d))


def _split(f, X, quad, h, work, equally_close=0):
    """Two triangles for each quad. equally_close: see mesh()."""
    A, B, C, D = (X[quad[:, i]] for i in range(4))
    normal = lambda p, q, r: _unit(np.cross(q - p, r - p))
    folds = np.stack([(normal(A, B, C) * normal(A, C, D)).sum(1) < 0, (normal(B, C, D) * normal(B, D, A)).sum(1) < 0], 1)
    if equally_close:  # a triangle without an area counts as folded, since only noise says where it faces
        flat = lambda p, q, r, s: (np.cross(q - p, r - p) * np.cross(r - p, s - p)).sum(1) < 1e-9 * h ** 4
        folds = np.stack([flat(A, B, C, D), flat(B, C, D, A)], 1)
    second = folds[:, 0].copy()  # take the diagonal BD
    open_ = np.flatnonzero(folds[:, 0] == folds[:, 1])
    if len(open_):
        a, b, c, d, q = A[open_], B[open_], C[open_], D[open_], quad[open_]
        off = [np.abs(evaluate(f, (p + r) / 2, work, 'diagonals')) for p, r in ((a, c), (b, d))]
        length = [np.linalg.norm(p - r, axis=1) for p, r in ((a, c), (b, d))]
        lowest = q[:, [1, 3]].min(1) < q[:, [0, 2]].min(1)
        shorter = np.where(np.abs(length[0] - length[1]) < 1e-6 * h, lowest, length[1] < length[0])
        better = np.where(np.abs(off[0] - off[1]) < 1e-6 * h, shorter, off[1] < off[0])
        if equally_close:
            height = np.stack([_least_height(a, b, c, d), _least_height(b, c, d, a)])
            flat = (np.abs(off[0] - off[1]) < equally_close * h) & (height.min(0) < height.max(0) / 2)
            better = np.where(flat, height[0] < height[1], better)
        second[open_] = better
    q, r = quad[~second], quad[second]
    return np.concatenate([q[:, [0, 1, 2]], q[:, [0, 2, 3]], r[:, [1, 2, 3]], r[:, [1, 3, 0]]]), int(folds.all(1).sum())


def mesh(f, origin, n, h, cells, cutoff=None, margin=MARGIN, fault=None, info=None, equally_close=0):
    """Vertices X, triangles F and the Work for the surface f = 0 in the given cells (m, 3) of the grid.

    Sides whose four cells aren't all given get no quad.
    margin: how far the vertices stay inside their cells. -1: they may lie up to a cell outside.
    equally_close: if the middles of both diagonals are equally close to the surface but for so many cells, the one
    that makes a much flatter triangle isn't taken. The C++ mesher has .01 since 2026-12-31, the comparison had 0.
    fault: one of FAULTS, a planted error for checks.
    info: a dict that receives the corrected faces of each round, and how many quads fold for both diagonals."""
    work, origin, info = Work(), np.asarray(origin, float), {} if info is None else info
    corner, number, _, _, _ = corner_table(cells, n)
    value = evaluate(f, origin + corner * h, work, 'corners')
    value[value == 0] = TINY * h
    # corner_table's offsets count x first, so corner i of a cell is x + 2 y + 4 z
    signs = (value < 0)[number] @ (1 << np.arange(8))
    active = np.flatnonzero((signs > 0) & (signs < 255))
    if not len(active):
        return np.zeros((0, 3)), np.zeros((0, 3), int), work
    size = np.asarray(n) + 2
    active = active[np.argsort(cells[active] @ np.array([size[1] * size[2], size[2], 1]), kind='stable')]
    cell, signs, number = cells[active], signs[active], number[active]
    label, info['corrected'] = label_cycles(cell, size, signs, fault)
    if fault == FAULTS[1]:
        label = np.minimum(label, 0)
    first = np.r_[0, np.cumsum(label.max(1) + 1)]  # first vertex of each cell
    count = first[-1]

    # the grid's sides with a change of sign. use: each use of one by a cell
    axis, low = np.array(SIDES).T
    at, side = np.nonzero(label >= 0)
    lower, upper = number[at, low[side]], number[at, low[side] | 1 << axis[side]]
    vertex = first[at] + label[at, side]
    _, where, use = np.unique(lower * 3 + axis[side], return_index=True, return_inverse=True)
    a, b, along = lower[where], upper[where], axis[side[where]]
    A, B = origin + corner[a] * h, origin + corner[b] * h
    P = A + find_roots(f, A, B, value[a], value[b], work, 'roots')[:, None] * (B - A)
    work['n_roots'] += len(P)
    N = _unit(slopes(f, P, h, work))

    # the point nearest to the tangent planes of each cycle, about the mean of its crossing points, in cells
    total = np.bincount(vertex, minlength=count)
    mean = np.stack([np.bincount(vertex, P[use, i], count) / total for i in range(3)], 1)
    d = np.einsum('ij,ij->i', P[use] - mean[vertex], N[use]) / h
    M, r = np.empty((count, 3, 3)), np.empty((count, 3))
    for i in range(3):
        r[:, i] = np.bincount(vertex, N[use, i] * d, count)
        for j in range(3):
            M[:, i, j] = np.bincount(vertex, N[use, i] * N[use, j], count)
    X = np.concatenate([pseudo_solve(M[i:i + CHUNK], r[i:i + CHUNK], CUTOFF if cutoff is None else cutoff)
                        for i in range(0, count, CHUNK)]) * h + mean
    corner_of = np.empty((count, 3))
    corner_of[vertex] = origin + cell[at] * h
    X = np.clip(X, corner_of + margin * h, corner_of + (1 - margin) * h)

    # the four vertices around each side, counterclockwise seen against its axis
    u, v = low[side] >> (axis[side] + 1) % 3 & 1, low[side] >> (axis[side] + 2) % 3 & 1
    quad = np.full((len(where), 4), -1)
    quad[use, np.where(v == 1, 1 - u, 2 + u)] = vertex
    whole = (quad >= 0).all(1)
    info['open'] = int((~whole).sum())
    turn = value[a] >= 0  # the lower end is outside
    quad[turn] = quad[turn][:, ::-1]
    quad = quad[whole]
    F, info['both fold'] = _split(f, X, quad, h, work, equally_close)
    if fault == FAULTS[3]:
        F = _turn_quad(F, quad[len(quad) // 2])
    return X, F, work


def _turn_quad(F, quad):
    """Turns the two triangles of one quad."""
    F, own = F.copy(), np.isin(F, quad).all(1)
    F[own] = F[own][:, ::-1]
    return F


if __name__ == '__main__':
    from common import ShapeModel
    from test_shapes import SHAPES
    for name, shape in SHAPES.items():
        m = ShapeModel(shape)
        origin, n = m.grid(m.cell)
        X, F, work = mesh(m, origin, n, m.cell, m.cells(origin, m.cell, n))
        print(f'{name}: {len(F)} triangles, {work.total()} values')
