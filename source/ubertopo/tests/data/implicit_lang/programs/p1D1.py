REACH = 60
TIP_R = 4
ROOT_R = 11
def sdf(p):
    arms = None
    for i in range(5):
        h = np.radians(72*i)
        end = (REACH - TIP_R)*np.array([np.sin(h), np.cos(h), 0])
        arm = cone(p, (0, 0, 0), end, ROOT_R, TIP_R)
        if i == 0:
            arms = arm
        else:
            arms = union(arms, arm)
    dome = ellipsoid(p, 21, 21, 18)
    d = smooth_union(arms, dome, 6)
    return np.maximum(d, -p[:,2])
