# Lakes and rivers in a procedural graph

- **Status:** built by stages 1 to 4b of [plan 11](../plans/2026-12-30-water.md), up to 2026-12-31. The permanent tests were compiled but not run yet. The numbers here come from throwaway programs.
- **For** people who build graphs. The ground and roads are in [procedural-terrain.md](procedural-terrain.md), beds and level places in [procedural-level-ground.md](procedural-level-ground.md), and plants in [procedural-vegetation.md](procedural-vegetation.md).

You say where the water is: a place and a level for each lake, and a line for each river. The graph finds the shores. The result is a solid body of water that stands in the ground.

## What water is

| Value | What it is |
|---|---|
| `terrain` | The ground: a grid of heights with a smooth surface through them |
| `water` | A second grid of heights, for the surface of the water. It also knows which places are wet, and which lake or river is there |
| `body` | The solid made of the water, with a surface, a bed and sides |

- **Water belongs to one terrain.** Each op that takes the water also needs the terrain for which it was made, and refuses any other.
- **Water never changes the ground.** Digging is done before, with `terrain.basin` and `terrain.channel`.

## The example

`source/ubertopo/tests/data/proc/lake_and_river.graph.txt`, with its values beside it, makes a tile of 400 m x 400 m: a lake with an island, a river from the western edge into the lake, a road that crosses the river on a dam, and about 290 trees.

These are the numbers that you will want to change. The root is `d6`, so `d6/23.4` is the fourth input of its node 23. x points east and y north, and 0, 0 is the middle of the tile.

| Number | Now | What it is |
|---|---|---|
| `d6/23.4` | 39.5 | Level of the lake |
| `d6/12.corners` | 7 corners and 4 | Outline of the lake's basin. The corners with ring 1 are the island |
| `d6/13.at` | 70 -30 0 | Where the 0, 0 of this outline is on the tile |
| `d6/18.depth`, `.slope` | 4, 0.25 | Depth of the basin, and how steep its banks are |
| `d6/19.points` | 50 -30 | A place in the water of the lake |
| `d6/20.points` | 4 points | Line of the river, downstream. Each has x, y, the radius of its bend and a transition |
| `d6/23.5`, `d6/23.6` | 10, 0.5 | Width of the river's water, and how steep its banks are |
| `d1/102.depth` | 1.2 | Depth of the river in its middle |
| `d6/21.points` | 4 points | Line of the road |
| `d6/22.above` | 1 | How far the road stays above water and ground |
| `d6/71.1` | 500 | Number of places that are tried for trees |
| `d6/71.5` | 5 | Room around each tree, as a radius. So two trees are at least 10 m apart |
| `d6/72.5`, `d6/72.6` | 4, 4 | Least distance of the trees from the water, and from the road with its slopes |

- **Outputs:** `tile`, `water` and `trees` are placements that a host can show. `lakes` is a table with the area, volume and greatest depth of the lake.
- **Each number was changed on its own.** [What happened](../plans/2026-12-30-water/stage-4-example.md#changed-inputs) is in a table: most changes work, and the others give a message that says what is wrong.
- **The heights of the ground aren't in the text,** because the grid is too large for one. `lake_heights()` in `tests/support/lake_and_river.h` makes them. The smaller `kept/lake-and-river-1` has everything in its text.

## The order of the steps

| # | Step | Op | Ground that it gets |
|---|---|---|---|
| 1 | Heights of the ground | `terrain.grid` | |
| 2 | Dig a hollow for the lake, if there is none | `terrain.basin` | Of step 1 |
| 3 | Line of the river, and its heights | `curve.alignment`, `ground.descend` | Of step 2 |
| 4 | Dig the river's bed | `terrain.channel` with the line of step 3 | Of step 2 |
| 5 | Fill the lakes | `water.lake` | **Of step 4** |
| 6 | Fill the river | `water.river`, with the lakes as `before` | **Of step 4** |
| 7 | Body of the water | `water.body` | **Of step 4** |
| 8 | Heights of the road | `water.cover`, then `ground.follow` on its result | **Of step 4** |
| 9 | Dam under the road | `terrain.level_along` with the road's line | **Of step 4** |
| 10 | Ground, road, heights of plants | `terrain.body`, `corridor.fit`, `corridor.place`, `ground.height` | Of step 9 |
| 11 | Places for plants | `water.at` with the ground of step 4, `corridor.clearance` | |

- **The water uses the ground of step 4.** All water steps read the ground of step 4, and all visible ground comes from step 9.
- **Without a river,** leave out steps 3, 4 and 6. **Without a road,** leave out 8 and 9. The later steps then use the ground of the last step that is left.

## A lake

1. **Find or dig a hollow.** `terrain.basin` takes an outline from `profile.make` and a frame that puts it on the ground. The op digs the floor `depth` below the ground at the frame.
2. Use `place.points` to name a place in the water. Only x and y count, and any place in the lake gives the same lake.
3. **Give its level** with `column.by_text`, by the key of the place.
4. **Fill it** with `water.lake`. Starting at the place, the water spreads to every point that it can reach and that lies below the level.

- To make an island, cut a hole in the outline of the basin by adding corners with ring 1. The ground there stays as it was. It is an island only as long as the level is below it.
- The water level that you choose determines where the shore lies, whatever the basin's outline. Take a level about half a metre below the lowest place on the rim. If the level is too high, the message names the highest level that works.
- **A shallow bank** makes a wide shore, which moves far when the level changes. In the example, half a metre changes the area of the lake by about 15%.
- **Several lakes** are several rows. Lakes with one level may lie side by side. With different levels they need land between them, 1.75 times the distance between two samples.
- Set `closed` = false for a lake that ends at the edge of the tile. The tile edge cuts off the lake's body 4 mm inside that edge ([why](#the-body)).
- **Sizes:** `areas`, `volumes` and `deepest` have a value for each row, for the part in the tile.

## A river

1. **Draw the line downstream** with `curve.alignment`.
   - It begins outside the tile, or inside it as a spring.
   - It ends outside the tile, or in the open water of a lake, a few metres from the shore.
   - Bends need a radius that is clearly larger than half the width of the water.
2. **Give it heights** with `ground.descend`. The line never rises, and stays `below` the ground on both sides.
   - Set `lowest` to the level of the lake into which it flows. Otherwise it follows the floor of the lake.
   - Set `width` to the width of the river and two distances between samples.
3. **Dig the bed** with `terrain.channel`. Its `width` is that of the water, and its `depth` that in the middle.
4. **Fill it** with `water.river`.

- The op builds the river at your chosen width and gives the river smooth banks. It needs a width of at least the distance between two samples. From twice that distance on, the shore is within a fifth of the distance from its place. Narrower than that, the banks get wavy.
- **`terrain.channel` only digs.** Where the ground is already lower, such as in a lake, it changes nothing.
- **Steep ground:** the line falls by at most 1 m in 6 m from one height to the next. Before a steeper place it goes down earlier, by at most 5 m. So a river can go down the bank of a lake.
- **The river has to come from above the lake's level.** A lake backs up into the bed as far as its level reaches.
- A river that flows into a lake forms one body with the lake, without a step.
- **Several rivers can flow into one lake,** if their mouths are far enough apart. Each line has to be at the lake's level when it gets to the shore, or they may be refused as too close. Rivers can't meet each other, and can't flow out of a lake.

## Water and roads

A road stops at both banks, or it crosses on a dam. What goes into the gap is in [Bridges](procedural-bridges.md) and [Culverts](procedural-culverts.md).

### A road that stops at both banks

`water.crossings` finds where the road is over water, and `curve.raise` lifts it there. The [guide to gaps](procedural-road-gaps.md#gaps-at-rivers) has the steps, the inputs and the messages.

- **In the order of the steps** they replace 8 to 10: `ground.follow` gets the ground of step 2, from before the river's bed. All later ops get that of step 4, and there is no dam.
- **A natural hollow** has no ground from before. Then the line goes down into the lake, and `curve.raise` lifts it out again. If its ramps get too steep, use `water.cover` for `ground.follow`, as for a dam.
- **Between the banks, the road leaves the ground and the water unchanged,** and no part of the road stands in the water.
- If a lake only touches the slopes of a road, the road still gets a gap of about 10 m to 50 m. Move the road a little if you don't want it.

### A road on a dam

- **`water.cover`** gives the ground with the water as its highest surface. `ground.follow` on it keeps the road above both.
- The `above` and `spacing` inputs of `ground.follow` strongly affect how steep the road is and how high it runs over the water. In the example, a height every 10 m and 1 m above gave a road with a grade of up to 8.6% that is 0.9 m above the water. With a height every 5 m the road was 13.7% steep at the dam.
- **The dam** is `terrain.level_along` with the road's line, a little wider than the road and with `above` = 0.2.
- **The water continues inside the dam.** The dam hides this water, but a cut view shows it. Water stands at the same height on both sides.
- **A road can cross a lake too.** The dam gets higher and the road steeper: 3.6 m and 19% in the example.

## Water and plants

`water.at` says for each place how deep the water is, how far the shore is, and how high the water stands.

1. Make the places for the plants, as in the [guide to vegetation](procedural-vegetation.md).
2. `water.at` with these places. In the water its `distance` is 0.
3. `column.compare` with `greater` and the distance that you want, then `filter`.
4. Do the same with `corridor.clearance` for the road ([more](procedural-vegetation.md#roads-areas-and-lines)).
5. Take the heights of the plants from the ground with the dam, step 9.

- **Distances are measured on the map,** from the middle of the trunk.
- **If your limit is above `farthest`, nothing passes it.** Every place farther away than `farthest` gets the value of the next number above `farthest`. So set `farthest`, which is 50 m, to at least your limit.
- To place reeds or a jetty, use `depth`. For example, pick places where the depth is more than 0 and less than 0.5.
- **To ask whether a place is in the water,** use `depth` or `distance`, and not the body. The body goes a little into the bank.

## The body

`water.body` makes one solid with the material `water`. Place it like any body, with `proto.make.body` and `place.set`.

- The water body labels its surface faces `water`, its bed faces `water_bed` and its upright side faces `water_side`.
- **It goes into the bank,** where the ground hides its edge. With samples 2 m apart it is at most 1.5 m, and with 5 m 3.6 m. So a cut shows a strip of water in the bank, and a list of overlapping parts has ground and water.
- The water body extends 10 cm into the ground below the bed.
- The water body stops 4 mm (1/256 m) inside the edge of the tile. If the body shared a plane with the side of the ground, the 10 cm of buried water would flicker. A viewer very close to the edge can see a 4 mm strip of bed in front of the end of the water.
- **`steps` = 2** is for very large lakes: about four times as fast, but it goes twice as far into the bank, and gaps can show at steep shores.
- **Names stay** when something changes elsewhere. A change at one lake leaves the ids of the others.

## All inputs

Lengths are in metres. A value without a default has to be given.

| Op | Input | Default | What it does |
|---|---|---|---|
| `terrain.basin` | `area`, `frame` | – | Outline of the hollow, and where it is. The frame has to stand upright |
| | `depth` | 2 | How far the floor is below the ground at the frame |
| | `slope` | 0.3 | Greatest rise of the banks for each metre. A larger one makes a larger lake |
| `ground.descend` | `curve` | – | Line of the river. Its own heights don't count |
| | `width` | 10 | Width of the strip whose ground the line has to stay below |
| | `spacing` | 50 | Distance between two heights. A smaller one follows the ground better |
| | `below` | 0.5 | How far the line stays below the ground |
| | `least_fall` | 0.0005 | Least fall for each metre, so 5 cm in 100 m |
| | `lowest` | -8192 | The line doesn't go below this height, and is level from there on |
| `terrain.channel` | `curve` | – | Line of the river, with the heights of the water |
| | `width` | 8 | Width of the water |
| | `depth` | 1 | Depth in the middle. Across the river the bed is a parabola |
| | `slope` | 0.5 | Rise of the banks above the water for each metre |
| `water.lake` | `before` | none | Lakes that are there already |
| | `places`, `levels` | – | A place in each lake, and the height of its surface |
| | `closed` | true | Whether a lake that reaches the edge of the tile is an error |
| `water.river` | `before` | none | The lakes |
| | `curve` | – | Line of the river, with the heights of the water |
| | `reach` | 30 | How far from the line water may get before it is an error |
| `water.at` | `at` | – | The places |
| | `farthest` | 50 | Distances are measured up to this |
| `water.cover` | – | | Only the terrain and the water |
| `water.crossings` | | | In the [guide to gaps](procedural-road-gaps.md#the-inputs-of-watercrossings) |
| `water.body` | `steps` | 4 | Fineness: cells between two samples, 4 or 2 |
| | `material` | "water" | Name of the material |

- Each of these ops has an input `terrain`, and the last four ops also have an input called `water`.
- **`terrain.level_along`** for the dam is in the [guide to level ground](procedural-level-ground.md#all-numbers).
- **`terrain.channel` also gives `deepest_cut`,** how much lower a sample is at most.
- **`water.river` also gives `widest`,** the width of the river where it is widest.

## What is refused

| Message, shortened | What to do |
|---|---|
| **Lakes** | |
| `the lake "north" begins on dry ground: … the ground is 41.24 m high, and the lake's level is 39.5 m` | Move the place into the hollow, or raise the level |
| `the lake "north" … runs out over the edge of the tile. It stays inside up to a level of 41.99 m` | Take a lower level, or `closed` = false |
| `… and so it would with every other level: … isn't in a hollow of the tile` | Dig a hollow with `terrain.basin`, or move the place |
| `the lakes "a" and "b" are the same one` | Remove one of the two rows |
| `the lakes "a" … and "b" … cover the same ground` | Give them one level, or more land between them |
| `the lakes … are only about 2 m apart` | Leave more land between them, or take samples that are closer together |
| `the lake "north" is too small for the samples` | Take samples that are closer together |
| `column.by_text: … has the text "pond", which has no number` | Give the new lake a level |
| **Rivers** | |
| `ground.descend: the ground falls too steeply for a river` | Lead the line down more slowly, or make the banks flatter |
| `the line rises` | Use `ground.descend` |
| `the line has no water … It needs a bed` | Dig it with `terrain.channel`, with the same line |
| `the river is 1 m wide, but the samples of the terrain are 2 m apart` | Take a larger width, or samples that are closer together |
| `the river ends …, inside the tile and not in a lake` | Lead it on into the open water, or to the edge |
| `the river begins …, and that isn't above the lake …, in which it ends` | Take a lower level for the lake, or begin on higher ground |
| `the river comes to the lake "north" 0.8 m too high` | Set `lowest` to the lake's level, and end the line further inside |
| `the river has a bend that is too tight` | Take a larger radius, or a narrower bed |
| `the river leaves its bed on the left side` | Take a larger `width` of `ground.descend`, or a larger `below`, so that the water lies lower. If the river may be this wide, take a larger `reach` |
| `Two rivers can't meet` | Lead both into the same lake |
| `the river … and … are only about 8 m apart` | A river needs land of 6 distances between samples to another river, or to a lake with a river of its own |
| **Roads** | |
| `water.crossings`: `… is under the road or its slopes …, too close to where the road enters the tile` | See [what is refused](procedural-road-gaps.md#messages-about-rivers) for roads |
| **Others** | |
| `the water was made for another terrain` | Link the terrain that `water.lake` or `water.river` got, step 4 |
| `… outside the samples of the terrain` | Move the place |
| `water.body: steps is 1` | Take 4 or 2 |

- **A river without a name:** messages about two rivers call each of them by its id, as a river has no key.
- An error in the water empties only the outputs that depend on the water. In the example, the road, its ground and the trees depend on the water too, so you see nothing.

## How exact it is

- **Distance to the shore** from `water.at`: within 13 mm with samples 5 m apart, and for half of the places within 1 mm.
- **Area of a lake:** within 0.01%.
- **Which places are wet** is decided on a grid 4 times as fine as the samples. A channel that is narrower than a quarter of the distance between samples lets no water through.
- The renderer draws the ground as flat triangles, so the picture differs a little from the ground that the ops calculate with. In the example a tree stood 0.16 m too low. Let trunks and posts begin 0.3 m below the ground.
- At the shore, a gap can show the side of the water. On gentle ground there are no gaps, or gaps of up to 3 cm. Between hills there were gaps of up to 0.35 m at 1 place in 1,000, and on very rough ground up to 0.7 m at 5 in 1,000.
- The road clears the water by `above` minus the drop of the smooth curve between two heights. That drop was 0.2 m in the example.

## What it costs

- **The example,** with 221 x 221 samples: 0.3 s for the first run or another level, 0.1 s for another line of the road, and 0.03 s for another number of trees.
- **401 x 401 samples:**

  | What | Time |
  |---|---|
  | `water.lake` for one lake of 1.4 km² | 0.15 s |
  | `water.body` for it, with `steps` 4 and 2 | 1 s, 0.2 s |
  | `water.river` across the whole tile | 0.12 s |
  | Its body, with `steps` 4 and 2 | 0.2 s, 0.07 s |
  | `water.cover` | 0.05 s |

- **The full check of a body** takes 15 s for the large lake. Use it only for tests.

## Limits

- The ops make only still water. They don't simulate flow or find the places where rain would collect.
- Each river keeps a single bed width and a single depth from start to end.
- **Two rivers can't join, and no river leaves a lake.** So there is no chain of lakes, and no river that splits.
- **No waterfalls.** A river falls by at most 25%.
- **Rough ground:** where the ground goes up and down by several metres within a few samples, most rivers are refused.
- **Tiles side by side:** there is a slit of 8 mm between the waters of two tiles, as each ends 4 mm before the edge. It shows as a thin line from near. Only two equal tiles were drawn beside each other, and nothing makes the surfaces of two different tiles meet.
- **Size:** at most 2,097,152 samples, such as 1,448 x 1,448, and 65,000 lakes. Levels are between -8192 and 8192 m.

## For code

- **`gen/water/`** has the type and the ops, and `gen/terrain/basin.cc`, `descend.cc` and `gen/water/channel_op.cc` prepare the ground. `water_ops.h` says what each op does.
- **How it works inside,** and what was measured: [lakes](../plans/2026-12-30-water/stage-1-lakes.md), [the body](../plans/2026-12-30-water/stage-2-body.md), [rivers](../plans/2026-12-30-water/stage-3-rivers.md), [their beds](../plans/2026-12-30-water/stage-4b-channel.md), and [the example](../plans/2026-12-30-water/stage-4-example.md).
