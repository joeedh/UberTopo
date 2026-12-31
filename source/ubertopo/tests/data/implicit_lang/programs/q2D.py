
def depth(V, a, n, rc):
    # depth of a hollow z = D*(r/a)^n that holds V around a stem of radius rc
    k = a**2/2 - a**2/(n+2) - rc**2/2 + rc**(n+2)/((n+2)*a**n)
    return V/(2*np.pi*k)

# basin
BA, BN, BZ = 1.10, 6, 0.10
BD = depth(0.8055, BA, BN, 0.21)
BL = BZ + BD
# middle bowl
MA, MN, MZ = 0.74, 2.5, 0.94
MD = depth(0.200, MA, MN, 0.10)
ML = MZ + MD
MR = ML + 0.05
# top bowl
TA, TN, TZ = 0.38, 2.5, 1.66
TD = depth(0.040, TA, TN, 0.06)
TL = TZ + TD

def inner(a, n, D, z0, r1, N):
    return [(r1*i/N, z0 + D*(r1*i/N/a)**n) for i in range(N+1)]

def offset(a, n, D, z0, r0, r1, N, t):
    out = []
    for i in range(N+1):
        r = r0 + (r1-r0)*i/N
        s = n*D/a*(r/a)**(n-1)
        q = np.sqrt(1+s*s)
        out.append((r + t*s/q, z0 + D*(r/a)**n - t/q))
    return out

def ease(out, r0, z0, r1, z1, N):
    for i in range(N+1):
        t = i/N
        out.append((r0 + (r1-r0)*(1-np.cos(np.pi*t))/2, z0 + (z1-z0)*t))

def bead(out, r, z0, z1, b):
    for i in range(9):
        t = np.pi*i/8
        out.append((r + b*np.sin(t), (z0+z1)/2 - (z1-z0)/2*np.cos(t)))

def revolve(p, outline):
    r = np.hypot(p[:,0], p[:,1])
    return extrude(np.stack([r, p[:,2], 0*r + 4], axis=1), outline, 8)

def fold(p, count):
    r = np.hypot(p[:,0], p[:,1])
    s = 2*np.pi/count
    a = np.mod(np.arctan2(p[:,1], p[:,0]) + s/2, s) - s/2
    return np.stack([r*np.cos(a), r*np.sin(a), p[:,2]], axis=1)

def flute(p, count, rc, rad, z0, z1):
    q = fold(p, count)
    dz = q[:,2] - np.clip(q[:,2], z0, z1)
    return np.sqrt((q[:,0]-rc)**2 + q[:,1]**2 + dz**2) - rad

def lobes(p, count):
    return np.abs(np.cos(count/2*np.arctan2(p[:,1], p[:,0])))

def bowl(p, a, n, D, z0, r1, rim, t, lip, g0, g1, count, amp):
    o = offset(a, n, D, z0, 0, r1, 28, t)
    o.append((r1 + 0.02, rim))
    o.append((0, rim))
    d = revolve(p, o)
    # moulded lip, 0.066 deep
    b = rim - 0.066
    d = union(d, revolve(p, [(r1-0.03, b), (lip-0.008, b), (lip-0.002, b+0.003), (lip, b+0.009),
                             (lip, rim-0.009), (lip-0.002, rim-0.003), (lip-0.008, rim), (r1-0.03, rim)]))
    z = offset(a, n, D, z0, g0, g1, 14, t-0.012)
    y = offset(a, n, D, z0, g0, g1, 14, t-0.03)
    for i in range(15):
        z.append(y[14-i])
    g = (revolve(p, z) - 0.004 - (amp+0.008)*lobes(p, count))*0.75
    return union(d, g)

def hollow(p, a, n, D, z0, r1):
    o = inner(a, n, D, z0, r1, 28)
    o.append((r1, 2.7))
    o.append((0, 2.7))
    return revolve(p, o)

def sdf(p):
    # basin
    o = [(0,0),(1.16,0),(1.16,0.05),(1.15,0.06),(1.125,0.068),(1.108,0.085),(1.10,0.105),(1.10,0.15),
         (1.108,0.19),(1.122,0.23),(1.138,0.265),(1.145,0.30),(1.16,0.312),(1.185,0.32),(1.20,0.332),(1.205,0.345),
         (1.205,BL-0.018),(1.20,BL-0.006),(1.188,BL)]
    c = inner(BA, BN, BD, BZ, BA, 40)
    for i in range(41):
        o.append(c[40-i])
    d = revolve(p, o)
    d = cut(d, flute(p, 40, 1.147, 0.05, 0.16, 0.245))
    # piers, their backs bedded in the wall
    q = fold(p, 8)
    d = union(d, box(move(q, (1.2025, 0, 0.21)), 0.145, 0.17, 0.42, chamfer=0.006))
    d = union(d, box(move(q, (1.15, 0, 0.155)), 0.18, 0.17, 0.31))
    d = union(d, box(move(q, (1.1725, 0, 0.04)), 0.225, 0.22, 0.08, chamfer=0.012))
    d = union(d, box(move(q, (1.20, 0, 0.415)), 0.17, 0.22, 0.05, chamfer=0.012))
    d = union(d, cylinder(move(q, (1.20, 0, 0.445)), 0.04, 0.05))
    d = union(d, sphere(move(q, (1.20, 0, 0.51)), 0.062))
    # raised panel on each pier's face
    d = cut(d, box(move(q, (1.28, 0, 0.23)), 0.026, 0.10, 0.22) )
    d = union(d, box(move(q, (1.262, 0, 0.23)), 0.026, 0.06, 0.18, chamfer=0.006))

    # middle bowl with four spouts
    r1 = MA*((MD+0.05)/MD)**(1/MN)
    m = bowl(p, MA, MN, MD, MZ, r1, MR, 0.065, 0.885, 0.31, 0.72, 32, 0.018)
    s = fold(p, 4)
    sp = box(move(s, (0.8325, 0, ML-0.01)), 0.265, 0.22, 0.12, round=0.02)
    sp = smooth_union(sp, cone(s, (0.60, 0, ML-0.115), (0.89, 0, ML-0.045), 0.035, 0.050), 0.03)
    m = union(m, sp)
    m = cut(m, hollow(p, MA, MN, MD, MZ, r1))
    m = cut(m, box(move(s, (0.90, 0, ML+0.15)), 0.7, 0.10, 0.30))
    d = union(d, m)

    # top bowl
    t = bowl(p, TA, TN, TD, TZ, TA, TL, 0.06, 0.45, 0.20, 0.335, 24, 0.012)
    t = cut(t, hollow(p, TA, TN, TD, TZ, TA))
    d = union(d, t)

    # column
    k = [(0,0.05),(0.27,0.05),(0.27,0.145),(0.262,0.157),(0.24,0.165),(0.21,0.18),(0.21,0.43)]
    bead(k, 0.21, 0.435, 0.475, 0.018)
    ease(k, 0.205, 0.478, 0.165, 0.502, 6)
    bead(k, 0.165, 0.505, 0.535, 0.013)
    ease(k, 0.16, 0.538, 0.145, 0.56, 5)
    k.append((0.135, 0.755))
    bead(k, 0.137, 0.76, 0.785, 0.013)
    for i in range(11):
        w = i/10
        k.append((0.137 + 0.133*(1-np.sqrt(1-0.98*w*w)), 0.79 + 0.085*w))
    k.append((0.265, 0.90))
    k.append((0.10, 0.905))
    k.append((0.10, 1.185))
    bead(k, 0.10, 1.19, 1.225, 0.02)
    ease(k, 0.09, 1.23, 0.128, 1.32, 8)
    ease(k, 0.128, 1.325, 0.065, 1.50, 12)
    bead(k, 0.068, 1.505, 1.53, 0.016)
    for i in range(11):
        w = i/10
        k.append((0.066 + 0.124*(1-np.sqrt(1-0.98*w*w)), 1.535 + 0.085*w))
    k.append((0.18, 1.635))
    k.append((0.06, 1.64))
    k.append((0.06, 1.855))
    bead(k, 0.06, 1.86, 1.89, 0.022)
    ease(k, 0.058, 1.893, 0.042, 1.925, 6)
    k.append((0.042, 2.24))
    k.append((0, 2.24))
    col = revolve(p, k)
    col = cut(col, flute(p, 12, 0.150, 0.024, 0.60, 0.715))
    d = union(d, col)

    # finial: a lobed bud and a ball
    f = [(0,1.93),(0.042,1.93)]
    ease(f, 0.045, 1.932, 0.115, 2.03, 10)
    ease(f, 0.115, 2.035, 0.030, 2.235, 14)
    f.append((0, 2.235))
    g = 1 + 0.16*(1 - lobes(p, 10))
    fp = np.stack([p[:,0]*g, p[:,1]*g, p[:,2]], axis=1)
    d = union(d, revolve(fp, f)*0.7)
    d = union(d, sphere(move(p, (0,0,2.272)), 0.045))
    return d
