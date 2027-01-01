# another ram: pointed shield, longer neck, horn farther out at the end, drooping ears
def one_side(p, g):
    way, thick = [(16, g*2.4, 25)], [2]
    for i in range(20):
        w = 8 + 14.6*i
        R = 7.3 + 1.4*w/270
        way.append((14.5 - R*np.sin(np.radians(w)), g*(4.6 + 0.0257*w + 0.9*np.sin(np.radians(w*0.6))), 22 + R*np.cos(np.radians(w))))
        thick.append(2.1 - 0.0049*w)
    horn = part(sweep(p, way, thick), 'horn', 'bone')
    ear = part(smooth_union(cone(p, (14.5, g*4, 22.5), (14.8, g*9, 22.5), 0.9, 1.15), cone(p, (14.8, g*9, 22.5), (15, g*13.6, 21), 1.15, 0.75), 0.5), 'ear', 'skin')
    eye = part(sphere(move(p, (21.5, g*3.9, 20)), 1.4), 'eye', 'amber')
    return [horn, ear, eye]

def sdf(p):
    outline = curve([(0, 0), (5, 1.8), (10, 8), (11.4, 18), (11.6, 27), (10.5, 32.7)], 5)
    shield = outline + [(0, 32.7)] + [(-y, z) for y, z in outline[:0:-1]]
    q = np.stack([p[:, 1], p[:, 2], p[:, 0]], axis=1)
    board = part(extrude(q, shield, 2.9), 'board', 'walnut')
    neck = sweep(p, curve([(7, 0, 15), (10, 0, 18), (14, 0, 21)], 5), curve([4.6, 4.6, 5.2], 5))
    skull = ellipsoid(move(p, (15, 0, 22)), 5.5, 5, 5)
    snout = sweep(p, [(17, 0, 21), (24, 0, 16), (28.5, 0, 12)], [5, 3.6, 2.6])
    head = part(smooth_union(smooth_union(neck, skull, 2), snout, 2), 'head', 'wool')
    return union(board, np.maximum(head, 2 - p[:, 0]), *one_side(p, 1), *one_side(p, -1))
