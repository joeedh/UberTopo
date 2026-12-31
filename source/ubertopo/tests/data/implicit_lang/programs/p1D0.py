RA, RB, L = 11, 4, 56      # arm radius at the middle and at the tip; L + RB = 60
def sdf(p):
    # fold the five sectors onto the north arm, so all arms are equal
    s = np.radians(72)
    a = np.abs(np.mod(np.arctan2(p[:,0], p[:,1]) + s/2, s) - s/2)
    r = np.hypot(p[:,0], p[:,1])
    q = np.stack([r*np.sin(a), r*np.cos(a), p[:,2]], axis=1)
    arm = cone(q, (0, 0, 0), (0, L, 0), RA, RB)
    near = cone(q, (0, 0, 0), (L*np.sin(s), L*np.cos(s), 0), RA, RB)
    arms = smooth_union(arm, near, fade(p, (0, 0, 0), 6, 26))
    dome = ellipsoid(p, 24, 24, 18)
    d = smooth_union(arms, dome, 5)
    # low knobs along the ridge of each arm
    for i in range(5):
        y = 28 + 6.5*i
        z = RA - (RA - RB)*y/L
        d = smooth_union(d, sphere(move(q, (0, y, z - 0.7)), 1.9 - 0.15*i), 0.8)
    return np.maximum(d, -p[:,2])
