# another candlestick: four round-edged discs on a plain rod, slimmer foot, arms made in a loop
def cup(q, rim):
    body = revolve(q, [(0, rim - 3.6), (1, rim - 3.6), (2, rim - 2.5), (2.4, rim), (0, rim)])
    return cut(body, cylinder(move(q, (0, 0, rim)), 1.13, 5.2))

def sdf(p):
    pad = part(cylinder(move(p, (0, 0, 0.5)), 7.3, 1), 'pad', 'green-felt')
    foot = revolve(p, [(0, 1), (7.3, 1), (7.3, 1.7), (4, 2.3), (1.6, 2.9), (1.2, 4), (1.2, 30.9), (0, 30.9)])
    discs = [cylinder(move(p, (0, 0, h)), r, t, chamfer=0.25) for h, r, t in [(8, 2.1, 1.2), (13, 2.3, 1.5), (18.2, 2.9, 3), (25, 1.95, 1)]]
    stand = part(union(foot, *discs), 'stand', 'brass')
    parts = [pad, stand, part(cup(p, 33.8), 'cup', 'silver', 5)]
    for i in range(5):
        s = turn(p, 'z', 72*i)
        way = curve([(1.5, 0, 19.4), (3.5, 0, 18.6), (6, 0, 16), (9, 0, 15.1), (11.6, 0, 16.6), (12.9, 0, 20), (13.1, 0, 23), (13.1, 0, 24.4)], 7)
        parts.append(part(sweep(s, way, curve([1.02, 1, 0.9, 0.8, 0.72, 0.68, 0.64, 0.6], 7)), 'arm', 'brass', i))
        parts.append(part(cup(move(s, (13.1, 0, 0)), 27.8), 'cup', 'silver', i))
    return union(*parts)
