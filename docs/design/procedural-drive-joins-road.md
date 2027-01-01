# A drive that joins the road, in a procedural graph

Status: **built** by its [plan](../plans/2026-12-30-drive-joins-road.md) on 2026-12-30. The example `small_site` uses it ([guide](procedural-sites.md)). For people who build graphs. Roads and ground are in [procedural-terrain.md](procedural-terrain.md), and beds for drives in [procedural-level-ground.md](procedural-level-ground.md).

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

- Under the piece, the ground lies `below` metres below the surface of the piece.
- **Beside it** a sample moves only if the ground would rise or fall by more than 0.5 m for each metre. If the piece itself is steeper than that somewhere, the limit is as steep as needed there.
- **Without this op** the ground comes through the piece as soon as the road climbs: 22 cm on a road of 10%.

| Input | Default | What it is |
|---|---|---|
| `terrain` | – | The ground with the beds of the road and the drive |
| `mouth` | – | From `road.mouth` |
| `drive` | – | The output `drive` of `road.mouth`, laid on the ground |
| `below` | 0.15 | 0 to 10. Take more if the samples are [far apart](#samples-that-are-far-apart) |

## `corridor.apron`

- Where the piece meets the drive, the piece is level from side to side and starts with the same grade as the drive.
- Where the piece meets the road, the piece has the slope of the lane and sits 8 mm higher than the edge of the lane. This lip grows smoothly from 0 at the drive.
  - The gravel of a shoulder rises to the lane, so it can be a few millimetres higher than the piece near the edge. Without the lip it showed there as a light line.
- The piece continues for 5 cm behind the edge of the lane and drops to 2 cm below the surface of the lane. The piece passes under the lane about 1.5 cm behind the edge, and up to 4 cm in a tight bend of a steep road. So both sides of the visible join are asphalt, and there is no gap in a bend.
- The sides of the piece are vertical and extend downward by `thickness`. The lower part has to be in the ground.
- The op returns a `shape`. The faces of the `shape` have the classes `top`, `bottom` and `side`. The number of a face is its row, from the drive to the road.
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
| `the drive's line ends at the edge of the road, and it has to end 5 m before it` | The same. This is usually the output `line` |
| `the drive's line ends 0.5 m beside the middle of the mouth`, or `the last piece … has another direction than the mouth` | The same. This is the line of another drive |
| `the piece between the drive and the road would have to climb 1.61 m within 2 m at one side, and at most 0.5 m for each metre are possible` | Take a larger `apron_length` in `road.mouth`. If the number is very large, the line isn't on the ground |
| `the last piece of the drive's line is steeper than 45 degrees` | Lay the line on the bed of step 3 |
| `the piece between the drive and the road reaches 0.5 m beyond the edge of the tile` | Move the drive away from the edge of the tile |
| `the edge of the lane "left" is up to 3 m away from where the mouth has it`, or `the corridor has no lane "left" on its left side` | Give `corridor.fit` the lanes of the last `road.mouth` |
| `the edge of the lane "left" is up to 0.02 m higher than the mouth has it` | Give `road.mouth` and `corridor.fit` the same line of the road |

## Steep roads and hillsides

The ground can only follow the piece as closely as its samples allow. If the piece is steep, make the piece longer. Increasing `apron_length` helps, but increasing `below` doesn't.

| Where, with samples 2 m apart | Most ground through the piece with `apron_length` 4 | 5, the default | 6 |
|---|---|---|---|
| Roads up to 25%, at a right angle | 0 | 0 | 0 |
| Roads up to 15%, drives up to 44 degrees off a right angle | 0 | 0 | 0 |
| Roads of 20% to 25%, the same drives | 21 mm | 0 | 0 |
| Bends with a radius of 10 m or more, roads up to 10% | 6 mm | 0 | 0 |
| The same bends, roads of 15% to 25% | 72 mm | 5 mm | 0 |
| Hillsides of 10% across the road, roads up to 10% | 0 | 0 | 0 |
| Hillsides of 15% across the road, roads up to 10% | 19 mm | 0 | 0 |
| Hillsides of 20% across the road, roads up to 10% | 186 mm, or refused | **43 mm, or refused** | 0 |
| A drive 12 m wide, roads up to 25% | 54 mm | 0 | 0 |

These are measured on the triangles that are drawn, with the other sizes at their defaults and drives 5 m wide where nothing else is said. The goal is at most 5 mm, and 15 mm in bends. The bold number misses it.

- **What still misses the goal with the default:** hillsides of 20% across the road. There, gravel can also show at the join: 1 mm on a level road, and 20 mm on a road of 10%.
- **What cures it:** `apron_length` 6.
- **Tight bends of steep roads** are refused earlier, by `terrain.level_along`: a radius below 12 m at 15%, and below 18 m at 25%.
- Next to the piece, the ground is up to 0.3 m lower than the upper edge of the piece, and usually 0.15 to 0.2 m lower.

## Samples that are far apart

With samples 5 m apart the ground follows the piece less closely. On roads up to 5% the default does. On steeper ones take a larger `below`. Then the piece and the end of the drive are higher above the ground, so make both thicker, or one can see under them.

| Road | `below` | Thickness of the piece and of the drive |
|---|---|---|
| Up to 5% | 0.15 | 0.4 |
| Up to 10% | 0.25 | 0.6 |
| Up to 15% | 0.3 | 0.75 |
| Up to 25% | 0.4 | 1 |

- This holds for drives of up to 44 degrees off a right angle, for bends with a radius of 20 m or more, and for drives up to 8 m wide. No ground comes through.
- With the default `below`, up to 10 mm came through at 10%, and 64 mm at 15%.
- **Bends of roads of 25%** need a radius of about 32 m with these samples. `terrain.level_along` refuses tighter ones.

## Limits

- Drive and road are different parts, so a view that draws outlines shows a line between them.
- The gravel of a shoulder goes on below the piece, 0.1 m wide. It can't be seen there, other than on hillsides of [20% or more](#steep-roads-and-hillsides).
- The crossfall of the lane goes on into the mouth.

## For code

- All of the code for the drive's mouth is in `gen/road/mouth/`. `mouth.h` is the value, `find_mouth.h` finds it, and `apron_surface.h` has `ApronSurface`, the surface that both `terrain.level_mouth` and `corridor.apron` use.
- **`terrain.level_mouth`** is registered with the ops of roads, because `gen/terrain` doesn't know roads.
- **Tests:** `test_road_mouth` and `test_road_apron`. `test_road_apron --lie` prints how each piece lies in its ground. `tests/support/road_join.h` checks what is seen at the join, from above and with low rays, for these roads and for the plans of `small_site`.
  - By default `test_road_apron` has 15 of the 62 roads in `tests/support/road_apron_lie.h`, on a tile of 140 m instead of 240 m, and `test_small_site_checks` has 5 of 18 sites and 2 of 15 moved roads and drives. They are chosen by hand, and are always the same.
  - `--whole` runs all of them, as do the tests with `_whole` in their names, which ctest has with `UT_WHOLE_SWEEPS` ([building.md](../building.md)).
