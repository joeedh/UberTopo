# sunflower in a stand
def blade(p, x0, z0, side):
    """a leaf that arches up and hangs down"""
    y = side*p[:, 1]
    lift = 1.1*(1 - ((y - 3.8)/3.8)**2)
    q = np.stack([p[:, 0] - x0, y - 5.3, p[:, 2] - z0 - lift], axis=1)
    return np.maximum(0.7*ellipsoid(q, 2.3, 5.4, 0.68), y - 10.4)

def sdf(p):
    C = np.array([8, 0, 32])
    n = np.array([0.6, 0, 0.8])
    stand = part(cylinder(move(p, (0, 0, 1)), 7.5, 2), 'stand', 'oak')

    a = np.array([0, 0, 9])
    b = np.array([0, 0, 21.333])
    c = C - 1*n
    way = [np.array([0, 0, 1.5]), np.array([0, 0, 5])] + [a*(1 - t/16)**2 + b*2*(t/16)*(1 - t/16) + c*(t/16)**2 for t in range(17)]
    stem = part(sweep(p, way, [1.35 - 0.0275*(w[2] - 4) for w in way]), 'stem', 'green')

    low = part(blade(p, 0, 10, 1), 'leaf', 'green', 0)
    high = part(blade(p, 0.8, 18, -1), 'leaf', 'green', 1)

    q = turn(move(p, C), 'y', np.degrees(np.arctan2(0.6, 0.8)))
    disc = part(ellipsoid(q, 4.5, 4.5, 3.2), 'disc', 'brown')
    s = around(q, 12)
    r = np.hypot(s[:, 0], s[:, 1])
    w = np.stack([s[:, 0] - 7.3, s[:, 1], s[:, 2] - 0.034*r*r + 1.0], axis=1)
    petal = part(0.75*ellipsoid(w, 3.7, 1.72, 0.62), 'petal', 'yellow')
    return union(stand, stem, low, high, disc, petal)
