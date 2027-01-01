# another propeller: blades wound like a screw in the other sense, with soft edges, cap nearly a half ball
def sdf(p):
    q = np.stack([p[:, 1], p[:, 2], p[:, 0]], axis=1)
    hub = part(cylinder(q, 28.3, 60.6), 'hub', 'brass')
    nose = [(28.2*np.cos(np.radians(a)), 35.6 + 46.5*np.sin(np.radians(a))) for a in range(0, 73, 6)]
    cap = part(union(revolve(q, [(0, 35.6)] + nose + [(0, nose[-1][1])]), cylinder(move(q, (0, 0, 32)), 23.1, 12)), 'cap', 'steel')
    rod = cylinder(move(q, (0, 0, -65)), 15.3, 89.4)
    shaft = part(cut(rod, box(move(p, (-90, 0, 20.3)), 42, 7.6, 20)), 'shaft', 'steel')
    blades = []
    r = np.hypot(q[:, 0], q[:, 1])
    for i in range(5):
        s = turn(q, 'z', 72*i + 20)
        u = r*np.arctan2(s[:, 1], s[:, 0])
        a = np.radians(-38)
        along = u*np.cos(a) + s[:, 2]*np.sin(a)
        across = s[:, 2]*np.cos(a) - u*np.sin(a)
        half = 28.3 - 0.0067*(r - 80)**2
        d = np.hypot(np.maximum(np.abs(along) - half + 2, 0), np.maximum(np.abs(across) - 1.2, 0)) - 2
        blades.append(part(0.8*np.maximum(d, np.maximum(r - 119.6, 20 - r)), 'blade', 'bronze', i))
    return union(hub, cap, shaft, *blades)
