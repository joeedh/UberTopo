# A site with buildings, a fence and a gate

Status: **built** by [plan 9](../plans/2026-12-28-small-site.md) on 2026-12-28 ([outcome](../plans/2026-12-28-small-site-outcome.md)). The drive joins the road since 2026-12-30 ([plan](../plans/2026-12-30-drive-joins-road.md)), and the gate follows the drive's width. For people who make or change a site with a procedural graph. It explains how the steps fit together. The single steps have guides of their own:

| Step | Guide |
|---|---|
| Ground and roads | [procedural-terrain.md](procedural-terrain.md) |
| Level ground, the drive's bed, lines on the ground | [procedural-level-ground.md](procedural-level-ground.md) |
| A drive that joins the road | [procedural-drive-joins-road.md](procedural-drive-joins-road.md) |
| Lakes and rivers, which the example doesn't have | [procedural-water.md](procedural-water.md) |
| One building | [procedural-buildings.md](procedural-buildings.md) |
| Fence | [procedural-barriers.md](procedural-barriers.md) |
| Posts, connectors, joints | [procedural-placements.md](procedural-placements.md) |
| Copies of lamps and masts | [procedural-assembly-copies.md](procedural-assembly-copies.md) |
| Wood and shrubs | [procedural-vegetation.md](procedural-vegetation.md) |
| Showing it in a document | [procedural-generated-block.md](procedural-generated-block.md) |

## The example

All examples here change the values of one graph, `source/ubertopo/tests/data/proc/small_site.graph.txt`, with `small_site.values.txt` beside it. Each of them was run. [graph.md](../plans/2026-12-28-small-site/graph.md) shows its nodes with explanations, as they were before the drive joined the road.

It makes a tile of ground of 200 × 200 m with a road, a wood, and a fenced compound with three buildings, a gate with two leaves, four camera masts, six lamps and a drive.

- The graph `d5` builds the compound. The root graph `d13` holds the ground, the road and the plants. So `d5/10` is node 10 of the compound.
- **Lengths** are in metres and angles in degrees. x points east and y north, and a direction counts counter-clockwise from x.
- **Everything is a table.** The number of buildings, lamps and masts depends only on how many rows the tables have.
- A document stores the same lists and numbers as members of the graph's nodes, where you can edit them.

## The order of the steps

| # | Step | Nodes | Why here |
|---|---|---|---|
| 1 | Heights of the ground, the road's line on them, and its lanes | `d13/16`, `21`, `22`, `34` | Everything else stands on the ground |
| 2 | Level the ground across the road's line | `d13/23` | The drive then meets the road at the road's height |
| 3 | A table of places, with width, depth and storeys | `d5/10` to `17`, `20` | One table serves the ground, the buildings and the road's check |
| 4 | Level ground under the places | `d5/18` to `23` | Finished ground can't be cut, so the heights have to change first |
| 5 | The mouth: the road's lane gets wider where the drive arrives | `d5/120`, `129` | It finds out where the drive ends |
| 6 | The drive's bed, up to the road's edge. It spares the places with a building | `d5/121`, `125`, `127`, `128` | It needs the level ground of step 4 to start at the right height |
| 7 | The drive itself, 10 cm above its bed. It ends 5 m before the road's edge | `d5/122` to `124`, `126`, `173` to `178` | On the older line of step 6 the ground comes through it on hills |
| 8 | The ground below the last 5 m, which is the final ground | `d5/130` | It has to fit between the end of the drive and the road's edge |
| 9 | Buildings, one group for each row | `d5/24` to `39` | |
| 10 | Fence, then gate | `d5/40` to `51`, `60` to `74`, `179` to `189` | They stand on the ground of step 8. The leaves are attached to the posts, so the posts come first |
| 11 | One mast and one lamp at the origin, then their copies | `d5/80` to `96`, `100` to `114`, `141` to `149` | An assembly is put together once and copied as a whole |
| 12 | The road with the lanes of step 5, fitted to the ground of step 8, and the check that it keeps away from the places | `d13/41`, `46` | A road that was fitted to an older ground is refused |
| 13 | The piece between the drive and the road, the part `drive end` | `d13/47` to `50`, `56` | It goes under the edge of the finished road |
| 14 | The solid ground, the road cut into it, the plants | `d13/17`, `42` to `45`, `51` to `55`, `61` to `116` | Plants need the places of everything else, to keep clear of it |

- **From step 9 on, use only the ground of step 8.** Two different grounds in one graph are the most likely cause of parts that hang or are buried.
- **In step 7, drape the output `drive` of the mouth,** and not the line that step 6 made. `ground.drape` refuses a line that it has already made ([more](procedural-level-ground.md#lines-on-the-ground)).
- **The fence's posts come from its plan,** `d5/40` without the gate (`189`), and only the sheet follows the draped line. The draped line has a point every 2 m, and each would get a post.

## Recipes

### Add a building

A building is one row in each of seven tables. They belong together by the name in the first column. This adds a shed of 6 × 5 m with one storey, turned by 30 degrees:

| Table | New row | Meaning |
|---|---|---|
| `d5/10.points` | `"shed" -14 6 30` | x and y of its middle, direction |
| `d5/12.numbers` | `"shed" 6` | Width, along its direction |
| `d5/13.numbers` | `"shed" 5` | Depth |
| `d5/14.numbers` | `"shed" 1` | Storeys. With 0 the place is only made level, as at the entrance |
| `d5/20.numbers` | `"shed" 1` | 1 makes the ground level here. 0 is for a hut on the level ground of another place, such as `guard` |
| `d5/37.numbers` | `"shed" 2` | Distance between windows |
| `d5/190.numbers` | `"shed" 0` | How far the roof rises in 1 m. 0 is a flat roof |

- **In a text, the number in the list's first line has to grow too,** such as `place_point 4` to `place_point 5`.
- **The other buildings stay as they are.** Each building's windows depend on its name and the seed `d13/18.2`, and not on its place in the table.
- **Shrubs make room.** In the example 8 of the 19 are left, because the shed stands where they grew. No other plant moves.
- **A new name gives new windows,** also for an old building.

### Give a building its own outline and roof

Without an outline of its own, a building is a rectangle with the width and depth from the tables. In the example, the office has an outline in the shape of an L. This gives the store one too, with a gable roof:

1. **Draw the outline on paper, with its first corner at 0, 0.** x goes along the building's front, which is its direction in `d5/10`, and y goes back into its depth. The store is 20 m wide and 12 m deep.
2. Name one corner of the building `a`. The door sits in the first wall after `a` when you walk counter-clockwise around the building. In a rectangle that is the front.
3. **Write a row for each corner into `d2/116.corners`,** below those of the office. Go around the building in order:

   ```
   row "store a" "store" "a" 0 0 0
   row "store b" "store" "b" 20 0 0
   row "store c" "store" "c" 20 12 0
   row "store d" "store" "d" 12 12 0
   row "store e" "store" "e" 12 7 0
   row "store f" "store" "f" 0 7 0
   ```

   - The first text is a name for the row. Each name must be unique within the whole list.
   - The second is the building's name, exactly as in the other tables.
   - The third is the name of the corner in this building.
   - Then come x, y and a number that is 0 for the outer edge. The corners of a courtyard have 1, those of a second one 2.
   - In a text, the number in the list's first line grows from 6 to 12.
4. **Choose the roof** in `d5/190.numbers`: `"store" 0.5` rises by half a metre in 1 m. 0 leaves the roof flat, with a parapet. The graph chooses which walls become gables ([how](procedural-buildings.md#pitched-roofs)).

**What to look out for:**

- **Keep the width and depth in `d5/12` and `d5/13` as large as the outline.** The ground is made level for that rectangle, and the middle of the rectangle is put on the place in `d5/10`. The outline doesn't follow these numbers, and nothing checks that it fits.
- **A misspelled name gives a rectangle,** without a message. So does a new name for the building in the other tables only.
- **Without a corner `a`** there is no door, also without a message.
- **Only this building is made again** when one of its corners or its pitch changes.
- **To get the rectangle back,** remove the rows of its corners.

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

### Make the drive and the gate wider

Only one number, `d13/18.6`, sets the width of the drive. The drive, its bed, the piece at its end, the wider part of the road and the gate all read this number.

The opening of the gate spans the drive's width plus 1.5 m on each side, which gives 8 m in the example. The number `d13/18.7` sets the margin of 1.5 m. A larger number there makes only the gate wider.

- The posts, the gate leaves and the ends of the fence move with the opening. The leaves are as long as they have to be to meet in the middle, with a gap of 4 cm.
- **The plants don't.** From a width of about 7 m on, a tree can reach over the drive. Then set `d13/103.3` and `d13/113.3`, the room between the middle of the drive and the crowns of trees and shrubs, to half the width and 0.5 m.
- **The guard's hut stays.** With a drive of 8 m or more, a gate that is open by 100 degrees stands in it. At 60 degrees it doesn't.
- A drive with a corner cannot exceed a certain width. The message about `sweep` [below](#what-can-go-wrong) says so.

### Move the gate

Four table rows store the position of the middle of the gate, and the drive begins behind the gate:

| Table | Rows |
|---|---|
| `d5/60.points`, the posts | `"left"` and `"right"`. Both have the middle of the gate, and the direction of their closed leaf. The graph moves them apart |
| `d5/40.points`, the fence | The first row, `"gate_right"`, and the last one, `"gate_left"`. The graph leaves the gate open between them |
| `d5/120.points`, the drive | `"gate"`, 4 m inside |

- Keep the fence straight at the gate by placing the nearest fence corners farther from the gate than the gate posts.
- The tables `d5/10` and `d5/111` have separate rows for the entrance, `guard` and the two lamps beside the gate.

### Make the compound larger

1. To move the fence, edit the corners in `d5/40.points`, except the first and last rows, which belong to the gate.
2. Edit `d13/53.corners` to move the clearing of the wood, which lies 6 m outside the fence. Without it, trees can grow inside. They keep clear of the parts, but not of the yard.
3. Edit `d13/54.corners` to move the area of the shrubs, which lies 3 m inside the fence.
4. The masts and lamps don't follow the fence. Move them in their tables.

### Lead the drive to a building

`d5/120.points` is the drive's line, from the inside to the road. The last point only gives the direction: the graph makes the last straight piece longer or shorter until it meets the road. This brings it to the store:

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

`d13/21.points` has the corners of the road's line, with radius and transition. **The end of the drive follows,** and its other points stay.

- **Nearer:** here the road can come at most 21.36 m further north. Beyond that its slopes reach into the 4 m around the entrance, and `corridor.keep_clear` says how far it has to go back.
- The gate causes trouble even earlier. From a move of about 20.6 m north on, the drive rises under the gate, and the leaves stand in it. Only the [command for overlaps](#what-isnt-reported) finds that.
- **Further away or turned:** the drive gets longer. It has to meet the road at 45 degrees or more, and its last straight piece needs about 11 m before the middle of the road.

### Other seeds and hills

- **`d13/18.2`** gives all buildings other windows. The plants have their own seeds.
- **Other heights** go into the grid `d13/16.heights`. On steeper ground the places need more room between them for their slopes.

## What each number changes

| Number | Now | A larger one |
|---|---|---|
| `d5/190.numbers`, `"office"` | 0.75 | A steeper gable roof. 0 is a flat roof with a parapet, and so is a number below 0 |
| `d5/23.slope` | 0.5 | Steeper slopes around the places, which need less room |
| `d5/125.slope` | 0.5 | The same beside the drive |
| `d13/18.6` | 5 | A wider drive, with its bed and its end, and a wider gate |
| `d13/18.7` | 1.5 | More room between the drive and the posts of the gate |
| `d5/129.apron_length` | 5 | A longer piece between the drive and the road, for [steep ground](procedural-drive-joins-road.md#steep-roads-and-hillsides) |
| `d5/129.radius` | 4 | Wider corners where the drive meets the road |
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
- When the road runs too near, the outputs for the ground and the plants come out empty. The compound, the lamps and the masts stay, and only the drive is shorter. For this, `corridor.apron` gets the corridor of `corridor.fit`, and not that of `corridor.keep_clear`.
- **A drive that can't join the road empties everything,** because the final ground depends on it.
- The split of the graph into outputs decides how much survives an error. All buildings and the fence are one output, so one wrong building empties them all. An output for each building would keep the others.
- **Some errors still empty all parts,** because the graph can't be run at all: an input without a value, a node with an unknown type, or two rows with one name.

| Message, shortened | Cause | Cure |
|---|---|---|
| `column.by_text: row 4 … has the text "shed", which has no number` | A new name is missing in one of the tables | The message names the node, such as `d5/12`. Add the row there |
| `entries 0 and 6 have the key "l1"` | Two rows with one name | Give one another name |
| `the places "store" and "office" need the same ground, but at different heights … No slope would do` | The places stand in each other or nearly so | Move one |
| `the places … are too close together for a slope of 0.5 … A slope of 0.55 would do` | Too little room for the slope | Move one, or use that slope in `d5/23.slope` |
| `the line passes too close to the place "store" …` | The drive runs past a building at another height | Move the drive, or lead it to the building |
| `the road with its slopes covers a part of the level place "entrance", or of the 4 m around it … it has to move 1.11 m to the right` | The road is too near | Move the points of `d13/21`, or the place |
| `road.mouth: the last straight piece of the drive, from "gate" to "road", is too short: it has to begin at least 1.54 m further from the road` | The road is much too near, or the drive has its last corner beside the road | Move the road away, or that corner in `d5/120` |
| `… meets the road's line at an angle of 40.42 degrees, and at least 45 are needed` | The road or the drive was turned | Add a point to `d5/120` before the road, so that the drive turns to it |
| `… doesn't lead to the road's line, however long it is made` | The drive leads away from the road, or the road's line ends before it | Turn the last piece in `d5/120`, or make `d13/21` longer |
| `… at most 4.74 m are possible` for `apron_length` | A corner of the drive is near the road | Move the corner away, or take that length in `d5/129` |
| `its joint "left" has the value 120, but -100 to 100 degrees are allowed` | The gate is opened too far | A smaller angle |
| `in the copy "north_east" the joint "tilt" has the value 95, but -30 to 80 degrees are allowed` | A camera is tilted too far | Change its row in `d5/147` |
| `the place "far" is at x 300 and y 5 m, outside the samples of the terrain` | A lamp, mast or building beyond the ground | Move it, or make the ground larger |
| `profile.pick: the outline "office": the side from "b" to "c" and the side from "f" to "a" cross or touch` | The corners aren't in order around the building, or one has a wrong number | `d2/116.corners` |
| `profile.pick: the outline "office": two corners have the key "a"` | Two corners of one building have the same name | Give one another name in the third column |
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
| A misspelled name in the list of outlines | A rectangle | No |
| An outline larger than the width and depth in the tables | A building beyond its level ground | Only if it stands in another part |
| One gate post removed | A gate with one leaf | No |
| All places removed | No level ground at the gate, and the leaves touch the ground | Yes: the leaves stand in the drive and in the ground |
| The gate moved, but not the ends of the fence | A gap, or parts in each other | Parts in each other, but no gap |
| A road that comes so near that the drive rises under the gate | The leaves stand in the drive | Yes |

- The command also lists intentional overlaps, such as posts in the ground: 10 groups for the site as it is. The end of the drive that sinks into the ground forms one of the groups. A mistake adds one to three.

- **Plants are different:** they keep clear of buildings, drive, road, fence, masts and lamps by themselves.

## Limits

- **An outline has fixed sizes.** It doesn't grow with the width and depth in the tables.
- A building cannot vary its outline between storeys or its pitch between the slopes of a roof.
- **Number of buildings:** up to about 100 different ones are comfortable. Every run looks at all rows, also if nothing changed: 18 ms for 100, 64 ms for 300. Buildings of equal size are different ones too, because each has its own windows.
- **Spacing of the samples:** the ground is level up to two spacings beyond each place. So with samples 2 m apart, leave about 8 m between a wall and the edge of a drive that passes at another height, and with 5 m about 20 m.
- **Distance of the road:** at least two spacings between its slopes and each level place (`d13/46.distance`).
- **Roads cross the whole tile.** A road can't end at the gate, so a drive joins it.
- **The drive, its end and the road are three parts.** They meet without a gap, but a view that draws outlines shows lines between them. A click on the drive or its end selects the site, and a click on the road the ground.
- No node rotates the whole compound. To rotate the compound, you have to rotate the coordinates in its lists.
- **The example has no wires between its masts.** They can be made with `assembly.table` and `attr.join_equal` ([how](procedural-assembly-copies.md#wires-between-copies)).

## Times

RelWithDebInfo with clang-cl on 16 threads. The [outcome of stage 5](../plans/2026-12-28-small-site-outcome/stage-5-site.md#times) has those from before the drive joined the road.

| Change | Graph | Whole update of a document |
|---|---|---|
| First run | 220 ms | 260 ms |
| Gate, mast or camera | 2.7 to 2.9 ms | 8 to 11 ms |
| A building moved | 137 ms | 175 ms |
| The road moved | 165 ms | 200 ms |

- When you open the gate, turn a camera or add a lamp, the graph rebuilds no body, so these edits run fast.
- **Moving a building changes the ground.** Most of the time is then for the road and the ground.
- **The joined drive costs** about 35 ms in a first run, and 15 to 30 ms when the ground changes. The wider lane gives the road more faces, and the piece is a body of its own.
- **The six blocks share one run of the graph.** Before they did, the gate took 19 to 22 ms.
- Measured in forgedcc, an edit of the gate took 24 to 28 ms before that, and the next frame 28 to 69 ms.
