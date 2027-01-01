# A hollow street hydrant with two capped side outlets and a large open front outlet, on a slab with a guard frame.
# Units are centimeters. The ground lies at z = 0, and the hydrant stands on the z axis.
outlet_z = 58           # height of the side outlets
ring_radius = 11        # the two rings on the barrel
ring_tube = 1.2
base_bolt = 9.9         # the bolts, from the axis along x and along y
flange_bolt = 9.19
front_z = 50            # the front outlet for fire engines: height of its middle line
front_end = 22          # x of its open end
front_radius = 7.8      # outside
front_bore = 5.8        # radius of the opening
main_bore = 7.2         # radius of the inside of the barrel, and of the dome that closes it
side_bore = 2.9         # radius of the bores of the side outlets
side_reach = 16         # how far they reach out from the axis
slab_radius = 43
slab_top = 3            # level with the top of the base plate
frame_radius = 38.5     # from the axis to the middle of the rail and of the posts
frame_tube = 2.2        # radius of the frame's tubes
rail_z = 74             # height of the rail's middle line
rail_start = 52         # the rail runs from here to 360 - 52, in degrees from +x towards +y
post_angles = (56, 138.7, 221.3, 304)

def upright(p, x, y, low, r, h):
    # a cylinder that stands at (x, y) and begins at the height low
    return cylinder(move(p, (x, y, low + h/2)), r, h)

def forward(p, z, x0, x1, r):
    # a cylinder along x, from x0 to x1, at the height z
    return cylinder(turn(move(p, ((x0 + x1)/2, 0, z)), 'y', 90), r, x1 - x0)

def guard_rail(p):
    # a round tube bent around the axis, open at the front, with round ends; both halves are alike
    x, y, z = p[:,0], np.abs(p[:,1]), p[:,2] - rail_z
    a = np.radians(rail_start)
    along = np.hypot(np.hypot(x, y) - frame_radius, z)
    end = np.sqrt((x - frame_radius*np.cos(a))**2 + (y - frame_radius*np.sin(a))**2 + z**2)
    return np.where(np.arctan2(y, x) >= a, along, end) - frame_tube

def sdf(p):
    # foot and barrel
    base_flange = upright(p, 0, 0, 0, 17, 3)
    base_top = 3
    barrel_low = upright(p, 0, 0, base_top - 1, 10, 29)
    barrel_low_top = base_top - 1 + 29
    flange = upright(p, 0, 0, barrel_low_top - 1, 15, 4)
    flange_top = barrel_low_top - 1 + 4
    barrel_radius = 11
    barrel_high = upright(p, 0, 0, flange_top - 1, barrel_radius, 39)
    barrel_high_top = flange_top - 1 + 39
    collar = upright(p, 0, 0, barrel_high_top - 3, 13.5, 4)
    collar_top = barrel_high_top - 3 + 4

    # the bonnet, a ball around the middle of the collar's top, with a five-sided nut
    bonnet = sphere(move(p, (0, 0, collar_top)), 12)
    top_plate = upright(p, 0, 0, collar_top + 12 - 3, 5, 4)
    top_nut = extrude(move(p, (0, 0, 85)), [(2.6, 0), (0.8, 2.5), (-2.1, 1.5), (-2.1, -1.5), (0.8, -2.5)], 6)
    d = union(base_flange, barrel_low, flange, barrel_high, collar, bonnet, top_plate, top_nut)

    # the side outlets with their caps
    nozzle_end = barrel_radius - 3 + 10
    cap_end = nozzle_end - 1 + 4
    for side in (1, -1):    # left, right
        nozzle = cylinder(turn(move(p, (0, side*(nozzle_end - 5), outlet_z)), 'x', 90), 5.5, 10)
        cap = cylinder(turn(move(p, (0, side*(cap_end - 2), outlet_z)), 'x', 90), 7.2, 4)
        cap_nut = box(move(p, (0, side*(cap_end - 1 + 1.75), outlet_z)), 3.4, 3.5, 3.4)
        d = union(d, nozzle, cap, cap_nut)

    # plate with the hydrant's number
    number_plate = box(move(p, (-(barrel_radius - 2 + 1.75), 0, 52)), 3.5, 8, 8)

    # ribs between the base flange and the barrel
    rib_z = base_top - 0.5 + 4.75
    rib_back = box(move(p, (-11.75, 0, rib_z)), 5.5, 2.4, 9.5)
    d = union(d, number_plate, rib_back)
    for side in (1, -1):    # left, right
        rib = box(move(p, (0, side*11.75, rib_z)), 2.4, 5.5, 9.5)
        d = union(d, rib)

    # rings around the barrel: discs with a round edge, whose outer part shows
    for z in (40, 65):
        ring = cylinder(move(p, (0, 0, z)), ring_radius + ring_tube, 2*ring_tube, round=ring_tube)
        d = union(d, ring)

    quarters = [(1, 1), (-1, 1), (-1, -1), (1, -1)]
    # bolts on the base flange
    for x, y in quarters:
        d = union(d, upright(p, x*base_bolt, y*base_bolt, base_top - 1, 1.4, 3))

    # bolts on the flange
    for x, y in quarters:
        d = union(d, upright(p, x*flange_bolt, y*flange_bolt, flange_top - 1, 1.2, 2.8))

    # the front outlet, open at the front
    d = union(d, forward(p, front_z, 5, front_end, front_radius))

    # the slab around the base plate, and the guard frame: posts from inside the slab to the rail's middle
    d = union(d, upright(p, 0, 0, 0, slab_radius, slab_top), guard_rail(p))
    for angle in post_angles:
        a = np.radians(angle)
        d = union(d, upright(p, frame_radius*np.cos(a), frame_radius*np.sin(a),
                             slab_top - 1, frame_tube, rail_z - slab_top + 1))

    # the waterway, cut last so that nothing fills it: up from below the ground to a dome
    # in the bonnet, out through the front, and into the side outlets up to their caps
    main = union(upright(p, 0, 0, -5, main_bore, collar_top + 5),
                 sphere(move(p, (0, 0, collar_top)), main_bore))
    front = forward(p, front_z, 0, front_end + 5, front_bore)
    sides = cylinder(turn(move(p, (0, 0, outlet_z)), 'x', 90), side_bore, 2*side_reach)
    return cut(d, union(main, front, sides))
