# Ground and roads in a procedural graph

Status: **built** by [plan 7](../plans/2026-12-25-terrain-and-road.md) ([outcome](../plans/2026-12-25-terrain-and-road-outcome.md)). For people who build graphs, and for those who write a host or an op.

A graph makes a square piece of ground from a grid of heights, and puts one road into it, with lanes, shoulders and slopes. The result is one solid body with smooth faces.

- [A complete example](#a-complete-example) is a script that makes such a tile. [All numbers](#all-numbers) lists what can be changed.
- **What is refused,** with what to do about it, is in a table at the end of each section: [line](#the-line-of-a-road), [lanes and slopes](#lanes-and-slopes), [road in the ground](#the-road-in-the-ground).
- [Limits](#limits) says what can't be made, and [rough ground](#rough-ground) how uneven the heights can be.
- [ops.md](../plans/2026-12-25-terrain-and-road/ops.md) has every op of the plan with its inputs, ids and errors.
- [procedural-water.md](procedural-water.md) has lakes and rivers, and roads that cross them.
- [procedural-road-gaps.md](procedural-road-gaps.md) leaves stretches out of a road, for example for a bridge.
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

## A complete example

A script for forgedcc that makes a tile of 400 m x 400 m with a road and its materials. It was run as it stands here (2026-12-26). The state it returns is `Ready`.

```js
const run = (id, inputs) => cdcc.run(ctx, id, inputs, {lastUsed: false})

// 1. The heights: 101 x 101 samples, 5 m apart, in metres. The first row is the southernmost.
const side = 101, z = new Float64Array(side * side)
for (let row = 0; row < side; row++)
  for (let column = 0; column < side; column++)
    z[row * side + column] = 100 + 8 * Math.sin(column / 14) + 6 * Math.cos(row / 17)
const {block: heights} = run('ubertopo.heights.new',
  {name: 'Hills', rows: side, columns: side, values: new Uint8Array(z.buffer)})

// 2. An object that shows a new, empty graph, and a function that adds a node to it.
const {object} = run('ubertopo.generated.new', {name: 'Tile'})
const graph = 'graphs["Tile"]'
const add = (op, {params = {}, links = {}, ...values}) => {
  const node = cdcc.addGraphNode(ctx, graph, 'proc.' + op)
  for (const [key, v] of Object.entries(params)) cdcc.set(ctx, `${graph}.nodes[#${node}].params.${key}`, v)
  for (const [key, v] of Object.entries(values)) cdcc.set(ctx, `${graph}.nodes[#${node}].inputs.${key}`, v)
  for (const [key, [from, output]] of Object.entries(links)) cdcc.addGraphLink(ctx, graph, from, output, node, key)
  return node
}

// 3. The ground: 81 samples without the margin, so a tile of 400 m in 8 x 8 blocks of 50 m.
const terrain = add('terrain.grid', {params: {heights}, spacing: 5, margin: 10})
const ground = add('terrain.body', {links: {terrain: [terrain, 'terrain']}, block: 10, material: 'grass', depth: 20})

// 4. The road's line. It begins and ends outside the tile, and gets its heights from the ground.
let last
for (const [key, x, y, radius, transition] of
     [['a', -260, -80, 0, 0], ['b', -60, -60, 120, 40], ['c', 70, 90, 100, 30], ['d', 260, 110, 0, 0]])
  last = add('bend_point.add', {links: last ? {before: [last, 'items']} : {}, key, x, y, radius, transition})
const line = add('curve.alignment', {links: {before: [last, 'items']}})
const curve = add('ground.follow',
  {links: {terrain: [terrain, 'terrain'], curve: [line, 'curve']}, spacing: 100, above: 0.3})

// 5. Lanes and shoulders, on each side from the line outwards.
let lanes
for (const [key, side, width, crossfall, name, material] of
     [['left', 'left', 3.5, -0.02, 'lane', 'asphalt'], ['left shoulder', 'left', 1.5, -0.04, 'shoulder', 'gravel'],
      ['right', 'right', 3.5, -0.02, 'lane', 'asphalt'], ['right shoulder', 'right', 1.5, -0.04, 'shoulder', 'gravel']])
  lanes = add('road.lane', {params: {side, widths: [{key: '0', distance: 0, width}]},
    links: lanes ? {before: [lanes, 'lanes']} : {}, key, crossfall, class: name, material})

// 6. The road is fitted to the ground and put into it.
const fit = add('corridor.fit', {links: {terrain: [terrain, 'terrain'], curve: [curve, 'curve'], lanes: [lanes, 'lanes']},
  cut: 1.5, fill: 2, material: 'bank'})
const place = add('corridor.place', {links: {ground: [ground, 'body'], corridor: [fit, 'corridor']}})

// 7. One placement at the origin, which is the output of the graph.
const prototype = add('proto.make.body', {links: {content: [place, 'body']}})
const frame = add('frame.make', {at: [0, 0, 0], x: [1, 0, 0], z: [0, 0, 1]})
const placed = add('place.set', {links: {prototype: [prototype, 'prototype'], frame: [frame, 'frame']}})
const output = cdcc.addGraphNode(ctx, graph, 'graph.output')
const id = cdcc.addGraphInterface(ctx, graph, 'output', 'tile', 'proc.coll')
cdcc.addGraphLink(ctx, graph, placed, 'items', output, `#${id}`)

// 8. A material for each name.
for (const [name, baseColor] of Object.entries({grass: [0.13, 0.19, 0.07], earth: [0.23, 0.14, 0.08],
     asphalt: [0.05, 0.05, 0.055], gravel: [0.32, 0.29, 0.25], bank: [0.24, 0.2, 0.1]}))
  run('render.material.new', {name, baseColor, roughness: 1})

// The state is Ready, or Failed with an error.
return forgedcc.updateGenerated(ctx).map((block) => [block.name, block.state, block.error])
```

- **To change something,** set a value of a node, such as `cdcc.set(ctx, 'graphs["Tile"].nodes[#ID].inputs.cut', 2)`. The number of a node is what `cdcc.addGraphNode` returned. The graph runs again before the next picture.
- **A click on the road** gives the key of a face: `forgedcc.pickKey(ctx, view, x, y)` returns it with a path. At this path are `class`, `material` and `area`. The key stays when a slope or a height changes.
- **A cut view** shows earth under the road, because the body is solid.
- **Two examples as texts** are in `source/ubertopo/tests/data/proc/`:
  - `terrain_road.graph.txt` has the same steps. Its `switch.curve` chooses between `ground.follow` and heights from a table. `terrain_road.values.txt` makes a tile of 200 m, and `terrain_road.large.values.txt` one of 2 km.
  - `road_side.graph.txt` adds a power line, posts and a building ([below](#things-beside-the-road)).
- **Without a document:** [procedural-ir-text.md](procedural-ir-text.md) says how to run such a text.

## All numbers

All lengths are in metres. A value without a default has to be given.

| Node | Input | Default | What it does |
|---|---|---|---|
| `terrain.grid` | `spacing` | – | Distance between two samples |
| | `margin` | 10 | Samples on each side that aren't part of the tile |
| `terrain.body` | `block` | 10 | Size of a block of ground, in gaps between samples. It changes the ids of all blocks |
| | `material`, `earth` | –, "earth" | Materials of the top, and of the sides and the bottom |
| | `depth` | 20 | How far the bottom is below the lowest sample |
| `bend_point.add`, or a row of `points` | `x`, `y` | – | Where two straight parts would meet |
| | `radius` | – | Radius of the bend, at least 10. The first and the last point have no bend, so theirs isn't used |
| | `transition` | – | Length over which the road goes from straight to the full bend |
| `ground.follow` | `spacing` | 200 | Distance between the heights taken from the ground. Larger: a smoother road with higher slopes |
| | `above` | 0.3 | How far the road lies above the ground at these places |
| `curve.profile` | `distance`, `height` | – | Heights that you give yourself |
| `curve.raise` | `heights` | – | Least height for each row of `spans` |
| | `ramp` | 60 | Length over which the line comes down again |
| `road.lane` | `side` | `left` | On which side of the line the lane is |
| | `widths` | – | Width of the lane, at one or more distances |
| | `crossfall` | -0.02 | How far it rises for each metre outwards |
| | `class`, `material` | "lane", "asphalt" | Names for simulations and for materials |
| `road.mouth` | `width` | 5 | Width of the drive |
| | `radius`, `radius_after` | 4, 0 | Length of the rounded corners along the road. 0 for the second one: the same as the first |
| | `depth` | 3 | How much wider the lane gets |
| | `apron_length` | 5 | How far before the edge of the lane the drive's body ends |
| | `lane` | "" | Key of the lane that gets wider. Empty: the outermost one of the class `lane` |
| `terrain.level_mouth` | `below` | 0.15 | How far the ground lies below the piece between drive and road |
| `corridor.apron` | `thickness` | 0.4 | Thickness of this piece |
| | `material` | "asphalt" | Its material |
| `corridor.fit` | `cut` | 1.5 | Metres outwards for each metre of height, where the road is below the ground. Larger: a flatter slope |
| | `fill` | 2 | The same where the road is above the ground |
| | `verge` | 1 | Least width of a slope |
| | `limit` | 40 | Greatest width of a slope |
| | `step` | 50 | Greatest length of one piece of road. It changes the ids of the pieces |
| | `material` | "grass" | Material of the slopes |
| | `gaps` | none | A table of [stretches to leave out](procedural-road-gaps.md), with the columns `from`, `to` and `key` |
| | `wall_material` | "concrete" | Material of the walls at the ends of these gaps |
| `corridor.place` | `check` | `quick` | `full` looks for all faults of the body, and takes minutes for a large tile |
| `corridor.keep_clear` | `distance` | 0 | How much around each level place has to stay free. Take two spacings of the samples |
| `corridor.clearance` | `farthest` | 50 | Points that are farther from the road all get the next number above this one. Take at least the limit that you compare with |

## The grid and the tile

- **Units and order:** heights are in metres. The first row is the southernmost, and a row goes from west to east.
- Each tile uses a local coordinate system with the origin in the middle of the tile. The x axis points east, y points north and z points up.
- The ground forms a smooth surface that passes through every sample. The surface can rise a little above or dip below the neighbouring samples, so a grid of real heights has to be cleaned of single wrong samples first.
- **`margin`** samples on each side belong to the surface but not to the tile. They give the ground beside the tile, which a neighbouring tile has inside. `margin` = 0 is allowed.
- **`block`** is the size of a block, in gaps between samples. Each side of the tile has to be a whole number of blocks.
- **Limits:** at least 4 x 4 samples, at least 0.1 m apart. No coordinate can be beyond ±8,192 m, also not between two samples.

## The body

- **Faces:** the blocks on top (class `terrain`), four flat sides (`terrain_side`) and one flat bottom (`terrain_bottom`). Sides and bottom have the material `earth`.
- The terrain body is solid and has one space, so a cut view shows earth below the ground.
- The bottom of the body lies `depth` metres below the lowest sample of the tile and its margin, and `depth` is at least 1 m.
- **Ids don't depend on heights.** A block's id comes from its row and column, counted from the south-west corner. A side's comes from its direction. So a selected block stays selected when the ground changes. Another size of `block` gives other blocks.
- The terrain supports slopes of any steepness. Overhangs are impossible, because each place has only one height.
- The program computes normals from the smooth surface and not from the triangles. As a result, no line shows where two blocks meet, or two pieces of a lane or slope.
- **It can't be cut or joined.** `body.realize` refuses a body with curved faces ([PD-035](../procedural-decisions.md#pd-035-to-pd-037-plan-7-a-terrain-tile-with-a-road-2026-12-26)).
- **Keep it outside of groups,** or make a prototype of it inside the group. A body that leaves a group gets new ids and is built again.

## Standing on the ground

- **`ground.height`** takes a `terrain` and a table `at` with a column `frame`. It gives the columns `height` and `normal` for these rows.
- **To put poles on the ground,** use `ground.height` for the stations of the line, and `place.offset` with the column `height`. The heights have to be made from the same stations, because a column fits a table by the ids of its rows.
- **The frames are in the tile's own space.** `ground.height` uses only their x and y. `place.offset` adds the height to the z that a frame has, so start with stations at z = 0.
- **A place outside the samples is refused.** The error has its x and y, and the text of its column `key`, or its row if there is no such column. A place on the margin is allowed.
- **Level ground under a building or a drive,** and a fence that follows the ground, are in [procedural-level-ground.md](procedural-level-ground.md).

## The line of a road

| Step | What | Result |
|---|---|---|
| 1. Line | `curve.alignment` with its list `points` | A `curve` at height 0 |
| 2. Heights | `ground.follow` with the terrain, or `curve.profile` with a table | The same curve with heights |
| 3. Stations | `curve.stations` | Rows with a `frame`, x along the road |

- **`points`** are where the straight parts would meet. Each has a `key`, `x`, `y`, a `radius` and a `transition`, in metres. The line starts at the first point, ends at the last one, and turns near those between them, without going through them.
- The parameter **`transition`** sets the length over which the curvature grows from 0 to the curvature of the arc. The curvature falls again over the same length after the arc. A `transition` of 0 gives a plain arc.
- **Begin and end outside the tile,** or on its edge. The curve has to cross the tile exactly once.
- **`ground.follow`** takes the height of the ground at equal distances of at most `spacing` between the two edges, adds `above`, and draws a smooth line through these heights. A larger `spacing` gives a smoother road, with more cut and fill. Beyond the tile the grade goes on.
- **`curve.profile`** is for heights that you know. `at` is a table with one row for each height, with the columns `distance` and `height`. The first row must have the distance 0, and the last row must have the length of the curve as its distance. A changed height changes the line by at most two rows on each side.
- **`curve.raise`** lifts such a line to a least height in some stretches, for example [over rivers](procedural-road-gaps.md#gaps-at-rivers).
- **Distances** are measured on the map, not along the slope.
- **Stations with `even`** stand at both ends of each bend, with the keys `KEY/in` and `KEY/out` in the column `corner`, and at equal distances between.
- **Things beside the road:** use `place.turn` with a frame that has the shift to the side. `place.offset` shifts all rows in the same direction.
- **To keep things away from the road,** use `corridor.clearance` with their table and the `corridor`. It gives each row its distance from the nearest place of the road with its slopes, and 0 on them. Then `column.compare` and `filter`.
- **A shape along the line,** such as a crash barrier or a curb: `sweep` refuses a path with bends or a profile, so put `curve.chords` before it ([how](procedural-barriers.md#a-crash-barrier)).

| Mistake | Message | What to do |
|---|---|---|
| A small radius | `curve.alignment: the radius at the point "b" is 9.5 m, but has to be at least 10 m` | Take a larger radius |
| A sharp turn | `the line turns by 168.69 degrees at the point "b", and can't turn by more than 150` | Use two points for the turn |
| Points that are too close for their bends | `the bends at the points "b" and "c" need 149.52 m and 115.32 m of the line from "b" to "c", which is 250.6 m long` | Make the radius or the transition of one of them smaller, or move them apart |
| A long transition | `the transition at the point "b" is 120 m long, and a turn of 56.54 degrees with the radius 120 m allows at most 118.42 m` | Take a shorter transition or a larger radius |
| Steep ground, or heights that differ too much | `ground.follow: the ground is too steep to follow: the grade is 27.6% at the distance 485.72 m, and can't be more than 25%` | Take a larger `spacing`, or lead the line across the hill at a flatter angle |
| A line that comes back | `ground.follow: the curve enters the tile more than once, at the distances … and …` | Move the points so that the line crosses the tile once |

## Lanes and slopes

| Step | What | Result |
|---|---|---|
| 1. Lanes | One `road.lane` for each lane and shoulder, in a chain through `before` | `lanes` |
| 2. Fit | `corridor.fit` with the terrain, the curve with its heights, and the lanes | A `corridor`, `deepest_cut` and `highest_fill` in metres |

- **Order:** on each side the first lane of the chain is next to the line, and each further one lies outside it. Left and right are seen along the line, and can be mixed in the chain.
- **`key`** names a lane. The names of its faces will be made from it, so don't change it later.
- **`widths`** has at least one row with `key`, `distance` and `width`. Between two rows the width changes smoothly. Before the first and behind the last it stays.
- **`crossfall`** is how many metres a lane rises for each metre outwards. -0.02 lets the water run off to the side.
- To model a **shoulder**, add a lane with `class` = `shoulder` and give that lane a separate material.
- **In a group,** link widths from outside to `widths_before`. The op `lane_width.add` makes them.
- The parameters **`cut`** and **`fill`** set the horizontal metres of slope for each metre of height. `cut` applies where the road is below the ground, and `fill` where the road is above the ground. A larger number gives a flatter slope.
- Every slope is at least **`verge`** wide and at most **`limit`** wide.
- **Slopes can be flatter than asked for** beside a terrace or a bank, because their foot can't jump.
- The parameter **`step`** limits the length of each piece of road. Pieces are counted from the middles of the bends, so a change at one bend leaves the names of nearly all others.
- **To check the heights,** look at `deepest_cut` and `highest_fill`. Large numbers mean that the line should follow the ground more closely.

| Mistake | Message of `corridor.fit` | What to do |
|---|---|---|
| The line ends in the tile | `the curve ends inside the tile, 30 m from its edge, but has to do that on the edge or beyond it` | Move the first or the last point beyond the edge. For a tile of 400 m that is more than 200 m from the middle |
| The road is too far below or above the ground | `the right slope doesn't meet the ground within 40 m at the distance 50.25 m; 9.86 m of height are left there` | Give the road other heights, take a smaller `cut` or `fill`, or a larger `limit` |
| The road runs close to the edge | `the foot of the left slope runs along the edge of the tile at the distance …, less than 1 m from it` | Let it cross the edge at a larger angle, or move it further inside. Less than about 6° is refused |
| The road only touches a corner | `the foot of the left slope never enters the tile; the road has to be further inside` | Move the line towards the middle of the tile |
| A slope reaches beyond the samples | `… is beyond the samples of the terrain …; the terrain needs a larger margin, or the road has to be further inside` | Take more samples and a larger `margin`, so that the tile stays the same |
| A bend is too tight for the width of the road or of a slope | `the left slope folds over itself at the distance …`, with the radius there | Take a larger radius, or make the slope lower there |
| The road crosses itself or passes close to itself | `the road comes back to itself: at the distances … and … its slopes are less than 1 m apart, or lie on each other` | Move the parts of the line apart |

All distances are along the curve, from its first point.

## A drive that joins the road

A lane can get wider where a drive arrives, and a piece of asphalt closes the gap between the two. The ops `road.mouth`, `terrain.level_mouth` and `corridor.apron` do that: [procedural-drive-joins-road.md](procedural-drive-joins-road.md).

## The road in the ground

| Step | What | Result |
|---|---|---|
| 1. Ground | `terrain.body`, from the same terrain that `corridor.fit` got | A solid `body` |
| 2. Road | `corridor.place` with this `ground` and the `corridor` | One solid `body`, and the table `faces` |
| 3. Placement | `proto.make.body`, `frame.make`, `place.set` | As for ground alone |

- **What it does:** it removes the blocks of ground that are closer than about 10 m to the slopes, puts lanes and slopes there, and closes the gap on each side with one face of ground. Lanes, slopes and sides end exactly at the edge of the tile.
- The faces get the classes `lane` and `shoulder` (or the classes that `road.lane` sets) and `slope`. The two closing faces get the class `terrain`. The rest is as in `terrain.body`.
- **Materials:** lanes have their own, slopes that of `corridor.fit`, and the closing faces that of the ground.
- **`faces`** has a row for each piece of a lane or slope and for the closing faces, with `class`, `material`, `key` (the key of the lane, or `left` and `right`) and `number`, which counts the pieces along the road. The rows have the ids of the faces.
- The road body also has the column `number`, which holds -1 for every face outside the road pieces.
- **Ids:** the id of a piece comes from the name of the station where it begins and from the key of its lane, or from its side. So most pieces and blocks stay selected when the road moves. Blocks that it newly covers go, and those that it leaves come back with their old ids.
- **With [gaps](procedural-road-gaps.md#what-comes-out)** there are walls of the class `abutment`, and one closing face with the key `beside`.
- **`check` = `full`** also looks for faces that touch or cross. It takes about 1 minute for 2 km over smooth hills, and 4 minutes over rough ground. It found no fault in any road that was tried, so `quick` is enough for normal work.
- Each tile can hold only one road. The op refuses a ground that already has a road.

| Mistake | Message of `corridor.place` | What to do |
|---|---|---|
| The ground has a road | `` `ground` has a road already `` | Link `ground` to `terrain.body`. A second road needs a second tile |
| The ground isn't from `terrain.body` | A message that begins with `` `ground` isn't a body that terrain.body makes `` | The same |
| Two different terrains | `` `ground` belongs to another terrain than `corridor` `` | Link `terrain.body` and `corridor.fit` to the same `terrain.grid` |
| The ground isn't deep enough | ``the road goes down to … m, … m along its curve, and the bottom of the ground is at … m. There has to be at least 1 m between them, so terrain.body needs a larger `depth` `` | Take a larger `depth` |

## Things beside the road

`road_side.graph.txt` shows all of these. They are placed parts in tables of their own, with an output for each table.

- **Posts along the shoulder:**
  1. `curve.stations` on the road's own curve, the one that `corridor.fit` gets, with `exact` and a `spacing`. Its rows lie on the line of the road, at the height of the road.
  2. `filter` on the column `distance`, to keep only the posts inside the tile. The line begins outside it, and no op says where the road enters. Read the distances from the picture, or calculate them from the points.
  3. `place.turn` with a `frame.make` whose `at` is (0, distance to the left, height). To the right is negative. Take the height from the lane and shoulder profile at that distance: with a lane of 3.5 m at -0.02, and 1 m of shoulder at -0.04, it is -0.11 m.
  4. `place.at` with the post.
- **Poles of a power line on the ground:** `curve.stations` on a line of their own at z = 0, `ground.height` for these stations, and the heights into the group of the power line ([procedural-barriers.md](procedural-barriers.md)).
- To place a building, let `place.turn` move the frame of the building to the middle of the building. Then read the ground height there with `ground.height`, and lift the building by that height with `place.offset`. The floor of the building stays level, so on a slope one side sinks into the ground while the opposite side stands above it. In the example the corners are between 0.85 m below and 0.76 m above the ground. Give the building a base that goes down far enough, or [make the ground level](procedural-level-ground.md) there.
- **`ground.height` doesn't know the road.** It gives the ground as it was before. Things on a lane, a shoulder or a slope get their height from the road's curve.
- If you put `corridor.keep_clear` after `corridor.fit`, the graph reports an error when the road comes too close to a building ([how](procedural-level-ground.md#a-road-beside-level-places)).
- **Nothing else keeps things away from the road by itself.** `corridor.clearance` gives each place its distance from the road with its slopes, and `filter` takes out those that are too close ([how](procedural-vegetation.md#roads-areas-and-lines)).

## Rough ground

Real heights are less smooth than hills from a formula. "Bumps of 0.6 m" means here that neighbouring samples, 5 m apart, differ by up to 0.6 m more than on the smooth hills.

- **It isn't refused.** The tile of 2 km with a road was built with bumps of up to 5 m. What is refused is ground that a slope can't meet within `limit`, and a road above 25% of grade.
- **It is slower and larger,** because the surface needs more triangles:

  | Bumps | First run | A number of the road changed | Triangles in memory |
  |---|---|---|---|
  | None | 1.3 s | 1.0 s | 8.7 MB |
  | 0.2 m | 2.6 s | 1.8 s | 15.6 MB |
  | 0.6 m | 3.9 s | 3.2 s | 24.9 MB |
  | 1 m | 4.3 s | 3.3 s | 25.0 MB |
  | 1.5 m | 4.1 s | 3.5 s | 30.3 MB |
  | 2 m | 7.6 s | 6.1 s | 43.4 MB |

  These are medians of 5 runs on a machine that was also building other programs, so they can be off by a third. At 0.6 m the first run was measured six times, with 3.6 to 5.2 s.
- Up to about 0.6 m, the tile takes about 4 s. Up to 1.1 m, the triangles of the tile stay below 25 MB. From about 1.7 m on, time and memory nearly double.
- **What helps:** smooth the heights before they go into the block, use fewer samples with a larger `spacing`, or make the tile smaller.
- **Single wrong samples** make a peak or a hole. Clean them first, since the surface goes through every sample.
- **Beside a step in the ground,** such as a terrace, slopes are flatter than asked for ([lanes and slopes](#lanes-and-slopes)).
- **Only heights from formulas were tried,** no real elevation data.

## Limits

- **One road for each tile,** and it goes from edge to edge. No junctions of roads, and no road that ends inside. A lane can get wider for a [drive](#a-drive-that-joins-the-road).
- **No tunnels for roads, and no retaining walls.** A road can have [gaps](procedural-road-gaps.md) with abutments, and finds them itself at rivers. [Bridges](procedural-bridges.md) and [culverts](procedural-culverts.md) go into them. Without a gap it crosses a river [on a dam](procedural-water.md#water-and-roads). Where a slope doesn't meet the ground within `limit`, the road is refused.
- **The ground can't be cut or joined** with other solids, so there is no cellar. For a level place under a building, change the heights first ([procedural-level-ground.md](procedural-level-ground.md)).
- **Tiles that lie side by side** weren't tried. No op makes sure that the ground or a road goes on in the next tile.
- Each lane keeps one crossfall over its whole length, including in bends.
- **A crash barrier along a bend has straight pieces.** So does its outline, up close. They turn by 5 degrees or less, and a smaller `angle` makes them finer ([how](procedural-barriers.md#a-crash-barrier)).
- **Each change builds the whole tile again.** For ground much larger than 2 km use several tiles.

## Heights in a document

- **`ubertopo.heights.new`** makes a block. Without `values` all heights are 0.
- **`ubertopo.heights.set`** writes a rectangle of samples: `block`, `row`, `column`, `rows`, `columns`, `values`. It is one undo step, which keeps only the samples of the rectangle. Samples that are there already, to the last bit, are no step: the block keeps its grid, and nothing made from it is stale.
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

- **With a road of 2.2 km,** from the start or from a change to the finished triangles, on a machine that was also building other programs:

  | | Smooth hills | Bumps of 0.6 m |
  |---|---|---|
  | `terrain.body` | 0.19 s | 0.7 s |
  | `corridor.fit` | 0.36 s | 0.8 s |
  | `corridor.place` | 0.37 s | 1.1 s |
  | Triangles and normals | 0.29 s | 1.2 s |
  | All of these, the first run | 1.3 s | 3.9 s |
  | A number of the road changed | 1.0 s | 3.2 s |
  | The heights changed | 1.2 s | 4.0 s |
  | Load a saved body | 0.3 s | 1.0 s |
  | Size of the saved body | 2.6 MB | 2.8 MB |
  | Triangles in memory | 8.7 MB | 24.9 MB |

- **Since plan 8 it is about 10% faster:** on smooth hills the first run takes 0.99 s instead of 1.10, and a number of the road 0.79 instead of 0.91 ([measured](../plans/2026-12-27-vegetation-stand-outcome/stage-9b-updates.md#the-terrain-tile-with-a-road-plan-7) one after the other). The table is older.
- **In a document,** from a change to the finished mesh, the times are nearly the same: 1.2 s, 1.1 s and 1.5 s on smooth hills, and 3.9 s, 3.4 s and 4.4 s with bumps of 0.6 m.

- A change to the road reruns the fit, the placement and the triangulation, while the result of `terrain.body` stays cached.
- **Each change of a sample builds the whole tile again.** For larger ground, use several tiles.
- **Very large blocks are slower too:** one block of 400 m takes three times as long as 64 blocks of 50 m.

## For code

- The directory **`gen/terrain/`** contains the terrain type and the terrain ops. The directory builds the target `ubertopo_terrain`, which does not depend on coredcc. `add_terrain_ops` adds them to a table, and `generators::add_all_ops` (`gen/all_ops.h`) adds all ops that the kit has.
- The method **`Terrain::field()`** returns the surface in steps of 2⁻¹³ m. All ops that receive the same terrain share one field.
- **`ground_body.h`** makes the parts of the body (`ground_parts`), and finds blocks, sides, bottom, surface and space in a body that `terrain.body` made (`find_ground_faces`). It doesn't use ids for that.
- **`shape/path/bends.h`, `shape/path/heights.h` and `shape/path/path.h`** have bends, profiles and the type `curve`. `Measured` (`shape/path/measured.h`) gives the place and the direction at a distance.
- **`gen/terrain/follow.h`** has `find_crossing`, where a path enters the tile and leaves it. **`shape/path/road_line.h`** makes the curves that `curves::build_road` takes.
- **`corridor.clearance` and `corridor.keep_clear`** are in `gen/road/` too.
- **`gen/road/`** has the types `lanes`, `corridor` and `mouth` and their ops. It is the target `ubertopo_road` and doesn't know coredcc. `fit_corridor()` does the work of `corridor.fit`, and `add_curves()` gives the curves and surfaces of a corridor for a body. `mouth/` has the type `mouth` and the ops for a drive that joins the road. `place/` has `corridor.place`: `place_corridor()` makes the parts of the body, and `build_placed()` builds it.
- **`shape/draw/surface_normals.h`** gives the normals of curved faces from their surfaces, for `PlacedMesh`.
- **`dcc/proc/height_block.h`** has the block, and `height_commands.h` its commands.
