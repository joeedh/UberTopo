def pol(th, r, z):
    a = np.radians(th)
    return (r*np.cos(a), r*np.sin(a), z)

def limb(p, pts, radii):
    return sweep(p, curve(pts, 3), curve(radii, 3))

# angle from east, heights of the main limb, side of the long fork, heights of the fork, heights of the twig
MAINS = [
 (14,  (3.15, 3.75, 4.2, 4.9, 5.5),   1, (4.25, 4.9, 5.4), (4.5, 4.75, 5.0)),
 (65,  (3.0, 3.6, 4.1, 5.0, 5.9),     1, (4.0, 4.5, 4.9),  0),
 (115, (3.2, 3.9, 4.4, 5.1, 5.6),     1, (4.5, 5.2, 5.7),  0),
 (166, (3.05, 3.6, 4.05, 4.9, 5.8),  -1, (4.1, 4.7, 5.1),  (4.4, 4.7, 5.0)),
 (217, (3.0, 3.4, 3.7, 4.0, 4.5),     1, (3.8, 4.3, 4.8),  0),
 (270, (3.1, 3.55, 3.95, 4.8, 5.6),   1, (3.9, 4.6, 5.1),  0),
 (323, (3.0, 3.4, 3.7, 4.0, 4.5),    -1, (3.8, 4.4, 4.9),  0),
]

def crown(p):
    out = []
    for i, m in enumerate(MAINS):
        th, z, s, za, zb = m
        a, b = pol(th, 1.2, z[1]), pol(th + 2*s, 2.0, z[2])
        out.append(part(limb(p, [pol(th, 0.2, z[0]), a, b, pol(th - s, 3.2, z[3]), pol(th + s, 4.4, z[4])],
                        [0.145, 0.125, 0.11, 0.098, 0.088]), 'main', 'bark', i))
        out.append(part(limb(p, [a, pol(th + 14*s, 2.0, za[0]), pol(th + 18*s, 3.0, za[1]), pol(th + 17*s, 3.75, za[2])],
                        [0.1, 0.095, 0.09, 0.087]), 'fork', 'bark', i))
        if zb != 0:
            out.append(part(limb(p, [b, pol(th - 15*s, 2.9, zb[0]), pol(th - 18*s, 3.6, zb[1]), pol(th - 17*s, 4.3, zb[2])],
                        [0.097, 0.093, 0.09, 0.087]), 'twig', 'bark', i))
    return out

def tops(p):
    c, e = (0, 0.08, 4.8), (0.05, 0.05, 5.9)
    R = [0.1, 0.095, 0.09, 0.087]
    return [part(limb(p, [c, pol(40, 1.0, 5.6), pol(38, 2.0, 6.2), pol(40, 2.9, 6.6)], R), 'top', 'bark', 0),
            part(limb(p, [c, pol(139, 1.0, 5.4), pol(142, 2.0, 6.1), pol(140, 2.9, 6.4)], R), 'top', 'bark', 1),
            part(limb(p, [e, pol(247, 0.9, 6.5), pol(251, 2.0, 6.8), pol(249, 2.8, 7.0)], R), 'top', 'bark', 2)]

def roots(p):
    out = []
    for i in range(6):
        t = 60*i + 20
        out.append(cone(p, pol(t, 0.4, 0.35), pol(t, 0.76, 0.02), 0.14, 0.1))
    return union(*out)

def sdf(p):
    stem = revolve(p, [(0, 0), (0.655, 0), (0.645, 0.05), (0.55, 0.2), (0.49, 0.5), (0.465, 0.9), (0.458, 1.3), (0.40, 2.0), (0.34, 2.7), (0, 2.7)])
    stem = part(smooth_union(stem, roots(p), fade(p, (0, 0, 0), 0.08, 0.95)), 'trunk', 'bark')
    lead = part(limb(p, [(0, 0, 2.6), (0.05, 0.05, 3.6), (0, 0.08, 4.8), (0.05, 0.05, 5.9), (0, 0, 6.8), (0.05, 0, 7.6)],
                [0.335, 0.2, 0.135, 0.115, 0.095, 0.088]), 'leader', 'bark')
    stem = union(stem, lead)
    d = smooth_union(stem, union(*crown(p)), fade(p, (0, 0, 3.1), 0.1, 0.6))
    d = union(d, *tops(p))
    return np.maximum(d, -p[:, 2])
