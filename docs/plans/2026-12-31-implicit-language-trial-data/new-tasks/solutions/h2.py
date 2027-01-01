# candlestick with five arms
def cup(q, rim):
    """a cup with a hole for a candle, its axis is the z axis of q"""
    body = revolve(q, [(0, rim - 4), (1.3, rim - 4), (2.2, rim - 2.6), (2.2, rim), (0, rim)])
    return cut(body, cylinder(move(q, (0, 0, rim)), 1.1, 6))

def sdf(p):
    pad = part(cylinder(move(p, (0, 0, 0.5)), 7.5, 1), 'pad', 'green-felt')
    side = [(7.5, 0.9), (7.5, 2), (3, 2.9), (1.4, 5), (2.5, 7), (1.3, 9), (2.3, 11.5), (1.4, 14), (1.5, 16), (2.7, 16.6), (2.7, 19.4),
            (1.3, 21), (2.2, 23), (1.1, 25), (1.9, 27), (1.1, 29), (1.2, 30.5)]
    stand = part(revolve(p, [(0, 0.9)] + side + [(0, 30.5)]), 'stand', 'brass')

    s = around(p, 5)
    way = [(2, 0, 18.3), (3.5, 0, 18), (5.4, 0, 15.6), (8, 0, 14.5), (10.7, 0, 15.6), (12.6, 0, 18.6), (13, 0, 22), (13, 0, 24.4)]
    arm = part(sweep(s, curve(way, 8), curve([1, 0.95, 0.9, 0.83, 0.76, 0.68, 0.6, 0.6], 8)), 'arm', 'brass')
    outer = part(cup(move(s, (13, 0, 0)), 28), 'cup', 'silver')
    middle = part(cup(p, 34), 'cup', 'silver')
    return union(pad, stand, arm, outer, middle)
