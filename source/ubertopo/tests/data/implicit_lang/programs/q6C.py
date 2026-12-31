# A weather station on a tripod. Meters; the ground is z = 0 and y is north.
leg_out = 0.80        # the feet, from the mast
strut_out = 0.42      # the outer ends of the struts, from the mast
arm_z = 2.15          # height of the cross arm
shield_x = -0.58      # the sun shield
vane_x = 0.58         # the wind vane: its post and the height of its rod
vane_z = 2.36
cup_z = 2.48          # height of the cup wheel

# the stone below the northern foot
stone_top = 0.35
stone_outline = [(-0.27, 0.64), (-0.20, 0.60), (0.21, 0.59), (0.27, 0.66),
                 (0.26, 1.00), (0.20, 1.05), (-0.21, 1.04), (-0.27, 0.99)]

# the rain gauge, south of the mast
gauge_y = -1.12       # its axis; far enough out that the cup wheel stays below 45 degrees
gauge_rim = 1.78      # height of the rim
gauge_r = 0.10        # inner radius
gauge_wall = 0.05     # walls and bottom
gauge_deep = 0.006/(np.pi*gauge_r**2)    # inner depth for 6.0 liters
gauge_arm_z = 1.69
gauge_arm_r = 0.027

# the ballast: a drum below the struts, set to the north to balance the gauge
ballast_y = 0.14
ballast_r = 0.24
ballast_low = 0.16
ballast_h = 0.28

def upright(p, x, y, low, r, h):
    # a cylinder that stands at (x, y) and begins at the height low
    return cylinder(move(p, (x, y, low + h/2)), r, h)

def rod(p, a, b, r):
    # a rod from point a to point b with round ends
    return cone(p, a, b, r, r)

def frustum(p, x, y, low, h, r_low, r_high):
    # an upright cone with flat ends that begins at the height low
    slope = (r_high - r_low)/h
    side = np.hypot(p[:,0] - x, p[:,1] - y) - r_low - slope*(p[:,2] - low)
    return intersect(side/np.hypot(1, slope), low - p[:,2], p[:,2] - low - h)

def sdf(p):
    mast = upright(p, 0, 0, 0.95, 0.035, 1.47)
    mast_top = 0.95 + 1.47
    hub = upright(p, 0, 0, 0.98, 0.09, 0.18)
    hub_low = upright(p, 0, 0, 0.5, 0.055, 0.08)
    hub_rod = upright(p, 0, 0, 0.52, 0.03, 0.48)
    d = union(mast, hub, hub_low, hub_rod)

    # the ballast hangs from the lower hub on a short stem
    ballast_top = ballast_low + ballast_h
    ballast = cylinder(move(p, (0, ballast_y, ballast_low + ballast_h/2)), ballast_r, ballast_h, round=0.02)
    stem = upright(p, 0, 0, ballast_top - 0.05, 0.04, 0.54 - ballast_top + 0.05)
    d = union(d, ballast, stem)

    # the tripod: three legs 120 degrees apart, the first to the north; each has a pad at its foot and a strut
    # ground: what the foot stands on; sunk: how far the pad goes into the stone, so that they are one solid
    for x, y, ground, sunk in [(0, 1, stone_top, 0.03), (-0.866, -0.5, 0, 0), (0.866, -0.5, 0, 0)]:
        leg = rod(p, (x*0.05, y*0.05, 1.07), (x*leg_out, y*leg_out, ground + 0.06), 0.03)
        pad = upright(p, x*leg_out, y*leg_out, ground - sunk, 0.085, 0.05 + sunk)
        # the outer end of the strut goes up with the leg
        strut_z = 0.565 + ground*(strut_out - 0.05)/(leg_out - 0.05)
        strut = rod(p, (0, 0, 0.54), (x*strut_out, y*strut_out, strut_z), 0.025)
        d = union(d, leg, pad, strut)
    d = union(d, extrude(p, stone_outline, stone_top))

    cross_arm = rod(p, (-0.62, 0, arm_z), (0.62, 0, arm_z), 0.028)

    # the sun shield: a rod with three cones, each with flat ends, radius 11 cm at the bottom and 7.5 cm at the top
    shield_rod = upright(p, shield_x, 0, arm_z - 0.45, 0.03, 0.45)
    d = union(d, cross_arm, shield_rod)
    for z in (1.72, 1.83, 1.94):
        shield = frustum(p, shield_x, 0, z, 0.055, 0.11, 0.075)
        d = union(d, shield)

    # the wind vane
    vane_post = upright(p, vane_x, 0, vane_z - 0.24, 0.026, 0.24)
    vane_rod = rod(p, (0.42, 0, vane_z), (0.86, 0, vane_z), 0.024)
    vane_tail = box(move(p, (0.855, 0, vane_z)), 0.19, 0.048, 0.2)
    vane_weight = ellipsoid(move(p, (0.42, 0, vane_z)), 0.045, 0.04, 0.04)
    d = union(d, vane_post, vane_rod, vane_tail, vane_weight)

    # the cup wheel at the top of the mast
    wind_hub = upright(p, 0, 0, mast_top - 0.02, 0.04, 0.12)
    d = union(d, wind_hub)
    for x, y in [(0.165, 0.095), (-0.165, 0.095), (0, -0.19)]:
        cup_arm = rod(p, (0, 0, cup_z), (x, y, cup_z), 0.024)
        cup = sphere(move(p, (x, y, cup_z)), 0.052)
        d = union(d, cup_arm, cup)

    # the rain gauge: an open round container on an arm; the arm ends inside its wall
    gauge_floor = gauge_rim - gauge_deep
    gauge = upright(p, 0, gauge_y, gauge_floor - gauge_wall, gauge_r + gauge_wall, gauge_deep + gauge_wall)
    gauge = cut(gauge, upright(p, 0, gauge_y, gauge_floor, gauge_r, 0.4))
    gauge_arm = rod(p, (0, 0, gauge_arm_z), (0, gauge_y + gauge_r + 0.031, gauge_arm_z), gauge_arm_r)
    d = union(d, gauge, gauge_arm)

    # box for the electronics, on the mast
    logger = box(move(p, (0, 0.1, 1.44)), 0.22, 0.14, 0.32)
    logger_top = 1.44 + 0.16
    logger_roof = box(move(p, (0, 0.1, logger_top - 0.02 + 0.025)), 0.28, 0.2, 0.05)
    return union(d, logger, logger_roof)
