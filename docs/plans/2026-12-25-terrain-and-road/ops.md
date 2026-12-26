# Plan 7: the ops

Part of [the plan](../2026-12-25-terrain-and-road.md). **Draft 2, after a pressure test, approved on 2026-12-26.** All of it is built. Where a stage did it differently, [its outcome](../2026-12-25-terrain-and-road-outcome.md) says so.

- **All ops are meant to be `Exact`:** equal bits on every machine. `curves/` takes its sines and cosines only from `detmath` [read]. The fit of draft 1 gave equal bits with clang-cl and MSVC on 60 roads [run]. The new foot, Linux, ARM and the triangles with MSVC are **not checked**.
- **Lengths** are in metres. "Step" is the grid's step of 2⁻¹³ m.
- **The tile has its own space,** with the origin in its middle. Terrain, curve and road share it. A frame puts the finished tile into the world.
- **Every error** names the op, the row's key where there is one, and the distance along the road.

## New types

| Type | What it holds |
|---|---|
| `terrain` | A grid of heights with its spacing. Between the samples the ground is a smooth surface that goes through all of them (the kind `heightfield` of `curves/`) |
| `lanes` | Lanes and shoulders to the left and right of a curve, each with a key |
| `corridor` | A road fitted to a terrain: the curve, the lanes, the two slopes, the places where they cross the tile's edge, and the stations. No faces yet |

`curve` and `body` exist and are extended. The guessed ops and types of G3 in `tests/support/proc/generator_table.h` go.

## Terrain

| Op | Inputs → outputs |
|---|---|
| `terrain.grid` | parameter `heights` (a grid); `spacing`, `margin` = 10 (samples) → `terrain` |
| `terrain.body` | `terrain`, `block` = 10 (sample distances), `material`, `depth` = 20, `earth` = "earth" → `body` |
| `ground.height` | `terrain`, `at` (a table with a column `frame`) → columns `height` and `normal` for the rows of `at` |
| `ground.follow` | `terrain`, `curve`, `spacing` = 200, `above` = 0.3 → `curve` with the ground's heights |

- **`heights` is a parameter, not an input,** because a document can give a grid only through a block that a parameter points to [read]. Rows go along y, columns along x.
- **`margin`:** so many samples on each side belong to the surface but not to the tile. A road that crosses the edge at an angle needs ground a little beyond it.
- **`terrain.body`** makes a solid piece of ground: one face on top for each block of samples, four flat sides, and one flat bottom `depth` metres below the lowest sample.
  - **Ids:** a block from its (row, column), counted from the south-west corner. A side from its direction. The bottom from its name.
  - **Classes:** `terrain`, `terrain_side`, `terrain_bottom`. Sides and bottom have the material `earth`.
  - **It has one space,** with the class `earth`, stated as solid (DEC-028).
- **`ground.height`** gives the undisturbed ground, without the road. Its columns belong to the rows it got, so `place.offset` can use them. It replaces the group `hills` of G2's proof.
- **`ground.follow`** is the recipe for a road that follows the ground, as one op.
  - Its heights are taken at equal distances of at most `spacing`, from the place where the curve enters the tile to the place where it leaves. The slope at each is that of the ground over half a gap on both sides. Outside the tile the grade stays the same.
  - **Why an op:** `curve.stations` with `exact` has no row at the end of the curve. With `even` it has a row at each end of a bend, and these can be close together. On ground with steps two close rows can give any grade.
- **Refused:** fewer than 4 × 4 samples; a spacing below 0.1 m; a tile or a height beyond ±8,192 m; a side that isn't a whole number of blocks; a `depth` below 1 m; a row of `at` outside the samples (named by its place); a curve that doesn't cross the tile.

## The road's line

| Op | Inputs → outputs |
|---|---|
| `curve.alignment` | parameter `points`: list of (key, x, y, radius, transition), type `bend_point` → `curve`, level at height 0 |
| `curve.profile` | `curve`, `at` (a table), `distance` (column), `height` (column) → `curve` with these heights |

- **`points`** are where the straight parts would meet, as road designers give them. At each point between the first and the last the road turns: a transition, an arc of the `radius`, a transition. In a transition (a clothoid) the curvature grows evenly from 0 to that of the arc.
  - **Why points and not a list of straights and arcs:** a changed point changes only the road up to its neighbours. In a list of lengths and curvatures each change moves everything behind it.
  - **`transition` = 0** gives a plain arc.
- **Where the line begins and ends:** the first and the last point lie on the edge of the tile or anywhere beyond it. What lies beyond is cut off. A point inside is refused by `corridor.fit`.
- **Two bends may touch** (an S-curve). A straight part between them may have any length. One shorter than a step is left out, and the two bends then share one point of the path.
- **`curve.profile`** is for a designed profile: a table with distances and heights. It draws a smooth line through them, with the slope at each row taken from its two neighbours. A changed height changes at most two gaps on each side.
- **Refused:** neighbouring points closer than 1 cm; a radius below 10 m; a turn above 150°; a bend that needs more room than there is between its neighbours, with both keys; a transition longer than the turn allows; heights that don't begin and end with the curve; a grade above 25%.

**What changes in the type `curve`:**
- `RunKind` gets `Bend` = 2. The path has a point at the start and end of each bend, with the keys `KEY/in` and `KEY/out`. Where two bends share a point, it has the key of the first, `KEY/out`.
- **Radius, transition and profile** are extra columns that a path without bends or profile doesn't have, so the saved form of today's paths keeps its bytes. `points()` has a fixed list of columns today [read], so it has to learn to leave some out.
- **The least length of 1 cm** for a run stays for paths without bends. Beside a bend it is one step.
- **`curve.stations`** has to work along bends, with the direction from the curve. Its results on straight paths can't change (PD-017). This is allowed: no old text can contain a bend.
- **`sweep` refuses a path with a bend.** It has to be told so: today it reads only the points and would build a straight wall through the bend [read]. A crash barrier along a curved road is a separate, later step.

## The road

| Op | Inputs → outputs |
|---|---|
| `road.lane` | `before` (optional `lanes`), `key`, parameter `side` (`left`, `right`), `crossfall` = −0.02, `class` = "lane", `material` = "asphalt"; parameter `widths`: list of (key, distance, width), type `lane_width`; `widths_before` (optional, rows that come before `widths`) → `lanes` |
| `corridor.fit` | `terrain`, `curve`, `lanes`, `cut` = 1.5, `fill` = 2, `verge` = 1, `limit` = 40, `step` = 50, `material` = "grass" → `corridor`, `deepest_cut`, `highest_fill` |
| `corridor.place` | `ground` (a `body`), `corridor`; parameter `check`: `quick` or `full`, as in `body.finish` → `body`, `faces` |

**`road.lane`**
- Lanes are nodes in a chain, from the curve outwards on each side. Shoulders are lanes with another class. Widths are a list (PD-014), and change smoothly from one row to the next.
- **Refused:** no key or one used twice, no width, a width below 10 cm or above 100 m, distances that don't increase by at least 1 cm, a crossfall beyond ±1, more than 60 lanes.

**`corridor.fit`: the slopes**
- **Limits:** `cut` and `fill` 0 to 100, `verge` 0.1 to 100 m, `limit` from `verge` to 200 m, `step` 5 to 10,000 m.
- `cut` and `fill` are the metres that a slope goes outwards for each metre of height, where the road lies below or above the ground.
- **The wanted foot** stands √(`verge`² + (run · height)²) from the road's edge, where height is the difference to the ground at the foot, and run is `cut` or `fill`. So the strip is never narrower than `verge`, and passes from cut to fill without a corner.
- **The real foot** is the smallest line that is nowhere closer to the road than the wanted foot, and whose distance from the road changes by at most 1 m for each metre of road. It is smoothed over 2 m, twice.
  - Without this limit the foot jumps wherever the ground is steeper than the slope, for example at a terrace.
  - **Price:** beside a step the slope is flatter than asked for. The foot stood up to 38 m further out than the formula says [run].
  - Where the foot nears the tile's edge, it may change less, so that it crosses the edge only once. The limit is 0.7 times the change that would make it run along the edge, but at least 0.1 m for each metre.
- **`verge`** can be 0.1 m or more. With 0.02 m the fit fails, since the two borders of the strip can't be proven to be apart [run].
- The strip between the road's edge and its foot is a surface of the kind `road3` with two borders. No new kind of surface is needed.
- **How exact:** inside the tile, the foot lies within 2⁻⁶ m (16 mm) of the ground, proven along the whole line, not sampled.

**`corridor.fit`: where the road crosses the edge**
- The op extends the line at both ends, first with a curvature that falls to 0 over 24 m, then straight, with the same grade, until everything has left the tile.
- Each border of a lane and each foot has to cross the tile's outline exactly twice. The crossings are found to the last bit.
- **Along the edge the road is cut** by a chain of short straight edges that lie exactly on the tile's edge. Each has a line on the road's surface (`segment2`) and a proven tolerance of at most 2⁻⁶ m. If a corner of the tile lies inside the road, the chain goes through it.

**`corridor.fit`: stations and their names**
- Stations cut the road into pieces of at most `step` metres. They need no special places: heights, widths, and the ends of arcs can change inside a piece.
- **Sections:** the road between two neighbouring bends' middles is a section, and so is the part before the first and after the last. At the edge of the tile, a section begins or ends where the last border or foot has crossed.
- Each section is divided evenly into as few pieces as possible.
- **Name of a station:** (key of the last bend before it, or `start`; number in the section). The middle of a bend has the number 0. The first piece of the road is always called `start`, wherever it begins.
- **Too close:** a station less than 2 m behind another, or before the end, is left out. The numbers of the others stay. That only happens with bends whose middles are less than 2 m apart, or beside the edge.
- **What a change does,** 3,000 random roads of 2 km with two bends [sim]. Share of roads where a station appears or disappears:

| Change | Draft 1 | Now | At most |
|---|---|---|---|
| A point moved 10 cm | 3.7% | 0.1% | 1 station |
| A point moved 1 m | 32% | 1.2% | 1 |
| A point moved 20 m | 96% | 27% | 2 |
| Radius 5% larger | 79% | 7% | 2 |
| First point 1 m further out | 47% | 0% | 0 |
| Whole road 1 m or 20 m to the side | – | 0% | 0 |
| Whole road 37 m along itself | 99% | 99%, only in the first and last section | 5 |

  **As built** (stage 5), with 300 roads: 0.7%, 3.7%, 29% to the side and 45% in any direction, 3%, 0%, 0%, 89%. At most 1, 1, 2, 1, 0, 0 and 4 stations ([with the real fit](../2026-12-25-terrain-and-road-outcome/stage-5-fit.md#names-of-stations-claim-18)).

  With a station at both ends of each arc and transition, a radius 5% larger renamed stations on 41% of the roads, up to 19 at once. So those stations are gone.

**`corridor.place`**
1. Finds the blocks that the road, its slopes and 10 m on each side touch, and removes them. It goes by faces and their neighbours, not by rows and columns.
2. Also removes blocks that are cut off from the tile's outline, and one of two blocks that touch only at a corner.
3. Adds the pieces of lanes and slopes, cut along the tile's edge. Where a border bends more than 1 m away from the straight line between its ends, it gets more corners, as many as it needs (halved again and again). These are no stations, so they change no face's id.
   - **Why:** `Builder` triangulates a face between its corners. In a tight bend the straight line can cut through a block that stays [run].
4. Closes the gap on each side with one face of ground. Its outline follows the slope's foot, the blocks that are left, and the edge of the tile with its corners.
5. Makes the four sides of the ground again, since the road changes their upper edge.
6. Compares the area of all faces on top, seen from above, with that of the tile. Both are whole numbers of steps, so they have to be equal. That takes no time.

**Ids of its faces**

| Face | Id from | Class |
|---|---|---|
| Lane or shoulder piece | (name of the station where it begins, lane key) | The lane's |
| Slope piece | (name of the station where it begins, side) | `slope` |
| Closing face | (side of the road) | `terrain` |
| A block that stays, a side, the bottom | Kept from `ground` | Kept |

**As built** (stage 6), the output `faces` is a table of the pieces of lanes and slopes and of the closing faces. It has the columns `class`, `material`, `key` (the lane's, or the side) and `number` (the station's place along the road, -1 for ground). The body has all of these but `key`, because the columns that an op adds to a body can't be texts.

**What the two corridor ops refuse**

| Case | Message |
|---|---|
| The line begins or ends inside the tile, or never enters it | Which end, and how far from the edge |
| A border of a lane or a foot never enters the tile, as with a road that only touches a corner | Which one |
| A border or a foot crosses the edge more than twice | Which one, and the distances |
| A foot comes within 1 m of the edge more than 10 m from where it crosses it | "the foot of the slope runs along the tile's edge", side, distance. This also refuses crossings flatter than about 6° |
| The slope doesn't meet the ground within `limit` | Side, distance, and the height that is left |
| The slope's foot leaves the samples | "a larger margin or a road further inside" |
| Lanes or slopes fold over themselves on the inner side of a bend | Side, distance, radius |
| The road comes back to itself: two places of its outline are closer than 1 m. They count if they are more than 10 m apart along the same foot, or more than 30 m along the road for opposite feet. A road that crosses itself is such a case | The two distances |
| A foot or a cut can't be proven exact enough after 10 rounds | Side, distance. Didn't occur in about 3,500 roads |
| The road goes below 1 m above the ground's bottom | "a larger `depth`" |
| `ground` isn't what `terrain.body` makes, or has a road already, or belongs to another terrain | – |

- **`corridor.fit` finds all of these but the last two.** It checks distances on the outline flattened to 5 cm, with every segment, not on samples.
- **If the body can't be built all the same,** the message has the reason that `build_regions` gives. Today `say_region_fault` then runs the full check to find the place, which takes 40 to 60 s for a tile. With curved faces that happens only with `check` = `full`, and the message says so.

## Existing ops and the new bodies

What works is expected from reading, **not checked**.

| Op | With a body that has curved faces |
|---|---|
| `proto.make.body`, `place.*`, `switch.body`, output, groups | Work |
| `body.set_columns` | Works |
| `body.realize` | Refuses: Booleans need flat faces, and a turned curved face isn't the same surface |
| `PlacedMesh` | Gets a normal for each corner |

## Cost

One machine, busy with other builds. Tile of 2 km × 2 km, 401 × 401 samples, road and slopes, solid ground. "Prototype" has the speed-up of stage 1 and the new edge. "Goal" is what the plan has to reach.

| Step | Draft 1 | Prototype | Goal |
|---|---|---|---|
| `terrain.body` | 2.0 s | 0.32 s, without the sides | 0.4 s |
| `corridor.fit` | 0.35 s | 0.68 s on average over 400 roads, 1.7 s at most. As built: 0.51 s, 0.8 s at most over 20 | 0.8 s |
| `corridor.place`, quick check | 6.1 s | 0.3 s for the faces, 0.45 s for the build. As built: 0.38 s in all | 0.8 s |
| Triangles and normals | 3.7 s | 0.45 s | 0.5 s |
| Loading a saved tile, which builds it again | – | As built: 0.28 s | 0.7 s |
