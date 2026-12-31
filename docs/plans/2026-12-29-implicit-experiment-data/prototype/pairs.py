"""Finds the pairs of triangles that meet where they shouldn't, in 64-bit whole numbers. Used by repair.py.

Exact while the coordinates of a pair differ by less than 2^20."""
import numpy as np


def cross(a, b):
    return np.stack([a[..., 1] * b[..., 2] - a[..., 2] * b[..., 1], a[..., 2] * b[..., 0] - a[..., 0] * b[..., 2],
                     a[..., 0] * b[..., 1] - a[..., 1] * b[..., 0]], -1)


def dot(a, b):
    return a[..., 0] * b[..., 0] + a[..., 1] * b[..., 1] + a[..., 2] * b[..., 2]


def normals(T):
    return cross(T[..., 1, :] - T[..., 0, :], T[..., 2, :] - T[..., 0, :])


def _segment_meets(P, Q, T, N, sp, sq):
    """Does the closed segment PQ meet the closed triangle T with normal N? sp, sq: the sides of P and Q of its plane."""
    out = np.zeros(len(P), bool)
    through = np.flatnonzero(((sp <= 0) & (sq >= 0) | (sp >= 0) & (sq <= 0)) & ((sp != 0) | (sq != 0)))
    if len(through):
        p, d, t = P[through], (Q - P)[through], T[through]
        s = [np.sign(dot(cross(t[:, i] - p, t[:, (i + 1) % 3] - p), d)) for i in range(3)]
        out[through] = ~((np.minimum(np.minimum(s[0], s[1]), s[2]) < 0) & (np.maximum(np.maximum(s[0], s[1]), s[2]) > 0))
    flat = np.flatnonzero((sp == 0) & (sq == 0))
    if len(flat):  # all in one plane: look along the longest axis of the normal
        n = N[flat]
        axis = np.abs(n).argmax(1)
        u, v = np.array([1, 2, 0])[axis], np.array([2, 0, 1])[axis]
        row = np.arange(len(flat))
        turn = np.sign(n[row, axis])
        two = lambda X: np.stack([X[row, u], X[row, v]], 1)
        p, q, t = two(P[flat]), two(Q[flat]), [two(T[flat][:, i]) for i in range(3)]
        side = lambda a, b, c: np.sign((b[:, 0] - a[:, 0]) * (c[:, 1] - a[:, 1]) - (b[:, 1] - a[:, 1]) * (c[:, 0] - a[:, 0]))
        inside = lambda c: np.all([side(t[i], t[(i + 1) % 3], c) * turn >= 0 for i in range(3)], 0)
        meet = inside(p) | inside(q)
        for i in range(3):  # crossing in their insides, or an end of the triangle's side on the segment
            a, b = t[i], t[(i + 1) % 3]
            meet |= (side(a, b, p) * side(a, b, q) < 0) & (side(p, q, a) * side(p, q, b) <= 0)
        out[flat] = meet
    return out


def bad(A, B, ids_a, ids_b):
    """For each pair of triangles, corners A, B (n, 3, 3) and corner numbers (n, 3): do they meet where they shouldn't?
    A pair with a collapsed triangle is never bad. That is counted apart."""
    out = np.zeros(len(A), bool)
    if not len(A):
        return out
    same = ids_a[:, :, None] == ids_b[:, None, :]
    in_b, in_a = same.any(2), same.any(1)
    shared = in_b.sum(1)
    na, nb = normals(A), normals(B)
    sa = np.sign(dot(A - B[:, :1], nb[:, None]))  # sides of A's corners
    sb = np.sign(dot(B - A[:, :1], na[:, None]))
    sa[in_b], sb[in_a] = 0, 0
    real = na.any(1) & nb.any(1)
    apart = (np.abs(sa.sum(1)) == 3 - shared) | (np.abs(sb.sum(1)) == 3 - shared)
    out[real & (shared == 3)] = True
    rest = real & ~apart
    k = np.flatnonzero(rest & (shared == 2))
    if len(k):  # in one plane: on the same side of the common side?
        i, j = in_b[k].argmin(1), in_a[k].argmin(1)
        s, t = A[k, (i + 1) % 3], A[k, (i + 2) % 3]
        out[k] = dot(cross(t - s, A[k, i] - s), cross(t - s, B[k, j] - s)) > 0
    k = np.flatnonzero(rest & (shared == 1))
    if len(k):
        i, j = in_b[k].argmax(1), in_a[k].argmax(1)
        p, q = (i + 1) % 3, (i + 2) % 3
        meet = _segment_meets(A[k, p], A[k, q], B[k], nb[k], sa[k, p], sa[k, q])
        p, q = (j + 1) % 3, (j + 2) % 3
        out[k] = meet | _segment_meets(B[k, p], B[k, q], A[k], na[k], sb[k, p], sb[k, q])
    k = np.flatnonzero(rest & (shared == 0))
    if len(k):
        meet = np.zeros(len(k), bool)
        for i in range(3):
            j = (i + 1) % 3
            meet |= _segment_meets(A[k, i], A[k, j], B[k], nb[k], sa[k, i], sa[k, j])
            meet |= _segment_meets(B[k, i], B[k, j], A[k], na[k], sb[k, i], sb[k, j])
        out[k] = meet
    return out


def find(V, F):
    """All bad pairs (n, 2) of a mesh with whole coordinates, sorted, and its collapsed triangles."""
    T = V[F]
    lo, hi = T.min(1), T.max(1)
    size = max(int((hi - lo).max()), 1)  # so triangles whose boxes meet are in neighboring cells of this size
    q = (lo - lo.min(0)) // size + 1
    n = q.max(0) + 2
    key = (q[:, 0] * n[1] + q[:, 1]) * n[2] + q[:, 2]
    order = np.argsort(key, kind='stable')
    key = key[order]
    out = [np.zeros((0, 2), int)]
    for x, y, z in np.ndindex(3, 3, 3):
        other = key + ((x - 1) * n[1] + y - 1) * n[2] + z - 1
        first, last = np.searchsorted(key, other), np.searchsorted(key, other, 'right')
        for i in range(0, len(F), 20000):
            count = (last - first)[i:i + 20000]
            a = np.repeat(np.arange(i, i + len(count)), count)
            b = np.arange(count.sum()) - np.repeat(np.cumsum(count) - count, count) + np.repeat(first[i:i + 20000], count)
            a, b = order[a], order[b]
            a, b = a[a < b], b[a < b]
            hit = (lo[a] <= hi[b]).all(1) & (hi[a] >= lo[b]).all(1)
            a, b = a[hit], b[hit]
            hit = bad(T[a], T[b], F[a], F[b])
            out.append(np.stack([a[hit], b[hit]], 1))
    out = np.concatenate(out)
    return out[np.lexsort(out.T[::-1])], np.flatnonzero(~normals(T).any(1))
