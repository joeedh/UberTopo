def sdf(p):
    arms = None
    ds = []
    for i in range(5):
        h = np.radians(72*i)
        ds.append(cone(p, (0, 0, 0), (56*np.sin(h), 56*np.cos(h), 0), 11, 4))
    arms = union(ds[0], ds[1], ds[2], ds[3], ds[4])
    dome = ellipsoid(p, 24, 24, 18)
    d = smooth_union(arms, dome, 6)
    return np.maximum(d, -p[:,2])
