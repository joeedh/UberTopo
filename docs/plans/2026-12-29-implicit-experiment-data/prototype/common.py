"""What mdc.py needs: counting of work, slopes, the root search, the solver's clamp, and grids for the test shapes."""
import numpy as np

MARGIN = .02      # free vertices keep this share of a cell from its border
SLOPE_STEP = 1e-4  # of a cell, for central differences
TINY = 1e-13       # of a cell: a value of 0 is replaced by this, so it counts as outside
CHUNK = 1 << 18


class Work(dict):
    """Values asked for, by purpose, and numbers of places searched for.

    corners    values at grid corners              slopes  values for slopes (6 for each)
    placing    values at free vertices (MS)        moving  values for moving vertices onto the surface (MS)
    diagonals  values for choosing diagonals (MDC) roots   values for root searches on sides
    n_slopes, n_moved, n_roots                     how many slopes, moved vertices and roots"""

    def __init__(self):
        super().__init__(corners=0, slopes=0, placing=0, moving=0, diagonals=0, roots=0, n_slopes=0, n_moved=0, n_roots=0)

    def total(self):
        """All values asked for."""
        return sum(self[k] for k in ('corners', 'slopes', 'placing', 'moving', 'diagonals', 'roots'))


def evaluate(f, P, work, purpose):
    work[purpose] += len(P)
    out = np.empty(len(P))
    for i in range(0, len(P), 4 * CHUNK):
        out[i:i + 4 * CHUNK] = f(P[i:i + 4 * CHUNK])
    return out


def slopes(f, P, h, work):
    G = np.empty_like(P)
    work['n_slopes'] += len(P)
    for a in range(3):
        step = np.zeros(3)
        step[a] = SLOPE_STEP * h
        G[:, a] = (evaluate(f, P + step, work, 'slopes') - evaluate(f, P - step, work, 'slopes')) / (2 * SLOPE_STEP * h)
    return G


def find_roots(f, A, B, fa, fb, work, purpose):
    """t with f(A + t (B - A)) = 0, where fa and fb have opposite signs. Regula falsi and bisection in turn, as in
    mesher2.py, until the value is below 1e-7 of |fa| + |fb| or the interval is below 1e-9."""
    va, tolerance = fa < 0, 1e-7 * (np.abs(fa) + np.abs(fb))
    lo, hi, flo, fhi = np.zeros(len(A)), np.ones(len(A)), fa.copy(), fb.copy()
    t = fa / (fa - fb)
    active = np.arange(len(A))
    for i in range(60):
        if not len(active):
            break
        s = t[active]
        value = evaluate(f, A[active] + s[:, None] * (B[active] - A[active]), work, purpose)
        go = np.abs(value) > tolerance[active]
        active, value, s = active[go], value[go], s[go]
        first = (value < 0) == va[active]
        a, b = active[first], active[~first]
        lo[a], flo[a], hi[b], fhi[b] = s[first], value[first], s[~first], value[~first]
        active = active[hi[active] - lo[active] > 1e-9]
        x, y, u, v = lo[active], hi[active], flo[active], fhi[active]
        t[active] = (x + y) / 2 if i % 2 == 0 else x + (y - x) * u / (u - v)
    return t


def pseudo_solve(A, b, cutoff):
    """Solves A y = b for symmetric A (n, k, k), leaving out eigenvalues below cutoff * the largest."""
    value, U = np.linalg.eigh(A)
    inverse = np.where(value > cutoff * value[:, -1:], 1 / np.maximum(value, 1e-30), 0)
    return np.einsum('nij,nj,nkj,nk->ni', U, inverse, U, b)


def corner_table(cells, n, free=(0, 0, 0)):
    """Numbers the grid's corners (free = 0, 0, 0), sides (one 1), faces (two 1) or cells (three 1) of the given cells.

    Returns their lowest corners (m, 3), the number of each cell's 8, 4, 2 or 1 of them, the offsets of these from the
    cell, and for each one a cell that has it and its place there."""
    fixed = [a for a in range(3) if not free[a]]
    offsets = np.zeros((2 ** len(fixed), 3), int)
    for i, a in enumerate(fixed):
        offsets[:, a] = np.arange(len(offsets)) >> i & 1
    size = np.asarray(n) + 2
    q = cells[:, None] + offsets
    key = (q[..., 0] * size[1] + q[..., 1]) * size[2] + q[..., 2]
    _, first, number = np.unique(key.ravel(), return_index=True, return_inverse=True)
    cell, place = first // len(offsets), first % len(offsets)
    return cells[cell] + offsets[place], number.reshape(len(cells), len(offsets)), offsets, cell, place


class ShapeModel:
    """A test shape as mdc.py needs it. Its steepness is at most 1. shift moves the grid, in cells."""

    def __init__(self, shape, cell=.04, unit=1., shift=(0, 0, 0), exact_grid=False):
        self.shape, self.cell, self.unit = shape, cell, unit
        self.shift, self.exact_grid = np.array(shift, float), exact_grid
        self.lo, self.hi, self.count = np.full(3, -shape.size), np.full(3, shape.size), 0

    def __call__(self, P):
        self.count += len(P)
        return self.shape.f(P)

    def grid(self, h):
        if self.exact_grid:  # corners at multiples of h
            origin = np.floor(self.lo / h - 1) * h
        else:
            origin = self.lo - (1.5037 + self.shift) * h
        n = np.ceil((self.hi + 1.5 * h - origin) / h).astype(int) + 1
        return origin, (n + 3) // 4 * 4

    def cells(self, origin, h, n):
        """As mesher2.contour with lipschitz=1: blocks of 4 cells, then cells, that may hold surface."""
        def near(q, size):
            return q[np.abs(self.shape.f(origin + (q + .5) * size)) <= np.sqrt(3) / 2 * size * 1.05 + 1e-9]
        grid = lambda m: np.stack(np.meshgrid(*[np.arange(k) for k in m], indexing='ij'), -1).reshape(-1, 3)
        blocks = near(grid(np.asarray(n) // 4), 4 * h)
        parts = [near((blocks[i:i + 50000, None] * 4 + grid([4] * 3)).reshape(-1, 3), h)
                 for i in range(0, len(blocks), 50000)]
        return np.concatenate(parts) if parts else np.zeros((0, 3), int)
