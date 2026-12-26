# Plan 7: the ops

Part of [the plan](../2026-12-25-terrain-and-road.md), draft 1. Nothing here is built.

- **All ops are meant to be `Exact`:** equal bits on every machine. `curves/` takes its sines and cosines only from `detmath` [read]. That the fit and the tessellation are equal with every compiler is **not checked**.
- **Lengths** are in metres. "Step" is the grid's step of 2⁻¹³ m.
- **The tile has its own space,** with the origin in its middle. Terrain, curve and road share it. A frame puts the finished tile into the world.
- **Every error** names the op, the row's key where there is one, and the distance along the road.

## New types

| Type | What it holds |
|---|---|
| `terrain` | A grid of heights with its spacing. Between the samples the ground is a smooth surface that goes through all of them (the kind `heightfield` of `curves/`) |
| `lanes` | Lanes and shoulders to the left and right of a curve, each with a key |
| `corridor` | A road fitted to a terrain: the curve, the lanes, the two slopes and the stations. No faces yet |

`curve` and `body` exist and are extended. The guessed ops and types of G3 in `tests/support/proc/generator_table.h` go.

## Terrain

| Op | Inputs → outputs |
|---|---|
| `terrain.grid` | parameter `heights` (a grid); `spacing`, `margin` = 10 (samples) → `terrain` |
| `terrain.body` | `terrain`, `block` = 10 (sample distances), `material` → `body` |
| `ground.height` | `terrain`, `at` (a table with a column `frame`) → columns `height` and `normal` for the rows of `at` |

- **`heights` is a parameter, not an input,** because a document can give a grid only through a block that a parameter points to [read]. Rows go along y, columns along x.
- **`margin`:** so many samples on each side belong to the surface but not to the tile. A road that crosses the edge at an angle needs ground a little beyond it.
- **`terrain.body`** makes one face for each block of samples. Face ids come from (row, column) of the block, counted from the south-west corner. Class `terrain`.
- **`ground.height`** gives the undisturbed ground, without the road. Its columns belong to the rows it got, so `place.offset` can use them. It replaces the group `hills` of G2's proof.
- **Refused:** fewer than 4 × 4 samples; a spacing below 0.1 m; a tile or a height beyond ±8,192 m; a side that isn't a whole number of blocks; a row of `at` outside the samples (named by its place).

## The road's line

| Op | Inputs → outputs |
|---|---|
| `curve.alignment` | parameter `points`: list of (key, x, y, radius, transition), type `bend_point` → `curve`, level at height 0 |
| `curve.profile` | `curve`, `at` (a table), `distance` (column), `height` (column) → `curve` with these heights |

- **`points`** are where the straight parts would meet, as road designers give them. At each point between the first and the last the road turns: a transition, an arc of the `radius`, a transition. In a transition (a clothoid) the curvature grows evenly from 0 to that of the arc.
  - **Why points and not a list of straights and arcs:** a changed point changes only the road up to its neighbours. In a list of lengths and curvatures each change moves everything behind it.
  - **`transition` = 0** gives a plain arc.
- **`curve.profile`** draws a smooth line through the heights, with the slope at each row taken from its two neighbours. A changed height changes at most two gaps on each side.
- **A road that follows the ground** is four nodes: `curve.stations` every 200 m → `ground.height` → `math` (raise a little) → `curve.profile`. A designed profile is a table with distances and heights.
- **Refused:** neighbouring points closer than 1 cm; a radius below 10 m; a turn above 150°; a bend that needs more room than there is between its neighbours, with both keys; a transition longer than the turn allows; heights that don't begin and end with the curve; a grade above 25%.

**What changes in the type `curve`:**
- `RunKind` gets `Bend` = 2. The path has a point at the start and end of each bend, with the keys `KEY/in` and `KEY/out`. Radius, transition and profile are extra columns that a path without bends or profile doesn't have, so the saved form of today's paths keeps its bytes.
- **`curve.stations`** has to work along bends, with the direction from the curve. Its results on straight paths can't change (PD-017). This is allowed: no old text can contain a bend.
- **`sweep` refuses a path with a bend.** It has to be told so: today it reads only the points and would build a straight wall through the bend [read]. A crash barrier along a curved road is a separate, later step.

## The road

| Op | Inputs → outputs |
|---|---|
| `road.lane` | `before` (optional `lanes`), `key`, parameter `side` (`left`, `right`), `crossfall` = −0.02, `class` = "lane", `material` = "asphalt"; parameter `widths`: list of (key, distance, width), type `lane_width` → `lanes` |
| `corridor.fit` | `terrain`, `curve`, `lanes`, `cut` = 1.5, `fill` = 2, `verge` = 1, `limit` = 40, `step` = 50, `material` = "grass" → `corridor`, `deepest_cut`, `highest_fill` |
| `corridor.place` | `ground` (a `body`), `corridor`; parameter `check`: `quick` or `full`, as in `body.finish` → `body` |

**`road.lane`**
- Lanes are nodes in a chain, from the curve outwards on each side. Shoulders are lanes with another class. Widths are a list (PD-014), and change smoothly from one row to the next.
- **Refused:** a key used twice, a width below 10 cm, distances that don't increase. `corridor.fit` refuses lanes that fold over themselves on the inner side of a bend.

**`corridor.fit`: the slopes**
- `cut` and `fill` are the metres that a slope goes outwards for each metre of height, where the road lies below or above the ground.
- **The foot of the slope** stands √(`verge`² + (run · height)²) from the road's edge, where height is the difference to the ground at the foot, and run is `cut` or `fill`. So the strip is never narrower than `verge`, and passes from cut to fill without a corner.
- The strip between the road's edge and its foot is a surface of the kind `road3` with two borders. No new kind of surface is needed.
- **How exact:** the foot lies within 2⁻⁶ m (16 mm) of the ground, proven along the whole line, not sampled.
- **Stations** cut the road into pieces: every `step` metres, and where a bend, a transition, a width or a height begins. Within 2 m of such a place the regular station is left out.
- **Station names:** the number of the step, or the key of the row that causes it. So a longer first part renames nothing behind it.

**`corridor.place`**
1. Finds the faces of the ground that the road, its slopes and 10 m on each side touch, and removes them. It goes by faces and their neighbours, not by rows and columns of blocks.
2. Also removes small pieces of ground that the road cuts off from both sides.
3. Adds the road's faces and the slopes.
4. Closes the gap on each side with one face of ground, between the slope's foot and the blocks that are left.

**Ids of its faces**

| Face | Id from | Class |
|---|---|---|
| Lane or shoulder piece | (station name, lane key) | The lane's |
| Slope piece | (station name, side) | `slope` |
| Closing face | (side) | `terrain` |
| A block that stays | Kept from `ground` | Kept |

All get the columns `class`, `material`, `key` (the lane's, or the side) and `number` (the station's place along the road).

**What the two corridor ops refuse**

| Case | Message |
|---|---|
| The slope doesn't meet the ground within `limit` | Side, distance along the road, and the height that is left |
| The slope's foot leaves the samples | "a larger margin or a road further inside" |
| The road ends inside the tile, or starts there | Which end, and how far from the edge |
| The road comes back close to itself, or touches the edge between its ends | The two distances along the road |
| The ground isn't in exactly two pieces beside the road. Two roads in one tile are such a case | "the road has to divide the tile in two" |
| `ground` isn't one terrain, or not the one that the corridor was fitted to | – |

## Existing ops and the new bodies

What works is expected from reading, **not checked**.

| Op | With a body that has curved faces |
|---|---|
| `proto.make.body`, `place.*`, `switch.body`, output, groups | Work |
| `body.set_columns` | Works |
| `body.realize` | Refuses: Booleans need flat faces, and a turned curved face isn't the same surface |
| `PlacedMesh` | Gets a normal for each corner |

## Cost

One machine, busy with other builds, one run each. Prototype, 2 km × 2 km, 401 × 401 samples. "Goal" is what the plan has to reach, and is an estimate.

| Step | Now | Goal |
|---|---|---|
| `terrain.body` | 2.0 s | 0.4 s |
| `corridor.fit` | 0.35 s | 0.35 s |
| `corridor.place`, quick check | 6.1 s | 1.0 s |
| Triangles and normals | 3.7 s | 1.0 s |
