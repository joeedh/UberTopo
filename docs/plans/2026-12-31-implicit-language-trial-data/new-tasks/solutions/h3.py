# claw hammer
def sdf(p):
    x, y, z = p[:, 0], np.abs(p[:, 1]), p[:, 2]
    h = np.minimum(z, 240)
    a = 17 - 0.0292*(h - 60) + 6*np.exp(-((z - 12)/13)**2)
    b = 12.5 - 0.025*(h - 60) + 3.5*np.exp(-((z - 12)/13)**2)
    rod = 0.9*(np.sqrt((x/a)**2 + (y/b)**2 + 0.0001) - 1)*b
    rod = np.maximum(rod, np.maximum(-z, z - 311.5))
    grip = part(np.maximum(rod, z - 115), 'grip', 'rubber')
    handle = part(np.maximum(rod, 114.5 - z), 'handle', 'ash')

    q = np.stack([p[:, 1], z - 290, x], axis=1)
    poll = revolve(q, [(0, 0), (11, 0), (11, 38), (15, 50), (15, 62), (0, 62)])
    block = box(move(p, (-2, 0, 289.5)), 46, 30, 29, chamfer=2)
    head = part(union(poll, block), 'head', 'steel')

    u = -x - 18
    middle = 290 - 0.0104*np.maximum(u, 0)**2
    half = 11.9 - 0.161*u
    bow = 0.68*(np.abs(z - middle) - half)
    claws = np.maximum(bow, np.maximum(y - 15.3, np.maximum(-70 - x, x + 20)))
    gap = np.maximum(3.1, 3.2 + 0.113*(-x - 35))
    slot = np.maximum(y - gap, x + 26)
    claw = part(np.maximum(claws, -slot), 'claw', 'blue-steel')
    return union(grip, handle, head, claw)
