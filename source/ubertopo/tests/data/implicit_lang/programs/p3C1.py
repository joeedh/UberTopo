T = 8
AF = 17
def sdf(p):
    ring = cylinder(move(p, (0, 0, T/2)), 14, T)
    head = cylinder(move(p, (140, 0, T/2)), 20, T)
    handle = box(move(p, (68.5, 0, 4)), 113, 14, 6)
    d = union(ring, head, handle)
    R = AF/2/np.cos(np.pi/6)
    hexa = [(R*np.cos(np.pi/3*i), R*np.sin(np.pi/3*i)) for i in range(6)]
    hole = extrude(move(p, (0, 0, -10)), hexa, 30)
    d = cut(d, hole)
    q = turn(move(p, (140, 0, 4)), 'z', 15)
    slot = box(move(q, (24, 0, 0)), 60, AF, 30)
    return cut(d, slot)
