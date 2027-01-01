# ship propeller; q has the shaft's axis as its z axis
def sdf(p):
    q = np.stack([p[:, 1], p[:, 2], p[:, 0]], axis=1)
    hub = part(revolve(q, [(0, -30), (28, -30), (28, 30), (22, 30), (22, 33), (0, 33)]), 'hub', 'brass')
    nose = [(r, h) for r, h in zip(curve([28, 27.2, 24.5, 18.5, 8], 6), curve([36, 46, 58, 70, 80], 6))]
    cap = part(revolve(q, [(0, 32), (22, 32), (22, 36)] + nose + [(0, 80)]), 'cap', 'steel')
    rod = cylinder(move(q, (0, 0, -65)), 15, 90)
    key = box(move(p, (-87.5, 0, 20)), 45, 8, 20)
    shaft = part(cut(rod, key), 'shaft', 'steel')

    s = turn(around(q, 5), 'x', 35)
    half = curve([(18, 14), (38, 17.5), (60, 27), (80, 31), (100, 28), (113, 18), (121, 5)], 6)
    outline = half + [(x, -y) for x, y in half[::-1]]
    flat = extrude(move(s, (0, 0, -3.6)), outline, 7.2)
    blade = part(np.maximum(flat, np.hypot(q[:, 0], q[:, 1]) - 120), 'blade', 'bronze')
    return union(hub, cap, shaft, blade)
