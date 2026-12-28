# Procedural plan 9, a small fenced site: outcome

- **Status:** stages 1 to 5 of 7 and the extra stage 5b are built (2026-12-28), on the branch `procedural/small-site`. Nothing is merged.
- The plan is [2026-12-28-small-site.md](2026-12-28-small-site.md).

## What was built

- **Stage 1:** a group that runs once for each row of a table, the ops `row.number`, `row.seed` and `place.points`, and all of it in documents. One table makes 12 different buildings.
- **Stage 2:** `terrain.level` makes the ground level under buildings, `terrain.level_along` gives a drive its bed, and `ground.drape` lays a fence's line on the ground. How to use them: [procedural-level-ground.md](../design/procedural-level-ground.md).
- **Stage 3:** `place.joint` attaches parts that turn or slide, with a value and limits for all rows or for each. The reader for hosts reports values outside the limits, and loops. How to use it: [procedural-placements.md](../design/procedural-placements.md#joints-parts-that-turn-or-slide).
- **Stage 4:** `assembly.place` copies a finished assembly to each row of a table, and each copy can have its own joint values. 12 masts look in 12 directions, and a change of one angle makes no body. How to use it: [procedural-assembly-copies.md](../design/procedural-assembly-copies.md).
- **Stage 5:** the whole site as one graph and as a document, with four camera masts. Checks on 18 sites find no part that hangs, is buried or stands in another. All times are below the plan's goals.
- **Stage 5b:** `corridor.keep_clear` gives an error if a road digs into the level ground of a building or comes too close to it. It names the building, the distance along the road, and how far the road has to move. How to use it: [the guide](../design/procedural-level-ground.md#a-road-beside-level-places).

## Times

Release, clang-cl, 16 threads, without ground. The [file of stage 1](2026-12-28-small-site-outcome/stage-1-rows.md#times) has more. The other limits of the [plan](2026-12-28-small-site.md#6-times-and-when-to-stop) belong to later stages.

| | Measured | Goal | Stop above |
|---|---|---|---|
| 30 buildings, first run | 134 ms | 200 ms | 400 ms |
| One more building beside 30 others | 12 ms | 15 ms | 40 ms |
| 100 different buildings, nothing changed | 18 ms | 25 ms | 50 ms |
| 300 masts of 4 parts, each with its own pose (the op alone) | 1.5 ms | 5 ms | 20 ms |

The whole site takes 185 ms for its first run. An opened gate takes 22 ms for the whole update of the document, and a moved building 163 ms ([all times of the site](2026-12-28-small-site-outcome/stage-5-site.md#times)).

The plan has no limits for the ops of stages 2 and 5b. `corridor.keep_clear` takes 2.4 ms on the site. On ground of 2 km with samples 5 m apart, `terrain.level` takes 3 to 49 ms for 1 to 100 places, and `terrain.level_along` 25 to 52 ms ([more](2026-12-28-small-site-outcome/stage-2-ground.md#times)).

`place.joint` takes about 1 µs for each part. `place.mate` and the reader for hosts are as fast as before ([more](2026-12-28-small-site-outcome/stage-3-joints.md#times)).

## What differs from the plan

| Plan | Built | Stage |
|---|---|---|
| An error names the row in its text | The row is also a field of the error, in `proc/` and in documents, so a user interface can show it | 1 |
| The building's group gives a prototype | It also gives the frame that the body was made in, because a building that is deeper than wide has its long side along x | 1 |
| Two places that are too close always get an error with a slope that would do | If both need the same sample of the ground, no slope would do, and the error says so | 2 |
| A line has the height of a kept place where they touch | It can differ by up to 0.1 m, and the kept place wins | 2 |
| Nothing about it | A kept place has to be level already | 2 |
| Nothing about it | The number columns of `place.joint` take whole numbers too, unlike `offsets` of `place.mate` | 3 |
| Wires between posed parts can be made after `assembly.place` | They can't, because no op gives a table back out of an assembly. An op `assembly.table` could be added ([more](2026-12-28-small-site-outcome/stage-4-copies.md#doubts)) | 4 |
| One camera mast | Four near the corners, each with its own pan and tilt | 5 |
| The drive's body follows the line that made its bed | It follows the final ground, because the ground came through the drive | 5 |
| `corridor.keep_clear` reports a road that covers a place | It has an input `distance` too, because the ground that is drawn right beside a road can differ from the level by a few centimetres | 5b |

## The stages

| Stage | What | File |
|---|---|---|
| 1 | Buildings from a table | [stage-1-rows.md](2026-12-28-small-site-outcome/stage-1-rows.md) |
| 2 | Level ground, and lines on the ground | [stage-2-ground.md](2026-12-28-small-site-outcome/stage-2-ground.md) |
| 3 | Joints: parts that turn or slide | [stage-3-joints.md](2026-12-28-small-site-outcome/stage-3-joints.md) |
| 4 | Copies of an assembly, each with its own pose | [stage-4-copies.md](2026-12-28-small-site-outcome/stage-4-copies.md) |
| 5 | The whole site as a graph and as a document | [stage-5-site.md](2026-12-28-small-site-outcome/stage-5-site.md) |
| 5b | A road that digs into level ground is an error | [stage-5b-roads.md](2026-12-28-small-site-outcome/stage-5b-roads.md) |
