CA, CC, CZ = 19.5, 24.0, 78.0      # cave ellipsoid
SPILL = CZ - CC + 18.75            # 13 l below this level
RE = 8.75                          # entrance radius
ZE = SPILL + RE

def smooth_path(pts):
    out, rad = [], []
    n = len(pts)
    for i in range(n - 1):
        a, b, c, d = pts[max(i-1, 0)], pts[i], pts[i+1], pts[min(i+2, n-1)]
        for t in (0.0, 0.5):
            q = 0.5*(2*b + (c-a)*t + (2*a-5*b+4*c-d)*t*t + (3*b-a-3*c+d)*t*t*t)
            out.append(q[:3])
            rad.append(q[3])
    out.append(pts[n-1][:3])
    rad.append(pts[n-1][3])
    return out, rad

def root(heading, wander, rs, zs, ra):
    pts = []
    for i in range(len(rs)):
        h = np.radians(heading + wander*np.sin(rs[i]/17.0 + heading))
        pts.append(np.array([rs[i]*np.sin(h), rs[i]*np.cos(h), zs[i], ra[i]]))
    return smooth_path(pts)

RS = [16, 33, 50, 66, 82, 98, 115]
ZS = [36, 21, 10, 5.8, 4.0, 2.8, 1.5]
RA = [14.5, 12.8, 10.9, 8.8, 7.3, 5.8, 3.5]
HEADS = [35, 153, 212, 272, 333]
PATHS = [root(HEADS[i], [4, -4, 4, -4, 4][i], RS, ZS, RA) for i in range(5)]
ARCH = root(96, 2, [14, 31, 46, 58, 70, 82, 95, 108, 119], [47, 42, 36, 30, 23.5, 14.5, 5, 2.4, 1],
            [12.5, 11, 9, 7.8, 7.2, 6.8, 6.2, 4.8, 3])

def bracket(p, heading, r, z, a, b, c):
    q = move(turn(p, 'z', -heading), (0, r, z))
    d = ellipsoid(q, a, b, c)
    d = d + 0.25*np.sin(1.6*np.sqrt(q[:,0]**2 + q[:,1]**2))
    return smooth_cut(d, q[:,2], 1.2)

def shard(p, wood, heading, w, H, lean):
    q = turn(p, 'z', -heading)
    o = [(-w, 98), (w, 98), (w*0.85, 108), (w*0.42+lean*0.5, 108+(H-108)*0.52), (lean+0.5, H), (lean-0.5, H),
         (-w*0.5+lean*0.4, 108+(H-108)*0.42), (-w*0.9, 107)]
    d = extrude(turn(move(q, (0, 36, 0)), 'x', 90), o, 26)
    k = 9.0/(H - 104)
    inner = (16.5 + (p[:,2]-104)*k - q[:,1])/np.sqrt(1 + k*k)
    return intersect(d, inner, wood)

def stump(p, flare):
    x, y, z = p[:,0], p[:,1], p[:,2]
    r = np.sqrt(x*x + y*y)
    th = np.arctan2(x, y)
    zc = np.maximum(z, 0)
    fl = np.exp(-zc/18.0)
    bark = 0.8*np.sin(17*th + 1.3*np.sin(zc/13.0)) + 0.4*np.sin(29*th - 1.7*np.sin(zc/9.0 + 1))
    bark = bark*np.clip(r/20.0, 0, 1)
    R = 30.8 - 0.022*zc + flare*fl + bark
    wood = (r - R)/np.sqrt(1.12 + (0.95*fl)**2)
    f = np.clip(r/26.0, 0, 1)**2
    ring = np.sqrt((x-3)**2 + (y-2)**2) + 0.8*np.sin(3*th)*f
    top = 112 + 0.06*y - 0.005*np.minimum(r, 32)**2 + 0.5*np.sin(1.5*ring) + f*(1.1*np.sin(5*th + 1) + 0.9*np.sin(13*th + 0.15*r))
    d = np.maximum(wood, (z - top)*0.65)

    for s in [(8, 9, 131, 2), (52, 7, 122, -2), (97, 8.5, 127, 1.5), (142, 7, 120.5, 2),
              (188, 6, 115.5, -1), (232, 8, 123.5, -2), (276, 6.5, 119.5, 1), (322, 8.5, 128, -2)]:
        d = union(d, shard(p, wood, s[0], s[1], s[2], s[3]))

    for i in range(5):
        a = np.radians(HEADS[i])
        d = smooth_union(d, sweep(p, PATHS[i][0], PATHS[i][1]), fade(p, (42*np.sin(a), 42*np.cos(a), 14), 12, 18))
    a = np.radians(96)
    d = smooth_union(d, sweep(p, ARCH[0], ARCH[1]), fade(p, (34*np.sin(a), 34*np.cos(a), 40), 9, 13))
    d = d + 0.3*np.sin(0.55*x + 0.2*z)*np.sin(0.5*y + 1)*np.sin(0.35*z + 0.2*x)

    d = smooth_union(d, bracket(p, 180, 27, 92, 21, 20, 9), 1.5)
    d = smooth_union(d, bracket(p, 236, 31, 57, 10, 10, 5), 1.2)
    d = smooth_union(d, bracket(p, 246, 31, 46, 13, 12, 6), 1.2)
    d = smooth_union(d, bracket(p, 128, 31, 62, 9, 8, 4.5), 1.2)

    d = smooth_cut(d, cylinder(turn(move(p, (0, -40, ZE)), 'x', 90), RE, 60), 1.5)
    d = cut(d, ellipsoid(move(p, (0, 0, CZ)), CA, CA, CC))
    return np.maximum(d, -z)

FLARE = 13.207100591715976

def sdf(p):
    return stump(p, FLARE)
