TOP = 30
TIP = 26

def radius(z):
    if z < 0:
        return 5.8 + 0.574*z
    if z < 11.5:
        return 5.8 + 4.2*np.sin(pi/2*z/11.5)
    if z < 23:
        return 7.25 + 2.75*np.cos(pi*(z - 11.5)/11.5)
    return 4.5 + 2.1*(1 - np.cos(pi/2*(z - 23)/7))

def smooth_max(a, b, k):
    return -smooth_union(-a, -b, k)

def sdf(p):
    z = p[:, 2]
    # endless turned form: reaches past the foot and the mouth, then cut flat
    levels = [-6 + 0.5*i for i in range(83)]
    form = revolve(p, [(0, -6)] + [(radius(h), h) for h in levels] + [(0, 35)])

    # shallow throwing rings on the outside
    rings = 0.05*np.cos(2*pi*(z - 11.5)/1.3)*np.clip((z - 2)/2, 0, 1)*np.clip((28.5 - z)/2, 0, 1)
    outer = smooth_max(form - rings, -z, 0.3)
    outer = smooth_max(outer, z - TOP, 0.35)
    foot = part(outer + np.clip(0.05*(z - 1.5), 0, 0.02), 'foot', 'dark-clay')
    jug = part(outer + np.clip(0.05*(1.5 - z), 0, 0.02), 'jug', 'terracotta')
    body = union(foot, jug)

    path = curve([(7, 0, 8.8), (9.5, 0, 10), (11.7, 0, 11.8), (13.7, 0, 14.8), (14.9, 0, 18.5), (15.8, 0, 22), (16.9, 0, 26), (18.2, 0, 30)], 8)
    tube = sweep(p, path, curve([2.9, 2.6, 2.35, 2.0, 1.72, 1.5, 1.35, 1.25], 8))
    spout = part(smooth_max(tube, z - TIP, 0.2), 'spout', 'blue-glaze')

    bend = curve([(-3.9, 0, 23.8), (-6.8, 0, 25.3), (-10, 0, 26), (-12.8, 0, 24.7), (-14.1, 0, 21.5), (-14.1, 0, 18), (-13.2, 0, 15), (-11.5, 0, 12), (-9, 0, 9.6)], 8)
    handle = part(sweep(p, bend, curve([1.65, 1.6, 1.55, 1.45, 1.35, 1.1, 0.88, 0.82, 0.8], 8)), 'handle', 'blue-glaze')

    d = smooth_union(body, spout, 1.0)
    d = smooth_union(d, handle, 0.7)

    cavity = part(smooth_max(form + 0.95, 1.6 - z, 0.8), 'jug', 'terracotta')
    channel = part(sweep(p, path, curve([2.0, 1.8, 1.55, 1.25, 1.05, 0.92, 0.85, 0.85], 8)), 'spout', 'blue-glaze')
    return cut(cut(d, cavity), channel)
