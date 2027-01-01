# clay jug
def sdf(p):
    z = p[:, 2]
    hs = [0, 1.5, 6, 12, 18, 22.5, 27, 31, 34]
    rs = [5.6, 6.2, 8.8, 10, 7.3, 4.5, 5.5, 6.6, 7]
    side = [(r, h) for r, h in zip(curve(rs, 8), curve(hs, 8))]
    body = revolve(p, [(0, 0)] + side + [(0, 34)])
    foot = part(intersect(body, z - 1.5, -(body + 0.6)), 'foot', 'dark-clay')
    jug = part(union(np.maximum(body, 1.4 - z), body + 0.4), 'jug', 'terracotta')

    way = curve([(8, 0, 9), (11.5, 0, 10.6), (14.4, 0, 15), (16, 0, 21.5), (17.4, 0, 26.5)], 8)
    spout = part(sweep(p, way, curve([2.6, 2.35, 1.95, 1.5, 1.4], 8)), 'spout', 'blue-glaze')
    bore = curve([(7, 0, 8.6), (11.5, 0, 10.6), (14.4, 0, 15), (16, 0, 21.5), (17.4, 0, 26.5), (18.3, 0, 29.5)], 8)
    channel = sweep(p, bore, curve([1.5, 1.45, 1.15, 0.8, 0.75, 0.75], 8))

    grip = curve([(-4.2, 0, 23.2), (-9, 0, 25.4), (-13.4, 0, 24), (-15.3, 0, 20), (-15, 0, 15.5), (-12.6, 0, 11.6), (-9, 0, 9.6)], 8)
    handle = part(sweep(p, grip, curve([1.6, 1.55, 1.45, 1.3, 0.9, 0.8, 0.8], 8)), 'handle', 'blue-glaze')

    d = union(foot, jug, spout, handle)
    d = cut(d, body + 1.1)
    d = cut(d, channel)
    return np.maximum(d, z - 30)
