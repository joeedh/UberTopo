# ram's head on a board; both sides at once through |y|
def sdf(p):
    m = np.stack([p[:, 0], np.abs(p[:, 1]), p[:, 2]], axis=1)
    plate = box(move(p, (1.25, 0, 17)), 2.5, 24, 34)
    arch = cylinder(turn(move(p, (0, 0, 14)), 'y', 90), 20, 20)
    board = part(intersect(plate, arch), 'board', 'walnut')

    neck = cone(p, (1, 0, 18), (13, 0, 21), 4.6, 4.8)
    skull = sphere(move(p, (14, 0, 22)), 5.5)
    snout = cone(p, (16, 0, 21), (27, 0, 13.3), 5.2, 3)
    head = smooth_union(smooth_union(neck, skull, 1.5), snout, 1.5)
    head = part(np.maximum(head, 1.2 - p[:, 0]), 'head', 'wool')

    root = [(15.5, 2.6, 24.5)]
    turns = [15*i for i in range(1, 21)]
    way = root + [(14.5 - 8*np.sin(np.radians(w)), 4.8 + 0.0286*w, 22 + 8*np.cos(np.radians(w))) for w in turns]
    thick = [2.3] + [2 - 0.00548*(w - 60) for w in turns]
    horn = part(sweep(m, way, thick), 'horn', 'bone')

    ear = part(ellipsoid(move(m, (14.5, 9.8, 22)), 0.95, 6, 1.75), 'ear', 'skin')
    eye = part(sphere(move(m, (20, 4.0, 21)), 1.5), 'eye', 'amber')
    return np.maximum(union(board, head, horn, ear, eye), -p[:, 0])
