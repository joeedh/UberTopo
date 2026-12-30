# Plan: the drive joins the road

- **Status:** draft 1. Not approved, and nothing is built.
- **Where it comes from:** [plan 9](2026-12-28-small-site.md#for-the-owner) left the drive and the road as two separate bodies, and its [outcome](2026-12-28-small-site-outcome.md) lists the strip of grass between them as open. The owner asked for this plan on 2026-12-30.
- **Marks:** [read] means that it is in the code, [prototype] that a throwaway script showed it in forgedcc, [inferred] that nobody has run it.

## Summary

- Today the drive ends in a square edge, 0.5 to 0.7 m of grass before the road.
- **The road's own lane gets wider where the drive arrives,** with rounded corners. The gravel shoulder runs around them. No op has to change for this: `road.lane` can already change its width along the road [read, prototype].
- **A small closing piece** fills the last metres between the drive and the edge of the road. It is level like the drive at one end, and follows the slope of the road at the other.
- Two new ops do the arithmetic, so that both follow when the drive or the road moves: `road.mouth` and `corridor.apron`.
- The road and the ground stay one solid body. The drive and the closing piece stay parts of their own.

## For the owner

1. **How closely should the drive and the road be joined?**
   - **a. As in the prototype: a wider lane and a closing piece. Recommended.** It looks joined, and uses the road builder as it is. The drive is still a separate part, so a click on it doesn't select the road.
   - b. A real junction: drive, road and ground become one body. It is needed for junctions of two roads. The code that puts a road into the ground knows only strips that run from edge to edge of the tile, so most of it would have to be written again.
   - c. Only the numbers of the prototype, without new ops. Then someone has to work out the distances again whenever the road or the drive moves, and the drive's end crosses the slope of the road at an angle.
2. **May the example `small_site` change?** It would get the joined drive.
   - **a. Yes. Recommended.** The frozen copy `kept/small-site-1` stays as it is, and still checks that old graphs give the same result.
   - b. No, make a second example. Then two graphs of 1,600 lines have to be kept in step.

## What the prototype showed

A script changed the numbers of `small_site` in a document, and made the closing piece from the edge of the road as it was drawn.

| What was tried | Result |
|---|---|
| The left lane widens from 2.75 to 5.75 m over 4 m on each side, and the shoulder narrows from 1 to 0.1 m | Works, with rounded corners. The slopes beside the road and the ground follow |
| The drive as it is, on top of that | It lies about 0.1 m above the lane, with a square end |
| The drive lowered to the height of the lane | It crosses the lane at an angle, because the road falls 0.08 m over the 5 m of the drive's width |
| The drive's line ends 4 m earlier, and with it the levelled bed | The ground rises up to 0.49 m through the closing piece |
| **The bed goes on to the road, and only the drive's body ends earlier** | **Works.** The ground is at most 1 mm above the closing piece, at four combinations of heights and lengths |

- **The update of the whole site** took 141 to 192 ms after these changes, and 211 to 229 ms the first time.
- **Not tried:** a drive that meets the road at a slant or in a tight bend, a steep road, a drive on the right side, two drives.

## The ops

```text
op road.mouth 1 exact in lanes:lanes in road:curve in drive:curve in width:float=5 in radius:float=4 in depth:float=3 in length:float=4 in lane:string="" out lanes:lanes out line:curve out drive:curve
op corridor.apron 1 exact in corridor:corridor in drive:curve in width:float=5 in thickness:float=0.4 in lane:string="" in material:string="asphalt" out shape:shape
```

### `road.mouth`

- **It finds where the drive meets the road:** the last straight piece of `drive`, made longer or shorter, in plan.
- **It widens a lane there** by `depth`, over the width of the drive, and lets it go back over `radius` on both sides. All lanes further out narrow to 0.1 m, the least that a lane can have [read].
- **`lane`** is the key of the lane that widens. Empty means the outermost lane of the class `lane` on the drive's side.
- **`line`** is the drive's line up to the edge of the widened lane. The bed (`terrain.level_along`) and the plants use it.
- **`drive`** is the same line, `length` metres shorter. The drive's body uses it.
- **Several drives:** one `road.mouth` after another, each with the lanes of the one before.
- **It only adds rows to the widths of the lanes.** So `corridor.fit`, `corridor.place` and everything after them stay as they are.

| Refused | Why |
|---|---|
| The drive's line doesn't reach the road's line | There is nothing to join |
| Less than 45 degrees between the two | The mouth would get very long |
| The lane or an outer one has a change of width inside the mouth | The two changes would mix. This is also the message for two drives that are too close together |
| The mouth reaches beyond an end of the road's line | |
| A closed drive, or one whose last piece is a bend | |
| `lane` names no lane on that side | |

### `corridor.apron`

- **It gives a slab** between the end of `drive` and the outer edge of the lane, as a `shape`. `drive` is the line of the drive's body, so its last point has the height of the drive's surface.
- **At the road** its upper edge lies on the edge of the lane, with a point at least every 0.5 m. The edge between two points differs from a curve with a radius of 300 m by 0.1 mm.
- **At the drive** it is straight and level, and as wide as `width`.
- **Between them** the height changes smoothly, and is level at the drive's end.
- **It goes down by `thickness`,** with upright sides, so its lower part is in the ground like that of the drive.
- **Faces** have the classes `top`, `bottom` and `side`, and ids from the names of the points, so that they stay selected when the road moves.
- **Refused:** a drive whose end is on the road or less than 0.5 m from its edge, and one that ends more than 50 m away.

## The example

- The compound `d5` gets the road's line and lanes as inputs, and gives the widened lanes, which `corridor.fit` uses.
- `d5/120`, the drive's line, goes to `road.mouth`. Its output `line` goes to the bed and to the masks of the plants, and its output `drive` to the body.
- The closing piece is made in the root, after `corridor.keep_clear`, and is added to the output `site` with the name `drive end`.
- **No circle:** `road.mouth` needs only the plan of the road's line, which is there before the ground is changed.
- **Moving the road** then moves the end of the drive too. Today a strip of grass opens.

## Stages

1. **`road.mouth`,** with tests against a second way to calculate the widths and the place where the lines meet: both sides, slants, bends, several drives, all errors.
2. **`corridor.apron`,** with tests of its edge against the surface of the road, and of the ground below it.
3. **The example and the guides** (`procedural-sites.md`, `procedural-terrain.md`), and the check that a moved road keeps the join.
4. **forgedcc:** the new UberTopo version, the site's test and its pictures.

The permanent tests are written and compiled, and only throwaway programs run here, as the owner asked on 2026-12-28.

## Known limits

- Drive and road are different parts, with a line between them in views that draw outlines.
- A lane can't have the width 0, so 0.1 m of gravel goes on below the closing piece.
- The crossfall of the lane goes on into the mouth.
- The drive has to end in a straight piece.
