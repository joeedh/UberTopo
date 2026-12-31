REACH = 60
TIP = 4
def sdf(p):
    arms = []
    for i in range(5):
        h = np.radians(72*i)
        end = ((REACH - TIP)*np.sin(h), (REACH - TIP)*np.cos(h), 0)
        arms.append(cone(p, (0, 0, 0), end, 11.5, TIP))
    star = union(arms[0], arms[1], arms[2], arms[3], arms[4])
    dome = ellipsoid(p, 23, 23, 18)
    d = smooth_union(dome, star, 6)
    return np.maximum(d, -p[:,2])
