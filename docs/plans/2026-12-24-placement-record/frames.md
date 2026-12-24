# Placement record: frames

Part of [procedural plan 4](../2026-12-24-placement-record.md), draft 3.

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
  positive. Both are exact, except for a number that is so small beside the largest that it becomes denormal (below 10⁻³⁰⁷); that does no harm. −0 becomes 0, in the position too. So equal results have equal bits and equal hashes.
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

A 3 × 4 matrix has exact quarter turns too. It was rejected because it can hold shear, its rows drift away from right angles over many products, and every op would have to check it. A size for each instance comes in plan 8 (PD-019) as a value beside the frame, as the mirrored flag is; the name `scale` is reserved for its column.

## The operations

All use only + − × ÷, comparisons, and scaling by powers of two, so they are `Exact`. Only making a frame from directions needs `sqrt`, which is exact in the same sense.

| Operation | Formula |
|---|---|
| A ∘ B | p = p_A + R(q_A) p_B, q = q_A q_B |
| Inverse | q' = (w, −x, −y, −z), p' = −R(q') p |
| Mirror image m of a frame, swapping y | p = (x, −y, z), q = (w, −x, y, −z) |
| Turning an instance in its own space by B (`place.turn`) | A ∘ B; for a mirrored instance A ∘ m(B) ([why](record.md#turning)) |
| From directions x and z | Below |

**From directions:**
1. Scale z by the power of two that brings its largest number to 1 or more and below 2, and x too. An error if all three numbers are 0, or if one is NaN or infinite. Without this step the squares of very long or very
   short directions overflow or become 0. The scaling has to use `ldexp`: for 5·10⁻³²⁴ the factor would be 2¹⁰⁷⁴, which isn't a `double`.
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

There is no op for an angle in degrees yet. A direction gives any turn: a random yaw is a random direction in the plane ([how a graph makes it](ops.md#a-random-turn-for-each-tree)).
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
| A quarter turn, a mirror or both, and any other shift | The shift is rounded to whole steps **first**, halves always up, and then added. So all points of an instance move alike, faces stay flat, thicknesses stay the same, and parts that touch still touch. Each coordinate is off by at most half a step, 0.06 mm |
| Any other turn | Each point is rounded by itself. Flat faces with more than three corners are no longer exactly flat |

- **The rule: floor(s + ½),** where s is the shift in steps. Halves go up, also for negative shifts.
  - **Why not away from zero,** as `TileFrame::to_lattice` rounds with `std::round`: two parts that touch can have shifts with different signs. In steps: part A reaches from 0 to 3 and is shifted by −1.5, part B from 0 to 2 and is shifted by 1.5.
    They touch at 1.5. Away from zero A ends at 1 and B starts at 2, a gap of one step. With halves up both are at 2.
  - Of 1,680 pairs that touch, all with shifts at half steps, 420 came apart or overlapped with halves away from zero, and none with halves up [run].
  - **It holds if the two shifts differ by exactly a whole number of steps.** If rounding in the frames moved one of them from 1.5 to 1.499999999999, there is a gap of one step again. Whole and half steps at usual distances are exact in a `double`, so with quarter turns this doesn't happen. After other turns, or many moves, it can.
  - **How to calculate it:** r = floor(s), and one more if s − r ≥ ½. This was right for all of 800,011 numbers. The sum s + ½ as a `double` was wrong for one of them, 0.49999999999999994 [run].
- **Why the shift is rounded and not each point:** both give the same as long as the sum of point and shift is exact. For large coordinates the sum itself is rounded, and then points could move differently. The number is also needed only once for each instance.
- **Half steps are common:** centring a part whose width is an odd number of steps gives one.
- **This needs equal steps** in the prototype and in the target. For different steps plan 5 has to say what happens. Plan 5 also builds the rounding and its test, since the test bodies here have doubles.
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
| `place.turn` on 2,000 random instances, half of them mirrored, against the part turned first and then placed | Equal within 10⁻¹⁴ m |
| (3, 4, 0) times 3·10⁻¹⁶² as a direction | (0.6, 0.8, 0) within rounding: scaling to length 1 gives 0.6000000000000001 on the way |
| Parent and part moved alike, up to 1,000 times | How far their connectors drift apart: the table in [record.md](record.md#the-reader-for-hosts) |
| A part whose `base` points down, on a `seat` that points up at a height of 5 m | Position (0, 0, 5) and no turn, exactly |

**The first check ran the formulas in C++,** with clang-cl and cl, each with and without `/arch:AVX2`, with `/fp:precise` and, for clang, without contraction. All four programs gave the same bits. gcc and clang on Linux weren't tried.
- With contraction switched on the bits differ, so the flag in `CMakeLists.txt` is needed.
- **`frame.split` and `frame.make` aren't inverse to the bit:** of 10,000 random turns that were split and made again, all had other bits. The turn is the same within rounding. A graph that does this runs the ops after it once more.

## Compared with other programs

A [survey](../../research/instance-transform-models.md) of Maya, 3ds Max, Houdini, Fusion 360, SolidWorks, Onshape and USD (2026-12-24, from their documentation) asked what each stores for an instance. What follows for the record is my inference.

| Topic | What the survey found | Here |
|---|---|---|
| Pivots | The procedural instancers of Maya and 3ds Max don't use the full transform stack of their scene objects. Only Houdini has a pivot for each instance | None. The prototype's origin and its connectors do that job, and `place.turn` turns about any other point |
| Size (plan 8, PD-019) | Houdini and USD apply the size first, then the rotation, then the position | The same order fits: size, mirror, `frame`. The connectors' positions scale along, their directions don't |
| A size for each direction | Common in the animation programs. With a turned part on a scaled one it gives shear, which a frame can't hold | Plan 8 decides. One factor for all directions avoids the problem |
| Mirroring | USD has negative sizes and no flag | An export to USD has to turn the flag into a negative size, or use a mirrored prototype |
| Length of the quaternion | USD expects length 1 | An export scales it |
