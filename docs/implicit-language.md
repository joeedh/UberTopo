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

**Units and directions.** Give every length in the unit that the task names. Angles are in degrees in the functions below, and in radians in `np`.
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
| `sweep(p, points, radii)` | A chain of cones through the points, with one radius for each point. Its round ends reach one radius beyond the first and the last point |
| `extrude(p, outline, h)` | A closed outline `[(x, y), ...]`, from z = 0 up to h |
| `revolve(p, outline)` | A closed outline `[(r, z), ...]` with r ≥ 0, turned around the z axis |

- **`curve(points, n)`** gives a smooth curve through the points, as a list with n pieces between neighbors. Use it for `sweep`, `extrude` and `revolve`.
  - The points have 2 to 4 coordinates.
  - It smooths plain numbers too, so radii fit to the points: `sweep(p, curve(points, 6), curve(radii, 6))`.
  - Between points it can swing out a little, also to a negative r in an outline for `revolve`, which is an error. Smoothed numbers stay between their two
    neighbors, so this helps: `[(r, z) for r, z in zip(curve(radii, 6), curve(heights, 6))]`.
  - The curve isn't closed. For a smooth closed outline, repeat the first point at the end.
- **Outlines close themselves:** the last point is joined to the first. Repeating the first point does no harm.
- **All of these distances are exact,** with two exceptions, where they are smaller: inside a `sweep`, and outside near the edges of a shape with a `chamfer`.
- **An outline as a distance in 2D:** ask for the middle of a very high `extrude`. This makes a plate with a round rim:

```
T = 4                                                        # thickness

def flat(x, y, outline):
    return extrude(np.stack([x, y, 0*x + 500], axis=1), outline, 1000)

def sdf(p):
    d = flat(p[:, 0], p[:, 1], [(-30, -20), (30, -20), (0, 40)])
    return np.hypot(np.maximum(d + T/2, 0), p[:, 2]) - T/2
```

## Position

- **`move(p, by)`** gives the points for a shape that is moved by the vector `by`.
- **`turn(p, axis, degrees)`** gives the points for a shape that is turned about `'x'`, `'y'`, `'z'` or a vector, counterclockwise seen from the axis's positive end.
- **`mirror(p, axis)`** gives the points for a shape that is mirrored in the plane x = 0, y = 0 or z = 0.
- **`around(p, count)`** repeats a shape `count` times around the z axis. The copy that you write stands in the direction +x:
  `sphere(move(around(p, 8), (30, 0, 0)), 4)` makes 8 balls in a ring.
  - A copy mustn't reach into its neighbor's sector. For 8 copies, a sector goes from −22.5 to 22.5 degrees.
  - Use a loop with `turn` for shapes that overlap, or that differ from each other.
- **Transforms apply to a shape from the innermost call outward, in reverse of the order in which they change `p`.**
  `box(turn(move(p, (5, 0, 0)), 'z', 30), 4, 2, 1)` turns the box and then moves it. `turn(turn(p, 'z', 90), 'x', 90)` turns
  a shape about x first and then about z.
- **To lay a shape along x or y,** turn it: `cylinder(turn(p, 'y', 90), 4, 50)` lies along x, and `cylinder(turn(p, 'x', 90), 4, 50)` along y.
  For `extrude` and `revolve`, exchanging the coordinates x, y and z shows better where the outline goes:
  - `extrude(np.stack([y, z, x], axis=1), outline, h)` has the outline in y and z, and goes from x = 0 to x = h.
  - `extrude(np.stack([x, z, -y], axis=1), outline, h)` has the outline in x and z, and goes from y = 0 to y = −h.
  - `revolve(np.stack([y, z, x], axis=1), outline)` is turned around the x axis, and the outline's second number is x.

## Joints and cuts

- **Sharp:** `union(a, b, ...)`, `intersect(a, b, ...)`, `cut(d, tool)`. For a list, write a star: `union(*limbs)`.
- **Rounded:** `smooth_union(a, b, k)`, `smooth_intersect(a, b, k)` and `smooth_cut(d, tool, k)`. k is where the rounding begins, measured from the corner.
  - A smooth union also pulls surfaces together that are closer than k to each other, not only those that touch.
  - Blend true distances, and add bumps afterwards. On a formula that is too steep, the blend comes out smaller.
- `cut` and each rounded joint accept only two shapes. To cut with several tools, join the tools first: `cut(d, union(a, b))`. For more rounded joints, write one inside another.
- **`fade(p, point, k, radius)`** gives a blend size that is k near `point`, within `radius`, and falls to 0 over a further distance k. With it, a smooth
  union acts only at a joint: `smooth_union(d, limb, fade(p, joint, 12, 20))`.
- **Flat cuts:** use a large box as the tool, or `np.maximum(d, -p[:, 2])` to keep z ≥ 0.
- **A bore has to go through:** make the tool longer than the wall. A tool that ends exactly at a face works too.

## How exact the built surface is

The surface is built from small cells. Whoever builds the model chooses their size.

- **Most points of the surface are less than a tenth of a cell off.**
- **Sharp edges are clean in any direction,** and smaller cells aren't needed for that. There are three exceptions:
  - Edges sharper than about 25 degrees are jagged. Two cells or more of them can be missing.
  - Where a wall is thinner than about 1.5 cells, or sharp edges lie within about 2 cells of each other, up to a cell of an edge can be missing.
  - If the report says that small pieces were dropped, or the surface is very tangled, all edges at an angle to x, y and z can be jagged, by up to half a cell.
- **A flat cut can have single points beyond its plane,** by about a tenth of a cell. So a model that is cut at z = 0 can be reported to begin at z = −0.08 if the cells are 0.8 wide. The program
  doesn't have to be changed for that.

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
- The mesh can place the border between two parts up to one cell away from its true position.
- **Where two distances are equal,** the first shape in the call owns the surface. After a `turn`, rounding can decide instead, and the names are mixed. So don't let two parts share a face:
  split one body as above, or let one part reach into the other.
- It is optional. Without it, the model is one part.

To split one body into parts, give each part a region with `np.where`. The large number means that the part is far away there:

```
def sdf(p):
    z = p[:, 2]
    body = revolve(p, [(0, 0), (20, 0), (20, 4), (8, 10), (8, 60), (0, 60)])
    foot = part(np.where(z < 2, body, 1e3), 'foot', 'felt')
    rest = part(np.where(z < 2, 1e3, body), 'body', 'brass')
    return union(foot, rest)
```

## Formulas

Any formula of p can be part of the distance. This gives a trunk 6 grooves:

```
def sdf(p):
    angle = np.arctan2(p[:, 1], p[:, 0])
    trunk = cylinder(move(p, (0, 0, 50)), 20, 100)
    return 0.8*(trunk + 1.5*np.cos(6*angle))
```

- Read the x, y and z coordinates as `p[:, 0]`, `p[:, 1]` and `p[:, 2]`.
- **Combine columns to points** with `np.stack([x, y, z], axis=1)`. Shapes accept points that you calculated, for example to bend or to taper a shape.
- **To choose for each point,** use `np.where(condition, a, b)`, and `&`, `|`, `~` with parentheses: `np.where((x > 0) & (z < 5), a, b)`.
  `if`, `and`, `or`, `not`, `min()` and `max()` work only with known numbers.
- The language refuses a model if any result is infinite or not a number. Don't divide by a distance that can be 0, and write `np.sqrt(np.maximum(a, 0))` if a can be negative.
  Not every mistake is noticed. These can hide a value that isn't a number, and then the surface is wrong:
  - `np.minimum`, `np.maximum`, `np.min`, `np.max`, `np.clip`, `np.sign`, `%`, `np.mod` and comparisons
  - `union`, `intersect`, `cut`, the rounded joints and `fade`
  - `box`, `cylinder`, `ellipsoid`, `extrude` and `revolve`, if a coordinate isn't a number
- **A value that changes along a line** comes from `np.interp(x, xp, fp)`: fp[i] at xp[i], and straight lines between them. `xp` and `fp` are lists of known numbers,
  and `xp` has to rise. Before the first and after the last number, the value stays the same: `r = np.interp(z, [0, 10, 40], [6, 9, 5])`.
- To get the angle from the z axis, use `np.arctan2(np.hypot(x, y), z)`. This expression runs faster than `np.arccos(z/r)` and needs no division.
- **Keep the slope near 1.** If your distance grows much faster than the real distance, the surface gets less exact. In that case, multiply your distance by a number below 1, as above.

## Python that works here

- **Statements:** assignments, functions with defaults and named arguments, `return`, `if`, `for`, `+=`.
- **Expressions:** arithmetic with `+ - * / // % ** @`, comparisons, `a if c else b`, lists, tuples, list comprehensions, indices and slices, `*list` in a call, `list.append`.
  `values[::-1]` is the list backwards.
- **Functions:** `range len float int abs min max sum enumerate zip`, and `pi`.
- **`np.`:** `sin cos tan arctan2 arcsin arccos sqrt abs exp log floor ceil sign hypot minimum maximum where clip interp mod radians degrees array stack dot cross
  sum min max mean linalg.norm pi`.
- **`np.sum`, `np.min`, `np.max`, `np.mean` and `np.linalg.norm` need an axis for values of p:** `np.linalg.norm(q, axis=1)` for each point's length, and
  `np.min([a, b, c], axis=0)` for the smallest of several distances.
- **Calculate with vectors as arrays:** `a = np.array([0, 0, 25])`, then `a + 12*direction`. Lists can only be joined with `+`.
- **Not available:** other imports, classes, `while`, `lambda`, `try`, text formatting, methods such as `x.min()`, assignment to parts of an array, arrays with 3 dimensions, random numbers.
- An exponent, and the number after `%`, must be a known number.
- The language computes with whole numbers exactly up to 2**63 − 1. For numbers that look random, this works: `seed = (seed*1103515245 + 12345) % 2147483648`.
- **Limits:** 40,000 bytes of text, 1,000,000 steps, 5,000 elements in a list or array, 40 calls inside each other. The distance can have 20,000 calculations
  for each point, and its shapes 100,000 numbers. A loop over a few thousand shapes reaches that.
  - A shape costs 1 calculation, joining it 1, `move` 3 and `turn` about 5 to 8. A box that is moved in a loop costs about 7 in all.
  - `sweep`, `extrude` and `revolve` cost 1, no matter how many points they have. Each of their points needs a few of the 100,000 numbers.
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
