# Plan 7, Stage 4: the road's line (2026-12-26)

Part of [the outcome](../2026-12-25-terrain-and-road-outcome.md).

**The goal is met.** The type `curve` can have bends and a height profile, and stations stand along them. Straight paths keep their bytes, their hashes and their stations. The [guide](../../design/procedural-terrain.md#the-line-of-a-road) says how to use it.

## What is built

- **Bends** (`shape/bends.*`, `shape/path.*`): the kind of run `Bend` = 2, which is a transition, an arc and a second transition. The path has a point at the start and at the end of each bend, `KEY/in` and `KEY/out`. Between them it follows the exact curve.
- **`curve.alignment`, `curve.profile`** (`shape/alignment_ops.cc`, `shape/heights.*`) and **`ground.follow`** (`gen/terrain/follow.*`), with all refusals of [ops.md](../2026-12-25-terrain-and-road/ops.md#the-roads-line).
- **`curve.stations`** works along bends with all its options. Its own code is the same: `shape/measured.h`, from which it takes places and directions, now knows bends and profiles.
- **`find_crossing`** says where a path enters the tile and where it leaves. It refuses a path that is closed, begins or ends inside, never enters, enters more than once, or runs along the edge for more than 1 m where it should cross it. Less than 8 mm on either side counts as on the edge. A path may touch the edge from inside, go through a corner, and begin or end exactly on the edge.
- **`make_road_line`** (`shape/road_line.*`) gives the line in the form that `curves::build_road` takes, for stage 5.

## Who reads a path

| Op | What it does with a bend or a profile |
|---|---|
| `curve.stations` | Follows both |
| `sweep` | Refuses both: `the path has a bend, "b", and only a path of straight runs can have a shape along it` |
| `curve.profile`, `ground.follow` | Take bends, and replace a profile that is there |
| `switch.curve` | Passes the curve on |
| `wire.span`, `place.*` | Get rows with frames and never a path. Tests: posts beside a curved line, and the poles and wires of G2 along an S-curve |

## What differs from the plan

- **A third column, `turn`,** besides `radius` and `transition`. Without it the angle would have to be calculated from the points, with rounding.
- **The profile isn't a column of the points.** Its rows have their own distances, so the path has them as a table of its own, behind its points in the saved form.
- **`sweep` refuses a profile too,** as it would build straight tops between the points.
- **Two bends that overlap by less than a step** (0.12 mm) also share a point. Otherwise rounding would decide whether a line with touching bends is refused.
- **A transition shorter than a step** counts as 0.
- **At the first and the last point** the radius and the transition don't matter, as there is no bend.
- **A profile** has to begin and end with the curve to 0.5 mm, and its rows have to be at least 1 cm apart.
- **`ground.follow`** needs a `spacing` of at least 1 m, and at least 1 m of the curve inside the tile. It also refuses ground on which the line would be steeper than 25%.

## Do straight paths keep every bit

Yes. `test_shape_path_kept` has the hashes of paths, their saved bytes and their stations, from every way of making them. The test was written and committed before the change (`1ec7193`), and passes since without an edit. The kept texts and the kept documents pass without a change too.

## Found on the way

- **A damaged file could stop the program for 20 s,** and so could such a number from a user: with a transition of less than about 10⁻³⁰⁶ m, `Cesaro2::make` takes that long to give up. This is why a transition is 0 or at least a step ([debugging guide](../../debugging/numerics.md#reading-a-damaged-path-takes-20-seconds)). `curves/` itself isn't changed.

## What is tested

- **`test_shape_bends`** (0.3 s): places, directions and lengths against a numerical integration of the curvature, to 0.1 µm. Where bends touch, the bound is 0.5 mm, as up to a step is left out there.
  - 300 random lines with radii from 7 to 1,000 m and turns to 155°: 207 are made, 185 of them with bends that touch. 93 are refused, each for a reason that the second calculation gives too.
  - The curvature has no jumps where there is a transition. All options of the stations. Refusals, saved forms, damaged files, renaming, groups at two depths.
- **`test_shape_lines`** (0.1 s): profiles without corners, a changed height that changes two gaps on each side, `make_road_line` with `build_road`, `sweep`, posts, and the power line.
- **`test_terrain_follow`** (0.1 s): crossings on, along and through the edge and the corners, 500 random straight lines against an exact cut, and the op.
- **`test_dcc_proc_lines`** (0.1 s): ground, line, heights and stations in a document have the hashes of the run without coredcc, also after saving and loading.
- Five hashes are written down, so CI compares the compilers.

## What isn't tested

- **Other compilers and the sanitizers.** CI does that.
- **Random curved lines across a tile.** The random test of `find_crossing` has straight lines only. Curved ones are tested by hand-made cases.
- **A line that crosses itself** isn't refused. `corridor.fit` has to do that.

## For stage 5

- **First `find_crossing(terrain, Measured(path), crossing, why)`,** then `make_road_line(path, beyond, 0x1p13, line, why)`. Both reasons are written for the user, so `corridor.fit` only adds its name.
- **`RoadLine`** has `plan` and `heights` for `build_road`, in steps. A distance d along the path, in steps, is at `begin` + d. `bends` has the key and the middle of each arc.
- **`beyond`** is in metres, on both sides. The curvature of a bend at an end falls to 0 over 24 m, and the grade goes on.
- **A path from `curve.polyline`** works if it is straight. One with a corner is refused, with the key of the point.
- **`half_tile`** gives half of the tile's size in metres.

## For stage 6

- **Names of stations** depend only on their number or on the point before them, as on straight paths. A changed bend leaves the ids and the bits of the stations before it.
- **Beside the road:** `place.offset` shifts along the axes of the whole table. For a shift to the side of the line, use `place.turn` with a frame that has the shift.
