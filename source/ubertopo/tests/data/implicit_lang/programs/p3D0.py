AF = 17
def sdf(p):
    ring = cylinder(move(p, (0, 0, 4)), 14, 8)
    head = cylinder(move(p, (140, 0, 4)), 20, 8)
    handle = box(move(p, (68, 0, 4)), 114, 14, 6)
    d = union(ring, head, handle)
    R = AF/np.sqrt(3)
    hexa = [(R*np.cos(np.radians(60*i)), R*np.sin(np.radians(60*i))) for i in range(6)]
    d = cut(d, extrude(move(p, (0, 0, -10)), hexa, 30))
    q = turn(move(p, (140, 0, 4)), 'z', 15)
    slot = box(move(q, (-6 + 30, 0, 0)), 60, AF, 30)
    return cut(d, slot)
