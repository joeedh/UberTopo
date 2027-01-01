# Level ground, and lines on the ground, in a procedural graph

Status: **built** by stages 2 and 5b of [plan 9](../plans/2026-12-28-small-site.md) on 2026-12-28 (outcome: [level ground](../plans/2026-12-28-small-site-outcome/stage-2-ground.md), [roads beside it](../plans/2026-12-28-small-site-outcome/stage-5b-roads.md)). For people who build graphs. The ground itself and roads are in [procedural-terrain.md](procedural-terrain.md), and a whole site in [procedural-sites.md](procedural-sites.md).

Curved ground can't be cut. So the heights have to change before `terrain.body` makes a solid of them.

| Op | What it does |
|---|---|
| `terrain.level` | Makes the ground level under rectangles, such as buildings |
| `terrain.level_along` | Gives a line, such as a drive, a bed that is level across |
| `ground.drape` | Lays a line of straight pieces on the ground, such as a fence |
| `corridor.keep_clear` | Gives an error if a road digs into the level ground |

Two more ops prepare the ground for water: `terrain.basin` digs a hollow, and `ground.descend` gives a river's line its heights ([guide to water](procedural-water.md)).

## The order of the steps

1. `terrain.grid`, and `ground.height` for the places of the buildings. `place.offset` lifts each place to its height.
2. `terrain.level` with these places, their widths and their depths.
3. `ground.drape` for the line of the drive, on the ground of step 2.
4. `terrain.level_along` with this line. Give it the places, widths and depths of step 2 as `keep`, `keep_widths` and `keep_depths`.
5. `ground.drape` for the fence, on the ground of step 4.
6. `terrain.body`, `corridor.fit` and `ground.height` for plants, all with the ground of step 4.
7. `corridor.keep_clear` takes the corridor of `corridor.fit` and the places, widths and depths of step 2. Link its output to `corridor.place` and to everything else that needs the corridor.

**If the drive joins the road,** `road.mouth` comes before step 3, and `terrain.level_mouth` shapes the ground once more after step 4. Then "the ground of step 4" means the ground that it gives ([order](procedural-drive-joins-road.md#the-order-of-the-steps)).

**Use the last ground for everything that follows.** A road that was fitted to an older ground doesn't fit the body, and `corridor.place` refuses the two.

**Without step 7** a road can dig into the ground under a building, and nothing says so. `corridor.fit` cuts the road's slopes into the ground and doesn't know the level places.

## All numbers

Lengths are in metres.

| Node | Input | Default | What it does |
|---|---|---|---|
| `terrain.level` | `places` | – | A table with a column `frame`. The middle of each rectangle is there, and its height is the height of the level ground |
| | `widths`, `depths` | – | Columns: the sizes along the frame's x and y |
| | `slope` | 0.5 | Greatest rise for each metre, outside of the level ground |
| `terrain.level_along` | `curve` | – | The line with its heights. It can have bends, and it can be closed |
| | `width` | 5 | Width of the bed |
| | `slope` | 0.5 | As above |
| | `above` | 0 | How far the bed lies below the line |
| | `keep`, `keep_widths`, `keep_depths` | none | Places that stay as they are. Link all three or none |
| `corridor.keep_clear` | `places`, `widths`, `depths` | – | As for `terrain.level` |
| | `distance` | 0 | How much around each place has to stay free, from 0 to 1,000. **Take two spacings of the samples** |
| `ground.drape` | `step` | 2 | Greatest distance between two points, at least 0.1 |
| | `above` | 0 | How far the line lies above the ground |

Both `terrain` ops also give `deepest_cut` and `highest_fill`, compared with the ground that they got.

## Level places

- The op makes the ground exactly level inside each rectangle, at any angle of the rectangle and with any spacing of the samples.
- The level area extends up to two sample spacings beyond the rectangle. With samples 5 m apart that is 10 m.
- Outside the level areas, the op changes the ground as little as possible. The ground keeps its height if the slope to every level place is flat enough. A gentle slope can reach far: with `slope` = 0.1, 20 m of height need 200 m.
- **Between two samples** the ground can be up to 1.34 times as steep as `slope`, because the surface is curved. A slope of 1 reaches about 53 degrees.
- Slopes that were steeper than `slope` before the op can keep their old steepness.
- You can list the rows of the places in any order.
- A place may extend beyond the edge of the tile. The op refuses a place that lies entirely outside the samples.
- **An empty table changes nothing.**

## The bed of a line

- The bed is level in the direction across the line. The bed ends in half a circle around the first and the last point.
- **At each sample** it has the height of the nearest place of the line, minus `above`.
- **Kept places have to be level already.** So `terrain.level` comes first, with the same places and sizes.
- **A hut on the level ground of a larger place** can be kept too, with the height that `ground.height` gives there. The ground may differ from it by 1e-9 m.
- **Without `keep`** the bed takes ground away from under a building that is near, and there is no error.
- **A line can lead to a kept place or cross it** if it has the same height there, up to 0.1 m. A line from `ground.drape` on the levelled ground always has.
- **A line can pass a kept place** at another height if there is room for the slope. Samples up to two spacings from the wall belong to the building, and samples up to two spacings from the bed belong to the bed. So with samples 2 m apart, leave about 8 m between the wall and the edge of the bed, and the room for the slope. With samples 5 m apart, leave about 20 m. At 45 degrees to the grid it is up to 1.4 times as much.
- **Avoid a sharp corner on a steep part of the line.** Behind the corner the line comes near itself at another height. Give the line a bend, or allow a larger `slope`.

## A road beside level places

- **`corridor.keep_clear` changes nothing.** It gives the road back, or an error.
- The check uses the whole road as drawn, including the shoulders and slopes. The road may not cover any part of a place, or of the `distance` around it. This strip has square corners, as if the place were wider and deeper by twice the distance.
- **Touching is allowed.** Less than 1 mm doesn't count.
- **A road at the height of the place is an error too.** A road isn't level, because its lanes slope to the side.
- **Take two spacings of the samples as `distance`,** so 4 m with samples 2 m apart. Beside a road the ground is drawn with other triangles. Closer than 1.5 spacings to the road, the drawn ground under a place was up to 0.11 m off with samples 5 m apart, and up to 0.03 m with samples 2 m apart. With two spacings it is exact.
- The reported distance for moving the road is correct only if the whole road moves sideways and the slopes keep their widths. On different ground the slopes get wider or narrower, so the next run can ask for a little more.
- The error message names only one direction, namely the direction with the shorter move. It doesn't look at whether another place is in the way there.
- **A place outside the tile** can't be covered, and is no error.
- **The order of the rows doesn't matter,** and without rows every road is allowed.

## Lines on the ground

- **`ground.drape` keeps every corner** and adds points between them. A point is named after the corner before it, such as `nw~3`. So parts of a fence keep their ids when another side gets longer.
- **It takes only straight pieces.** For a road with bends use `ground.follow`.
- **Drape the original line each time,** and not a line that `ground.drape` made. The added points of the second time would get the same names as those of the first, and that is an error.
- **The drawn ground isn't exactly the calculated one,** because it consists of flat triangles. Where level ground bends into a slope, the prototype found up to 0.22 m between them. So let posts begin a little below the ground.

## What is refused

| Message | What to do |
|---|---|
| `the places "store" and "pump" are too close together for a slope of 0.5: there are 5 m of height to climb within 6 m. A slope of 0.84 would do` | Take that slope, move the places apart, or bring their heights closer |
| `the places "store" and "pump" need the same ground, but at different heights: 0 m and 5 m. No slope would do` | Move them apart, give them one height, or take samples that are closer together |
| `the place "store" isn't level: its frame leans` | Use a frame whose z points straight up |
| `the place "far" is outside the samples of the terrain` | Move it, or make the terrain larger |
| `the line passes over the place "entrance" at the distance …` | Give the line the height of the place there. `ground.drape` on the levelled ground does |
| `the line passes too close to the place "store" at the distance …. … No slope would do` | Move the line away, or take samples that are closer together |
| `the line passes too close to the place "store" for a slope of 0.5 …. A slope of … would do` | Take that slope, or move the line away |
| `the line comes too close to itself, or climbs too steeply, for a slope of …` | The message names both distances. Move the two parts of the line apart, or take the slope that it names |
| `the road with its slopes covers a part of the level place "store", or of the 4 m around it that have to stay free. At the distance 222.75 m it is up to 0.53 m higher than the place. If its slopes stay as wide as they are, it has to move 3.35 m to the right there, seen along the road` | Move the points of the road's line near this distance, or move the place |
| `ground.height: the place "store" is at x 300 and y 26 m, outside the samples of the terrain` | Move it, or make the terrain larger |
| `the ground isn't level at the place "store", so there is nothing to keep` | Put `terrain.level` before it, with the same places, widths and depths |
| `the curve has a bend at "b", but only a line of straight pieces can be laid on the ground` | Use `ground.follow` |
| `two points have the key "a~1"` | The line comes from `ground.drape` already. Link the original line |

## What it costs

RelWithDebInfo with clang, 401 × 401 samples that are 5 m apart (2 km). The body and the road take most of the time after a change ([costs of the ground](procedural-terrain.md#what-it-costs)).

| `terrain.level` | 1 place | 12 places | 100 places |
|---|---|---|---|
| `slope` = 0.5 | 3 ms | 5 ms | 22 ms |
| `slope` = 0.1 | 5 ms | 20 ms | 49 ms |

`terrain.level_along` takes 25 to 52 ms there, with 0 to 100 kept places. `corridor.keep_clear` takes 17 ms there for 100 places beside a road of 1.5 km, and 23 ms if it finds an error. All of this runs in one thread.

## For code

- **`gen/terrain/level.h`** has the rule without a graph: which samples a rectangle touches, and `lead_to_fixed()`, which fixes some samples and moves the others.
- **`gen/terrain/level_places.h`** reads a table of level places, with its names for messages.
- **`gen/road/keep_clear.cc`** has `corridor.keep_clear`. `tests/support/clear_road.h` measures the drawn triangles under a place.
- **`gen/terrain/level_ops.cc`** has the two `terrain` ops and their messages, and **`drape.cc`** has `ground.drape`.
- **`tests/support/ground_level.h`** has the rule in a second way, without any short cut. The tests compare the bits of both.
