# another sunflower: round arc for the stem, pointed petals in a loop, the upper leaf on the side of +y
def leaf(p, a, b, c, d, i):
    way = curve([a, b, c, d], 8)
    wide = curve([0.7, 2, 1.7, 0.6], 8)
    flat = []
    for k in range(len(way) - 1):
        u, v = way[k], way[k + 1]
        m = (u + v)/2
        e = (v - u)/np.linalg.norm(v - u)
        q = p - m
        along = q @ e
        up = np.cross(np.array([1, 0, 0]), e)
        side = np.hypot(np.maximum(np.abs(q[:, 0]) - wide[k] + 0.5, 0), q @ up) - 0.5
        flat.append(np.maximum(side, np.abs(along) - 0.5*np.linalg.norm(v - u) - 0.1))
    return part(union(*flat), 'leaf', 'green', i)

def sdf(p):
    C = np.array([8, 0, 32])
    n = np.array([0.6, 0, 0.8])
    stand = part(revolve(p, [(0, 0), (7.3, 0), (7.3, 1.2), (6.9, 1.7), (0, 1.7)]), 'stand', 'oak')
    # an arc of radius 24 between the z axis and the bloom's axis
    t = 24/3
    knee = np.array([0, 0, 32 - 8/0.6*0.8])
    start = knee - np.array([0, 0, t])
    way = [np.array([0, 0, 1.6])] + [start + np.array([24*(1 - np.cos(w)), 0, 24*np.sin(w)]) for w in np.radians(np.array([0, 7, 14, 21, 28, 36.87]))] + [C - 1.5*n]
    stem = part(sweep(p, way, [1.45 - 0.029*(w[2] - 4) for w in way]), 'stem', 'green')
    la = leaf(p, np.array([0, -0.5, 7.5]), np.array([0, -4, 11.2]), np.array([0, -7.5, 11.4]), np.array([0, -11.3, 8.9]), 0)
    lb = leaf(p, np.array([0.4, 0.5, 16.5]), np.array([0.6, 4, 19.4]), np.array([0.6, 7, 19.2]), np.array([0.6, 9.3, 16.8]), 1)

    q = turn(move(p, C), 'y', np.degrees(np.arctan2(0.6, 0.8)))
    disc = part(smooth_union(cylinder(move(q, (0, 0, -0.4)), 4.8, 1.6, round=0.6), ellipsoid(q, 3.4, 3.4, 2.4), 0.6), 'disc', 'brown')
    petals = []
    for i in range(12):
        s = turn(q, 'z', 30*i + 9)
        r = np.hypot(s[:, 0], s[:, 1])
        w = np.stack([s[:, 0], s[:, 1], s[:, 2] - 0.42*np.maximum(r - 5, 0) + 0.5], axis=1)
        half = curve([(3, 0.6), (6, 1.35), (8.5, 1.45), (10, 1), (11.2, 0.1)], 4)
        edge = extrude(move(w, (0, 0, -0.5)), half + [(x, -y) for x, y in half[::-1]], 1.0)
        petals.append(part(0.85*edge, 'petal', 'yellow', i))
    return union(stand, stem, la, lb, disc, *petals)
