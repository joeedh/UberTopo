# Ground and roads in a procedural graph

Status: **being built** by [plan 7](../plans/2026-12-25-terrain-and-road.md). Stages 3 to 6 made what is described here ([outcome](../plans/2026-12-25-terrain-and-road-outcome.md)). What is left is the proof with whole graphs. For people who build graphs, and for those who write a host or an op.

- [ops.md](../plans/2026-12-25-terrain-and-road/ops.md) has every op of the plan with its inputs, ids and errors.
- [procedural-generated-block.md](procedural-generated-block.md) says how a host shows what a graph makes.

## A tile in five steps

| Step | What | Result |
|---|---|---|
| 1. Heights | The command `ubertopo.heights.new` with `name`, `rows`, `columns` and `values` | A block `ubertopo.Heights` in the document |
| 2. Terrain | `terrain.grid`. Its parameter `heights` points to the block. Inputs: `spacing`, `margin` | A `terrain` |
| 3. Body | `terrain.body` with `block`, `material`, `depth` and `earth` | A solid `body` |
| 4. Placement | `proto.make.body`, `frame.make`, `place.set` | A table with one placement |
| 5. Output | An output of the graph with this table | `ubertopo.Generated` shows it |

- **For ground of 2 km x 2 km** take 421 x 421 samples that are 5 m apart. With `margin` = 10 and `block` = 10 this gives 40 x 40 blocks of 50 m.
- **Materials** are names, such as `grass` and `earth`. The host gives each name a material.

## The grid and the tile

- **Units and order:** heights are in metres. The first row is the southernmost, and a row goes from west to east.
- **The tile has its own space:** the origin is in its middle, x goes to the east, y to the north and z up.
- **Between the samples** the ground is a smooth surface that goes through every sample. It can go a little above or below its neighbours, so a grid of real heights has to be cleaned of single wrong samples first.
- **`margin`** samples on each side belong to the surface but not to the tile. They give the ground beside the tile, which a neighbouring tile has inside. `margin` = 0 is allowed.
- **`block`** is the size of a block, in gaps between samples. Each side of the tile has to be a whole number of blocks.
- **Limits:** at least 4 x 4 samples, at least 0.1 m apart. No coordinate can be beyond ±8,192 m, also not between two samples.

## The body

- **Faces:** the blocks on top (class `terrain`), four flat sides (`terrain_side`) and one flat bottom (`terrain_bottom`). Sides and bottom have the material `earth`.
- **It is solid:** it has one space, so a cut view shows earth below the ground.
- **The bottom** is `depth` metres below the lowest sample of the tile and its margin, and `depth` is at least 1 m.
- **Ids don't depend on heights.** A block's id comes from its row and column, counted from the south-west corner. A side's comes from its direction. So a selected block stays selected when the ground changes. Another size of `block` gives other blocks.
- **Slopes of any steepness** work, but not overhangs, as each place has one height.
- **Normals come from the surface,** not from the triangles. So no line shows where two blocks meet, or two pieces of a lane or slope.
- **It can't be cut or joined.** `body.realize` refuses a body with curved faces ([PD-035](../procedural-decisions.md#pd-035-to-pd-037-plan-7-a-terrain-tile-with-a-road-2026-12-26)).
- **Keep it outside of groups,** or make a prototype of it inside the group. A body that leaves a group gets new ids and is built again.

## Standing on the ground

- **`ground.height`** takes a `terrain` and a table `at` with a column `frame`. It gives the columns `height` and `normal` for these rows.
- **To put poles on the ground,** use `ground.height` for the stations of the line, and `place.offset` with the column `height`. The heights have to be made from the same stations, because a column fits a table by the ids of its rows.
- **The frames are in the tile's own space.** `ground.height` uses only their x and y. `place.offset` adds the height to the z that a frame has, so start with stations at z = 0.
- **A place outside the samples is refused,** with the place and the row. A place on the margin is allowed.

## The line of a road

| Step | What | Result |
|---|---|---|
| 1. Line | `curve.alignment` with its list `points` | A `curve` at height 0 |
| 2. Heights | `ground.follow` with the terrain, or `curve.profile` with a table | The same curve with heights |
| 3. Stations | `curve.stations` | Rows with a `frame`, x along the road |

- **`points`** are where the straight parts would meet. Each has a `key`, `x`, `y`, a `radius` and a `transition`, in metres. The line starts at the first point, ends at the last one, and turns near those between them, without going through them.
- **`transition`** is the length over which the curvature grows from 0 to that of the arc, and falls again behind it. 0 gives a plain arc.
- **Begin and end outside the tile,** or on its edge. The curve has to cross the tile exactly once.
- **`ground.follow`** takes the height of the ground at equal distances of at most `spacing` between the two edges, adds `above`, and draws a smooth line through these heights. A larger `spacing` gives a smoother road, with more cut and fill. Beyond the tile the grade goes on.
- **`curve.profile`** is for heights that you know. `at` is a table with one row for each height, with the columns `distance` and `height`. The first distance is 0, and the last one is the length of the curve. A changed height changes the line by at most two rows on each side.
- **Distances** are measured on the map, not along the slope.
- **Stations with `even`** stand at both ends of each bend, with the keys `KEY/in` and `KEY/out` in the column `corner`, and at equal distances between.
- **Things beside the road:** use `place.turn` with a frame that has the shift to the side. `place.offset` shifts all rows in the same direction.
- **A shape along the line** isn't possible yet. `sweep` refuses a path with bends or a profile.

| Mistake | Message |
|---|---|
| A small radius | `curve.alignment: the radius at the point "b" is 9.5 m, but has to be at least 10 m` |
| A sharp turn | `the line turns by 168.69 degrees at the point "b", and can't turn by more than 150` |
| Points that are too close for their bends | `the bends at the points "b" and "c" need 149.52 m and 115.32 m of the line from "b" to "c", which is 250.6 m long` |
| A long transition | `the transition at the point "b" is 120 m long, and a turn of 56.54 degrees with the radius 120 m allows at most 118.42 m` |
| Steep ground, or heights that differ too much | `ground.follow: the ground is too steep to follow: the grade is 27.6% at the distance 485.72 m, and can't be more than 25%` |
| A line that comes back | `ground.follow: the curve enters the tile more than once, at the distances … and …` |

## Lanes and slopes

| Step | What | Result |
|---|---|---|
| 1. Lanes | One `road.lane` for each lane and shoulder, in a chain through `before` | `lanes` |
| 2. Fit | `corridor.fit` with the terrain, the curve with its heights, and the lanes | A `corridor`, `deepest_cut` and `highest_fill` in metres |

- **Order:** on each side the first lane of the chain is next to the line, and each further one lies outside it. Left and right are seen along the line, and can be mixed in the chain.
- **`key`** names a lane. The names of its faces will be made from it, so don't change it later.
- **`widths`** has at least one row with `key`, `distance` and `width`. Between two rows the width changes smoothly. Before the first and behind the last it stays.
- **`crossfall`** is how many metres a lane rises for each metre outwards. -0.02 lets the water run off to the side.
- **A shoulder** is a lane with `class` = `shoulder` and a material of its own.
- **In a group,** link widths from outside to `widths_before`. The op `lane_width.add` makes them.
- **`cut` and `fill`** say how many metres a slope goes outwards for each metre of height, where the road is below or above the ground. A larger number gives a flatter slope.
- **`verge`** is the least width of a slope, and **`limit`** the largest one.
- **Slopes can be flatter than asked for** beside a terrace or a bank, because their foot can't jump.
- **`step`** is the greatest length of one piece of road. Pieces are counted from the middles of the bends, so a change at one bend leaves the names of nearly all others.
- **To check the heights,** look at `deepest_cut` and `highest_fill`. Large numbers mean that the line should follow the ground more closely.

| Mistake | Message of `corridor.fit` |
|---|---|
| The line ends in the tile | `the curve ends inside the tile, 30 m from its edge, but has to do that on the edge or beyond it` |
| The road is too far below or above the ground | `the right slope doesn't meet the ground within 40 m at the distance 50.25 m; 9.86 m of height are left there` |
| The road runs close to the edge | `the foot of the left slope runs along the edge of the tile at the distance …, less than 1 m from it` |
| The road only touches a corner | `the foot of the left slope never enters the tile; the road has to be further inside` |
| A slope reaches beyond the samples | `… is beyond the samples of the terrain …; the terrain needs a larger margin, or the road has to be further inside` |
| A bend is too tight for the width of the road or of a slope | `the left slope folds over itself at the distance …`, with the radius there |
| The road crosses itself or passes close to itself | `the road comes back to itself: at the distances … and … its slopes are less than 1 m apart, or lie on each other` |

All distances are along the curve, from its first point.

## The road in the ground

| Step | What | Result |
|---|---|---|
| 1. Ground | `terrain.body`, from the same terrain that `corridor.fit` got | A solid `body` |
| 2. Road | `corridor.place` with this `ground` and the `corridor` | One solid `body`, and the table `faces` |
| 3. Placement | `proto.make.body`, `frame.make`, `place.set` | As for ground alone |

- **What it does:** it removes the blocks of ground that are closer than about 10 m to the slopes, puts lanes and slopes there, and closes the gap on each side with one face of ground. Lanes, slopes and sides end exactly at the edge of the tile.
- **Classes:** `lane` and `shoulder`, or what `road.lane` says, `slope`, and `terrain` for the two closing faces. The rest is as in `terrain.body`.
- **Materials:** lanes have their own, slopes that of `corridor.fit`, and the closing faces that of the ground.
- **`faces`** has a row for each piece of a lane or slope and for the closing faces, with `class`, `material`, `key` (the key of the lane, or `left` and `right`) and `number`, which counts the pieces along the road. The rows have the ids of the faces.
- **The body has the column `number` too.** It is -1 for faces that aren't pieces of the road.
- **Ids:** the id of a piece comes from the name of the station where it begins and from the key of its lane, or from its side. So most pieces and blocks stay selected when the road moves. Blocks that it newly covers go, and those that it leaves come back with their old ids.
- **`check` = `full`** also looks for faces that touch or cross. It takes about 1 minute for 2 km over smooth hills, and 4 minutes over rough ground. It found no fault in any road that was tried, so `quick` is enough for normal work.
- **One road for each tile.** A ground that has a road already is refused.

| Mistake | Message of `corridor.place` |
|---|---|
| The ground has a road | `` `ground` has a road already `` |
| The ground isn't from `terrain.body` | A message that begins with `` `ground` isn't a body that terrain.body makes `` |
| Two different terrains | `` `ground` belongs to another terrain than `corridor` `` |
| The ground isn't deep enough | ``the road goes down to … m, … m along its curve, and the bottom of the ground is at … m. There has to be at least 1 m between them, so terrain.body needs a larger `depth` `` |

## Heights in a document

- **`ubertopo.heights.new`** makes a block. Without `values` all heights are 0.
- **`ubertopo.heights.set`** writes a rectangle of samples: `block`, `row`, `column`, `rows`, `columns`, `values`. It is one undo step, which keeps only the samples of the rectangle.
- **`values`** are the bytes of 64-bit numbers, row by row. In a script: `new Uint8Array(heights.buffer)` for a `Float64Array`.
- **One call takes at most 64 MiB,** which is 2,896 x 2,896 samples. For a larger grid, make a block without `values` and fill it in parts. The most is 4,096 x 4,096.
- **The size of a grid can't change.** Make a new block and let the node point to it.
- **To read the samples,** use the members `rows`, `columns` and `values` of the block. `values` is empty for a grid above 64 MiB.
- **When graphs run again:** after a change of the samples, every graph that points to the block, and no other graph. A change of the block's name runs nothing.
- **Without a block,** if none was chosen, `terrain.grid` refuses the grid, which has 0 x 0 samples. If the block was deleted, the error is `parameter heights: the block is gone`. Undo brings both back.
- **Reading files** with heights isn't built. A script can read them.

## What it costs

RelWithDebInfo with clang on the owner's machine, 421 x 421 samples of smooth hills:

| | Time | Size |
|---|---|---|
| Make the block | 3 ms | 1.7 MB |
| Change one sample | 2 ms | 368 bytes in undo |
| Change all | 6 ms | 2.8 MB in undo |
| Run the graph for ground alone | 0.17 s | |
| Triangles and normals | 0.31 s | |
| Save the document, load it | 77 ms, 8 ms | 1.4 MB |

- **With a road of 2.2 km:**

  | | Smooth hills | Bumps of up to 0.6 m between neighbouring samples |
  |---|---|---|
  | `terrain.body` | 0.17 s | 0.51 s |
  | `corridor.fit` | 0.47 s | 0.90 s |
  | `corridor.place` | 0.38 s | 0.94 s |
  | Triangles and normals | 0.29 s | 1.0 s |
  | Load a saved body | 0.28 s | 0.70 s |
  | Size of the saved body | 2.6 MB | 3.0 MB |
  | Triangles in memory | 8.7 MB | 24.6 MB |

- **A change of the road** runs the fit, the placement and the triangles again, but not `terrain.body`.
- **Each change of a sample builds the whole tile again.** For larger ground, use several tiles.
- **Very large blocks are slower too:** one block of 400 m takes three times as long as 64 blocks of 50 m.

## For code

- **`gen/terrain/`** has the type and the ops. It is the target `ubertopo_terrain` and doesn't know coredcc. `add_terrain_ops` adds them to a table, and `generators::add_all_ops` (`gen/all_ops.h`) adds all ops that the kit has.
- **`Terrain::field()`** is the surface, in steps of 2⁻¹³ m. All ops that get one terrain share it.
- **`ground_body.h`** makes the parts of the body (`ground_parts`), and finds blocks, sides, bottom, surface and space in a body that `terrain.body` made (`find_ground_faces`). It doesn't use ids for that.
- **`shape/bends.h`, `shape/heights.h` and `shape/path.h`** have bends, profiles and the type `curve`. `Measured` (`shape/measured.h`) gives the place and the direction at a distance.
- **`gen/terrain/follow.h`** has `find_crossing`, where a path enters the tile and leaves it. **`shape/road_line.h`** makes the curves that `curves::build_road` takes.
- **`gen/road/`** has the types `lanes` and `corridor` and their ops. It is the target `ubertopo_road` and doesn't know coredcc. `fit_corridor()` does the work of `corridor.fit`, and `add_curves()` gives the curves and surfaces of a corridor for a body. `place/` has `corridor.place`: `place_corridor()` makes the parts of the body, and `build_placed()` builds it.
- **`shape/surface_normals.h`** gives the normals of curved faces from their surfaces, for `PlacedMesh`.
- **`dcc/proc/height_block.h`** has the block, and `height_commands.h` its commands.
