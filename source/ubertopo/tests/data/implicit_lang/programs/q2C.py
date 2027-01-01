
def curve(pts, n):
    # smooth curve through the points
    out = []
    m = len(pts)
    for i in range(m - 1):
        a = pts[max(i-1, 0)]
        b = pts[i]
        c = pts[i+1]
        e = pts[min(i+2, m-1)]
        for j in range(n):
            t = j / n
            q = []
            for k in range(2):
                q.append(0.5*(2*b[k] + (c[k]-a[k])*t + (2*a[k]-5*b[k]+4*c[k]-e[k])*t*t + (3*b[k]-a[k]-3*c[k]+e[k])*t*t*t))
            out.append((q[0], q[1]))
    out.append(pts[m-1])
    return out

def revolve(r, z, pts):
    return extrude(np.stack([r, z, 0*r + 5], axis=1), pts, 10)

def bowl(r, z, a, c, A, C, zc, zr, lip):
    N = 24
    pts = [(-0.3, zc - C)]
    for i in range(N + 1):
        t = np.pi/2*i/N
        if zc - C*np.cos(t) < zr - 0.08:
            pts.append((A*np.sin(t), zc - C*np.cos(t)))
    pts.append((A + lip*0.5, zr - 0.070))
    pts.append((A + lip, zr - 0.060))
    pts.append((A + lip, zr - 0.007))
    pts.append((A + lip - 0.007, zr))
    pts.append((a + 0.010, zr))
    pts.append((a + 0.003, zr - 0.008))
    for i in range(N + 1):
        t = np.pi/2*(N - i)/N
        pts.append((a*np.sin(t), zc - c*np.cos(t)))
    pts.append((-0.3, zc - c))
    return revolve(r, z, pts)

def lobes(r, z, th, n, amp, am, cm, zc, r0, ztop):
    e = np.hypot(r/am, (z - zc)/cm)
    mask = np.clip((e - 1)/0.04, 0, 1)*np.clip((ztop - z)/0.05, 0, 1)*np.clip((r - r0)/0.12, 0, 1)
    return amp*np.abs(np.cos(n*th/2))*mask

def sdf(p):
    x = p[:,0]
    y = p[:,1]
    z = p[:,2]
    r = np.hypot(x, y)
    th = np.arctan2(y, x)

    # basin
    RB = 1.02
    basin = revolve(r, z, [(-0.3, 0), (1.17, 0), (1.17, 0.065), (1.155, 0.08), (1.13, 0.10), (1.13, 0.315),
        (1.145, 0.325), (1.155, 0.345), (1.17, 0.352), (1.17, 0.388), (1.158, 0.40), (RB+0.012, 0.40), (RB, 0.388),
        (RB, 0.21), (RB-0.012, 0.175), (RB-0.035, 0.15), (RB-0.07, 0.14), (-0.3, 0.14)])
    q = np.pi/4
    b = np.mod(th, q) - q/2
    panel = np.stack([r - 1.14, b*1.13, z - 0.21], axis=1)
    basin = cut(basin, box(panel, 0.05, 0.52, 0.15, round=0.01))
    basin = union(basin, ellipsoid(move(panel, (-0.03, 0, 0)), 0.035, 0.15, 0.05))

    # piers
    a = np.mod(th + q/2, q) - q/2
    s = np.stack([r*np.cos(a), r*np.sin(a), z], axis=1)
    pier = box(move(s, (1.15, 0, 0.20)), 0.20, 0.20, 0.40)
    pier = cut(pier, box(move(s, (1.25, 0, 0.21)), 0.024, 0.12, 0.20))
    pier = union(pier, box(move(s, (1.16, 0, 0.04)), 0.22, 0.24, 0.08, chamfer=0.01))
    pier = union(pier, box(move(s, (1.16, 0, 0.405)), 0.23, 0.24, 0.05, chamfer=0.01))
    pier = union(pier, cylinder(move(s, (1.16, 0, 0.44)), 0.05, 0.04))
    pier = union(pier, sphere(move(s, (1.16, 0, 0.505)), 0.068))
    pier = np.maximum(pier, -z)
    d = union(basin, pier)

    # lower column
    low = [(-0.3, 0.10), (0.27, 0.10), (0.27, 0.19), (0.255, 0.205)]
    for v in curve([(0.235, 0.21), (0.25, 0.235), (0.235, 0.265), (0.18, 0.285), (0.15, 0.33), (0.17, 0.42), (0.19, 0.50),
                    (0.175, 0.60), (0.14, 0.69), (0.125, 0.75)], 4):
        low.append(v)
    for v in curve([(0.155, 0.76), (0.165, 0.775), (0.155, 0.79), (0.15, 0.80), (0.18, 0.835), (0.25, 0.865), (0.29, 0.90)], 3):
        low.append(v)
    low.append((-0.3, 0.90))
    m1 = np.clip((z - 0.31)/0.06, 0, 1)*np.clip((0.73 - z)/0.06, 0, 1)
    column = revolve(r, z, low) + 0.012*m1*(1 - np.abs(np.sin(6*th)))
    d = smooth_union(d, column, 0.012)

    # middle bowl
    ZM = 1.20
    AM = 0.64
    mid = bowl(r, z, AM, 0.278, AM + 0.062, 0.345, ZM, 1.24, 0.020)
    mid = mid - lobes(r, z, th, 32, 0.014, AM + 0.031, 0.3125, ZM, 0.27, 1.165)
    u = np.maximum(np.abs(x), np.abs(y))
    w = np.minimum(np.abs(x), np.abs(y))
    sp = np.stack([u, z, w + 0.108], axis=1)
    spout = extrude(sp, [(0.665, 1.09), (0.70, 1.108), (0.765, 1.108), (0.785, 1.090), (0.84, 1.090), (0.85, 1.10),
                         (0.85, 1.22), (0.84, 1.232), (0.80, 1.238), (0.665, 1.238)], 0.216)
    mid = smooth_union(mid, spout, 0.01)
    ch = np.stack([u, z, w + 0.05], axis=1)
    mid = cut(mid, extrude(ch, [(0.55, 1.18), (0.67, 1.18), (0.95, 1.17), (0.95, 1.4), (0.55, 1.4)], 0.10))

    # upper column
    up = [(-0.3, 0.89), (0.18, 0.89), (0.18, 0.965), (0.165, 0.98)]
    for v in curve([(0.15, 0.985), (0.12, 1.005), (0.095, 1.06), (0.085, 1.15), (0.095, 1.27), (0.115, 1.38), (0.105, 1.46), (0.075, 1.545)], 4):
        up.append(v)
    for v in curve([(0.10, 1.555), (0.108, 1.568), (0.10, 1.58), (0.105, 1.595), (0.15, 1.62), (0.18, 1.64)], 3):
        up.append(v)
    up.append((-0.3, 1.64))
    m2 = np.clip((z - 1.03)/0.05, 0, 1)*np.clip((1.53 - z)/0.05, 0, 1)
    upper = revolve(r, z, up) + 0.008*m2*(1 - np.abs(np.sin(5*th)))
    mid = smooth_union(mid, upper, 0.012)
    d = smooth_union(d, mid, 0.02)

    # top bowl
    ZT = 1.85
    AT = 0.305
    top = bowl(r, z, AT, 0.181, AT + 0.060, 0.245, ZT, 1.875, 0.018)
    top = top - lobes(r, z, th, 20, 0.012, AT + 0.030, 0.213, ZT, 0.14, 1.80)
    d = smooth_union(d, top, 0.012)

    # finial
    fin = [(-0.3, 1.63), (0.10, 1.63), (0.10, 1.69)]
    for v in curve([(0.085, 1.70), (0.055, 1.74), (0.045, 1.82), (0.05, 1.90), (0.075, 1.94)], 4):
        fin.append(v)
    for v in [(0.095, 1.945), (0.10, 1.955), (0.095, 1.968), (0.07, 1.975)]:
        fin.append(v)
    for v in curve([(0.055, 1.985), (0.085, 2.03), (0.105, 2.09), (0.098, 2.15), (0.07, 2.21), (0.038, 2.26), (0.018, 2.30), (0.008, 2.32)], 4):
        fin.append(v)
    fin.append((-0.3, 2.32))
    m3 = np.clip((z - 1.99)/0.06, 0, 1)*np.clip((2.28 - z)/0.12, 0, 1)
    finial = revolve(r, z, fin) + 0.012*m3*(1 - np.abs(np.cos(4*th + 7*z)))
    d = smooth_union(d, finial, 0.01)
    return 0.85*d
