def polar(h, r, z):
    a = np.radians(h)
    return np.array([r*np.sin(a), r*np.cos(a), z])

def trunkbody(p):
    x = p[:, 0]
    y = p[:, 1]
    z = p[:, 2]
    th = np.arctan2(y, x)
    R = 28.6 + 0.02*(82 - z) + 12*np.exp(-np.maximum(z, -5)/18)
    groove = 0.8*np.cos(11*th + 0.035*z + 0.8*np.sin(z*0.06)) + 0.4*np.cos(19*th - 0.02*z)
    side = (np.hypot(x, y) - R - groove)*0.85
    top = 113 + 1.3*np.sin(x*0.35)*np.cos(y*0.3) + 0.8*np.sin(x*0.8 + y*0.6)
    return np.maximum(side, (z - top)*0.8)

def sdf(p):
    z = p[:, 2]
    d = part(trunkbody(p), 'trunk', 'bark')

    # splinters: heading, base radius, tip height, thickness
    spl = [(10, 21, 130, 7.5), (85, 21, 122, 6.5), (150, 20, 126, 7), (235, 21, 123, 7), (310, 20, 128, 7)]
    tips = []
    for i in range(len(spl)):
        h, r, top, w = spl[i]
        a = polar(h, r, 101)
        m = polar(h + 3, r + 0.5, 117)
        b = polar(h + 5, r + 1.5, top)
        tips.append(part(sweep(p, [a, m, b], [w, 0.65*w, 1.2]), 'splinter', 'wood', i))
    d = smooth_union(d, union(*tips), 2.5)

    # roots; root[1] is the arch that hedgehogs walk under
    heads = [15, 74, 133, 193, 252, 314]
    bends = [5, -4, 4, -5, 4, -4]
    roots = []
    for i in range(6):
        h = heads[i]
        b = bends[i]
        if i == 1:
            rs = [14, 32, 46, 60, 71, 92, 111]
            zs = [38, 34, 32.3, 32.5, 23.5, 4.3, 2]
            rad = [15.6, 12.5, 9.9, 8.8, 8.8, 6.8, 3.6]
        else:
            rs = [12, 32, 45, 60, 75, 95, 111]
            zs = [32, 17, 10, 7, 5.5, 3.8, 2]
            rad = [16.7, 14.65, 12.55, 10.45, 8.9, 6.8, 3.6]
        off = [0, 0, b*0.6, b, 0, -b*0.5, 0]
        pts = [polar(h + off[j], rs[j], zs[j]) for j in range(7)]
        roots.append(part(sweep(p, curve(pts, 6), curve(rad, 6)), 'root', 'bark', i))
    d = smooth_union(d, union(*roots), 7)

    # roof fungus
    f = cylinder(move(p, (0, -27, 94.5)), 18, 5.5, round=2)
    d = union(d, part(f, 'fungus', 'fungus'))

    # cave and entrance
    cave = ellipsoid(move(p, (0, 0, 78)), 20, 20, 25)
    hole = cylinder(turn(move(p, (0, -30, 80.28)), 'x', 90), 8.75, 60)
    d = cut(d, part(union(cave, hole), 'cave', 'heartwood'))
    return np.maximum(d, -z)
