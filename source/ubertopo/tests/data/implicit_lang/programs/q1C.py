CAVE_R = 19.5
CAVE_BOTTOM = 54.0
CAVE_H = 44.0
SILL = 67.65          # 13 liters below this level
HOLE_R = 8.7
HOLE_Z = SILL + HOLE_R

def polar(r, heading, z):
    h = np.radians(heading)
    return np.array([r*np.sin(h), r*np.cos(h), z])

def root(p, heading, spec):
    # spec: (distance, heading offset, z, radius), smoothed as a Catmull-Rom curve
    c = [np.array([s[0], heading + s[1], s[2], s[3]]) for s in spec]
    n = len(c)
    pts = []
    rad = []
    for i in range(n - 1):
        a = c[max(i-1, 0)]
        b = c[i]
        e = c[i+1]
        f = c[min(i+2, n-1)]
        for j in range(5):
            t = j/5
            v = 0.5*(2*b + (e - a)*t + (2*a - 5*b + 4*e - f)*t**2 + (3*b - a - 3*e + f)*t**3)
            pts.append(polar(v[0], v[1], v[2]))
            rad.append(float(v[3]))
    v = c[n-1]
    pts.append(polar(v[0], v[1], v[2]))
    rad.append(float(v[3]))
    return sweep(p, pts, rad)

def bark(p):
    x, y, z = p[:,0], p[:,1], p[:,2]
    rho = np.hypot(x, y)
    th = np.arctan2(y, x) + 0.10*np.sin(z/17) + 0.002*z
    zz = np.maximum(z, 0)
    fl = 15*np.exp(-zz/16)
    R = 28 + (100 - zz)*0.05 + fl
    g = 0.75*np.sin(9*th + 0.6) + 0.55*np.sin(16*th + 2 + 0.6*np.sin(z/9)) + 0.35*np.sin(27*th + 1)
    g = g*np.clip(rho/22, 0, 1)**2
    slope = 0.05 + fl/16
    return (rho - R - g)/np.sqrt(1.25 + slope**2)

def splinter(p, heading, tip, width, lean):
    # a flat blade standing in the rim of the trunk
    h = np.radians(heading)
    x, y, z = p[:,0], p[:,1], p[:,2]
    r = x*np.sin(h) + y*np.cos(h)
    t = x*np.cos(h) - y*np.sin(h)
    f = 5.5/width
    q = np.stack([r, (t - lean*(z - 105)/20)*f, z], axis=1)
    return cone(q, (21.5, 0, 101), (23.5, 0, tip - 0.6), 6.2, 0.6)

def bracket(p, heading, dist, z, r, h, droop):
    c = polar(dist, heading, z)
    q = move(p, c)
    rho2 = q[:,0]**2 + q[:,1]**2
    a = np.arctan2(q[:,1], q[:,0])
    s = 1 + 0.03*np.sin(5*a + z)*np.clip(rho2/(r*r), 0, 1)
    zz = q[:,2] + droop*np.minimum(rho2, 1.5*r*r)
    w = np.stack([q[:,0]*s, q[:,1]*s, zz], axis=1)
    return cylinder(w, r, h, round=0.42*h)*0.9

def sdf(p):
    x, y, z = p[:,0], p[:,1], p[:,2]
    b = bark(p)
    # jagged break: a hollow in the middle, a ragged rim
    rho = np.hypot(x, y)
    th = np.arctan2(y, x)
    rim = np.clip((rho - 6)/20, 0, 1)**2
    H = 107.6 + 0.7*np.sin(0.41*x + 0.9*np.sin(0.3*y))*np.sin(0.37*y + 1) + rim*(3.2 + 2.2*np.sin(5*th + 0.8) + 1.6*np.sin(11*th + 2) + 0.9*np.sin(19*th))
    d = np.maximum(b, (z - H)*0.65)
    s = splinter(p, 25, 131, 14, 3)
    for a in [(56, 115, 8, 1), (92, 124.5, 11, -3), (150, 120.5, 9, 2), (200, 114.5, 9, 2), (228, 128, 13, -3), (262, 114.5, 8, -1), (297, 122.5, 10, 3), (345, 115, 9, -2)]:
        s = np.minimum(s, splinter(p, a[0], a[1], a[2], a[3]))
    s = np.maximum(s, b)
    d = smooth_union(d, s, 1.5)

    # callus around the entrance
    d = smooth_union(d, ellipsoid(move(p, (0, -23, HOLE_Z - 1)), 14, 8, 15), 4)

    # roots lying on the ground
    for a in [(20, 1, 1.0), (78, -1, 0.95), (197, 1, 1.0), (252, -1, 1.05), (312, 1, 0.95)]:
        w = a[1]
        k = a[2]
        r = root(p, a[0], [(20, 0, 46, 9*k), (31, 0, 27, 11*k), (44, 2*w, 11, 11.3*k), (59, 5*w, 5, 9.8*k),
                           (76, 2*w, 4, 7.9*k), (95, -4*w, 3, 6*k), (113, 0, 1, 3)])
        d = smooth_union(d, r, 11)
    # the arch
    r = root(p, 132, [(18, 0, 46, 10), (34, 0, 43, 9.5), (48, 1, 39.5, 8.5), (62, 3, 32.5, 7.8), (74, 4, 20, 7.4),
                      (84, 3, 7.5, 7.2), (96, -1, 3, 6), (113, -4, 1, 3)])
    d = smooth_union(d, r, 10)

    # fungi
    d = smooth_union(d, bracket(p, 180, 28.5, 92.3, 20, 6, 0.008), 2.5)
    d = smooth_union(d, bracket(p, 283, 30, 62, 12, 4.5, 0.012), 2)
    d = smooth_union(d, bracket(p, 268, 31, 53, 9, 4, 0.015), 2)
    d = smooth_union(d, bracket(p, 70, 30, 67, 10, 4.2, 0.012), 2)

    # cave and entrance
    cave = cylinder(move(p, (0, 0, CAVE_BOTTOM + CAVE_H/2)), CAVE_R, CAVE_H, round=12)
    hole = cylinder(turn(move(p, (0, -30, HOLE_Z)), 'x', 90), HOLE_R, 36)
    d = smooth_cut(d, np.minimum(cave, hole), 2)
    return np.maximum(d, -z)
