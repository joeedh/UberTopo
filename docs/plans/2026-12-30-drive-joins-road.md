# Plan: the drive joins the road

- **Status:** draft 2, after a [pressure test](2026-12-30-drive-joins-road/pressure-test.md) with throwaway versions of the ops. **Approved** by the owner on 2026-12-30 with both recommendations ([PD-051](../procedural-decisions/from-pd-050.md#pd-051-the-drive-joins-the-road-2026-12-30)). All four stages are **built** ([guide](../design/procedural-drive-joins-road.md), [what stage 2 found](#what-stage-2-found), [what stage 3 found](#what-stage-3-found), [what stage 4 found](#what-stage-4-found)). [What changed](#what-the-pressure-test-changed).
- **Where it comes from:** [plan 9](2026-12-28-small-site.md#for-the-owner) left the drive and the road as two separate bodies, and its [outcome](2026-12-28-small-site-outcome.md) lists the strip of grass between them as open. The owner asked for this plan on 2026-12-30.
- **Marks:** [read] means that it is in the code, [run] that a throwaway program or script showed it, [not run] that it is only reasoned.

## Summary

- Before this plan the drive ended in a square edge, 0.5 to 0.7 m of grass before the road.
- **The road's own lane gets wider where the drive arrives,** with rounded corners. The gravel shoulder runs around them. `road.lane` can already change its width along the road [run].
- **A small closing piece** fills the last metres between the drive and the edge of the road. It begins with the grade of the drive and meets the edge of the lane, also if the road climbs.
- **The ground below the piece is shaped to fit,** so that it doesn't come through.
- Three new ops do the arithmetic, so that everything follows when the drive or the road moves: `road.mouth`, `terrain.level_mouth` and `corridor.apron`. No existing op changes.
- The road and the ground stay one solid body. The drive and the closing piece stay parts of their own.

## For the owner

1. **How closely should the drive and the road be joined?**
   - **a. A wider lane and a closing piece, as above. Recommended.** It looks joined, and uses the road builder as it is. The drive is still a separate part of the site, so a click on it doesn't select the road.
   - b. A real junction: drive, road and ground become one body. Junctions of two roads will need that. The code that puts a road into the ground knows only strips that run from edge to edge of the tile, so most of it would have to be written again.
   - c. Only other numbers in the graph, without new ops. Then someone has to work out the distances again whenever the road or the drive moves, and the drive's end crosses the slope of the road at an angle.
2. **May the example `small_site` change?** It would get the joined drive.
   - **a. Yes. Recommended.** The frozen copy `kept/small-site-1` stays as it is, and still checks that old graphs give the same result.
   - b. No, make a second example. Then two graphs of 1,600 lines have to be kept in step.

## The ops

```text
type mouth opaque
op road.mouth 1 exact in lanes:lanes in road:curve in drive:curve in width:float=5 in radius:float=4 in radius_after:float=0 in depth:float=3 in apron_length:float=5 in lane:string="" out lanes:lanes out mouth:mouth out line:curve out drive:curve
op terrain.level_mouth 1 exact in terrain:terrain in mouth:mouth in drive:curve in below:float=0.15 out terrain:terrain
op corridor.apron 1 exact in corridor:corridor in mouth:mouth in drive:curve in thickness:float=0.4 in material:string="asphalt" out shape:shape
```

- **The value `mouth`** says where the drive meets the road: the side, the lane, the width, and the edge of the widened lane with its heights. The other two ops read all of this from it, so their numbers can't disagree with those of `road.mouth`.
- **One function gives the surface of the closing piece** to both of them.

### `road.mouth`

- **Where they meet:** the last straight piece of `drive` is made longer or shorter in plan until it meets the road's line. If the road crosses it several times, the crossing nearest to the drive's end counts.
- **The lane is at its full width between the two places where the sides of the drive meet the widened edge.** These are found on the edge itself. For a drive of 5 m that is 12.6 m along the line on the inside of a bend with a radius of 10 m, and 3.2 m on the outside [run].
- **The lane gets wider by `depth`,** and goes back over `radius` on both sides. `radius_after` is for the side further along the road, and 0 means the same as `radius`. All lanes further out narrow to 0.1 m, the least that a lane can have [read].
- **The corner is a smooth S-curve,** not a part of a circle, because that is how lanes change their width [read].
- **`lane`** is the key of the lane that widens. Empty means the outermost lane of the class `lane` on the drive's side.
- **`line`** is the drive's line up to the edge of the widened lane, for the bed (`terrain.level_along`) and the plants. **`drive`** ends `apron_length` metres before it, for the drive's body. Only the body ends early, as the bed has to reach the road: without it the ground came 0.49 m through the piece [run].
- **Several drives:** one `road.mouth` after another, each with the lanes of the one before.

| Refused | Why |
|---|---|
| The drive's line doesn't reach the road's line | There is nothing to join |
| Less than 45 degrees between the two | The mouth would get very long |
| The last straight piece is shorter than `apron_length` and the way to the edge | The drive's body would have to end in a bend. The message names the longest `apron_length` that works |
| `apron_length` below 0.5 m or above 100 m | It would leave no room for a piece, or is a mistake |
| `apron_length` leaves less than 0.5 m at one side of the drive | At a slant, one corner of the drive is nearer to the road than its middle. The message names the least `apron_length` |
| A `radius` below 0.5 m or above 1,000 m | `corridor.fit` accepted even 5 mm, with slopes of 94% beside it [run] |
| The lane or an outer one changes its width anywhere in the mouth | The two changes would mix. Two drives that are too close together get this message too: less than `width` + 2 `radius` between their middles |
| The mouth reaches beyond an end of the road's line | |
| A closed drive, or one with bends | `ground.drape` takes only straight pieces [read] |
| `lane` names no lane on that side | |
| `width` outside 0.5 to 100 m, `depth` outside 0 to 100 m, or a lane wider than 100 m | `road.lane` takes at most 100 m [read] |
| A road's line that is closed or has corners | |
| A side of the drive that doesn't meet the edge properly, or an edge that folds in a tight bend | The mouth has no clear end there. "Properly" means that the edge is less than 60 degrees off a right angle to the drive in its whole width |

- **`road` has to be the line that `corridor.fit` gets,** with its heights. The op can't notice a wrong one, so the guide says it.
- **The name `apron_length`:** the approved draft had `length`, which coredcc doesn't allow for an input [read]. It was found at the start of stage 1, and only the name changed.
- **What `mouth` holds** (`gen/road/mouth/mouth.h`): the side, the key of the lane, `width`, `apron_length`, the direction of the drive's last piece, and points on the edge from the drive's right side to its left one, seen towards the road.
  - Each point has `x`, `y`, `z` and the slope of the lane's surface there, in metres up for each metre along x and y.
  - Their number depends only on `width`: a column is at most 0.25 m wide, so 5 m have 20 columns. The 60 degrees above keep two neighbours at most 0.5 m apart.
- **A throwaway stage 2 needed only `mouth` and the drive's line on the ground** [run]. It was tried on roads up to 24%, slants up to 44 degrees, bends down to 10 m, hillsides, and all site plans of the tests.

### `terrain.level_mouth`

- **It moves the ground below the closing piece** to `below` metres under its surface, and beside it no more than the slopes of `corridor.fit` need. It comes after the drive's bed and before `corridor.fit`.
- **`drive`** is the line of the drive's body, on the ground.
- **Why it is needed:** the bed is level across the drive, but the edge of the lane falls with the road. On a road that climbs 10%, the ground came 164 mm through the piece without this op, and not at all with it [run].
- **No circle:** the heights of the lane's edge follow from the road's line, the widths and the crossfall, and not from the corridor.

### `corridor.apron`

- **It gives a slab** between the end of `drive` and the edge of the lane, as a `shape`. `drive` is the line of the drive's body, so its last point has the height of the drive's surface.
- **At the drive** it is straight and level across, and begins with the drive's grade.
- **At the road** it has a point at least every 0.5 m along the edge of the lane, and is 8 mm higher than the edge. Then it goes on for 5 cm inside the lane, to 2 cm below its surface.
  - In tight bends the road is drawn with straight pieces, and gaps of up to 14 mm were left there [run]. The strip inside the lane closes them [run].
  - The first version had no lip, and 3 cm and 1 cm instead of 5 and 2. [The pictures showed gravel](#what-the-pictures-showed) along the edge.
- **Rows** are at most 0.5 m long. A piece longer than 20 m has 40 of them.
- **It goes down by `thickness`,** with upright sides, so its lower part is in the ground like that of the drive.
- **Both ops refuse** a line that isn't the output `drive`, and a piece that climbs or falls more than 0.5 m for each metre in any column. `terrain.level_mouth` also refuses a piece that reaches beyond the tile, and `corridor.apron` a corridor whose lane isn't where the mouth says, by more than 5 mm.
- **Limits:** `below` 0 to 10 m, `thickness` 0.05 to 10 m.
- **Its faces may be bent.** `body.finish` takes them, also with its full check [run].
- **Ids:** the number of rows and columns depends only on `width` and `apron_length`. So faces stay selected when the road moves.

## The example

| Step | Where |
|---|---|
| The compound gets the road's line, its lanes and the width of the drive as new inputs 4, 5 and 6 | `d13/18` |
| `road.mouth`, with the drive's line `d5/120` | `d5/129` |
| The drive's outline is made from its width, so that one number is enough | `d5/173` to `178`, before `d5/122` |
| `line` goes to the bed, and to the masks of the plants (output 306) | `d5`, `d13` |
| `drive` is laid on the new bed, for the drive's body | `d5/126` |
| `terrain.level_mouth` gives the final ground (output 301), also for the buildings, the fence, the gate, the masts and the lamps | `d5/130` |
| New outputs: the lanes (313), the draped line of the drive's body (314) and the mouth (315) | `d5` |
| `corridor.fit` uses the new lanes | `d13/41` |
| The closing piece, from the corridor of `corridor.fit`. It is added to the output `site` with the name `drive end` | `d13/47` to `50`, `56` |

- **Moving the road** then moves the end of the drive too. Before, a strip of grass opened.
- **All 18 site plans of the tests** build this way [run]. [What stage 3 found](#what-stage-3-found) has the numbers.

## Stages

1. **`road.mouth` and the type `mouth`,** with tests against a second way to calculate the edge: both sides, slants, bends down to 10 m, two radii, several drives, all errors, saving and loading.
2. **`terrain.level_mouth` and `corridor.apron`.** The tests measure the drawn ground against the piece and the drive's body, and the piece's edge against the drawn road: roads up to 25%, slants, bends, hillsides, drives that rise or fall, and samples 2 and 5 m apart.
   - **Goal:** not more than 5 mm of ground comes through on straight roads up to 25%, and 15 mm in bends. No open gap.
3. **The example and the guides** (`procedural-sites.md`, `procedural-level-ground.md`). Three checks of the site have to change: `overlaps()`, because the drive and its end touch, `bad_drive_end`, which measures the strip of grass, and the list of parts that stand in each other.
4. **forgedcc:** the new UberTopo version, the site's test and its pictures.

The permanent tests are written and compiled, and only throwaway programs run here, as the owner asked on 2026-12-28.

## What stage 2 found

All of this was measured on the drawn triangles, with throwaway programs. The permanent tests ran in CI first, and pass there ([stage 4](#what-stage-4-found)).

- **The default of `apron_length` was 4, and stage 3 made it 5.** With 4 m, up to 24 mm came through at slanted drives on steep roads, and up to 72 mm in bends.
- **The numbers here are from before the lip** that stage 3 added. The [guide](../design/procedural-drive-joins-road.md#steep-roads-and-hillsides) has the present ones, which are better.
- **With 5 m the goal is met** on straight roads up to 25%, with drives up to 44 degrees off a right angle (2 mm), and in bends on roads up to 25% (12 mm). No open gap was found.
- **It still isn't met** in two kinds of places. A longer piece cures them:
  - Hillsides of 15% across the road: 7 mm, and 5 mm with 6 m. At 20% it is 43 mm or refused, 7 mm with 6 m, and 5 mm with 7 m.
  - A drive 12 m wide on a road of 25%: 6 mm, and 3 mm with 6 m.
- **A larger `below` doesn't cure steep pieces,** and can make them worse.
- **Samples 5 m apart** need a larger `below` on roads steeper than 5%, and thicker slabs. The [guide](../design/procedural-drive-joins-road.md#samples-that-are-far-apart) has the numbers.
- **The refusal of steep pieces is new.** On a road of 25%, a piece 12 m wide and 2 m long let 0.59 m of the road's slope through.

## What stage 3 found

Measured with throwaway programs on the drawn triangles of the 18 site plans, and of 30 sites whose road or drive was moved.

- **The join holds.** No gap, no place that is covered twice, and no step of more than 6 mm.
- **Faces:** the ground has 347 instead of 351, because the wider slopes cover four faces of grass. The drive has 118 instead of 142, because it is shorter. All others keep their ids. The new part has 502.
- **Plants:** none is added, goes, or moves sideways. In the site plans 1 to 4 trees change their height, by at most 7 mm. Fence, gate, lamps, masts and buildings don't move.
- **`corridor.keep_clear`** refuses a road that comes more than 21.36 m nearer, instead of 23.20 m. From about 20.6 m on, the leaves of the gate stand in the drive, and only `ubertopo.generated.overlaps` finds that.
- **A road that is too near still empties only the ground and the plants.** The piece is made from the corridor before `corridor.keep_clear`, which gives the same corridor or an error. The approved plan had it after that, and then the compound was empty too.
- **Times of the graph:** a first run takes 220 instead of 185 ms, a moved building 137 instead of 121 ms, and the gate the same as before.

### What the pictures showed

forgedcc drew the site, and a thin light line ran along the join of the piece and the lane. It was the gravel of the shoulder. The measurements had allowed it, because up to 5 mm of ground above the piece counted as good.

- **Cause:** the gravel rises by about 4% to the lane, and the piece ended exactly at the calculated height of the lane's edge. The drawn edge is up to 1 mm higher and 3 mm further in. So the gravel was above the piece just before the edge.
- **Fix:** the piece ends 8 mm higher, and goes under the lane inside the lane. `terrain.level_mouth` doesn't change.
- **A new check** looks at the drawn join with samples 1 mm apart, from above and with rays 10 degrees above the surface, from the road and from the drive.

| Widest gravel in the join | Before | Now |
|---|---|---|
| The site as in the file | 24 mm | 0 |
| All its plans and moved roads | 42 mm | 0 |
| The roads of stage 2 | 150 mm or more | 0 |

- **How the numbers were chosen:** a lip of 5 mm left 59 mm of gravel at steep pieces, and one of 6 mm left 25 mm in a bend. With 8 mm, about 490 roads with the default `apron_length` are clean, other than hillsides of 20%, where a piece of 6 m is the cure.
- **A strip of 6 cm or more** can come out of the lane in a tight bend. With 5 cm it always ends below the lane, by at least 2 mm.
- **The step at the join** is at most 0.7 mm, and 0.5 mm in the site. Before it was 0.4 mm.

## What stage 4 found

- **In UberTopo:** stages 1 to 3 were merged with [#77](https://github.com/joeedh/UberTopo/pull/77). The new tests passed in their first run, with clang on Linux and with MSVC.
- **One changed test was wrong,** `test_dcc_proc_site_errors`. With a road that is too near, only the compound, the ground and the plants change. The test expected that the lamps and the masts change too. [#78](https://github.com/joeedh/UberTopo/pull/78) corrected it.
- **In forgedcc:** no C++ changed. Its script test of the site expects the closing piece, its overlap with the ground, and the new error of a road that is much too near. That test hasn't run yet: a script that isn't kept gave the values that it expects.
- **Tried there with pictures:** the road moved 6 m away, and a drive that arrives at a slant. Both still join.
- **Time:** the first update of the site takes about 225 ms in forgedcc, and an update after moving the road or the drive's end about 160 ms.

## What the pressure test changed

| Draft 1 | Now |
|---|---|
| The ground stays below the closing piece by itself | Only on nearly level roads. A new op shapes the ground |
| The piece is level at the drive's end | It begins with the drive's grade. With a drive that falls 4 m to the road, the ground came 84 mm through |
| The mouth is as long as the drive is wide | It is found on the edge of the widened lane |
| `width` and `lane` are inputs of two ops | The value `mouth` carries them |
| One radius | Two, because a slanted drive can need them, and inputs can't be added later |
| The piece ends exactly on the edge | It ends 8 mm higher, and goes under the lane inside the lane |
| Five kinds of errors | Nine |

## Known limits

- Drive and road are different parts, with a line between them in views that draw outlines.
- A lane can't have the width 0, so 0.1 m of gravel goes on below the closing piece.
- The crossfall of the lane goes on into the mouth.
- With the default `apron_length` some ground can still show on hillsides of 20% across the road. The [guide](../design/procedural-drive-joins-road.md#steep-roads-and-hillsides) has the numbers and the cure.
- Samples 5 m apart need a larger `below` on roads steeper than 5% [run].
- Where a hillside or a difference in height is too steep for the drive's bed, `terrain.level_along` refuses it, as today.
