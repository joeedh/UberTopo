def sdf(p):
    x = p[:, 0]
    y = p[:, 1]
    z = p[:, 2]
    ya = np.abs(y)

    # head: a tube along x at height 290, from x=-25 to the striking face at x=62
    hp = [(-25, 0, 290), (0, 0, 290), (20, 0, 290), (36, 0, 290), (50, 0, 290), (62, 0, 290)]
    hr = [12, 12.5, 12, 11, 13.5, 15]
    body = sweep(p, curve(hp, 6), curve(hr, 6))
    body = np.maximum(body, x - 62)
    body = np.maximum(body, -25 - x)
    head = part(body, 'head', 'steel')

    # claws: bow-shaped plates, x from -70 to -25, mirrored in y
    c = 0.0173
    s = x + 30
    fz = 289 - c*s*s
    slope = -2*c*s
    t = 19 + 0.375*s
    dperp = (z - fz)/np.sqrt(1 + slope*slope)
    slab = np.abs(dperp) - t/2
    yi = 3.25 + 0.111*(-35 - x)
    claw = np.maximum(slab, yi - ya)
    claw = np.maximum(claw, ya - 15)
    claw = np.maximum(claw, -70 - x)
    claw = np.maximum(claw, x + 25)
    claw = part(claw, 'claw', 'blue-steel')

    # handle: elliptical section, tapering upward
    a = np.where(z < 180, 17 - 0.02917*(z - 60), 13.5 - 0.0155*(z - 180))
    b = np.where(z < 180, 12.5 - 0.025*(z - 60), 9.5 - 0.0116*(z - 180))
    de = (np.hypot(x/a, y/b) - 1)*0.8*np.minimum(a, b)

    hd = np.maximum(de, 115 - z)
    hd = np.maximum(hd, z - 310)
    handle = part(hd, 'handle', 'ash')

    gd = np.maximum(de, z - 115)
    gd = np.maximum(gd, -z)
    knob = ellipsoid(move(p, (0, 0, 12)), 21, 16, 12)
    grip = part(union(gd, knob), 'grip', 'rubber')

    return union(head, claw, handle, grip)
