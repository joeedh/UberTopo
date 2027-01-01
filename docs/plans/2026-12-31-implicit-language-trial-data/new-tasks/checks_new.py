"""Judges meshes for the six tasks o1 to o3 and h1 to h3 of tasks.json.

judge(task_id, X, F, own, parts) -> [{name, met, detail}] in the order of the task's targets
    X (n,3) in the task's unit; F (m,3) triangles with outward normals; own (m): the number of each triangle's part, -1 for none;
    parts: "name material" for each number, as in info['part'] of worker.mesh. `blade[3]` counts as `blade`.

Everything is measured on the mesh, with the tools of ../../judge2. Which part owns a place is judged by random points of the
surface that are at least two of the agents' cells away from where the prompt puts the border."""
import json, os, re, sys, time
import numpy as np
NEW = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, os.path.join(NEW, '..', '..', 'judge2'))
from common import *
from scipy.signal import find_peaks

NEWCHECKS = {}
_T = json.load(open(os.path.join(NEW, 'tasks.json'), encoding='utf8')); TASKS = {q['id']: q for q in _T}
SIZE = {k: float(max(b - a for a, b in zip(q['space']['lo'], q['space']['hi']))) for k, q in TASKS.items()}
def t(task, target): return lambda f: NEWCHECKS.setdefault(task, {}).__setitem__(target, f)


# ======== parts
class Names:
    def __init__(n, s, F0, own, parts, X0):
        own = np.asarray(own).astype(np.int64).ravel(); F0 = np.asarray(F0).reshape(-1, 3)
        base = [re.sub(r'\[\d+\]$', '', p.split(' ')[0]) + ' ' + p.split(' ')[1] for p in parts]; n.list = sorted(set(base)); k = np.array([n.list.index(b) for b in base] + [-1], int)
        if len(own) != len(F0): raise ValueError('own has the wrong length')
        own = k[np.where((own < 0) | (own >= len(base)), len(base), own)]
        ok = (F0[:, 0] != F0[:, 1]) & (F0[:, 1] != F0[:, 2]) & (F0[:, 2] != F0[:, 0])
        if ok.sum() == len(s.F): n.own = own[ok]
        else: X0 = np.asarray(X0, float); n.own = own[cKDTree(X0[F0].mean(1)).query(s.X[s.F].mean(1))[1]]
        a, N, _ = s.tri(); g = np.random.default_rng(7); m = 400000; w = np.cumsum(a); q = np.minimum(np.searchsorted(w, g.random(m) * w[-1]), len(a) - 1); u = np.sqrt(g.random(m)); v = g.random(m); x = s.X[s.F[q]]
        n.P = x[:, 0] * (1 - u)[:, None] + x[:, 1] * (u * (1 - v))[:, None] + x[:, 2] * (u * v)[:, None]; n.N = N[q]; n.o = n.own[q]; n.area = w[-1] / m; n.tree = None

    def id(n, name): return next((i for i, b in enumerate(n.list) if b.split(' ')[0] == name), -2)

    def exactly(n, c, *want):
        have = [b for i, b in enumerate(n.list) if (n.o == i).any()]; missing = [w for w in want if w not in have]; c.true('missing parts', not missing, ', '.join(missing).replace(' ', ':') or 'none')
        good = np.isin(n.o, [n.list.index(w) for w in want if w in n.list]); other = [b for b in have if b not in want] + ['without a name'] * bool((n.o < 0).any()); c.most('surface of no or other parts (' + (', '.join(other).replace(' ', ':') or 'none') + '), %', 100 * (1 - good.mean()), 1)

    def share(n, c, label, m, name):
        """at least 95 % of the sample points in the mask belong to the part"""
        if m.sum() < 30: return c.true(label + ': surface there', False, f'{int(m.sum())} points')
        return c.least(f'{label}: belongs to {name}, %', 100 * (n.o[m] == n.id(name)).mean(), 95)

    def at(n, Q):
        if n.tree is None: n.tree = cKDTree(n.P)
        return n.o[n.tree.query(Q)[1]]


# ======== measuring
def circle(segs, n=26):
    """the largest circle inside a region of a section: centre and diameter"""
    a, b = segs[:, 0], segs[:, 1]; e = b - a; l = np.maximum((e * e).sum(1), 1e-300); lo, hi = np.minimum(a, b).min(0), np.maximum(a, b).max(0); c = (lo + hi) / 2; w = (hi - lo) / 2; best = 0., c
    for _ in range(7):
        P = np.stack(np.meshgrid(*[c[i] + w[i] * np.linspace(-1, 1, n) for i in (0, 1)], indexing='ij'), -1).reshape(-1, 2); P = P[winding(P, segs) != 0]
        if len(P):
            d = np.full(len(P), np.inf)
            for i in range(0, len(segs), 400): u = np.clip(((P[:, None] - a[None, i:i + 400]) * e[i:i + 400]).sum(2) / l[i:i + 400], 0, 1); d = np.minimum(d, ln(P[:, None] - a[None, i:i + 400] - u[..., None] * e[i:i + 400]).min(1))
            k = int(d.argmax())
            if d[k] > best[0]: best = float(d[k]), P[k]
        c = best[1]; w = np.maximum(w * .33, 1e-9)
    return best[1], 2 * best[0]


def widest(P):
    """largest extent over all directions"""
    d = np.radians(np.arange(0, 180, 2)); q = P @ np.stack([np.cos(d), np.sin(d)]); return float(np.ptp(q, 0).max())


def spin(s, M, o): return s.moved(A(M, float), -A(M, float) @ A(o, float))
def rim(s, z, deg, far, r0=(0, 0)):
    """outer radius around an upright axis, from rays that come from outside; nan where nothing is met before the axis"""
    d = head(np.asarray(deg, float)); h = s.hit(d * far + A([*r0, z]), -d); return np.where(h < far, far - h, np.nan)


def unroll(s, r, z0, z1, h):
    """the cylinder of radius r around the z axis, cut by the solid, rolled out on a grid of spacing h: regions with centre (u along the
    arc, z), angle, area, points and the largest circle's diameter"""
    def f():
        n = int(np.ceil(2 * np.pi * r / h)); hu = 2 * np.pi * r / n; th = (np.arange(n) + .37) / n * 2 * np.pi; zs = np.arange(z0 + h / 2, z1, h); R = s.runs(np.stack([r * np.cos(th), r * np.sin(th), np.full(n, z0)], 1), UP, 16) + z0; m = np.zeros((n, len(zs)), bool)
        for k in range(R.shape[1]): m |= (zs >= np.nan_to_num(R[:, k, :1], nan=np.inf)) & (zs <= np.nan_to_num(R[:, k, 1:], nan=-np.inf))
        full = m.all(1); cut = int(np.argmin(m.sum(1))); m = np.roll(m, -cut, 0); lab, k = ndimage.label(m, np.ones((3, 3))); D = ndimage.distance_transform_edt(np.pad(m, 1), (hu, h))[1:-1, 1:-1]; out = []
        for i in range(1, k + 1):
            a, b = np.nonzero(lab == i); P = np.stack([a * hu, zs[b]], 1); ar = len(P) * hu * h
            if ar < 16 * h * h: continue
            c = P.mean(0); w, V = np.linalg.eigh(np.cov((P - c).T)); v = V[:, 1]; v = v * np.sign(v[0] or 1); edge = (lab[a, b] > 0) & (D[a, b] <= 1.5 * max(hu, h))
            out.append(dict(area=ar, z=c[1], deg=float(np.degrees((c[0] / hu + cut + .37) / n * 2 * np.pi) % 360), P=P, v=v, long=float(np.ptp(P @ v) + h), wide=float(np.ptp(a * hu) + hu), thick=float(2 * D[a, b].max() - h), rim=P[edge], full=bool(full.any())))
        return sorted(out, key=lambda q: q['deg'])
    return s.keep(('unroll', r, z0, z1, h), f)


def gaps(R, r):
    """smallest distance between regions that follow each other around the cylinder"""
    best = np.inf
    for i in range(len(R)):
        b = R[(i + 1) % len(R)]['rim']
        for k in (-1, 0, 1): best = min(best, float(cKDTree(R[i]['rim']).query(b + A([k * 2 * np.pi * r, 0]))[0].min()))
    return best


def steps(c, R, n, tol, label):
    """n regions, evenly around"""
    if not c.count(label, len(R), n): return False
    d = np.sort([q['deg'] for q in R]); [c.near(label + ', angle between neighbors', v, 360 / n, tol) for v in np.diff(np.r_[d, d[0] + 360])]; return True


def ring_same(c, label, r, tol): r = r[np.isfinite(r)]; return c.true(label + ' met', len(r) > 0) and c.most(label + ', largest difference from the mean', float(abs(r - r.mean()).max()), tol)
def box_points(s, lo, hi): X = s.pts(); return X[((X >= lo) & (X <= hi)).all(1)]


# ======== o1 jug (cm)
@t('o1', 'one_piece')
def _(s, n, c): one_piece(s, c); holes(s, c, 2, 1.)
@t('o1', 'size')
def _(s, n, c): c.near('lowest z', s.lo[2], 0, .1); c.between('highest z', s.hi[2], 28.9, 31.1); r = rim(s, .3, [90, 270], 40); c.least('width of the foot', float(r.sum()), 9.8)
@t('o1', 'profile')
def _(s, n, c):
    z = np.arange(2, s.hi[2] - .1, .25); w = (80 - s.hit(np.stack([0 * z, 0 * z + 40, z], 1), (0, -1, 0)) - s.hit(np.stack([0 * z, 0 * z - 40, z], 1), (0, 1, 0))); w = np.where(np.isfinite(w), w, 0); m = (z >= 5) & (z <= 20); i = int(np.argmax(np.where(m, w, -1)))
    c.near('belly, width', w[i], 20, .6); c.between('belly, height', z[i], 9.5, 14.5); j = i + int(np.argmin(w[i:])); c.near('neck, width', w[j], 9, .6); k = np.flatnonzero(w[i:] < w[j] + .05) + i; c.between('neck, height', z[k][np.argmin(abs(z[k] - 22.5))], 19.5, 25.5)
    r = rim(s, s.hi[2] - .5, [90, 270], 40); c.between('mouth, width', float(r.sum()), 11.5, 14.1)
    for h in (4, 12, 22, 27):
        d = np.arange(0, 360, 10); r = rim(s, h, d, 40); side = abs(np.sin(np.radians(d))) > .64; ring_same(c, f'radius at height {h}', r[side], .35)
        c.most(f'hollow places towards +x and -x at height {h}', float(np.nanmax(np.nanmean(r[side]) - np.nan_to_num(r[~side], nan=0.))), .35)
@t('o1', 'wall')
def _(s, n, c):
    a, b = s.runs([(0, 0, 45)], DOWN)[0, 0]; ok = c.true('a bottom on the axis', bool(np.isfinite(b))) and c.between('bottom, thickness', b - a, .9, 2.3) and c.near('bottom, underside', 45 - b, 0, .2)
    P, d = s.thick(lambda p: (p[:, 2] > 4) & (p[:, 2] < 27) & (abs(p[:, 1]) > abs(p[:, 0])))
    if c.true('wall to measure', len(d) > 100): c.add(f'wall of 0.8 to 1.4 at {len(d)} places, %', ((d >= .7) & (d <= 1.5)).mean() >= .97, 100 * float(((d >= .7) & (d <= 1.5)).mean()), 'at least 97'); c.true('thickness, 2 % to 98 %', True, f'{np.quantile(d, .02):.3g} to {np.quantile(d, .98):.3g}')
@t('o1', 'spout')
def _(s, n, c):
    R = [r for r in s.sec(0, 11.5, .3)]; c.true('spout at x = 11.5', bool(R)) and c.between('width at x = 11.5', max(r.w[0] for r in R), 3.9, 5.6)
    R = [r for r in s.sec(2, 22, .3) if r.c[0] > 9]; c.count('regions of the spout at z = 22', len(R), 1) and c.between('width at z = 22', R[0].w[1], 2.5, 3.5); c.between('largest x', s.hi[0], 16.9, 20.1)
@t('o1', 'pours')
def _(s, n, c):
    top = s.hi[2]; lid = lambda P: np.maximum(hyp(P) - 7.5, abs(P[:, 2] - top)) - .5
    c.true('a ball of diameter 1.2 gets out through the spout', linked(s, .55, s.lo - 3, s.hi + 3, (.24, .12, .06), [((0, 0, 12), None)], lid)[0])
    w = Water(s, (s.lo[0] - 2, s.hi[0] + 2), (s.lo[1] - 2, s.hi[1] + 2), .2); q = w.around((0, 0, 4)); c.true('holds water', q is not None) and c.least('water rises to', q['level'], 23.8)
def _grip(s, z): R = [r for r in s.sec(2, z, .2) if r.hi[0] < -7]; return R
@t('o1', 'handle')
def _(s, n, c):
    for z, a, b in ((21, 2.4, 3.), (15, 1.5, 2.)): R = _grip(s, z); c.count(f'regions of the handle at z = {z}', len(R), 1) and c.between(f'width at z = {z}', R[0].w[1], a - .1, b + .1)
@t('o1', 'hand')
def _(s, n, c):
    h = .04; zs, xs = np.arange(s.lo[2] - 1, s.hi[2] + 1, h) + .0031, np.arange(s.lo[0] - 1, s.hi[0] + 1, h) + .0017; m = s.shadow(1, zs, xs); lab, k = ndimage.label(~m); best = 0
    for i in range(1, k + 1):
        q = lab == i
        if q[0].any() or q[-1].any() or q[:, 0].any() or q[:, -1].any() or xs[np.nonzero(q)[1]].mean() > 0: continue
        f = ndimage.minimum_filter(q, (int(6.9 / h), int(2.9 / h)), mode='constant'); best = max(best, int(f.any()) + 1)
    c.true('opening that is closed all around', best > 0); c.true('a rectangle 3 by 7 fits', best > 1)
@t('o1', 'names_body')
def _(s, n, c):
    n.exactly(c, 'foot dark-clay', 'jug terracotta', 'spout blue-glaze', 'handle blue-glaze'); P = n.P; side = abs(P[:, 1]) > 3.6; below = (P[:, 2] < .7) & ((n.N[:, 2] < -.5) | (hyp(P) > 4) & (n.N[:, 2] < .5))
    n.share(c, 'outside below 0.7', below, 'foot'); k = (P[:, 2] > 2.3) & side; out = (n.N[:, :2] * P[:, :2]).sum(1) > 0; n.share(c, 'outside above 2.3', k & out, 'jug'); n.share(c, 'inside above 2.3', k & ~out, 'jug')
@t('o1', 'names_limbs')
def _(s, n, c):
    P = n.P; i = np.flatnonzero((P[:, 0] > 0) & (hyp(P) > 12.5))[:20000]; h = s.hit(P[i] + .05 * n.N[i], n.N[i]) if len(i) else np.zeros(0); m = np.zeros(len(P), bool); m[i[h > 2.2]] = True; n.share(c, 'outside of the spout', m, 'spout')
    z = np.arange(0, s.hi[2], .25); r = np.nan_to_num(np.nanmean([rim(s, v, [60, 120, 240, 300], 40) for v in z], 1), nan=0.); T = cKDTree(np.stack([r, z], 1)); m = P[:, 0] < -4; d = T.query(np.stack([hyp(P), P[:, 2]], 1))[0]; n.share(c, 'handle', m & (abs(P[:, 1]) < 3) & (d > 1.6) & (hyp(P) > np.interp(P[:, 2], z, r)), 'handle')


# ======== o2 sunflower (cm)
C2, N2 = A([8., 0, 32]), A([.6, 0, .8]); B2 = A([[.8, 0, -.6], [0, 1, 0], [.6, 0, .8]])
def _bloom(s): return s.keep('bloom', lambda: spin(s, B2, C2))
def _stem(s):
    """middle and thickness of the stem at each height; those where a leaf joins are marked"""
    def f():
        out = {}; p = A([0., 0])
        for z in np.arange(4, 26.1, 1):
            R = s.sec(2, float(z), .2)
            if not R: break
            r = min(R, key=lambda r: 0 if r.has(p) else edge_dist(r, p)) if all(hasattr(r, 'has') for r in R) else (region_at(R, p) or min(R, key=lambda r: edge_dist(r, p))); q, d = circle(r.segs); clean = r.area < 1.55 * np.pi / 4 * d * d
            if clean: p = q
            out[float(z)] = q, d, clean
        return out
    return s.keep('stem', f)
@t('o2', 'one_piece')
def _(s, n, c): one_piece(s, c); c.near('lowest z', s.lo[2], 0, .1); c.between('highest z', s.hi[2], 37.9, 42.1)
@t('o2', 'stand')
def _(s, n, c):
    r = region_at(s.sec(2, .8), (5, 0)) or region_at(s.sec(2, .8), (0, 0))
    if not c.true('a plate at z = 0.8', r is not None): return
    m = (r.lo + r.hi) / 2; d = ln(r.segs[:, 0] - m); [c.near('width of the plate', 2 * v, 15, .5) for v in (d.min(), d.max())]; c.most('its middle from the z axis', float(ln(m)), .3)
    R = s.runs(5 * head(np.arange(0, 360, 15)) + A([0, 0, -3.]), UP)[:, 0]; [c.between('thickness of the plate', b - a if np.isfinite(b) else 0., 1.5, 2.5) for a, b in R]; c.least('center of mass inside the edge', float(d.min() - ln(s.com()[:2] - m)), 2.45)
def _petals(s): return unroll(_bloom(s), 8.5, -4, 8, .04)
@t('o2', 'ring')
def _(s, n, c):
    b = _bloom(s); R = _petals(s)
    if not steps(c, R, 12, 2, 'petals'): return
    c.least('air between neighbors', gaps(R, 8.5), .6); P = b.X[(b.X[:, 2] > -4) & (b.X[:, 2] < 8)]; a = np.degrees(np.arctan2(P[:, 1], P[:, 0])); r = hyp(P)
    for q in R: c.near('tip from the axis', r[abs((a - q['deg'] + 180) % 360 - 180) < 15].max(), 11, .4)
    M = A([[np.cos(np.pi / 6), -np.sin(np.pi / 6), 0], [np.sin(np.pi / 6), np.cos(np.pi / 6), 0], [0, 0, 1]]); u = b.moved(M, (0, 0, 0)); D = changed(u, b, .22, .3, A([-12., -12, -4]), A([12., 12, 8]), lambda p, i: hyp(p) < 6.5); c.most('places unlike after a turn by 30 degrees', len(D), 3)
@t('o2', 'petals')
def _(s, n, c):
    b = _bloom(s); R = _petals(s)
    if not c.count('petals', len(R), 12): return
    [c.between('width', q['wide'], 2.5, 3.7) for q in R]; P, d = b.thick(lambda p: (abs(hyp(p) - 8.5) < .4) & (p[:, 2] > -4) & (p[:, 2] < 8), n=12000, own=lambda p, m: abs(m[:, 2]) > .65); a = np.degrees(np.arctan2(P[:, 1], P[:, 0]))
    for q in R: v = d[abs((a - q['deg'] + 180) % 360 - 180) < 12]; c.between('thickness', float(np.quantile(v, .9)) if len(v) > 10 else None, .8, 1.7)
    m = [(lambda Q: sum(q['z'] * q['area'] for q in Q) / sum(q['area'] for q in Q) if Q else np.nan)(unroll(b, r, -4, 8, .05)) for r in (6, 10)]; c.between('petals further in front at 10 than at 6', float(m[1] - m[0]), 1.4, 3.1)
@t('o2', 'dome')
def _(s, n, c): b = _bloom(s); h = 12 - b.hit(np.concatenate([[(0., 0, 12)], 3.5 * head(np.arange(0, 360, 30)) + A([0, 0, 12.])]), DOWN); c.true('C is inside', b.inside((0, 0, 0))); c.between('the front on the axis beyond that at 3.5', float(h[0] - h[1:].mean()), .9, 2.6)
@t('o2', 'stem_path')
def _(s, n, c):
    S = _stem(s); c.true('a stem from z = 4 to 26', len(S) == 23) and c.most('middle at z = 5 from the z axis', float(ln(S[5.][0])), .75)
    R = [r for r in _bloom(s).sec(2, -4., .2)]; q = [circle(r.segs) for r in R]; c.most('middle 4 behind C from the axis of the bloom', min([float(ln(a)) for a, d in q if d > .8] or [9.]), .75)
    D = [(z + 1, unit(A([*(S[z + 2][0] - S[z][0]), 2.]))) for z in S if z + 2 in S and S[z][2] and S[z + 2][2]]; c.least('places with a clear section of the stem', len(D), 8)
    for i, (z, d) in enumerate(D):
        for w, e in D[i + 1:]:
            if w - z >= 2: c.most('turn within 2', float(np.degrees(np.arccos(np.clip(d @ e, -1, 1)))) / ((w - z) / 2), 16); break
@t('o2', 'stem_thickness')
def _(s, n, c):
    S = _stem(s)
    if not c.true('a stem from z = 4 to 24', 24. in S): return
    c.near('thickness at z = 4', S[4.][1], 2.7, .32); c.near('thickness at z = 24', S[24.][1], 1.6, .22); v = [S[z][1] for z in S if S[z][2] and z <= 24]; c.least('clear sections', len(v), 9); c.most('largest growth upward', float(max((b - min(v[:i + 1]) for i, b in enumerate(v[1:])), default=9.)), .1)
@t('o2', 'leaves')
def _(s, n, c):
    X = s.pts(); z = []
    for g in (1, -1):
        R = [r for r in s.sec(1, 5. * g, .2) if 3 < r.c[1] < 23]; w = 'on the side of ' + ('+y' if g > 0 else '-y')
        if not c.count('regions 5 ' + w, len(R), 1): continue
        c.between('width ' + w, widest(R[0].segs[:, 0]), 3.4, 5.6); c.between('thickness ' + w, circle(R[0].segs)[1], .8, 1.7); P = X[(X[:, 2] < 23) & ((X[:, 2] > 3) | (abs(X[:, 1]) > 7.8)) & (g * X[:, 1] > 2.5)]; i = int(np.argmax(g * P[:, 1])); c.between('tip ' + w, g * P[i, 1], 8.9, 12.1)
        c.least('tip below the highest place ' + w, float(P[:, 2].max() - P[i, 2]), 1.4); c.most('highest place ' + w, float(P[:, 2].max()), 22.95); R = [r for r in s.sec(1, 2.5 * g, .1) if 3 < r.c[1] < 23]; c.true('leaf 2.5 ' + w, bool(R)) and z.append(float(np.mean([r.c[1] for r in R])))
    if len(z) == 2: c.most('height of the lower leaf', min(z), 15.5); c.least('height of the upper leaf', max(z), 14)
@t('o2', 'names_bloom')
def _(s, n, c):
    n.exactly(c, 'petal yellow', 'disc brown', 'stem green', 'leaf green', 'stand oak'); Q = (n.P - C2) @ B2.T; M = n.N @ B2.T; r = hyp(Q); k = (Q[:, 2] > -4) & (Q[:, 2] < 8); n.share(c, 'bloom beyond 6.5', k & (r > 6.5) & (r < 12), 'petal'); n.share(c, 'front within 3.5', k & (r < 3.5) & (M[:, 2] > .2) & (Q[:, 2] > -1), 'disc')
@t('o2', 'names_green')
def _(s, n, c):
    P = n.P; n.share(c, 'stand', (P[:, 2] < 2.45) & (hyp(P) > 2.5) & (hyp(P) < 7.8), 'stand'); S = _stem(s); m = np.zeros(len(P), bool)
    for z in S:
        e = ln(P[:, :2] - S[z][0]) - .95 * S[z][1]
        if z <= 24 and ((abs(P[:, 2] - z) < 1.3) & (e > 0) & (e < 1)).sum() < 5: m |= (abs(P[:, 2] - z) < .3) & (ln(P[:, :2] - S[z][0]) < .85 * S[z][1])
    n.share(c, 'stem', m, 'stem'); n.share(c, 'leaves', (abs(P[:, 1]) > 3) & (P[:, 2] > 3) & (P[:, 2] < 23), 'leaf')


# ======== o3 ram (cm)
L3 = A([14.5, 0, 22.])
def _half(s, w):
    """the section by the plane through L at the angle w: regions in the coordinates (y, distance from L)"""
    def f(): d = A([-np.sin(np.radians(w)), 0, np.cos(np.radians(w))]); u = A([0, 1., 0]); return A([u, d, np.cross(u, d)])
    M = f(); return s.keep(('half', w), lambda: spin(s, M, L3).sec(2, 0., .05)), M
def _horn(s, w, g):
    """the horn's region there on one side, None if it isn't a region of its own"""
    R, M = _half(s, w); R = [r for r in R if g * r.c[0] > 2.5 and 5 < r.c[1] < 11.5 and r.lo[1] > 3]; return (max(R, key=lambda r: r.area) if R else None), M
W3 = range(60, 271, 30)
@t('o3', 'one_piece')
def _(s, n, c): one_piece(s, c); mirror(s, c, 1, .45, .4)
@t('o3', 'board')
def _(s, n, c):
    c.near('lowest x', s.lo[0], 0, .1); R = s.sec(0, 1.)
    if not c.true('a board at x = 1', bool(R)): return
    lo, hi = np.min([r.lo for r in R], 0), np.max([r.hi for r in R], 0); c.between('width', hi[0] - lo[0], 21.9, 26.1); c.between('height', hi[1] - lo[1], 31.9, 36.1); c.near('lower end', lo[1], 0, .1); c.least('flat against the wall, %', 100 * area(s, 0, .2) / area(s, 0, 1.), 85)
    y, z = np.arange(lo[0], hi[0], .25) + .01, np.arange(lo[1], hi[1], .25) + .01; l, a, b = s.cols(0, y, z); f = np.r_[True, l[1:] != l[:-1]] if len(l) else np.zeros(0, bool); T = np.full(len(y) * len(z), np.nan); T[l[f]] = np.where(a[f] < .2, b[f], np.nan)[:]; T = T.reshape(len(y), len(z))
    k = ndimage.binary_erosion(np.isfinite(T), iterations=5) & (np.hypot(y[:, None], z[None] - 19) > 8.5); v = T[k]; c.true('places to measure', len(v) > 100) and c.least('board of 2 to 3 thickness, %', 100 * float(((v > 1.9) & (v < 3.1)).mean()), 90)
@t('o3', 'head')
def _(s, n, c):
    p = s.far_point((1, 0, 0), (30, 0, 12.5)); c.between('foremost point, x', p[0], 27.9, 30 + 2.1); c.between('foremost point, z', p[2], 9.8, 15.2); c.most('foremost point, from y = 0', abs(p[1]), 4)
    for x, a, b in ((20, 9, 13), (26, 5, 8)): R = [r for r in s.sec(0, float(x), .5) if r.lo[0] < 0 < r.hi[0]]; c.true(f'head at x = {x}', bool(R)) and c.between(f'width at x = {x}', max(R, key=lambda r: r.area).w[0], a - .1, b + .1)
@t('o3', 'horn_path')
def _(s, n, c):
    for g in (1, -1):
        y = []
        for w in (30, *W3):
            r, _ = _horn(s, w, g)
            if r is None:
                if w > 30: c.true('a horn of its own at each angle', False, f'none at {w}')
                continue
            c.between('middle from L', r.c[1], 6.9, 9.1); w > 30 and y.append((w, g * r.c[0]))
        y = dict(y); 60 in y and c.between('middle from y = 0 at 60 degrees', y[60], 3.9, 7.1); 270 in y and c.between('middle from y = 0 at 270 degrees', y[270], 10.9, 14.1); v = list(y.values()); len(v) > 1 and c.least('way outward for each 30 degrees', float(np.diff(v).min()), 0)
        c.true('horn at 275 degrees', _horn(s, 275, g)[0] is not None); c.true('no horn at 335 degrees', _horn(s, 335, g)[0] is None)
@t('o3', 'horn_thickness')
def _(s, n, c):
    for g in (1, -1):
        d = [circle(r.segs)[1] if (r := _horn(s, w, g)[0]) is not None else None for w in W3]
        if c.true('a horn of its own at each angle', None not in d): c.near('thickness at 60 degrees', d[0], 4, .42); c.near('thickness at 270 degrees', d[-1], 1.7, .32); c.most('largest growth from one angle to the next', float(np.diff(d).max()), 0)
@t('o3', 'horn_free')
def _(s, n, c):
    for g in (1, -1):
        for w in range(60, 271, 15):
            r, _ = _horn(s, w, g); R = _half(s, w)[0]
            if c.true('a horn of its own at each angle', r is not None, 'yes' if r is not None else f'none at {w}'): c.least('air around the horn', min([gap2(r, q) for q in R if q is not r] or [9.]), .7)
@t('o3', 'ears')
def _(s, n, c):
    X = s.pts(); k = np.hypot(X[:, 0] - 14.5, X[:, 2] - 22) < 3.5
    for g in (1, -1):
        R = s.sec(1, 10. * g, .2); r = min(R, key=lambda r: ln(r.c - L3[[0, 2]])) if R else None
        if c.true('an ear 10 from y = 0', r is not None): c.most('its middle from L', float(ln(r.c - L3[[0, 2]])), 2.1); c.between('width', widest(r.segs[:, 0]), 1.9, 4.6); c.least('thickness', circle(r.segs)[1], 1.1)
        c.between('tip from y = 0', float((g * X[k, 1]).max(initial=0)), 13.9, 17.1)
@t('o3', 'eyes')
def _(s, n, c):
    for g in (1, -1):
        P = n.P[(n.o == n.id('eye')) & (g * n.P[:, 1] > 0)]
        if not c.least('points of an eye', len(P), 100): continue
        for _i in range(3): q = np.linalg.lstsq(np.c_[2 * P, np.ones(len(P))], (P * P).sum(1), rcond=None)[0]; r = float(np.sqrt(max(q[3] + q[:3] @ q[:3], 0))); e = abs(ln(P - q[:3]) - r); P0, P = P, P[e <= max(3 * np.median(e), .02)]
        c.near('diameter', 2 * r, 3, .33); c.most('surface away from a ball, 90 %', float(np.quantile(abs(ln(P0 - q[:3]) - r), .9)), .12); c.between('middle, x', q[0], 17.9, 23.1); c.between('middle, z', q[2], 16.9, 24.1); c.least('visible, %', 100 * len(P0) * n.area / (4 * np.pi * r * r), 30)
@t('o3', 'names_head')
def _(s, n, c): n.exactly(c, 'head wool', 'horn bone', 'ear skin', 'eye amber', 'board walnut'); P = n.P; n.share(c, 'x below 1.5', P[:, 0] < 1.5, 'board'); n.share(c, 'muzzle', (P[:, 0] > 24) & (abs(P[:, 1]) < 5), 'head')
@t('o3', 'names_horn')
def _(s, n, c):
    Q = []
    for g in (1, -1):
        for w in range(60, 271, 15):
            r, M = _horn(s, w, g)
            if r is not None: q = r.segs.mean(1); Q.append(L3 + q[:, :1] * M[0] + q[:, 1:] * M[1])
    if c.true('horns to look at', len(Q) > 20): c.least('belongs to horn, %', 100 * float((n.at(np.concatenate(Q)) == n.id('horn')).mean()), 95)
    Q = []
    for y in (10., 12., -10., -12.):
        R = s.sec(1, y, .1)
        if R: r = min(R, key=lambda r: ln(r.c - L3[[0, 2]])); q = r.segs.mean(1); ln(r.c - L3[[0, 2]]) < 4 and Q.append(np.stack([q[:, 0], 0 * q[:, 0] + y, q[:, 1]], 1))
    if c.true('ears to look at', len(Q) == 4): c.least('belongs to ear, %', 100 * float((n.at(np.concatenate(Q)) == n.id('ear')).mean()), 95)


# ======== h1 propeller (mm); measured with the shaft's axis as z, x and y being the old y and z
H1 = A([[0., 1, 0], [0, 0, 1], [1, 0, 0]])
def _prop(s): return s.keep('prop', lambda: s.moved(H1, (0, 0, 0)))
D24 = np.arange(0, 360, 15) + 4.
def _blades(s, r): return unroll(_prop(s), float(r), -40, 40, .25)
@t('h1', 'one_piece')
def _(s, n, c): one_piece(s, c); holes(s, c, 0, 5); c.near('lowest x', s.lo[0], -110, 1); c.near('highest x', s.hi[0], 80, 1)
@t('h1', 'hub')
def _(s, n, c):
    b = _prop(s)
    for z in (-28, 28): r = rim(b, z, D24, 200); k = r < 30; c.least('directions without a blade', int(k.sum()), 12); [c.near('radius of the hub', v, 28, .5) for v in r[k]]
    [c.between('radius at the bottom of the groove', v, 20.7, 23.8) for v in rim(b, 33, D24, 200)]
    for R in b.runs(25.5 * head(np.arange(0, 360, 30) + 3.) + A([0, 0, -150.]), UP, 2): c.near('back end of the hub', R[0, 0] - 150, -30, 1); c.near('front end of the hub', R[0, 1] - 150, 30, 1); c.near('begin of the cap', R[1, 0] - 150 if np.isfinite(R[1, 0]) else None, 36, 1)
@t('h1', 'cap')
def _(s, n, c):
    b = _prop(s); z = [37.5, 42, 46, 50, 54, 58, 62, 66, 70, 74, 77.5]; R = A([rim(b, v, D24, 200) for v in z])
    if not c.true('cap in all directions', bool(np.isfinite(R).all())): return
    m = R.mean(1); c.near('diameter at 37.5', 2 * m[0], 56, 1); c.between('diameter at 58', 2 * m[5], 43.7, 52.3); c.most('growth towards the front', float(np.diff(m).max()), .1); [c.most('difference between directions, in diameter', 2 * float(np.ptp(v)), .8) for v in R]
    r = np.arange(0, 16, .25); h = np.stack([b.hit(r[:, None] * d + A([0, 0, 130.]), DOWN) for d in head(D24[::2])]); h = h - h[:, :1]; w = [r[np.argmax(v > .4)] if (v > .4).any() else 16. for v in h]; c.between('flat front face, width', 2 * float(np.mean(w)), 11.5, 21.); c.most('slope of the face', float(abs(h[:, r <= 5]).max()), .4)
@t('h1', 'shaft')
def _(s, n, c):
    b = _prop(s)
    for x in (-105, -85, -65, -40): [c.near('radius of the shaft', v, 15, .4) for v in rim(b, x, np.linspace(-180, 0, 13), 200)]
    for x in (-50, -40): [c.near('radius in front of the slot', v, 15, .4) for v in rim(b, x, D24, 200)]
@t('h1', 'slot')
def _(s, n, c):
    for x in (-106, -90, -73):
        h = s.hit([(x, 0, 12.5)], [(0, 1, 0), (0, -1, 0)]); c.near('width', float(h.sum()), 8, .6) ; c.most('off the middle', float(abs(h[0] - h[1]) / 2) if np.isfinite(h).all() else 99., .4)
        for y in (-3, 0, 3): c.near('floor above the axis', 40 - float(s.hit([(x, y, 40)], DOWN)[0]), 10, .6)
    c.between('length', float(s.hit([(s.lo[0] - 20, 0, 12.5)], EX)[0]) - 20, 39.5, 50.5)
@t('h1', 'ring')
def _(s, n, c):
    for r in (60, 80): steps(c, _blades(s, r), 5, 1, f'blades at {r}')
    b = _prop(s); X = b.pts(); r = hyp(X); R = _blades(s, 80); a = np.degrees(np.arctan2(X[:, 1], X[:, 0]))
    for q in R[:8]: c.near('tip from the axis', float(r[abs((a - q['deg'] + 180) % 360 - 180) < 36].max(initial=0)), 120, 1.5)
    k = r > 32; c.true('blades', bool(k.any())) and c.most('reach along x', float(abs(X[k, 2]).max()), 30.5)
@t('h1', 'slant')
def _(s, n, c):
    g = []
    for r in (60, 95):
        R = _blades(s, r)
        if c.count(f'blades at {r}', len(R), 5): a = [float(np.degrees(np.arctan(q['v'][1] / (q['v'][0] or 1e-9)))) for q in R]; [c.near(f'slant at {r}', abs(v), 35, 5) for v in a]; g += a
    c.true('all in the same sense', len(g) > 0 and len(set(np.sign(g))) == 1)
@t('h1', 'blade_shape')
def _(s, n, c):
    for r, a, b in ((38, 30, 42), (80, 55, 70), (116, 2, 45)):
        R = _blades(s, r)
        if not c.count(f'blades at {r}', len(R), 5): continue
        [c.between(f'width at {r}', q['long'], a - .5, b + .5) for q in R]
        if r == 80: [c.between('thickness at 80', q['thick'], 5.7, 9.3) for q in R]
        if r < 100: c.least(f'free space at {r}', gaps(R, r), 7.6 if r == 38 else 29.6)
@t('h1', 'names_blades')
def _(s, n, c):
    n.exactly(c, 'blade bronze', 'hub brass', 'cap steel', 'shaft steel'); P = n.P; r = np.hypot(P[:, 1], P[:, 2]); n.share(c, 'beyond 34 from the axis', r > 34, 'blade'); k = (abs(P[:, 0]) < 25) & (r < 28.6)
    if (r > 29.5).any(): k[k] = cKDTree(P[r > 29.5]).query(P[k])[0] > 6
    n.share(c, 'hub away from the blades', k, 'hub')
@t('h1', 'names_axis')
def _(s, n, c): x = n.P[:, 0]; r = np.hypot(n.P[:, 1], n.P[:, 2]); n.share(c, 'x above 41', x > 41, 'cap'); n.share(c, 'x below -35', (x < -35) & (r < 20), 'shaft')


# ======== h2 candlestick (cm)
def _cup(s, k):
    """middle of the hole of a cup, found by rays inside it, and the height of the rim. k = 5 is the middle cup"""
    def f():
        g = A([0., 0]) if k == 5 else 13 * head(72. * k)[:2]; z = (34 if k == 5 else 28) - 1.3
        for _ in range(3):
            d = head(np.arange(0, 360, 30)); h = s.hit(A([*g, z]), d)
            if not (h > 0).all() or not (h < 4).all(): return None
            P = g + h[:, None] * d[:, :2]; q = np.linalg.lstsq(np.c_[2 * P, np.ones(len(P))], (P * P).sum(1), rcond=None)[0]; g = q[:2]
        X = s.pts(); m = hyp(X[:, :2] - g) < 2.5; return g, float(X[m, 2].max())
    return s.keep(('cup', k), f)
def _cups(s, c):
    Q = [_cup(s, k) for k in range(6)]; c.count('cups with a round hole at their places', sum(q is not None for q in Q), 6); return None if None in Q else Q
def _arms(s, r): return [q for q in unroll(s, float(r), 8, 23.5, .04) if q['area'] > .3]
@t('h2', 'one_piece')
def _(s, n, c): one_piece(s, c); holes(s, c, 0, .8); c.near('lowest z', s.lo[2], 0, .1); c.near('highest z', s.hi[2], 34, .3)
@t('h2', 'foot')
def _(s, n, c): [c.near(f'radius at z = {z}', v if np.isfinite(v) else None, 7.5, .25) for z in (.4, 1.4) for v in rim(s, z, D24, 30)]
@t('h2', 'ridges')
def _(s, n, c):
    z = np.arange(3, 30.01, .1); R = A([rim(s, v, 36 + 72. * np.arange(5), 30) for v in z]); c.true('a stand at all heights', bool(np.isfinite(R).all()))
    R = np.nan_to_num(R, nan=0.); m = R.mean(1); c.most('difference between directions', float(np.ptp(R, 1).max()), .2); c.least('smallest radius', float(m.min()), .75); c.most('largest radius', float(m[1:].max()), 3.05); c.least('ridges', len(find_peaks(m, prominence=.55)[0]), 4)
@t('h2', 'cups')
def _(s, n, c):
    Q = _cups(s, c)
    if Q is None: return
    a = [float(np.degrees(np.arctan2(q[0][1], q[0][0]))) % 360 for q in Q[:5]]; c.near('angle of the first cup', (a[0] + 180) % 360 - 180, 0, 1); [c.near('angle between neighbors', (a[(i + 1) % 5] - a[i]) % 360, 72, 1) for i in range(5)]; c.most('middle cup from the z axis', float(ln(Q[5][0])), .2)
    for q in Q[:5]: c.near('outer cup from the z axis', float(ln(q[0])), 13, .3); c.near('rim of an outer cup', q[1], 28, .3)
    c.near('rim of the middle cup', Q[5][1], 34, .3)
    for q in Q: r = rim(s, q[1] - .4, np.arange(0, 360, 30), 5, q[0]); c.between('outer width', 2 * float(np.mean(r)), 3.7, 5.1)
@t('h2', 'candle_holes')
def _(s, n, c):
    Q = _cups(s, c)
    for g, z in Q or []:
        d = head(np.arange(0, 360, 30)); [c.near('radius of the hole', v, 1.1, .1) for y in (.6, 2.) for v in s.hit(A([*g, z - y]), d)]; O = A([*g, z - .5]) + np.r_[[(0., 0, 0)], .7 * d[::2]]; f = s.hit(O, DOWN) + .5
        c.between('depth', float(f[0]), 2.4, 3.6); c.most('unevenness of the floor', float(np.ptp(f)), .2); c.true('free above', bool((s.hit(A([*g, z + .05]) + np.r_[[(0., 0, 0)], .95 * d], UP) > 20).all()))
@t('h2', 'arms_bend')
def _(s, n, c):
    rs = np.arange(3.5, 11.01, .25); Z_ = []
    for r in rs:
        R = _arms(s, r)
        if not c.count('arms around the axis', len(R), 5): return
        Z_.append([q['z'] for q in R])
    Z_ = A(Z_); [c.near('height at 3.5', v, 18, 1) for v in Z_[0]]; i = Z_.argmin(0); [c.near('lowest height', v, 14.5, 1) for v in Z_.min(0)]; [c.between('distance of the lowest place', v, 5.75, 10.25) for v in rs[i]]
@t('h2', 'arms_thickness')
def _(s, n, c):
    T = []
    for r in np.arange(3.5, 10.01, .5):
        R = _arms(s, r)
        if not c.count('arms around the axis', len(R), 5): return
        T.append([q['thick'] for q in R])
    T = A(T).mean(1); c.near('thickness at 3.5', float(T[0]), 1.9, .22); c.most('largest growth outward', float((T - np.minimum.accumulate(T)).max()), .08); R = [r for r in s.sec(2, 22., .1) if ln(r.c) > 8]; c.count('arms at z = 22', len(R), 5) and [c.near('thickness at z = 22', circle(r.segs)[1], 1.2, .17) for r in R]
@t('h2', 'equal_arms')
def _(s, n, c):
    a = np.radians(72); M = A([[np.cos(a), -np.sin(a), 0], [np.sin(a), np.cos(a), 0], [0, 0, 1]]); D = changed(s.moved(M, (0, 0, 0)), s, .3, .3, s.lo - 1, s.hi + 1, lambda p, i: np.zeros(len(p), bool)); c.most('places unlike after a turn by 72 degrees', len(D), 3); c.count('regions at z = 22', len(s.sec(2, 22., .1)), 6)
@t('h2', 'names_stand')
def _(s, n, c):
    n.exactly(c, 'pad green-felt', 'stand brass', 'arm brass', 'cup silver'); P = n.P; r = hyp(P); n.share(c, 'below 0.5', P[:, 2] < .5, 'pad'); d = np.min([ln(P - A([*(3 * head(72. * k)[:2]), 18])) for k in range(5)], 0); n.share(c, 'stand', (P[:, 2] > 1.8) & (P[:, 2] < 29) & (r < 2.5) & (d > 2.6), 'stand')
@t('h2', 'names_arms')
def _(s, n, c):
    P = n.P; n.share(c, 'arms', (hyp(P) > 4.5) & (P[:, 2] > 10) & (P[:, 2] < 23), 'arm'); Q = _cups(s, c)
    for g, z in Q or []: n.share(c, 'cup', (hyp(P[:, :2] - g) < 2.7) & (P[:, 2] > z - 3), 'cup')


# ======== h3 hammer (mm)
D12 = np.arange(0, 360, 30)
def _wheel(r): a = np.radians(D12); return np.stack([0 * a, r * np.cos(a), r * np.sin(a)], 1)
def _claw(s, g):
    """for one claw: y of its middle at x = -62 and a function for top and bottom of its section at some x"""
    def f():
        def tb(x, y): a, b = s.runs(np.stack([x, 0 * x + y, 0 * x + 400.], 1), DOWN)[:, 0].T; return 400 - a, 400 - b
        for y in (11, 9, 13, 7.5):
            a, b = tb(A([-62.]), g * y)
            if np.isfinite(b[0]) and b[0] > 150:
                R = s.runs([(-62, 0, (a[0] + b[0]) / 2)], (0, g, 0))[0, 0]
                if np.isfinite(R).all() and R[0] > 0: y = g * float(R.mean()); return y, lambda x: tb(np.asarray(x, float), y)
        return None
    return s.keep(('claw', g), f)
def _claws(s, c): Q = [_claw(s, g) for g in (1, -1)]; return Q if c.true('two claws with a slot at x = -62', None not in Q) else []
@t('h3', 'one_piece')
def _(s, n, c): one_piece(s, c); holes(s, c, 0, 5); c.near('lowest z', s.lo[2], 0, .5); c.between('highest z', s.hi[2], 304.5, 315.5); mirror(s, c, 1, 2.5, 2)
@t('h3', 'face')
def _(s, n, c):
    x = 84 - s.hit(np.concatenate([_wheel(0)[:1], _wheel(6), _wheel(12)]) + A([84, 0, 290]), (-1, 0, 0)); [c.near('place of the face, x', v, 62, 1) for v in x]; c.most('unevenness', float(np.ptp(x)), .5)
    P = s.on(lambda p: p[:, 0] - 50); P = P[P[:, 2] > 255]; w = [float((P @ d - 290 * d[2]).max()) for d in _wheel(1)] if len(P) else [0]; [c.near('radius of the face', v, 15, .5) for v in w]; c.most('difference between directions', max(w) - min(w), .6)
@t('h3', 'neck')
def _(s, n, c): a = np.radians(D24); d = np.stack([0 * a, np.cos(a), np.sin(a)], 1); [c.between('radius at x = 36', 60 - v, 9.8, 12.2) for v in s.hit(A([36, 0, 290]) + 60 * d, -d)]
@t('h3', 'claw_bow')
def _(s, n, c):
    for y, f in _claws(s, c):
        a, b = f([-30, -38, -46, -54, -62, -64]); m = (a + b) / 2; c.between('middle at x = -30', m[0], 283.7, 294.3); c.most('middle at x = -64', m[5], 270.3); d = np.diff(m[:5]) / -8; c.least('the slope grows by', float(np.diff(d).min()), -.01); c.least('from x = -30 to -62 the slope grows by', float(d[-1] - d[0]), .1); c.least('fall', float(d[1:].min()), 0)
    c.near('smallest x', s.lo[0], -70, 3)
@t('h3', 'claw_thickness')
def _(s, n, c):
    for y, f in _claws(s, c):
        x = np.arange(-30, -63, -4.); a, b = f(x); a1, b1 = f(x - 1.5); a2, b2 = f(x + 1.5); k = (a1 + b1 - a2 - b2) / 6; h = (a - b) / np.sqrt(1 + k * k); c.between('thickness at x = -30', h[0], 15.6, 22.4); c.between('thickness at x = -62', h[-1], 5.6, 8.4); c.most('growth towards the tip', float(np.diff(h).max()), .1)
@t('h3', 'slot')
def _(s, n, c):
    Q = _claws(s, c)
    if not Q: return
    x = A([-62., -58, -54, -50, -46, -42, -38, -35]); a, b = Q[0][1](x); O = np.stack([x, 0 * x, (a + b) / 2], 1); w = s.hit(O, (0, 1, 0)) + s.hit(O, (0, -1, 0)); c.between('width at x = -62', w[0], 10.7, 14.3); c.between('width at x = -35', w[-1], 5.2, 7.8); c.most('growth towards the head', float(np.diff(w).max()), .1)
    a, b = Q[0][1]([-30.]); c.between('end of the slot, x', -95 + float(s.hit([(-95, 0, (a[0] + b[0]) / 2)], EX)[0]), -30.5, -19.5); c.true('open from top to bottom', bool(np.isinf(s.hit([(v, 0, 400) for v in (-62, -50, -35)], DOWN)).all()))
    c.between('both claws at x = -62', 80 - float(s.hit(O[:1] + A([0, 40, 0]), (0, -1, 0))[0] + s.hit(O[:1] - A([0, 40, 0]), (0, 1, 0))[0]), 27.7, 34.3)
@t('h3', 'handle')
def _(s, n, c):
    for z, a, b in ((60, 34, 25), (180, 27, 19)): R = s.sec(2, float(z), 20); c.count(f'regions at z = {z}', len(R), 1) and (c.near(f'along x at z = {z}', R[0].w[0], a, 1.5), c.near(f'along y at z = {z}', R[0].w[1], b, 1.5), c.between('share of the rectangle', R[0].area / R[0].w.prod(), .75, .82))
@t('h3', 'ends')
def _(s, n, c):
    c.least('knob along x', max((r.w[0] for z in np.arange(2, 25.1, 1) for r in s.sec(2, float(z), 20)), default=0.), 41.6); top = s.hi[2]; R = s.sec(2, top - 2.5, 5.); r = min(R, key=lambda r: ln(r.c)) if R else None
    if not c.true('an end of the handle on top', r is not None and bool(ln(r.c) < 8)): return
    c.between('end along x', r.w[0], 19.6, 26.4); c.between('end along y', r.w[1], 11.6, 18.4); m = (r.lo + r.hi) / 2; w = r.w / 2; O = [(m[0], m[1] + w[1] + 1.5, 400), (m[0], m[1] - w[1] - 1.5, 400), (m[0] + w[0] + 2, m[1], 400), (m[0] - w[0] - 2, m[1], 400)]; c.between("end above the head's top", top - (400 - float(s.hit(O, DOWN).min())), 4.6, 8.4)
@t('h3', 'names_steel')
def _(s, n, c): n.exactly(c, 'head steel', 'claw blue-steel', 'handle ash', 'grip rubber'); P = n.P; n.share(c, 'striking side', (P[:, 0] > 20) & (P[:, 2] > 260), 'head'); n.share(c, 'claws', P[:, 0] < -35, 'claw')
@t('h3', 'names_handle')
def _(s, n, c): P = n.P; z = P[:, 2]; n.share(c, 'handle from 125 to 260', (z > 125) & (z < 260) & (abs(P[:, 0]) < 20), 'handle'); n.share(c, 'end on top', (z > s.hi[2] - 2.) & (abs(P[:, 0]) < 16), 'handle'); n.share(c, 'below 105', z < 105, 'grip')


def judge(task_id, X, F, own, parts, only=None):
    names = [q['id'] for q in TASKS[task_id]['targets']]; n = None; F0 = F
    try: s = Solid(X, F, SIZE[task_id])
    except MemoryError: raise
    except Exception as e: return [dict(name=q, met=False, detail=f'no usable mesh: {e}') for q in names]
    s.skin = TASKS[task_id]['space']['detail'] / 25; out = []
    try: n = Names(s, F0, own, parts, X)
    except Exception as e: n = e
    for q in names:
        if only and q not in only: continue
        for again in range(3):
            c = Check(s.tol)
            try:
                if isinstance(n, Exception) and (q.startswith('names') or q == 'eyes'): raise n
                with np.errstate(all='ignore'): NEWCHECKS[task_id][q](s, n, c)
                met, d = c.met, c.detail(); break
            except MemoryError as e: met, d = False, f'NOT ENOUGH MEMORY on this machine, judge this mesh again: {e}'; time.sleep(10 * (again < 2))
            except Exception as e: met, d = False, f'could not be evaluated: {type(e).__name__}: {e}. ' + c.detail(); break
        out.append(dict(name=q, met=bool(met), detail=d))
    if s.notes: out[0]['detail'] += ' (' + ', '.join(dict.fromkeys(s.notes)) + ')'
    return out


assert all([q['id'] for q in x['targets']] == [k for k in NEWCHECKS[x['id']]] for x in _T)
