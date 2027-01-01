# another jug: belly higher, wall of changing thickness, joints rounded, spout and handle near other ends of their ranges
def sdf(p):
    z = p[:, 2]
    hs = [0, 1, 2, 7, 13.3, 18, 21.2, 25, 29.3]
    rs = [6.5, 6.6, 6, 8.4, 10.25, 7.2, 4.3, 5, 6.85]
    side = [(r, h) for r, h in zip(curve(rs, 7), curve(hs, 7))]
    body = revolve(p, [(0, 0)] + side + [(0, 29.3)])
    ih = [1.9, 2.1, 3.5, 7.5, 13.2, 17.7, 21, 25, 29.3, 31]
    ir = [0, 3.5, 5.4, 7.35, 9.3, 6.4, 3.4, 4.15, 6, 6.4]
    hollow = revolve(p, [(r, h) for r, h in zip(curve(ir, 7), curve(ih, 7))] + [(0, 31)])

    way = curve([(8.6, 0, 6.5), (11.5, 0, 7.6), (15, 0, 11.5), (17, 0, 18), (17.7, 0, 25.2)], 8)
    spout = part(sweep(p, way, curve([2.9, 2.65, 2.1, 1.5, 1.34], 8)), 'spout', 'blue-glaze')
    bore = curve([(7, 0, 6.2), (11.5, 0, 7.6), (15, 0, 11.5), (17, 0, 18), (17.7, 0, 25.2), (17.9, 0, 28)], 8)
    channel = sweep(p, bore, curve([1.9, 1.8, 1.3, 0.75, 0.64, 0.64], 8))

    grip = curve([(-4, 0, 21.8), (-8.5, 0, 23.9), (-13.4, 0, 23), (-15.6, 0, 19), (-15.3, 0, 15), (-13, 0, 11.6), (-9, 0, 10.4)], 8)
    handle = part(sweep(p, grip, curve([1.7, 1.6, 1.5, 1.25, 0.8, 0.78, 0.78], 8)), 'handle', 'blue-glaze')

    jug = part(body, 'jug', 'terracotta')
    d = smooth_union(jug, spout, 0.7)
    d = smooth_union(d, handle, 0.5)
    d = cut(cut(d, hollow), channel)
    foot = part(intersect(body + 0.0, z - 1.5, 0.6 - z), 'foot', 'dark-clay')
    sole = part(np.maximum(body - 0.02, z - 1.5), 'foot', 'dark-clay')
    return union(d, cut(sole, hollow - 0.3), foot)
