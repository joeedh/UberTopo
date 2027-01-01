R = 4.5          # channel radius
W = 4.5          # wall
K = 6            # rounding of the pocket walls

P = [(-42,-22,40), (-22,-21,40), (0,-23.5,40), (22,-21,40), (42,-22,40)]
T = [(-42,23,40), (42,23,40)]
P_in = [(-58,-22,28), (-42,-22,40)]
T_in = [(58,23,28), (42,23,40)]
X = [(0,48,12), (0,0,12), (0,0,19)]
BOLTS = [(-20,-34), (20,-34), (-20,36), (20,36), (-57,0), (57,0)]
A = [(-42,-22), (42,-22)]
B = [(-42,23), (42,23)]

def chain(p, pts):
    out = []
    for i in range(len(pts)-1):
        out.append(cone(p, pts[i], pts[i+1], R, R))
    return union(*out)

def up_seg(p, a, b):
    # distance to a level segment and everything above it
    x = p[:,0]
    y = p[:,1]
    z = p[:,2]
    ax = b[0]-a[0]
    ay = b[1]-a[1]
    t = np.clip(((x-a[0])*ax + (y-a[1])*ay)/(ax*ax+ay*ay), 0, 1)
    h = np.hypot(x-a[0]-t*ax, y-a[1]-t*ay)
    return np.hypot(h, np.maximum(a[2]-z, 0))

def up_point(p, a):
    h = np.hypot(p[:,0]-a[0], p[:,1]-a[1])
    return np.hypot(h, np.maximum(a[2]-p[:,2], 0))

def keep(p):
    # where the metal stays; everything else inside the footprint is pocket
    x = p[:,0]
    y = p[:,1]
    z = p[:,2]
    items = []
    for i in range(4):
        items.append(up_seg(p, P[i], P[i+1]) - R - W)
    items.append(up_seg(p, T[0], T[1]) - R - W)
    for s in [P_in, T_in]:
        a = np.array(s[0])
        b = np.array(s[1])
        pts = [up_point(p, a + (b-a)*(i/14)) for i in range(15)]
        items.append(union(*pts) - R - W)
    items.append(up_seg(p, X[0], X[1]) - R - W)
    items.append(np.hypot(np.maximum(np.hypot(x,y)-14, 0), np.maximum(18-z, 0)) - W)
    for c in A + B:
        items.append(np.hypot(np.maximum(np.hypot(x-c[0],y-c[1])-8, 0), np.maximum(46-z, 0)) - W)
    for s in [(-1,-22), (1,23)]:
        radial = np.maximum(np.hypot(y-s[1], np.maximum(28-z, 0)) - 8, 0)
        items.append(np.hypot(radial, np.maximum(55 - s[0]*x, 0)) - W)
    for c in BOLTS:
        items.append(np.hypot(x-c[0], y-c[1]) - 12)
    d = items[0]
    for i in range(1, len(items)):
        d = smooth_union(d, items[i], K)
    return d

def sdf(p):
    z = p[:,2]
    block = box(move(p, (0,0,28)), 130, 90, 56, chamfer=1)

    valve = cylinder(move(p, (0,0,43)), 14, 50)
    bolts = union(*[cylinder(move(p, (c[0],c[1],28)), 4, 80) for c in BOLTS])
    tops = union(*[cylinder(move(p, (c[0],c[1],56)), 8, 20) for c in A+B])
    west = cylinder(turn(move(p, (-65,-22,28)), 'y', 90), 8, 20)
    east = cylinder(turn(move(p, (65,23,28)), 'y', 90), 8, 20)

    sysP = union(chain(p, P), chain(p, P_in), cone(p, (-42,-22,40), (-42,-22,47), R, R), cone(p, (42,-22,40), (42,-22,47), R, R))
    sysT = union(chain(p, T), chain(p, T_in), cone(p, (-42,23,40), (-42,23,47), R, R), cone(p, (42,23,40), (42,23,47), R, R))
    sysX = chain(p, X)

    pocket = np.maximum(-keep(p), box(p, 119, 79, 400))
    pocket = np.maximum(pocket, z - 51)

    d = part(block, 'block', 'steel')
    voids = union(part(union(valve, bolts, tops), 'openings', 'steel'),
                  part(union(west, sysP), 'P', 'red'),
                  part(union(east, sysT), 'T', 'blue'),
                  part(sysX, 'X', 'green'),
                  part(pocket, 'pocket', 'dark'))
    return np.maximum(cut(d, voids), -z)
