def sdf(p):
    shaft = cylinder(turn(move(p, (30, 0, 0)), 'y', 90), 10, 60)
    collar = cylinder(turn(move(p, (70, 0, 0)), 'y', 90), 15, 20)
    thin_end = cylinder(turn(move(p, (102.5, 0, 0)), 'y', 90), 8, 45)
    d = union(shaft, collar, thin_end)
    keyway = box(move(p, (30, 0, 11)), 30, 6, 10)
    pin_hole = cylinder(turn(move(p, (117, 0, 0)), 'x', 90), 2.5, 40)
    return cut(cut(d, keyway), pin_hole)
