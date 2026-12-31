# The modeling language for implicit surfaces

This manual is for whoever writes a model, usually a language model. It can be given to one as it is. How the language is read is in the
[plan of the reader](plans/2026-12-31-implicit-reader.md), and why it looks like this is in the [design](design/implicit-surfaces.md).

A model is a small Python program that defines `sdf(p)`. `p` holds many points at once, as an array of shape (n, 3) with x, y, z. The result is one
number for each point: the distance to the surface, negative inside the solid. Where the exact distance is hard to get, a smaller one is fine.

```
T = 8                                                        # a named number

def sdf(p):
    base = box(move(p, (0, 0, T/2)), 80, 40, T)              # centered on the point given to move
    post = cylinder(move(p, (15, 0, T + 25)), 10, 50)
    bore = cylinder(move(p, (15, 0, 30)), 4, 200)
    return cut(union(base, post), bore)
```

**Units and directions.** Every length is in the unit that the task names. Angles are in degrees in the functions below, and in radians in `np`.
z is up, x is east (right), y is north (back). A heading is counted clockwise from north: 90 degrees is east, so its direction is
`(sin(heading), cos(heading), 0)`.

## Shapes

| Function | Notes |
|---|---|
| `sphere(p, r)` | |
| `ellipsoid(p, a, b, c)` | Half sizes along x, y, z |
| `box(p, sx, sy, sz, round=0, chamfer=0)` | Full sizes, centered on the origin |
| `cylinder(p, r, h, round=0, chamfer=0)` | The axis is z, centered on the origin |
| `cone(p, a, b, ra, rb)` | A round limb from point a to point b, with round ends |
| `sweep(p, points, radii)` | A chain of cones through the points, with one radius for each point |
| `extrude(p, outline, h)` | A closed outline `[(x, y), ...]`, from z = 0 up to h |
| `revolve(p, outline)` | A closed outline `[(r, z), ...]` with r ≥ 0, turned around the z axis |

- **`curve(points, n)`** gives a smooth curve through the points, as a list with n pieces between neighbors. Use it for `sweep`, `extrude` and `revolve`.
  - The points have 2 to 4 coordinates.
  - It smooths plain numbers too, so radii fit to the points: `sweep(p, curve(points, 6), curve(radii, 6))`.
  - Between points it can swing out a little, also to a negative r in an outline for `revolve`, which is an error. Smoothed numbers stay between their two
    neighbors, so this helps: `[(r, z) for r, z in zip(curve(radii, 6), curve(heights, 6))]`.
  - The curve isn't closed. For a closed outline, repeat the first point at the end.

## Position

- **`move(p, by)`** gives the points for a shape that is moved by the vector `by`.
- **`turn(p, axis, degrees)`** gives the points for a shape that is turned about `'x'`, `'y'`, `'z'` or a vector, counterclockwise seen from the axis's positive end.
- **`mirror(p, axis)`** gives the points for a shape that is mirrored in the plane x = 0, y = 0 or z = 0.
- **`around(p, count)`** repeats a shape `count` times around the z axis. The copy that you write stands in the direction +x:
  `sphere(move(around(p, 8), (30, 0, 0)), 4)` makes 8 balls in a ring.
  - A copy mustn't reach into its neighbor's sector. For 8 copies, a sector goes from −22.5 to 22.5 degrees.
  - Use a loop with `turn` for shapes that overlap, or that differ from each other.
- **The innermost call is the last step.** `box(turn(move(p, (5, 0, 0)), 'z', 30), 4, 2, 1)` turns the box and then moves it.
  `turn(turn(p, 'z', 90), 'x', 90)` turns a shape about x first and then about z.

## Joints and cuts

- **Sharp:** `union(a, b, ...)`, `intersect(a, b, ...)`, `cut(d, tool)`. For a list, write a star: `union(*limbs)`.
- **Rounded:** `smooth_union(a, b, k)` and `smooth_cut(d, tool, k)`. k is where the rounding begins, measured from the corner.
  - A smooth union also pulls surfaces together that are closer than k to each other, not only those that touch.
  - Blend true distances, and add bumps afterwards. On a formula that is too steep, the blend comes out smaller.
- **`fade(p, point, k, radius)`** gives a blend size that is k near `point`, within `radius`, and falls to 0 over a further distance k. With it, a smooth
  union acts only at a joint: `smooth_union(d, limb, fade(p, joint, 12, 20))`.
- **Flat cuts:** use a large box as the tool, or `np.maximum(d, -p[:, 2])` to keep z ≥ 0.
- **A bore has to go through:** make the tool longer than the wall. A tool that ends exactly at a face works too.

## Names and materials

`part(d, name, material)` returns d unchanged and gives its surface a name and a material:

```
def sdf(p):
    trunk = part(cone(p, (0, 0, 0), (0, 0, 40), 5, 3), 'trunk', 'bark')
    balls = []
    for i in range(4):
        q = turn(p, 'z', 90*i)
        balls.append(part(sphere(move(q, (5, 0, 20)), 2), 'ball', 'moss', i))
    return union(trunk, *balls)
```

- **A copy in a loop gets a number** with the fourth argument: the balls are `ball[0]` to `ball[3]`.
- **Names and materials** have up to 60 letters, digits, `_`, `-` and `.`, and begin with a letter. Name the material by what it is, such as `brick`.
- **Mark a shape before it is joined.** In unions and blends, the part whose distance decides there owns the surface. A cut surface belongs to the
  tool if the tool is marked, otherwise to the part that was cut.
- It is optional. Without it, the model is one part.

## Formulas

Any formula of p can be part of the distance. This gives a trunk 6 grooves:

```
def sdf(p):
    angle = np.arctan2(p[:, 1], p[:, 0])
    trunk = cylinder(move(p, (0, 0, 50)), 20, 100)
    return 0.8*(trunk + 1.5*np.cos(6*angle))
```

- **x, y and z** are `p[:, 0]`, `p[:, 1]` and `p[:, 2]`.
- **Combine columns to points** with `np.stack([x, y, z], axis=1)`. Shapes accept points that you calculated, for example to bend or to taper a shape.
- **To choose for each point,** use `np.where(condition, a, b)`, and `&`, `|`, `~` with parentheses: `np.where((x > 0) & (z < 5), a, b)`.
  `if`, `and`, `or`, `not`, `min()` and `max()` work only with known numbers.
- **Every result has to be finite,** or the model is refused. Not every mistake is noticed: `np.minimum` and `np.maximum` can hide a value that isn't a
  number, and then the surface is wrong. Don't divide by a distance that can be 0, and write `np.sqrt(np.maximum(a, 0))` if a can be negative.
- **The angle from the z axis** is `np.arctan2(np.hypot(x, y), z)`. It is computed faster than `np.arccos(z/r)` and has no division.
- **Keep the slope near 1.** A distance that grows much faster than the real one makes the surface less exact. Multiply it by a number below 1, as above.

## Python that works here

- **Statements:** assignments, functions with defaults and named arguments, `return`, `if`, `for`, `+=`.
- **Expressions:** arithmetic with `+ - * / // % ** @`, comparisons, `a if c else b`, lists, tuples, list comprehensions, indices and slices, `*list` in a call, `list.append`.
- **Functions:** `range len float int abs min max sum enumerate zip`, and `pi`.
- **`np.`:** `sin cos tan arctan2 arcsin arccos sqrt abs exp log floor ceil sign hypot minimum maximum where clip mod radians degrees array stack dot cross
  sum min max mean linalg.norm pi`.
- **`np.sum`, `np.min`, `np.max`, `np.mean` and `np.linalg.norm` need an axis for values of p:** `np.linalg.norm(q, axis=1)` for each point's length, and
  `np.min([a, b, c], axis=0)` for the smallest of several distances.
- **Calculate with vectors as arrays:** `a = np.array([0, 0, 25])`, then `a + 12*direction`. Lists can only be joined with `+`.
- **Not available:** other imports, classes, `while`, `lambda`, `try`, text formatting, methods such as `x.min()`, assignment to parts of an array, arrays with 3 dimensions, random numbers.
- **Exponents and the number after `%`** have to be known numbers.
- **Whole numbers** are exact up to 2**63 − 1. For numbers that look random, this works: `seed = (seed*1103515245 + 12345) % 2147483648`.
- **Limits:** 40,000 bytes of text, 1,000,000 steps, 5,000 elements in a list or array, 40 calls inside each other. The distance can have 20,000 calculations
  for each point, and its shapes 100,000 numbers. A loop over a few thousand shapes reaches that.
- **An error names the line and column,** what was found, and often what to write instead.

## Example: a limb on a trunk, in cm

```
def direction(heading, rise):
    h, r = np.radians(heading), np.radians(rise)
    return np.array([np.sin(h)*np.cos(r), np.cos(h)*np.cos(r), np.sin(r)])

def sdf(p):
    trunk = part(cone(p, (0, 0, 0), (0, 0, 400), 30, 15), 'trunk', 'bark')
    a = np.array([0, 0, 250])
    b = a + 120*direction(60, 30)
    c = b + 80*direction(80, 60)
    limb = part(sweep(p, curve([a, b, c], 6), curve([10, 7, 4], 6)), 'limb', 'bark')
    joint = a + 21*direction(60, 0)
    d = smooth_union(trunk, limb, fade(p, joint, 12, 22))
    knot = ellipsoid(move(p, (-8, -20, 200)), 9, 9, 6)
    d = smooth_union(d, knot, fade(p, (-8, -20, 200), 4, 13))
    return np.maximum(d, -p[:, 2])
```

## Example: a turned bowl with a ring of balls

```
def sdf(p):
    side = curve([(6, 0), (14, 4), (18, 12), (18, 20)], 8)
    inner = curve([(16.5, 20), (16.5, 12), (12.5, 5.5), (0, 2)], 8)
    bowl = part(revolve(p, [(0, 0)] + side + inner), 'bowl', 'clay')
    ring = sphere(move(around(p, 12), (18, 0, 16)), 1.5)
    return smooth_union(bowl, part(ring, 'balls', 'glaze'), 0.5)
```
