T = 8
AF = 17
R = AF/np.sqrt(3)
def sdf(p):
    ring = cylinder(move(p, (0, 0, T/2)), 14, T)
    head = cylinder(move(p, (140, 0, T/2)), 20, T)
    handle = box(move(p, (64, 0, 4)), 128, 14, 6)
    d = union(ring, head, handle)
    pts = [(R*np.cos(np.radians(60*i)), R*np.sin(np.radians(60*i))) for i in range(6)]
    hole = extrude(move(p, (0, 0, -10)), pts, 30)
    q = turn(move(p, (140, 0, 4)), 'z', 15)
    slot = box(move(q, (-6 + 30, 0, 0)), 60, AF, 40)
    return cut(cut(d, hole), slot)
