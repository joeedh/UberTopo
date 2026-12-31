"""Repair of a mesh that was rounded to whole grid steps, as stated in docs/plans/2026-12-30-implicit-mesher.md.
Try it on the test shapes: python repair.py

A fault is a pair of triangles that meet where they shouldn't (pairs.bad), or a triangle whose corners lie on one line.
Each step makes one change near the first fault: move a corner to a neighboring grid point, or collapse a side.
A change is only made if fewer faults are left, so it always ends. All decisions are made in whole numbers."""
import numpy as np

import pairs

STEPS = np.array([(x, y, z) for x in (-1, 0, 1) for y in (-1, 0, 1) for z in (-1, 0, 1) if x or y or z])
FAULTS = 'no link condition', 'own triangles not tested'


class Change:
    """what: ('move', v, point) or ('collapse', kept, gone, point).
    old: triangles that go. slots, ids, at: numbers, corners and corner positions of those that come.
    cost: six times the volume that the surface sweeps, then the squared length of the move."""

    def __init__(self, what, cost, old, slots, ids, at):
        self.what, self.cost, self.old, self.slots, self.ids, self.at = what, cost, old, slots, ids, at


class Mesh:
    def __init__(self, V, F, found, fault=None):
        """found: the result of pairs.find(V, F). fault: one of FAULTS, a planted error for checks."""
        self.V, self.F, self.fault = np.array(V, np.int64), np.array(F, np.int64), fault
        self.alive = np.ones(len(F), bool)
        self._order = np.argsort(self.F.ravel(), kind='stable') // 3
        self._start = np.r_[0, np.cumsum(np.bincount(self.F.ravel(), minlength=len(V)))]
        self._around = {}
        T = self.V[self.F]
        self.lo, self.hi = T.min(1), T.max(1)
        self.origins = {}  # of a changed vertex: where it and those joined with it were
        self.partners, self.collapsed = {}, set(found[1].tolist())
        for a, b in found[0].tolist():
            self._pair(a, b)

    def _pair(self, a, b):
        self.partners.setdefault(a, set()).add(b)
        self.partners.setdefault(b, set()).add(a)

    def around(self, v):
        """The triangles at a vertex."""
        if v not in self._around:
            self._around[v] = set(self._order[self._start[v]:self._start[v + 1]].tolist())
        return self._around[v]

    def neighbors(self, v):
        return {w for t in self.around(v) for w in self.F[t].tolist()} - {v}

    def faults(self):
        return [(t,) for t in sorted(self.collapsed)] + [(t, u) for t in sorted(self.partners) for u in sorted(self.partners[t]) if t < u]

    def count(self):
        return len(self.collapsed), sum(map(len, self.partners.values())) // 2

    def connected(self, fault):
        """How many faults are joined to this one by common triangles: collapsed triangles, bad pairs."""
        seen, waiting = set(fault), list(fault)
        while waiting:
            new = self.partners.get(waiting.pop(), set()) - seen
            seen |= new
            waiting += new
        return sum(t in self.collapsed for t in seen), sum(len(self.partners.get(t, ())) for t in seen) // 2

    # ---- candidates
    def _allowed(self, v, p, limit):
        return all(((p - np.array(o)) ** 2).sum() <= limit * limit for o in self.origins.get(v, [self.V[v].tolist()]))

    def _swept(self, tris, p):
        T = self.V[self.F[tris]]
        return int(np.abs(pairs.dot(p - T[:, 0], pairs.normals(T))).sum())

    def _moves(self, v, limit):
        tris = sorted(self.around(v))
        for step in STEPS:
            p = self.V[v] + step
            if self._allowed(v, p, limit):
                at = self.V[self.F[tris]]
                at[self.F[tris] == v] = p
                yield Change(('move', v, p), (self._swept(tris, p), int((step ** 2).sum())), tris, tris, self.F[tris], at)

    def _collapses(self, a, b, limit):
        at_a, at_b = self.around(a), self.around(b)
        shared = at_a & at_b
        opposite = {v for t in shared for v in self.F[t].tolist()} - {a, b}
        link = (len(shared) == 2 == len(opposite) and self.neighbors(a) & self.neighbors(b) == opposite
                and not len(at_a) == 3 == len(at_b))
        if not link and self.fault != FAULTS[0]:
            return
        keep, A, B = sorted(at_a ^ at_b), self.V[a], self.V[b]
        ids = self.F[keep].copy()
        moved = (ids == a) | (ids == b)
        ids[ids == b] = a
        for p in {tuple(p.tolist()): p for p in (A, B, (A + B) // 2)}.values():
            if self._allowed(a, p, limit) and self._allowed(b, p, limit):
                at = self.V[ids]
                at[moved] = p
                cost = self._swept(sorted(at_a), p) + self._swept(sorted(at_b), p), int(((A - B) ** 2).sum())
                yield Change(('collapse', a, b, p), cost, sorted(at_a | at_b), keep, ids, at)

    def candidates(self, fault, limit):
        corners = sorted({v for t in fault for v in self.F[t].tolist()})
        for v in corners:
            yield from self._moves(v, limit)
        for a, b in sorted({(min(v, w), max(v, w)) for v in corners for w in self.neighbors(v)}):
            yield from self._collapses(a, b, limit)

    # ---- judging and making a change
    def _new_faults(self, change, near):
        """Bad pairs and collapsed triangles that a change brings. near: numbers of all triangles that could be met."""
        near = near[~np.isin(near, change.old)]
        lo, hi = change.at.min(1), change.at.max(1)
        a, b = np.nonzero((lo[:, None] <= self.hi[near]).all(2) & (hi[:, None] >= self.lo[near]).all(2))
        F, slots = self.F[near[b]], np.asarray(change.slots)
        hit = pairs.bad(change.at[a], self.V[F], change.ids[a], F)
        found = np.stack([slots[a[hit]], near[b[hit]]], 1)
        if self.fault != FAULTS[1]:
            a, b = np.triu_indices(len(slots), 1)
            hit = pairs.bad(change.at[a], change.at[b], change.ids[a], change.ids[b])
            found = np.concatenate([found, np.stack([slots[a[hit]], slots[b[hit]]], 1)])
        return found, slots[~pairs.normals(change.at).any(1)]

    def _near(self, lo, hi):
        return np.flatnonzero(self.alive & (self.lo <= hi).all(1) & (self.hi >= lo).all(1))

    def _difference(self, change, near):
        found, flat = self._new_faults(change, near)
        gone = {(min(t, u), max(t, u)) for t in change.old for u in self.partners.get(t, ())}
        return len(flat) - sum(t in self.collapsed for t in change.old), len(found) - len(gone)

    def _make(self, change):
        found, flat = self._new_faults(change, self._near(change.at.min((0, 1)), change.at.max((0, 1))))
        for t in change.old:
            for u in self.partners.pop(t, ()):
                if u in self.partners:
                    self.partners[u].discard(t)
                    if not self.partners[u]:
                        del self.partners[u]
            self.collapsed.discard(t)
            for v in self.F[t].tolist():
                self.around(v).discard(t)
        self.alive[change.old] = False
        _, *joined, p = change.what
        self.origins[joined[0]] = [o for v in joined for o in self.origins.get(v, [self.V[v].tolist()])]
        self.V[joined[0]] = p
        for t, ids, at in zip(change.slots, change.ids, change.at):
            self.F[t], self.lo[t], self.hi[t], self.alive[t] = ids, at.min(0), at.max(0), True
            for w in ids.tolist():
                self.around(w).add(t)
        for a, b in found.tolist():
            self._pair(a, b)
        self.collapsed.update(flat.tolist())

    def attempt(self, fault, limit):
        """Makes the best change for a fault, if there is one that leaves fewer faults. Returns what it did."""
        options = list(self.candidates(fault, limit))
        if not options:
            return None
        near = self._near(np.min([c.at.min((0, 1)) for c in options], 0), np.max([c.at.max((0, 1)) for c in options], 0))
        less = [self._difference(c, near) for c in options]
        flat, bad = self.connected(fault)
        order = range(len(options))
        clears = [i for i in order if less[i][0] <= -flat and less[i][1] <= -bad]
        if clears:
            best = min(clears, key=lambda i: options[i].cost + (i,))
        else:
            best = min(order, key=lambda i: less[i] + options[i].cost + (i,))
            if less[best] >= (0, 0):
                return None
        self._make(options[best])
        return options[best].what

    def result(self):
        used, F = np.unique(self.F[self.alive], return_inverse=True)
        return self.V[used], F.reshape(-1, 3)


def repair(V, F, step, fault=None):
    """V: whole grid steps. step: grid steps in a cell. Returns the new V and F, the changes, and the faults that are left.

    No corner ends up further than half a cell from where it was."""
    m, done, stuck = Mesh(V, F, pairs.find(V, F), fault), [], set()
    while waiting := [f for f in m.faults() if f not in stuck]:
        before, what = m.count(), m.attempt(waiting[0], step / 2)
        if what is None:
            stuck.add(waiting[0])
        else:
            assert m.count() < before
            done.append(what[0])
            stuck = set()  # what was stuck may have changed
    return *m.result(), done, m.faults()


if __name__ == '__main__':
    import mdc
    from common import ShapeModel
    from test_shapes import SHAPES
    for steps in 12, 6:
        for name, shape in SHAPES.items():
            m = ShapeModel(shape)
            origin, n = m.grid(m.cell)
            X, F, _ = mdc.mesh(m, origin, n, m.cell, m.cells(origin, m.cell, n))
            V = np.rint(X / m.cell * steps).astype(np.int64)
            found = pairs.find(V, F)
            W, G, done, left = repair(V, F, steps)
            print(f'{steps} steps in a cell, {name}: {len(found[0])} bad pairs and {len(found[1])} collapsed triangles, '
                  f'{len(done)} changes, {len(left)} left')
            assert not len(pairs.find(W, G)[0])
