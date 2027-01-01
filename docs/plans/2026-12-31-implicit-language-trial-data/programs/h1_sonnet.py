SL = 35
T = 7.5

def sdf(p):
    x = p[:, 0]
    y = p[:, 1]
    z = p[:, 2]
    ax = np.stack([y, z, x], axis=1)          # revolve axis = world x

    hub = part(cylinder(move(ax, (0, 0, 0)), 28, 60), 'hub', 'brass')
    neck = part(cylinder(move(ax, (0, 0, 33)), 22.25, 6.4), 'hub', 'brass')

    prof = [(0, 36)]
    for i in range(25):
        t = i/24
        prof.append((28 - 2*t - 18*t**2.585, 36 + 44*t))
    prof.append((0, 80))
    cap = part(revolve(ax, prof), 'cap', 'steel')

    shaft = cylinder(move(ax, (0, 0, -69.5)), 15, 81)    # x from -110 to -29
    shaft = part(shaft, 'shaft', 'steel')
    slot = part(box(move(p, (-90, 0, 20)), 50, 8, 20), 'shaft', 'steel')   # x -115..-65, floor z = 10
    shaft = cut(shaft, slot)

    right = curve([(16, 20), (17, 28), (18, 38), (24, 52), (29.5, 68), (31.5, 82), (30.5, 95), (26.5, 107), (19, 115.5), (10, 119.2), (0, 120)], 6)
    left = [(-right[len(right) - 2 - i][0], right[len(right) - 2 - i][1]) for i in range(len(right) - 1)]
    outline = right + left

    c = np.cos(np.radians(SL))
    sn = np.sin(np.radians(SL))
    blades = []
    for k in range(5):
        q = turn(p, 'x', 72*k)
        r = np.hypot(q[:, 1], q[:, 2])
        a = r*np.arctan2(q[:, 1], q[:, 2])
        s = q[:, 0]*sn + a*c
        t = q[:, 0]*c - a*sn
        flat = extrude(np.stack([s, r, 50 + 0*r], axis=1), outline, 100)
        d = np.hypot(np.maximum(flat + T/2, 0), t) - T/2
        blades.append(0.8*d)
    blade = part(union(*blades), 'blade', 'bronze')

    return union(hub, neck, cap, shaft, blade)
