# A crab on eight legs with a sea snail on its back, looking towards +x; the right claw holds a pearl (not modeled).
# Centimeters; the ground is z = 0 and left is +y.
lift = 2.0           # how far the body is raised; feet and claws stay
hip_z = 3.9 + lift   # heights of the legs' joints
knee_z = 6.3 + lift
foot_z = 0.38
hip_radius = 0.75    # radii of the legs there
knee_radius = 0.6
foot_radius = 0.38
claw_z = 4.2         # height of the claws
pearl = (13.6, -3.6, 4.2)
pearl_radius = 1.9
pearl_gap = 0.13     # air between the pearl and the finger and thumb
snail_size = 1.025   # sets the snail's volume: 66 cubic centimeters outside the crab

def around_pearl(start, end, r0, r1, n):
    # a limb that follows the pearl at its height; angles counterclockwise from +x
    points = []
    radii = []
    for i in range(n + 1):
        a = np.radians(start + (end - start)*i/n)
        r = r0 + (r1 - r0)*i/n
        gap = pearl_gap + 0.2*max(0, -np.cos(a))    # more air in front of the palm
        R = pearl_radius + gap + r
        points.append((pearl[0] + R*np.cos(a), pearl[1] + R*np.sin(a), pearl[2]))
        radii.append(r)
    return points, radii

def snail_shell(p, size):
    # a tube that winds up around an axis leaning back, and shrinks by the same factor each turn
    foot = np.array([-3.2, 0, 8.6])
    u = np.array([-0.5, 0, 0.8660254])     # the axis
    e1 = np.array([0.8660254, 0, 0.5])
    e2 = np.array([0, 1.0, 0])
    H = 4.0*size
    R = 1.9*size
    points = []
    radii = []
    n = 45
    for i in range(n + 1):
        turns = 3.6*i/n
        s = 1.7**(-turns)
        a = np.radians(-30 - 360*turns)
        points.append(foot + H*(1 - s)*u + R*s*(np.cos(a)*e1 + np.sin(a)*e2))
        radii.append(1.5*size*s)
    whorls = sweep(p, points, radii)
    core = cone(p, foot - 1.5*u, foot + 0.85*H*u, 1.9*size, 0.3*size)    # fills the middle, down into the back
    return union(whorls, core)

def sdf(p):
    # the body
    shell = ellipsoid(move(p, (0, 0, 4 + lift)), 5.2, 6.6, 2.3)
    d = shell
    shell_front = ellipsoid(move(p, (2.6, 0, 4 + lift)), 3.4, 5.2, 1.8)
    d = union(d, smooth_union(shell_front, shell, 0.8))
    belly = ellipsoid(move(p, (-0.6, 0, 3 + lift)), 4.2, 4.8, 1.5)
    d = union(d, smooth_union(belly, union(shell, shell_front), 0.6))

    # the sea snail
    d = union(d, smooth_union(snail_shell(p, snail_size), shell, 0.4))

    for side in (1, -1):    # left, right
        # the eyes
        eye = cone(p, (5.2, 1.5*side, 4.6 + lift), (6, 1.8*side, 6.1 + lift), 0.4, 0.5)
        d = union(d, smooth_union(eye, shell_front, 0.3))

        # the legs, from front to back
        legs = [((2.9, 5.2), (3.8, 9.3), (5.2, 12.2)),
                ((1, 5.2), (1.1, 9.3), (1.2, 13.4)),
                ((-0.9, 5.2), (-1.6, 9.3), (-3.2, 13)),
                ((-2.8, 4.85), (-4.3, 8.8), (-7.2, 11))]    # x and y of hip, knee and foot
        uppers = []
        for hip, knee, foot in legs:
            hip = (hip[0], hip[1]*side, hip_z)
            knee = (knee[0], knee[1]*side, knee_z)
            foot = (foot[0], foot[1]*side, foot_z)
            leg_upper = cone(p, hip, knee, hip_radius, knee_radius)
            leg_lower = cone(p, knee, foot, knee_radius, foot_radius)
            d = union(d, smooth_union(leg_upper, shell, 0.4), leg_lower)
            uppers.append(leg_upper)

        # the arms with their claws: the left one closed, the right one around the pearl
        if side == 1:
            wrist = (9.6, 5.6, claw_z)
            palm_at = (10.8, 4.5, claw_z)
            palm_turn = -35
            finger_points = [(11.6, 4.7, claw_z), (13.6, 4.4, claw_z), (14.9, 3.2, claw_z)]
            finger_radii = [0.72, 0.55, 0.38]
            thumb_points = [(11.4, 3.4, claw_z), (12.9, 2.9, claw_z), (14.4, 2.6, claw_z)]
            thumb_radii = [0.65, 0.52, 0.36]
        else:
            wrist = (8.8, -6.05, claw_z)
            palm_at = (9.62, -5.1, claw_z)
            palm_turn = 30
            finger_points, finger_radii = around_pearl(-155, -38, 0.72, 0.38, 12)
            thumb_points, thumb_radii = around_pearl(195, 40, 0.65, 0.36, 14)
        # the shoulder rises with the body, elbow and wrist stay
        arm = sweep(p, [(4, 4.4*side, 3.9 + lift), (7.6, 7.2*side, 4.4), wrist], [0.95, 0.85, 0.75])
        d = union(d, smooth_union(arm, union(shell, shell_front, uppers[0]), 0.5))
        palm = ellipsoid(turn(move(p, palm_at), 'z', palm_turn), 2.1, 1.45, 1.25)
        d = union(d, smooth_union(palm, arm, 0.4))
        finger = sweep(p, finger_points, finger_radii)
        d = union(d, smooth_union(finger, palm, 0.2))
        thumb = sweep(p, thumb_points, thumb_radii)
        d = union(d, smooth_union(thumb, union(palm, finger), 0.2))

    # flat at the ground
    ground = box(move(p, (0, 0, -5)), 60, 60, 10)
    return cut(d, ground)
