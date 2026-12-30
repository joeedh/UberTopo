# A drive that joins the road, in a procedural graph

Status: **built** by stages 1 and 2 of its [plan](../plans/2026-12-30-drive-joins-road.md) on 2026-12-30. The example `small_site` doesn't use it yet. For people who build graphs. Roads and ground are in [procedural-terrain.md](procedural-terrain.md), and beds for drives in [procedural-level-ground.md](procedural-level-ground.md).

| Op | What it does |
|---|---|
| `road.mouth` | Makes one lane wider where the drive arrives, with rounded corners |
| `terrain.level_mouth` | Shapes the ground below the piece that closes the gap |
| `corridor.apron` | Makes this piece: a slab between the end of the drive and the edge of the lane |

The road and the ground stay one body. The drive and the closing piece are parts of their own.

## The order of the steps

1. **The road's line and its lanes:** `ground.follow` or `curve.profile`, and `road.lane`.
2. **`road.mouth`** with the lanes, the road's line with its heights, and the drive's line.
3. **The beds:** `ground.drape` for the output `line`, and `terrain.level_along` for it.
4. **The line of the drive's body:** `ground.drape` for the output `drive`, on the ground of step 3. `above` is how high the drive lies on its bed, such as 0.1.
5. **`terrain.level_mouth`** with the ground of step 3, the `mouth`, and the line of step 4.
6. **`corridor.fit`** with the ground of step 5, the lanes of step 2, and the same road's line as in step 2. Then `terrain.body` and `corridor.place` as for any road, with the ground of step 5.
7. **The drive's body:** `sweep` along the line of step 4, then `body.finish`.
8. **`corridor.apron`** with the corridor of step 6, the `mouth`, and the line of step 4, then `body.finish`.

- **Several drives:** steps 2, 3 and 5 are chains. Each `road.mouth` takes the lanes of the one before, and each `terrain.level_mouth` the ground of the one before. Make all beds first. `corridor.fit` comes after the last one.
- **There is no circle:** the heights of the lane's edge follow from the road's line and the lanes, so the ground can be shaped before the corridor is made.

## `road.mouth`

- **`road`** is the curve that `corridor.fit` gets, with its heights. The op can't notice another curve, and the heights of the mouth would be wrong.
- **`drive`** is a `curve.polyline` that is open. Its last straight piece is made longer or shorter until it meets the road, so it doesn't have to end at the right place.
- **`width`** is that of the drive. The lane has its full width between the two places where the sides of the drive meet its edge.
- **`radius` and `radius_after`** are the lengths along the road over which the lane gets wider and goes back. `radius_after` is on the side that is further along the road's line. 0 means the same as `radius`.
- **The lanes further out,** such as a shoulder, are 0.1 m wide there.
- **Several drives:** one `road.mouth` for each, in a chain through `lanes`.

| Output | What it is |
|---|---|
| `lanes` | The lanes with the wider part |
| `mouth` | Where the drive meets the edge of the lane, with the heights and the slope of the lane there |
| `line` | The drive's line up to the edge of the lane |
| `drive` | The same line, but `apron_length` shorter. The drive's body ends there |

| Mistake | Message of `road.mouth` | What to do |
|---|---|---|
| The drive leads somewhere else | `the last straight piece of the drive, from "gate" to "road", doesn't lead to the road's line` | Turn the last piece to the road |
| A flat angle | `… meets the road's line at an angle of 39.8 degrees, and at least 45 are needed` | Add a point before the road, so that the drive turns |
| A slanted drive, or one in a tight bend | `the drive doesn't meet the edge of the lane "left" properly near the distance …` | Lead it straighter to the road, or take a smaller `depth` or `width` |
| Two drives that are too close, or a lane that changes its width there | `the lane "left" changes its width between 164.5 m and 168.5 m …, and the mouth goes from 167.5 m to 180.5 m` | Move one of them. Two drives need `width` + 2 `radius` between their middles, and more at a slant or in a bend |
| A wrong `apron_length` | `… leaves less than 0.5 m at one side of the drive …` or `… the drive would end before it` | Take the length that the message names |

## `terrain.level_mouth`

- **Below the piece** the ground lies `below` metres under its surface.
- **Beside it** a sample moves only if the ground would rise or fall by more than 0.5 m for each metre. If the piece itself is steeper than that somewhere, the limit is as steep as needed there.
- **Without this op** the ground comes through the piece as soon as the road climbs: 19 cm on a road of 10%.

| Input | Default | What it is |
|---|---|---|
| `terrain` | – | The ground with the beds of the road and the drive |
| `mouth` | – | From `road.mouth` |
| `drive` | – | The output `drive` of `road.mouth`, laid on the ground |
| `below` | 0.15 | 0 to 10. Take more if the samples are [far apart](#samples-that-are-far-apart) |

## `corridor.apron`

- **At the drive** the piece is level across, and begins with the grade of the drive.
- **At the road** it ends on the edge of the lane, with the slope of the lane. It goes on for 3 cm below the lane's surface, so that no gap can be seen in a bend.
- **Its sides are upright,** and it goes down by `thickness`. The lower part has to be in the ground.
- **The result is a `shape`.** Its faces have the classes `top`, `bottom` and `side`. The number of a face is its row, from the drive to the road.
- **Some of its faces are bent.** `body.finish` takes them, also with its full check.
- **Ids:** they depend only on the rows and columns, and these only on `width` and `apron_length`. So a face stays selected when the road or the drive moves.
  - A column is at most 0.25 m wide.
  - A row is at most 0.5 m long. A piece longer than 20 m has 40 rows.

| Input | Default | What it is |
|---|---|---|
| `corridor` | – | From `corridor.fit`. The op only checks that its lane ends where the mouth says |
| `mouth`, `drive` | – | As above |
| `thickness` | 0.4 | 0.05 to 10 |
| `material` | "asphalt" | |

## What the two ops refuse

| Message | What to do |
|---|---|
| `the drive's line is closed`, `… has bends` or `… has a profile` | Take the output `drive` of `road.mouth`, laid on the ground with `ground.drape` |
| `the drive's line ends at the edge of the road, and it has to end 4 m before it` | The same. This is usually the output `line` |
| `the drive's line ends 0.5 m beside the middle of the mouth`, or `the last piece … has another direction than the mouth` | The same. This is the line of another drive |
| `the piece between the drive and the road would have to climb 1.61 m within 2 m at one side, and at most 0.5 m for each metre are possible` | Take a larger `apron_length` in `road.mouth`. If the number is very large, the line isn't on the ground |
| `the last piece of the drive's line is steeper than 45 degrees` | Lay the line on the bed of step 3 |
| `the piece between the drive and the road reaches 0.5 m beyond the edge of the tile` | Move the drive away from the edge of the tile |
| `the edge of the lane "left" is up to 3 m away from where the mouth has it`, or `the corridor has no lane "left" on its left side` | Give `corridor.fit` the lanes of the last `road.mouth` |
| `the edge of the lane "left" is up to 0.02 m higher than the mouth has it` | Give `road.mouth` and `corridor.fit` the same line of the road |

## Steep roads and hillsides

The ground can only follow the piece as closely as its samples allow. **If the piece is steep, make it longer:** a larger `apron_length` helps, and a larger `below` doesn't.

| Where, with samples 2 m apart | `apron_length` | Ground that comes through |
|---|---|---|
| Roads up to 15%, drives of up to 44 degrees off a right angle | 4 | At most 2 mm |
| Roads of 20% to 25%, at a right angle | 4 | At most 2 mm |
| Roads of 20% to 25%, slanted drives | 4 | Up to 8 mm, and 24 mm at 44 degrees |
| The same | 5 | At most 2 mm |
| Bends with a radius of 10 m or more, roads up to 10% | 4 | At most 13 mm |
| The same bends, roads of 15% to 25% | 4 | Up to 72 mm on the inside of the bend |
| The same | 5 | At most 12 mm |
| Hillsides of 10% across the road, roads up to 10% | 4 | Up to 6 mm |
| Hillsides of 15% across the road, roads up to 10% | 4 | Up to 27 mm |
| The same | 6 | At most 3 mm |

These are measured on the triangles that are drawn, with drives 5 m wide and the default sizes. A drive 12 m wide on a road of 25% needs an `apron_length` of 6 or more.

- **`apron_length` 5 does in most places.** The default of 4 is for roads that aren't steep.
- **Beside the piece** the ground is up to 0.35 m lower than its upper edge, and mostly 0.15 to 0.2 m.

## Samples that are far apart

With samples 5 m apart the ground follows the piece less closely. On roads up to 5% the default does. On steeper ones take a larger `below`. Then the piece and the end of the drive are higher above the ground, so make both thicker, or one can see under them.

| Road | `below` | Thickness of the piece and of the drive |
|---|---|---|
| Up to 5% | 0.15 | 0.4 |
| Up to 10% | 0.25 | 0.6 |
| Up to 15% | 0.3 | 0.75 |

- This holds for drives of up to 44 degrees off a right angle, for bends with a radius of 20 m or more, and for drives up to 8 m wide. At most 3 mm of ground comes through, and 8 mm in bends at 15%.
- With the default `below`, up to 25 cm came through in bends of steep roads.
- **For steeper roads take samples 2 m apart.** In bends of 25% a `below` of 0.4 still left 15 mm.

## Limits

- Drive and road are different parts, so a view that draws outlines shows a line between them.
- The gravel of a shoulder goes on below the piece, 0.1 m wide.
- The crossfall of the lane goes on into the mouth.

## For code

- **`gen/road/mouth/`** has all of it. `mouth.h` is the value, `find_mouth.h` finds it, and `apron_surface.h` has `ApronSurface`, the surface that both `terrain.level_mouth` and `corridor.apron` use.
- **`terrain.level_mouth`** is registered with the ops of roads, because `gen/terrain` doesn't know roads.
- **Tests:** `test_road_mouth` and `test_road_apron`. `test_road_apron --lie` prints how each piece lies in its ground.
