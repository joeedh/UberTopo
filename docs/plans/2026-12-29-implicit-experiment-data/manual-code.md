# The modeling code

A model is Python code that defines `sdf(p)`. `p` is an array of shape (n, 3) with n points x, y, z. The result is an array of n numbers:
the distance from each point to the surface, negative inside the solid. Where the exact distance is hard to get, a smaller one is fine.

**Units and directions.** Every length is in the unit that the task names. Angles are in degrees in the functions below, and in radians in `np`.
z is up, x is east (right), y is north (back). A heading is counted clockwise from north: 90 degrees is east, so its direction is
`(sin(heading), cos(heading), 0)`.

```
T = 8                                                        # a named number
def sdf(p):
    base = box(move(p, (0, 0, T/2)), 80, 40, T)              # centred on the point given to move
    post = cylinder(move(p, (15, 0, T + 25)), 10, 50)
    d = union(base, post)
    bore = cylinder(move(p, (15, 0, 30)), 4, 200)
    return cut(d, bore)
```

## Shapes

| Function | Notes |
|---|---|
| `sphere(p, r)` | |
| `ellipsoid(p, a, b, c)` | half sizes along x, y, z |
| `box(p, sx, sy, sz, round=0, chamfer=0)` | full sizes, centred on the origin |
| `cylinder(p, r, h, round=0, chamfer=0)` | axis is z, centred on the origin |
| `cone(p, a, b, ra, rb)` | a round limb from point a to point b, with round ends |
| `sweep(p, points, radii)` | a chain of cones through the points, one radius for each point |
| `extrude(p, outline, h)` | a closed outline `[(x, y), ...]`, from z = 0 up to h |

## Position

- `move(p, by)` gives the points for a shape that is moved by the vector `by`.
- `turn(p, axis, degrees)` gives the points for a shape that is turned about `'x'`, `'y'`, `'z'` or a vector, counterclockwise seen from the axis's positive end.
- `mirror(p, axis)` gives the points for a shape that is mirrored in the plane x = 0, y = 0 or z = 0.
- To turn a shape and then move it, write `box(turn(move(p, (5, 0, 0)), 'z', 30), 4, 2, 1)`.
  The innermost call is the last step: `turn(turn(p, 'z', 90), 'x', 90)` turns the shape about x first and then about z.

## Joints and cuts

- `union(a, b, ...)`, `intersect(a, b, ...)`, `cut(d, tool)`: sharp.
- `smooth_union(a, b, k)` and `smooth_cut(d, tool, k)`: rounded. k is where the rounding begins, measured from the corner. A smooth union also
  pulls other surfaces together that are closer than k to each other.
- `fade(p, point, k, radius)` gives a blend size that is k near `point`, within `radius`, and falls to 0 over a further distance k. With it a smooth
  union acts only near a joint: `smooth_union(d, limb, fade(p, joint, 12, 20))`.
- To cut a shape off flat, use a large box as the tool, or `np.maximum(d, -p[:,2])` to keep z >= 0.

## Python that works here

- Assignments, functions, `if`, `for` over a range, list or tuple, list comprehensions, arithmetic, comparisons, and indexing such as `p[:,0]`.
- `range len float int abs min max enumerate zip`, and `list.append`.
- `np.`: `sin cos tan arctan2 arcsin arccos sqrt abs exp log floor ceil sign hypot minimum maximum where clip mod radians degrees array stack dot cross
  norm sum min max mean pi`.
- Loops don't go over arrays, and lists can't be multiplied: write `[0.2 for i in range(4)]`.
- Nothing else: no imports, classes, `while`, `lambda`, text formatting, or assignment to parts of an array.

## An organic example (here in cm)

```
def direction(heading, rise):
    h, r = np.radians(heading), np.radians(rise)
    return np.array([np.sin(h)*np.cos(r), np.cos(h)*np.cos(r), np.sin(r)])
def sdf(p):
    trunk = cone(p, (0, 0, 0), (0, 0, 400), 30, 15)
    a = np.array([0, 0, 250])
    b = a + 120*direction(60, 30)
    c = b + 80*direction(80, 60)
    limb = sweep(p, [a, b, c], [10, 7, 4])
    joint = a + 21*direction(60, 0)
    d = smooth_union(trunk, limb, fade(p, joint, 12, 22))
    knot = ellipsoid(move(p, (-8, -20, 200)), 9, 9, 6)
    d = smooth_union(d, knot, fade(p, (-8, -20, 200), 4, 13))
    return np.maximum(d, -p[:,2])
```
