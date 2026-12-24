# Placement record: frames

Part of [procedural plan 4](../2026-12-24-placement-record.md), draft 2.

## What a frame is

A position `p` (3 doubles, metres) and a turn `q` = (w, x, y, z) (4 doubles). It moves a point v to p + R(q) v.

- **Directions:** x is forward, y is left, z is up. For a connector, z points out of the part and x is the direction that has to line up.
- **`q` doesn't have the length 1.** R(q) divides by |q|²:

```
n = w² + x² + y² + z²,  s = 2 / n
R = | 1 − s(y²+z²)   s(xy − wz)     s(xz + wy)   |
    | s(xy + wz)     1 − s(x²+z²)   s(yz − wx)   |
    | s(xz − wy)     s(yz + wx)     1 − s(x²+y²) |
```

- **One form for a turn:** after each operation all four numbers are scaled by one power of two, so that the largest lies from 1 up to 2, and their sign is chosen so that the first one that isn't 0 is
  positive. Both are exact. −0 becomes 0, in the position too. So equal results have equal bits and equal hashes.
- **Two turns can be equal and have different bits,** for example (1, 2, 3, 4) and (3, 6, 9, 12). That costs a second run of the ops after them, and nothing else.

## Why not length 1

| | Length 1 | As proposed |
|---|---|---|
| A quarter turn about x | (√½, √½, 0, 0), rounded | (1, 1, 0, 0) |
| The 24 quarter turns: matrices with rounded numbers | 12 of 24 [run] | None [run] |
| Products of two of them that aren't one of the 24, bit for bit | 144 of 576 [run] | None [run] |
| After each composition | Scale again, with a `sqrt` | One power of two |
| Straight walls, poles and stairs | Off by 10⁻¹⁶ here and there | Exact |
| Agreement with `csg::GridPlacement`, which holds only quarter turns | Needs a tolerance | Can be read off exactly |

A 3 × 4 matrix has exact quarter turns too. It was rejected because it can hold shear and scaling, its rows drift away from right angles over many products, and every op would have to check it.

## The operations

All use only + − × ÷, comparisons, and scaling by powers of two, so they are `Exact`. Only making a frame from directions needs `sqrt`, which is exact in the same sense.

| Operation | Formula |
|---|---|
| A ∘ B | p = p_A + R(q_A) p_B, q = q_A q_B |
| Inverse | q' = (w, −x, −y, −z), p' = −R(q') p |
| Mirror image of a frame, swapping y | p = (x, −y, z), q = (w, −x, y, −z) |
| From directions x and z | Below |

**From directions:**
1. Scale z by the power of two that brings its largest number to 1 or more and below 2, and x too. An error if all three numbers are 0, or if one is NaN or infinite. Without this step the squares of very long or very
   short directions overflow or become 0.
2. Scale both to length 1.
3. Subtract from x its part along z. If what is left has a squared length under 10⁻¹², the two are parallel: an error.
4. Scale x to length 1 again; y = z × x.
5. Read the quaternion from the matrix without a `sqrt`: of the four usual formulas take the one with the largest first number, and the first one if two are equal. The length doesn't matter.

Directions along the axes, of any length that a `double` can hold, give one of the 24 exact turns [run for 12 lengths from 5·10⁻³²⁴ to 1.7·10³⁰⁸].

**Attaching a part.** P is the parent's frame, C its connector, D the part's own connector, and F = (0, 1, 0, 0) the half turn about x that makes the two z directions face each other. O is a shift by `offset` along z.
m(f) is the mirror image of f if the parent is mirrored, and n(f) if the part is:

```
frame of the part = P ∘ m(C ∘ O ∘ F) ∘ inverse(n(D))
```

The x directions of the two connectors then agree. With an offset of 0 their origins meet.

**A result that isn't finite** is an error of the op, with the row. Positions near the largest `double` can overflow in a product.

**A connector of an instance:** P ∘ m(C), with the instance's flag.

## Angles

There is no op for an angle in degrees yet. A direction gives any turn: a random yaw is a random direction in the plane.
- `std::sin` differs between machines, so an op that calls it isn't `Exact`.
- A polynomial made of + and × would be. The first plan that needs angles writes one (plan 9 at the latest).

## Frames and a body's grid

Bodies of generators have coordinates on a grid with a step of 2⁻¹³ m, about 0.12 mm (PD-008; plan 5 chooses the step). A frame has doubles.

- **A prototype keeps its own grid** and its own origin. The connectors are in metres in the prototype's space, that is, after the grid's coordinates were turned into metres, which is exact.
- **An instance never touches the grid.** Drawing, picking and simulation use the frame and the prototype's points in metres.
- **Only `body.realize` rounds again,** when it copies instances into one body with one grid.

| The frame | Result on the grid |
|---|---|
| A quarter turn, a mirror or both, and a shift by whole steps | Exact. It is what `csg::GridPlacement` can hold, so a Boolean can take the prototype without a copy |
| A quarter turn, a mirror or both, and any other shift | The shift is rounded to whole steps **first**, and then added. So all points of an instance move alike, faces stay flat and thicknesses stay the same. Each coordinate is off by at most half a step, 0.06 mm |
| Any other turn | Each point is rounded by itself. Flat faces with more than three corners are no longer exactly flat |

- **Why the shift is rounded and not each point:** `TileFrame::to_lattice` uses `std::round`, which rounds halves away from zero. With a shift of half a step, a part from −1 to +1 would go to 0 and 2 or to −1 and 2, depending on the
  signs, and could get a step thicker. Half steps are common: centring a part whose width is an odd number of steps gives one. With points rounded one by one, 88 of 4,000 shifts split an instance; with the shift rounded first, none did [run].
- **This needs equal steps** in the prototype and in the target. For different steps plan 5 has to say what happens.
- **The last case is open and belongs to plan 5:** refuse it, split the faces into triangles, or give each turned instance a tolerance. This plan only builds `body.realize` for test bodies, whose
  coordinates are doubles.
- **Large coordinates:** the grid reaches ±8,192 m from its origin. A frame has no such limit. Going there and back at 1,000 km gives an error of 5 × 10⁻¹⁰ m [run]. Graphics cards
  use `float`, so a host has to subtract an origin first ([host.md](host.md)).

## What was tried

A script with these formulas [run]:

| Tried | Result |
|---|---|
| All 24 quarter turns: matrices, products, mirror images | Only 0, 1 and −1 in the matrices; every product and image is one of the 24, bit for bit |
| Quarter turns with shifts in steps of 2⁻¹³ m, with and without a mirror, there and back | On the grid, and the same bits after going back |
| 100,000 random frames multiplied, then their inverses | The matrix is off from right angles by 2 × 10⁻¹⁶, the same as after 1,000. The position is off by 4 × 10⁻¹¹ m, after a way to 2,335 m |
| 2,000 random mates, for mirrored and unmirrored parts and parents | The connectors' origins meet and their z directions are opposite, within 1.2 × 10⁻¹⁴ |
| Parent and part moved alike, up to 1,000 times | How far their connectors drift apart: the table in [record.md](record.md#the-reader-for-hosts) |
| A part whose `base` points down, on a `seat` that points up at a height of 5 m | Position (0, 0, 5) and no turn, exactly |

**The pressure test ran the formulas in C++,** with clang-cl and cl, each with and without `/arch:AVX2`, with `/fp:precise` and, for clang, without contraction. All four programs gave the same bits. gcc and clang on Linux weren't tried.
- With contraction switched on the bits differ, so the flag in `CMakeLists.txt` is needed.
- **`frame.split` and `frame.make` aren't inverse to the bit:** of 10,000 random turns that were split and made again, all had other bits. The turn is the same within rounding. A graph that does this runs the ops after it once more.
