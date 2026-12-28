# Plan 8, stage 7: points, areas, distances and the road

## Result

- **All masks of `stand` run.** On the tile of 2 km, 39,744 of 58,346 plants stay. No trunk stands on the road or its slopes, in the clearing, outside the outline or within 8 m of the power line. A test checks every plant with formulas of its own.
- **Another limit for the noise takes 164 ms** (goal 200 ms), although three more masks are there now.
- **A moved road takes 228 ms** for the stand's ops. That is above the goal of 200 ms and well below the 500 ms at which the plan stops.
- All three ops are exact, as the plan says.
- No existing op, id, hash or draw key changed.

## What is built

| File, in `source/ubertopo/` | What it has |
|---|---|
| `shape/scatter/query_ops.*` | The ops `query.inside` and `query.distance` |
| `shape/scatter/level_distance.*` | Which points are in an area, a path as straight pieces, distances |
| `shape/scatter/nearest_line.*` | A tree of boxes that finds the nearest line |
| `shape/scatter/area_rows.*` | The test of `sample.lattice`. It also takes lines now, and rows and cells may be left out |
| `gen/road/clearance.*` | The outline of a road with its slopes, and the op `corridor.clearance` |
| `tests/test_shape_queries.cc`, `tests/test_road_clearance.cc` | The tests of the ops |
| `tests/test_proc_stand_masks.cc` | The masks of `stand`, plant by plant |

- **`query.inside`** sorts the points into cells and asks the test that `sample.lattice` has. So both always agree, also on a side.
- **`query.distance`** puts everything that it measures to into one tree. The tree leaves out only boxes that are certainly farther away. The result is therefore the smallest of the distances from the single lines, to the last bit, and the order of the rows or lines doesn't matter.
- **1 mm for bends is kept.** Arcs and transitions become straight pieces that are at most 2⁻¹¹ m (0.49 mm) away. This follows from the length of a piece and the smallest radius. A dense search of 7,486 distances found at most 0.488 mm.

## What differs from the plan

| Plan | Now | Why |
|---|---|---|
| `corridor.clearance` measures straight across the road | The level distance to the nearest place of the road with its slopes | See below |
| It fails for a point near the road without a place straight across | It never fails | Every point has a distance |
| Beyond `farthest` the value is `farthest` | The next number above `farthest` | `greater than 3` with `farthest` = 3 emptied the stand (finding 7 of the pressure test) |
| The noise is the first mask | The noise is the last one | Another limit for it runs one `logic` instead of four |
| Trunks begin at the ground | 0.3 m below it, and 0.1 m for the hazels | On a slope the lower side hung in the air |

### What the clearance is measured to

- **To the outline of the road:** both feet of the slopes and the two ends. Inside of it the clearance is 0.
- **It is a distance that a user can trust:** nothing of the road is nearer. "Straight across" gives more than that where a slope changes its width or where the road bends.

| 20 roads, about 2,700 points beside each, up to 40 m away | Result |
|---|---|
| Straight across is never smaller | in all points, to 1 mm |
| Straight roads, and several with wide bends | equal, to 1 cm |
| Largest difference | 6.70 m |
| Points that are 3 m or less from the road, but more than 3 m straight across | up to 12 for each road |

- **It has no jumps** between pieces, at the ends or inside tight bends. The test walks 40 lines past each road in steps, and the clearance never changes by more than the step.
- **At the edge of the tile** the corridor goes on for at least 8 m along the road, and the clearance counts that part too. If the road leaves at less than about 20° to the edge, a point farther along the edge can get more than 3 m although the road would pass closer outside the tile. The drawn road is always counted.

### `farthest`

- Every limit up to `farthest` works. **With a limit above `farthest` nothing is greater,** so the stand is empty. That is easy to see, but there is no message. The default of 50 m is above all usual limits.
- 0, negative numbers, NaN and more than 2²⁸ m are refused.

## The stand

How many plants stay. The first column is each mask alone, the second one is the mask with all above it.

| Mask | 600 m, alone | 600 m, together | 2 km, alone | 2 km, together |
|---|---|---|---|---|
| After the spacing | 5,278 | 5,278 | 58,346 | 58,346 |
| In the outline | 4,493 | 4,493 | 52,600 | 52,600 |
| Not in the clearing | 5,191 | 4,406 | 57,264 | 51,518 |
| More than 8 m from the power line | 5,147 | 4,282 | 57,850 | 51,036 |
| More than 3 m from the road | 5,086 | 4,102 | 57,689 | 50,406 |
| Noise above -0.2 | 4,140 | 3,198 | 45,951 | 39,744 |

- **The road moved** (one of its points by 30 or 40 m): 74 plants went and 64 came on 600 m, 298 and 266 on 2 km. Each of them is less than 3 m from one of the two roads. All others have the same place, size, species and shape (check S3).
- What runs again then: `corridor.clearance`, one `column.compare`, two `logic`, `filter`, and the group that places the plants.
- **The trunks:** `foot` and `edge` of each section moved down. Each plant still is one closed solid and is drawn as a copy, so it has 100 triangles or more.
- **The hedge didn't change.** It has no ground, and its line rises by at most 4%. Under a trunk of 8 cm that is 3 mm.

## Times

Release, clang-cl, middle of 7 runs, tile of 2 km. "Before" is stage 6b, with the noise as the only mask.

| | Before | Now | Goal | Stop above |
|---|---|---|---|---|
| First run | 1,104 ms | 1,502 ms, of which 331 for fitting the road | 2.5 s | 5 s |
| Another limit for the noise | 179 ms | 164 ms | 0.2 s | 0.5 s |
| Another shape of the oaks | 58 ms | 51 ms | 0.3 s | 0.6 s |
| The road moved, only the stand | – | **228 ms** (561 with the road) | 0.2 s | 0.5 s |
| Values of the first run | 189.5 MB | 223.5 MB | 300 MB | 512 MB |

- On 600 m: 244 ms, 14 ms, 11 ms, and 28 ms for the moved road (141 with the road).
- **The order of the masks saves about 15 ms.** With the noise first, another limit takes 179 ms.
- The noise's change can be faster now because fewer plants are left to place: 39,744 instead of 45,951.

The ops of the stand after the road moved:

| Op | ms |
|---|---|
| Everything outside the ops (ids, hashes, cache) | 110 |
| `corridor.clearance`: 20 for the outline, 28 for the distances | 49 |
| `filter` | 13 |
| `ground.height`, `place.at`, `random.turn`: each | 9 |
| `place.turn`, `column.lookup`: each | 8 |
| `place.offset`, `random.pick`, `column.join_text`: each | 3 to 4 |
| `logic`, `column.compare` | 1 |

- In a first run, both `query.inside` together take 6 ms and `query.distance` takes 4.
- **What would help:** sharing books ([stage 6b](stage-6b-books.md#ideas-that-werent-used)) works on the 110 ms outside the ops. How much of that it saves wasn't measured. No time is above a stop limit, so it isn't needed now.

Single searches with 58,000 points:

| | Lines | ms |
|---|---|---|
| A line, up to 50 m | 6,000 | 26 |
| The same line, any distance | 6,000 | 631 |
| An area | 4,000 | 52 |
| 50,000 places | 50,000 | 232 |

- **A large `farthest` is slow,** because far points then have to look at much of the line.

## Tests

- **`test_shape_queries`** (5 s, label `san_slow`):
  - `query.inside` against `sample.lattice` on random stars with holes, also far from the origin, and against whole numbers on sides and corners;
  - the tree against each line alone;
  - bends against a dense search; curve, area and places together;
  - `farthest` at, below and above the distances and the limits;
  - no points, no places, a point at the center of a bend, closed curves, holes, wrong numbers;
  - other orders of the rows, and a pinned hash.
- **`test_road_clearance`** (11 s, label `san_slow`): 27 roads with cuts and fills of up to 6 m, tight bends, transitions, and a road that comes back beside itself. At most 0.481 mm from a dense search. Then walks without jumps, known places, orders and a pinned hash. `--across` prints the comparison above.
- **`test_proc_stand_masks`** (5 s, label `san_slow`): the masks and the moved road on 600 m. `--large` does it on 2 km (50 s, label `long`).
- **Ran and passed,** Release with clang-cl: these three, the large tile, `test_proc_stand_graphs`, `test_shape_lattice`, `test_shape_all_ops`, `test_proc_kept_texts`, `test_dcc_proc_shapes` and `test_dcc_proc_roads`.

## Faults put in on purpose

Each was taken out again.

| Fault | Found by |
|---|---|
| The tree leaves boxes out too early | `test_shape_queries` |
| A point on a side is outside | `test_shape_queries` |
| A point on the upper edge of the area's box is outside | `test_shape_queries` |
| Pieces of a bend are twice as long | `test_shape_queries` |
| Beyond `farthest` the value is `farthest` | `test_shape_queries` |
| An outline that lies over itself has a hole there | `test_shape_queries` |
| The same, only for cells without a side | First by **nothing**. `test_shape_queries` has the case now |
| The clearance counts from the edge of the lanes | `test_road_clearance` |
| The road ends at the edge of the tile | `test_road_clearance` |
| A point on the road gets its distance from the foot | `test_road_clearance` |
| The limit at the road is 2.9 m | `test_proc_stand_masks` |
| One oak begins at the ground | `test_proc_stand_graphs` |

## For stage 8

- **A plant's height is measured from its frame** (z = 0) and not from its lowest point. The trunks go 0.3 m lower, so the height of the body's box is too large by that much, times the size.
- The volume below the frame belongs to the trunk, and so not to the crown.

## What wasn't checked

- Debug builds, gcc and cl, Linux and the sanitizers. Only CI runs those. The pinned hashes show there whether the bits are equal.
- The rest of UberTopo's tests, and forgedcc with this version.
- Check S4, a road that moves where no plants are. It comes with stage 9.
- Roads that leave the tile at less than 20°, compared with how they would go on outside.
- Pictures. Somebody else makes them.
