ZS = 1.24

def sdf(p):
    x = p[:, 0]
    y = p[:, 1]
    z = p[:, 2]

    # basin: stone cup, water to z = 0.385 (hollow r < 0.90, z 0.06..0.385)
    basin = part(revolve(p, [(0, 0), (0.98, 0), (0.98, 0.385), (0.90, 0.385), (0.90, 0.06), (0, 0.06), (0, 0)]), 'basin', 'stone')

    # eight piers around the basin wall
    piers = []
    for k in range(8):
        a = k*np.pi/4
        c = np.cos(a)
        sa = np.sin(a)
        s = x*c + y*sa
        t = -x*sa + y*c
        q = np.stack([s - 1.01, t, z - 0.1925], axis=1)
        piers.append(box(q, 0.22, 0.16, 0.385))
    piers_u = union(*piers)

    # middle bowl: rim 1.29, hollow r < 0.50 from z 0.96, water to 1.24
    mid = revolve(p, [(0, 0.85), (0.58, 0.85), (0.58, 1.29), (0.50, 1.29), (0.50, 0.96), (0, 0.96), (0, 0.85)])
    for dx, dy in [(1, 0), (0, 1), (-1, 0), (0, -1)]:
        s = x*dx + y*dy
        t = -x*dy + y*dx
        notch = box(np.stack([s - 0.55, t, z - 1.49], axis=1), 0.20, 0.12, 0.5)
        mid = cut(mid, notch)
    for dx, dy in [(1, 0), (0, 1), (-1, 0), (0, -1)]:
        s = x*dx + y*dy
        t = -x*dy + y*dx
        spout = box(np.stack([s - 0.60, t, z - 1.19], axis=1), 0.24, 0.12, 0.10)
        mid = union(mid, spout)
    mid = part(mid, 'middle_bowl', 'stone')

    # top bowl: rim 1.586, floor 1.44, hollow annulus r 0.05..0.30
    top = part(revolve(p, [(0, 1.36), (0.38, 1.36), (0.38, 1.586), (0.30, 1.586), (0.30, 1.44), (0, 1.44), (0, 1.36)]), 'top_bowl', 'stone')

    # central column, stem and finial
    column = cylinder(move(p, (0, 0, 0.75)), 0.15, 1.38)
    stem = cylinder(move(p, (0, 0, 1.76)), 0.05, 0.64)
    finial = ellipsoid(move(p, (0, 0, 2.16)), 0.10, 0.10, 0.14)

    return union(basin, piers_u, column, mid, top, stem, finial)
