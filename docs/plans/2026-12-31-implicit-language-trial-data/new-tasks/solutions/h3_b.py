# another hammer: claws on a round arc, slimmer head, handle from stacked ellipses
def sdf(p):
    x, y, z = p[:, 0], p[:, 1], p[:, 2]
    def_a = [(0, 20), (10, 22), (25, 21.5), (45, 17), (60, 16.6), (115, 16.3), (180, 13), (230, 11.5), (307, 10.6)]
    k = curve([h for h, a in def_a], 4)
    w = curve([a for h, a in def_a], 4)
    outline = [(0, 0)] + [(a, h) for a, h in zip(w, k)] + [(0, 307)]
    q = np.stack([x, y*1.39, z], axis=1)
    rod = 0.72*revolve(q, outline)
    grip = part(np.maximum(rod, z - 113), 'grip', 'rubber')
    handle = part(np.maximum(rod, 112 - z), 'handle', 'ash')
    s = turn(move(p, (0, 0, 290)), 'y', 90)
    face = union(cylinder(move(s, (0, 0, 54)), 14.6, 15, chamfer=0.6), cylinder(move(s, (0, 0, 30)), 10.3, 50))
    cheek = intersect(box(move(p, (-3, 0, 289)), 44, 26, 25), cylinder(turn(move(p, (-3, 0, 289)), 'x', 90), 22.3, 60))
    head = part(smooth_union(face, cheek, 2), 'head', 'steel')
    # the bow: an arc of radius 62 around (-14, 228), thinner towards the tip
    dx, dz = x + 14, z - 228
    r = np.hypot(dx, dz)
    a = np.arctan2(-dx, dz)
    bow = np.abs(r - 62) - np.maximum(11.2 - 9.4*a, 1)
    claws = np.maximum(0.9*bow, np.maximum(np.abs(y) - 16.6, np.maximum(-68.5 - x, x + 15)))
    gap = 3.5 + 0.113*np.maximum(-x - 35, 0)
    slot = np.maximum(np.abs(y) - gap, x + 28.5)
    wide = np.maximum(claws, np.abs(y) - 13 - 0.08*np.maximum(-x - 20, 0))
    claw = part(np.maximum(wide, -slot), 'claw', 'blue-steel')
    claw = np.maximum(claw, -dz)
    return union(grip, handle, head, claw)
