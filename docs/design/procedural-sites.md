# A site with buildings, a fence and a gate

Status: **built** by [plan 9](../plans/2026-12-28-small-site.md) on 2026-12-28 ([outcome](../plans/2026-12-28-small-site-outcome.md)). For people who make or change a site with a procedural graph. It explains how the steps fit together. The single steps have guides of their own:

| Step | Guide |
|---|---|
| Ground and roads | [procedural-terrain.md](procedural-terrain.md) |
| Level ground, the drive's bed, lines on the ground | [procedural-level-ground.md](procedural-level-ground.md) |
| One building | [procedural-buildings.md](procedural-buildings.md) |
| Fence | [procedural-barriers.md](procedural-barriers.md) |
| Posts, connectors, joints | [procedural-placements.md](procedural-placements.md) |
| Copies of lamps and masts | [procedural-assembly-copies.md](procedural-assembly-copies.md) |
| Wood and shrubs | [procedural-vegetation.md](procedural-vegetation.md) |
| Showing it in a document | [procedural-generated-block.md](procedural-generated-block.md) |

## The example

All examples here change the values of one graph, `source/ubertopo/tests/data/proc/small_site.graph.txt`, with `small_site.values.txt` beside it. Each of them was run. [graph.md](../plans/2026-12-28-small-site/graph.md) shows its nodes with explanations.

It makes a tile of ground of 200 × 200 m with a road, a wood, and a fenced compound with three buildings, a gate with two leaves, four camera masts, six lamps and a drive.

- **`d5` is the compound** and `d13` the root, with the ground, the road and the plants. So `d5/10` is node 10 of the compound.
- **Lengths** are in metres and angles in degrees. x points east and y north, and a direction counts counter-clockwise from x.
- **Everything is a table.** The number of buildings, lamps and masts depends only on how many rows the tables have.
- **In a document** the same lists and numbers are members of the graph's nodes, and can be edited there.

## The order of the steps

| # | Step | Nodes | Why here |
|---|---|---|---|
| 1 | Heights of the ground, and the road's line on them | `d13/16`, `21`, `22` | Everything else stands on the ground |
| 2 | Level the ground across the road's line | `d13/23` | The drive then meets the road at the road's height |
| 3 | A table of places, with width, depth and storeys | `d5/10` to `17`, `20` | One table serves the ground, the buildings and the road's check |
| 4 | Level ground under the places | `d5/18` to `23` | Finished ground can't be cut, so the heights have to change first |
| 5 | The drive's bed, which spares the places with a building | `d5/120`, `121`, `125`, `127`, `128` | It needs the level ground of step 4 to start at the right height |
| 6 | The drive itself, 10 cm above the ground of step 5 | `d5/123`, `124`, `126` | On the older line of step 5 the ground comes through it on hills |
| 7 | Buildings, one group for each row | `d5/24` to `39` | |
| 8 | Fence, then gate | `d5/40` to `51`, `60` to `74` | They stand on the ground of step 5. The leaves are attached to the posts, so the posts come first |
| 9 | One mast and one lamp at the origin, then their copies | `d5/80` to `96`, `100` to `114`, `141` to `149` | An assembly is put together once and copied as a whole |
| 10 | The road, fitted to the ground of step 5, and the check that it keeps away from the places | `d13/41`, `46` | A road that was fitted to an older ground is refused |
| 11 | The solid ground, the road cut into it, the plants | `d13/17`, `42` to `116` | Plants need the places of everything else, to keep clear of it |

- **From step 6 on, use only the ground of step 5.** Two different grounds in one graph are the most likely cause of parts that hang or are buried.
- **Drape the drive's original line again in step 6,** and not the line that step 5 used. `ground.drape` refuses a line that it has already made ([more](procedural-level-ground.md#lines-on-the-ground)).
- **The fence's posts come from its plan,** `d5/40`, and only the sheet follows the draped line. The draped line has a point every 2 m, and each would get a post.

## Recipes

### Add a building

A building is one row in each of six tables. They belong together by the name in the first column. This adds a shed of 6 × 5 m with one storey, turned by 30 degrees:

| Table | New row | Meaning |
|---|---|---|
| `d5/10.points` | `"shed" -14 6 30` | x and y of its middle, direction |
| `d5/12.numbers` | `"shed" 6` | Width, along its direction |
| `d5/13.numbers` | `"shed" 5` | Depth |
| `d5/14.numbers` | `"shed" 1` | Storeys. With 0 the place is only made level, as at the entrance |
| `d5/20.numbers` | `"shed" 1` | 1 makes the ground level here. 0 is for a hut on the level ground of another place, such as `guard` |
| `d5/37.numbers` | `"shed" 2` | Distance between windows |

- **In a text, the number in the list's first line has to grow too,** such as `place_point 4` to `place_point 5`.
- **The other buildings stay as they are.** Each building's windows depend on its name and the seed `d13/18.2`, and not on its place in the table.
- **Shrubs make room.** In the example 8 of the 19 are left, because the shed stands where they grew. No other plant moves.
- **A new name gives new windows,** also for an old building.

### Move or remove a building

- **Move:** change its row in `d5/10.points`. Its ground, the drive's bed, the fence, the road and the plants follow.
- **Remove:** take its row out of `d5/10.points`. Its rows in the other tables can stay, since nobody asks for them.

### Add a lamp

One row in `d5/111.points`, for example `"l7" 35 5 90`. The arm points in the direction.

### Add a mast and turn its camera

| Table | New row | Meaning |
|---|---|---|
| `d5/80.points` | `"gate" 24 -7 0` | The place |
| `d5/145.numbers` | `"gate" 120` | Pan, from −180 to 180 |
| `d5/147.numbers` | `"gate" 30` | Tilt, from −30 to 80 |

To turn a camera, change its number in `d5/145` or `d5/147`. The limits are in `d5/90` and `d5/96`.

### Open the gate

`d13/18.3` is the angle of both leaves. 0 is closed, 60 is the example, positive angles open to the inside and negative ones to the outside. The limits of ±100 degrees are in `d5/74`.

### Make the gate wider

Four things belong together. For a gate of 10 m instead of 8 m:

| Table | Change |
|---|---|
| `d5/60.points`, the posts | `"left" 7 -10 0` and `"right" 17 -10 180` |
| `d5/40.points`, the fence's ends, 0.16 m outside of the posts | `"gate_left" 6.84 -10 0` and `"gate_right" 17.16 -10 0` |
| `d5/68.points`, the length of a leaf | `"b" 4.84 0 0`: half the distance of the posts, less 0.16 m for the hinge and the gap |
| `d5/125.width`, the drive's bed, and `d5/12` for the entrance | Only if the drive has to be wider too |

If the leaves are forgotten, the gate has a gap in its middle and nothing says so.

### Make the compound larger

1. **The fence:** the corners in `d5/40.points`.
2. **The wood's clearing:** `d13/53.corners`, 6 m outside of the fence. Without it, trees can grow inside. They keep clear of the parts, but not of the yard.
3. **The shrubs' area:** `d13/54.corners`, 3 m inside of the fence.
4. **Masts and lamps** don't follow the fence. Move them in their tables.

### Lead the drive to a building

`d5/120.points` is the drive's line, from the inside to the road. This brings it to the store:

```
list d5/120.points waypoint 6 key x y z
  row "store" 22.1 26 0
  row "a" 16.1 26 0
  row "b" 13.5 24.5 0
  row "c" 12 21.9 0
  row "gate" 12 -6 0
  row "road" 12 -41 0
```

- **Lamp `l6` then stands in the drive.** Move it, for example to `"l6" 16 12 90`.
- **Round the corners with several points.** The drive's line has a point every metre (`d5/126.step`), and a drive of 5 m with a corner of 90 degrees doesn't fit between two of them. Turns of 30 degrees fit.

### Move the road

`d13/21.points` has the corners of the road's line, with radius and transition. Here it can come at most 23.20 m further north. Beyond that its slopes reach into the 4 m around the entrance, and `corridor.keep_clear` says how far it has to go back. The drive doesn't follow: change its last point too, or a strip of ground is left between them.

### Other seeds and hills

- **`d13/18.2`** gives all buildings other windows. The plants have their own seeds.
- **Other heights** go into the grid `d13/16.heights`. On steeper ground the places need more room between them for their slopes.

## What each number changes

| Number | Now | A larger one |
|---|---|---|
| `d5/23.slope` | 0.5 | Steeper slopes around the places, which need less room |
| `d5/125.slope` | 0.5 | The same beside the drive |
| `d5/125.width` | 5 | A wider bed. The drive's own width is in its outline |
| `d5/126.above` | 0.1 | The drive stands further out of the ground. At 0.02 the ground comes through it |
| `d5/46.spacing` | 2.5 | Fewer fence posts |
| `d13/16.spacing` | 2 | The same heights cover a larger tile, more coarsely. Level ground reaches further beyond each place, so `d13/46.distance` has to grow too |
| `d13/22.above`, `d13/23.above` | 0.12 | Both have to be equal. They set the road's height above the ground beside it |
| `d13/46.distance` | 4 | More room between the road and the level places. Keep it at two spacings of the samples or more |

The numbers of the plants are in the [guide to vegetation](procedural-vegetation.md).

## What can go wrong

**An error empties only the parts that depend on it.** The message names the node, the row and usually the cure.

- **Each part has a block and an output of its own.** With the gate opened too far, the compound is empty, and the ground, the plants, the lamps and the masts stay.
- **An error in the level places empties everything,** because all other parts stand on them. An example is a building of width 0.
- **A road that is too near empties the ground and the plants.** The compound, the lamps and the masts stay, at the heights of the new ground, which isn't shown.
- **How much stays depends on how the graph is split.** All buildings and the fence are one output, so one wrong building empties them all. An output for each building would keep the others.
- **Some errors still empty all parts,** because the graph can't be run at all: an input without a value, a node with an unknown type, or two rows with one name.

| Message, shortened | Cause | Cure |
|---|---|---|
| `column.by_text: row 4 … has the text "shed", which has no number` | A new name is missing in one of the tables | The message names the node, such as `d5/12`. Add the row there |
| `entries 0 and 6 have the key "l1"` | Two rows with one name | Give one another name |
| `the places "store" and "office" need the same ground, but at different heights … No slope would do` | The places stand in each other or nearly so | Move one |
| `the places … are too close together for a slope of 0.5 … A slope of 0.55 would do` | Too little room for the slope | Move one, or use that slope in `d5/23.slope` |
| `the line passes too close to the place "store" …` | The drive runs past a building at another height | Move the drive, or lead it to the building |
| `the road with its slopes covers a part of the level place "entrance", or of the 4 m around it … it has to move 1.11 m to the right` | The road is too near | Move the points of `d13/21`, or the place |
| `its joint "left" has the value 120, but -100 to 100 degrees are allowed` | The gate is opened too far | A smaller angle |
| `in the copy "north_east" the joint "tilt" has the value 95, but -30 to 80 degrees are allowed` | A camera is tilted too far | Change its row in `d5/147` |
| `the place "far" is at x 300 and y 5 m, outside the samples of the terrain` | A lamp, mast or building beyond the ground | Move it, or make the ground larger |
| `the place "store" has the width 0` | Width or depth isn't set | `d5/12` or `d5/13` |
| `sweep: the run from "store~10" to "yard" is too short for the turns at its ends` | A sharp corner in the drive | Round it with several points |
| `the ground is too steep to follow: the grade is 39.1% …` | The hills are too high for the road | Lower hills, or another line for the road |

More messages about ground are [in its guide](procedural-level-ground.md#what-is-refused).

## What isn't reported

No message comes by itself for these mistakes. **The command `ubertopo.generated.overlaps` finds parts that stand in each other,** but a person or a program has to call it after a change ([how](procedural-generated-block.md#parts-that-stand-in-each-other)). For the others, look at a picture.

| Mistake | What you see | Does the command find it? |
|---|---|---|
| A building on the fence, or in the gate or the drive | They stand in each other, unless their level ground has different heights. That is an error | Yes |
| A building in another one, such as the guard's hut in the office | Only the outer one | Yes |
| A lamp or mast in a building, in the drive or on the road | They stand in each other | Yes. On the road the group has the material `asphalt` |
| Two lamps in one place | One lamp | Yes |
| One gate post removed | A gate with one leaf | No |
| All places removed | No level ground at the gate, and the leaves touch the ground | Yes: the leaves stand in the drive and in the ground |
| A gate whose leaves, posts and fence ends don't fit together | A gap, or parts in each other | Parts in each other, but no gap |
| The road moved away from the drive | Grass between them | No |

- **The command also lists what is meant,** such as posts in the ground: 9 groups for the site as it is. A mistake adds one to three.

- **Plants are different:** they keep clear of buildings, drive, road, fence, masts and lamps by themselves.
- **The drive and the road aren't joined.** They are separate bodies. In the example a strip of grass of 0.5 to 0.7 m is left between them.

## Limits

- **Buildings are rectangles.** Other outlines from a table aren't built.
- **Number of buildings:** up to about 100 different ones are comfortable. Every run looks at all rows, also if nothing changed: 18 ms for 100, 64 ms for 300. Buildings of equal size are different ones too, because each has its own windows.
- **Spacing of the samples:** the ground is level up to two spacings beyond each place. So with samples 2 m apart, leave about 8 m between a wall and the edge of a drive that passes at another height, and with 5 m about 20 m.
- **Distance of the road:** at least two spacings between its slopes and each level place (`d13/46.distance`).
- **Roads cross the whole tile.** A road can't end at the gate, so a drive joins it.
- **Turning the whole compound** means turning the numbers of its lists. No node does it.
- **Wires between copied masts** can't be made, because no op gives a table back out of an assembly ([more](procedural-assembly-copies.md#wires-cables-and-joined-bodies)).

## Times

RelWithDebInfo with clang-cl on 16 threads. The [outcome of stage 5](../plans/2026-12-28-small-site-outcome/stage-5-site.md#times) has all of them.

| Change | Graph | Whole update of a document |
|---|---|---|
| First run | 185 ms | 232 ms |
| Gate, mast or camera | 2.6 to 2.9 ms | 8 to 11 ms |
| A building moved | 116 ms | 163 ms |

- **Opening the gate, turning a camera or adding a lamp makes no body again.** That is why it is fast.
- **Moving a building changes the ground.** Most of the time is then for the road and the ground.
- **The six blocks share one run of the graph.** Before they did, the gate took 19 to 22 ms.
- **In forgedcc** an edit of the gate took 24 to 28 ms before that, and the next frame 28 to 69 ms.
