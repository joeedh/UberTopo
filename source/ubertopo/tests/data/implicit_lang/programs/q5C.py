# A crab on eight legs with two claws and a sea snail on its back, looking towards +x.
# Centimeters; the ground is z = 0 and left is +y.
# The left claw is closed, the right one holds a pearl (not modeled).
lift = 2.0           # how far the crab has raised its body
hip_z = 3.9 + lift   # heights of the legs' joints
knee_z = 6.3 + lift
foot_z = 0.38
hip_radius = 0.75    # radii of the legs there
knee_radius = 0.6
foot_radius = 0.38
claw_z = 4.2         # height of the claws, which stay when the body rises

pearl = (13.6, -3.6, 4.2)
pearl_radius = 1.9

snail_base = (-2.4, 0, 8.65)   # middle of the snail's first full whorl
snail_lean = 13                # degrees that its tip leans back
snail_size = 0.97              # scales the whorls sideways
snail_height = 4.3             # from that whorl to where the spiral would end in a point
snail_start = -0.4             # turns; what is before 0 sinks into the crab's back
snail_end = 3.3
whorl_ratio = 0.62             # size of each whorl compared with the one below

def around_pearl(p, start, end, r_start, r_end, air_start, air_end):
    # a tapered limb that bends around the pearl, in the plane of its center.
    # start, end: angles in degrees, counterclockwise from +x. The air falls to air_end after 40 % of the way.
    points = []
    radii = []
    n = 14
    for i in range(n + 1):
        t = i/n
        r = r_start + (r_end - r_start)*t
        air = air_end + (air_start - air_end)*max(0, 1 - t/0.4)
        a = np.radians(start + (end - start)*t)
        reach = pearl_radius + air + r
        points.append((pearl[0] + reach*np.cos(a), pearl[1] + reach*np.sin(a), pearl[2]))
        radii.append(r)
    return sweep(p, points, radii)

def snail(p):
    # a tube that winds up around a core and gets smaller in proportion
    q = turn(move(p, snail_base), 'y', -snail_lean)
    points = []
    radii = []
    n = 64
    for i in range(n + 1):
        turns = snail_start + (snail_end - snail_start)*i/n
        s = whorl_ratio**turns
        a = 2*np.pi*turns + np.radians(84)
        points.append((1.75*snail_size*s*np.cos(a), 1.75*snail_size*s*np.sin(a), snail_height*(1 - s)))
        radii.append(max(1.38*snail_size*s, 0.33))
    s = whorl_ratio**snail_end
    core = cone(q, (0, 0, 0), (0, 0, snail_height*(1 - s)), 1.75*snail_size, 0.36)
    return union(sweep(q, points, radii), core)

def sdf(p):
    # the body
    shell = ellipsoid(move(p, (0, 0, 4 + lift)), 5.2, 6.6, 2.3)
    d = shell
    shell_front = ellipsoid(move(p, (2.6, 0, 4 + lift)), 3.4, 5.2, 1.8)
    d = union(d, smooth_union(shell_front, shell, 0.8))
    belly = ellipsoid(move(p, (-0.6, 0, 3 + lift)), 4.2, 4.8, 1.5)
    d = union(d, smooth_union(belly, union(shell, shell_front), 0.6))

    # the snail, grown onto the back
    d = union(d, smooth_union(snail(p), shell, 0.5))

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

        # the arms with their claws: the shoulder rises with the body, elbow and wrist stay
        arm = sweep(p, [(4, 4.4*side, 3.9 + lift), (7.6, 7.2*side, 4.4), (9.6, 5.6*side, claw_z)], [0.95, 0.85, 0.75])
        d = union(d, smooth_union(arm, union(shell, shell_front, uppers[0]), 0.5))
        if side == 1:    # the closed claw
            palm = ellipsoid(turn(move(p, (10.8, 4.5, claw_z)), 'z', -35), 2.1, 1.45, 1.25)
            finger = sweep(p, [(11.6, 4.7, claw_z), (13.6, 4.4, claw_z), (14.9, 3.2, claw_z)], [0.72, 0.55, 0.38])
            thumb = sweep(p, [(11.4, 3.4, claw_z), (12.9, 2.9, claw_z), (14.4, 2.6, claw_z)], [0.65, 0.52, 0.36])
            k = 0.2
        else:            # the claw with the pearl: palm behind it, finger on the right, thumb on the left
            palm = ellipsoid(turn(move(p, (9.94, -5.43, claw_z)), 'z', 26.6), 1.95, 1.5, 1.25)
            finger = around_pearl(p, 215, 320, 0.72, 0.38, 0.3, 0.14)
            thumb = around_pearl(p, 193, 48, 0.68, 0.36, 0.3, 0.14)
            k = 0.35
        d = union(d, smooth_union(palm, arm, 0.4))
        d = union(d, smooth_union(finger, palm, k))
        d = union(d, smooth_union(thumb, union(palm, finger), k))

    # flat at the ground
    ground = box(move(p, (0, 0, -5)), 60, 60, 10)
    return cut(d, ground)
