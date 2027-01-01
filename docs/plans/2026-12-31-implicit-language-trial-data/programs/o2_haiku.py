pts = [(0, 0, 1.5), (0, 0, 5), (0.07, 0, 10), (0.47, 0, 15), (1.48, 0, 20), (3.39, 0, 25), (5.6, 0, 28.8), (7.4, 0, 31.2)]
radii = [1.4, 1.3, 1.18, 1.05, 0.95, 0.8, 0.74, 0.7]

def h(s):
    return 0.03125*(s*s - 36.0) - 0.5

def bloom(p):
    rx = p[:, 0] - 8.0
    rz = p[:, 2] - 32.0
    a = 0.8*rx - 0.6*rz
    t = 0.6*rx + 0.8*rz
    return a, p[:, 1], t

def petal_d(p, k):
    a, b, t = bloom(p)
    ang = np.radians(30.0*k)
    c = np.cos(ang)
    sn = np.sin(ang)
    s = a*c + b*sn
    n = b*c - a*sn
    q = np.stack([s - 7.5, n, t - h(s)], axis=1)
    return 0.8*box(q, 7.0, 3.1, 1.25)

def disc_d(p):
    a, b, t = bloom(p)
    q = np.stack([a, b, t + 0.1], axis=1)
    dome = np.maximum(sphere(q, 4.3), -(t + 2.0))
    rho = np.sqrt(a*a + b*b)
    back = np.maximum(rho - 5.0, np.maximum(-(t + 2.0), t))
    return np.minimum(dome, back)

def leaf_d(p, xc, z0, sg):
    x = p[:, 0]
    y = p[:, 1]
    z = p[:, 2]
    Y = sg*y
    zc = z0 - 0.0273*Y*Y
    d = np.maximum(np.maximum(np.abs(x - xc) - 2.3, np.abs(z - zc) - 0.6), np.maximum(Y - 10.5, -1.0 - Y))
    return 0.8*d

def sdf(p):
    stand = part(cylinder(move(p, (0, 0, 1)), 7.7, 2.0), 'stand', 'oak')
    stem = part(sweep(p, curve(pts, 4), curve(radii, 4)), 'stem', 'green')
    leaves = part(union(leaf_d(p, 0.07, 10.0, 1.0), leaf_d(p, 0.79, 17.0, -1.0)), 'leaf', 'green')
    petals = [part(petal_d(p, k), 'petal', 'yellow') for k in range(12)]
    disc = part(disc_d(p), 'disc', 'brown')
    return union(stand, stem, leaves, disc, *petals)
