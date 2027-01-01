def half(q):
    parts = []
    parts.append(ellipsoid(move(q, (0.67, 0.10, 1.40)), 0.05, 0.025, 0.02))
    parts.append(sweep(q, [(0.70, 0.05, 1.36), (0.72, 0.10, 1.56)], [0.03, 0.03]))
    parts.append(sweep(q, [(0.74, 0.10, 1.58), (0.72, 0.26, 1.60), (0.70, 0.41, 1.57)], [0.026, 0.026, 0.026]))
    for yk in [0.10, 0.18, 0.26, 0.34, 0.41]:
        parts.append(sweep(q, [(0.72, yk, 1.58), (0.70, yk + 0.02, 2.10)], [0.025, 0.025]))
    for x in [-0.40, 0.44]:
        parts.append(sweep(q, [(x, 0.15, 0.04), (x, 0.06, 0.80)], [0.032, 0.032]))
        parts.append(ellipsoid(move(q, (x, 0.15, 0.04)), 0.05, 0.035, 0.04))
    return union(*parts)

def sdf(p):
    b1 = ellipsoid(move(p, (0, 0, 0.855)), 0.30, 0.14, 0.22)
    b2 = ellipsoid(move(p, (0.30, 0, 0.86)), 0.24, 0.19, 0.27)
    b3 = ellipsoid(move(p, (-0.45, 0, 0.86)), 0.22, 0.18, 0.25)
    body = smooth_union(smooth_union(b1, b2, 0.04), b3, 0.04)
    neck = sweep(p, [(0.34, 0, 0.98), (0.50, 0, 1.16), (0.64, 0, 1.30)], [0.12, 0.095, 0.08])
    head = sweep(p, [(0.70, 0, 1.34), (0.86, 0, 1.40), (0.98, 0, 1.42)], [0.075, 0.055, 0.04])
    tail = sweep(p, [(-0.62, 0, 0.95), (-0.70, 0, 0.88)], [0.035, 0.025])
    d = union(body, neck, head, tail)
    return union(d, half(p), half(mirror(p, 'y')))
