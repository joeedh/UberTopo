def lerp(t, xs, ys):
    for i in range(len(xs) - 1):
        if t <= xs[i+1]:
            return ys[i] + (ys[i+1]-ys[i])*(t-xs[i])/(xs[i+1]-xs[i])
    return ys[len(ys)-1]

def sdf(p):
    x = p[:, 0]
    y = np.abs(p[:, 1])
    z = p[:, 2]
    q = np.stack([x, y, z], axis=1)

    board = part(box(move(p, (1.25, 0, 17)), 2.5, 24, 34, round=0.4), 'board', 'walnut')

    # head: neck, skull and muzzle
    neckp = np.stack([x, y*1.3, z], axis=1)
    neck = sweep(neckp, [(2, 0, 17), (8, 0, 19), (13.5, 0, 22)], [6, 5.3, 5.2])/1.3
    skull = ellipsoid(move(p, (14.5, 0, 22)), 6, 5.5, 6)
    mp = np.stack([x, y*1.05, z], axis=1)
    muzzle = cone(mp, (17, 0, 21), (27.8, 0, 13.2), 5.3, 2.8)/1.05
    head = smooth_union(neck, skull, 1.5)
    head = smooth_union(head, muzzle, 1.5)
    nostril = sphere(move(q, (30.4, 1.2, 14.0)), 0.6)
    mouth = sweep(q, [(30.7, 0, 12.4), (29, 1.9, 11.7), (26.5, 2.9, 12.4)], [0.3, 0.3, 0.25])
    head = cut(head, union(nostril, mouth))
    head = np.maximum(head, 1.0 - x)
    head = part(head, 'head', 'wool')

    # horns: once around the line x = 14.5, z = 22
    angs = [0, 30, 60, 90, 180, 270, 305]
    ys = [2.6, 4.3, 6.0, 7.4, 10.3, 12.5, 13.2]
    pts = []
    rads = []
    for i in range(62):
        a = 5*i
        t = np.radians(a)
        R = lerp(a, [0, 30, 400], [5.8, 8, 8])
        pts.append((14.5 - R*np.sin(t), lerp(a, angs, ys), 22 + R*np.cos(t)))
        rads.append(2.0 - (a - 60)*1.15/210)
    horn = sweep(q, pts, rads)
    # shallow growth rings near the root, above 60 degrees left smooth
    ang = np.mod(np.degrees(np.arctan2(14.5 - x, z - 22)), 360)
    rings = np.where((ang < 55) & (z > 24), 0.12*np.abs(np.sin(np.radians(ang*18))), 0.0)
    horn = part(horn + rings, 'horn', 'bone')

    # ears: a hollowed leaf through the middle of each curl
    e = turn(move(q, (14.5, 9.5, 22)), 'y', -25)
    ear = ellipsoid(e, 0.95, 6.0, 1.9)
    hollow = ellipsoid(move(e, (1.25, 1.0, 0)), 0.75, 4.0, 1.1)
    ear = part(cut(ear, hollow), 'ear', 'skin')

    eye = part(sphere(move(q, (20, 4.35, 21.4)), 1.5), 'eye', 'amber')

    return union(board, head, horn, ear, eye)
