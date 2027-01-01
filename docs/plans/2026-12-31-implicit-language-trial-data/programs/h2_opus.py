def bez(a, b, c, d, n):
    out = []
    for i in range(n):
        t = i/n
        u = 1 - t
        out.append([u**3*a[k] + 3*u*u*t*b[k] + 3*u*t*t*c[k] + t**3*d[k] for k in range(2)])
    return out

LOW = (8, 14.5)
END = (13, 24.3)
path = bez((0.5, 20.2), (3, 20.2), (5, 14.5), LOW, 14) + bez(LOW, (11, 14.5), (13, 17.5), END, 16) + [[13, 24.3]]
run = [0.0]
for i in range(1, len(path)):
    run.append(run[i-1] + float(np.hypot(path[i][0] - path[i-1][0], path[i][1] - path[i-1][1])))
# radius falls linearly along the limb
radii = [1.04 - 0.0235*s for s in run]
limb = [(a[0], 0, a[1]) for a in path]

body = [(0, 0), (7.5, 0), (7.5, 1.8), (7.1, 2.1), (5.2, 2.25), (3.6, 2.5), (2.6, 2.9), (1.9, 3.5),
        (1.4, 4.5), (1.4, 4.9), (2.7, 5.6), (1.4, 6.3),
        (1.1, 7.4), (1.2, 8.1), (2.4, 8.7), (1.2, 9.3),
        (1.05, 10.4), (1.2, 11.5), (2.3, 12.1), (1.2, 12.7),
        (1.1, 13.5), (1.2, 14.1), (2.2, 14.7), (1.2, 15.3), (1.2, 15.9),
        (2.1, 16.7), (2.6, 17.1), (2.6, 21.3), (2.1, 21.7), (1.2, 22.3),
        (1.1, 23.1), (1.2, 23.7), (2.4, 24.3), (1.2, 24.9),
        (1.0, 26.0), (1.1, 26.9), (2.2, 27.5), (1.1, 28.1),
        (1.0, 28.9), (1.3, 30.0), (1.3, 30.4), (0, 30.4)]

side = curve([(1.5, -3.8), (1.95, -3.2), (1.8, -2.0), (1.85, -1.0), (2.2, -0.3)], 6)
cupline = [(0, -3.8)] + side + [(2.2, 0), (1.1, 0), (1.1, -3), (0, -3)]

def sdf(p):
    z = p[:, 2]
    d = revolve(p, body)
    pad = part(np.where(z < 1.0, d, 50.0), 'pad', 'green-felt')
    stand = part(np.where(z < 1.0, 50.0, d), 'stand', 'brass')
    parts = [pad, stand, part(revolve(move(p, (0, 0, 34)), cupline), 'cup', 'silver')]
    for i in range(5):
        q = turn(p, 'z', 72*i)
        parts.append(part(sweep(q, limb, radii), 'arm', 'brass'))
        parts.append(part(revolve(move(q, (13, 0, 28)), cupline), 'cup', 'silver'))
    return union(*parts)
