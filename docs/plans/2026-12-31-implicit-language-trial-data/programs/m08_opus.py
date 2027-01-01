T = 8.4

def sdf(p):
    x, y, z = p[:, 0], p[:, 1], p[:, 2]
    # plate: outline in (y, z), thickness in x
    q = np.stack([y, z, x], axis=1)
    edge = np.maximum(box(turn(q, 'z', 0), 88, 116, 400), -1000)
    corner = np.stack([np.maximum(np.abs(y) - 32, 0), np.maximum(np.abs(z) - 46, 0)], axis=1)
    edge = np.maximum(edge, np.linalg.norm(corner, axis=1) - 12)
    ny = np.maximum(34 - np.abs(y), 0)
    nz = np.maximum(np.abs(z) - 22, 0)
    notch = np.hypot(ny, nz) - 10
    edge = smooth_cut(edge, notch, 6)
    plate = part(np.maximum(edge, np.abs(x - T/2) - T/2), 'plate', 'steel')

    # web: outline in (x, z), y from -15.8 to -4.8
    w = np.stack([x, z, y + 15.8], axis=1)
    outline = [(1, -36), (8, -36), (72, -8), (88, 2.5), (128, 2.5), (128, 46), (100, 46), (8, 50), (1, 50)]
    web = part(extrude(w, outline, 11), 'web', 'steel')

    r = np.stack([x - 128, z - 22, y], axis=1)
    ring = part(cylinder(r, 24, 41), 'ring', 'steel')
    d = smooth_union(plate, web, 4.5)
    d = smooth_union(d, ring, 4)
    d = np.maximum(d, -x)
    d = cut(d, part(cylinder(r, 17.5, 200), 'bore', 'steel'))
    h = np.stack([np.abs(y) - 32, np.abs(z) - 46, x], axis=1)
    return cut(d, part(cylinder(h, 4.5, 100), 'bolt_holes', 'steel'))
