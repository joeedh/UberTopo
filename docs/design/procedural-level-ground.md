# Level ground, and lines on the ground, in a procedural graph

Status: **built** by stage 2 of [plan 9](../plans/2026-12-28-small-site.md) on 2026-12-28 ([outcome](../plans/2026-12-28-small-site-outcome/stage-2-ground.md)). For people who build graphs. The ground itself and roads are in [procedural-terrain.md](procedural-terrain.md).

Curved ground can't be cut. So the heights have to change before `terrain.body` makes a solid of them.

| Op | What it does |
|---|---|
| `terrain.level` | Makes the ground level under rectangles, such as buildings |
| `terrain.level_along` | Gives a line, such as a drive, a bed that is level across |
| `ground.drape` | Lays a line of straight pieces on the ground, such as a fence |

## The order of the steps

1. `terrain.grid`, and `ground.height` for the places of the buildings. `place.offset` lifts each place to its height.
2. `terrain.level` with these places, their widths and their depths.
3. `ground.drape` for the line of the drive, on the ground of step 2.
4. `terrain.level_along` with this line. Give it the places, widths and depths of step 2 as `keep`, `keep_widths` and `keep_depths`.
5. `ground.drape` for the fence, on the ground of step 4.
6. `terrain.body`, `corridor.fit` and `ground.height` for plants, all with the ground of step 4.

**Use the last ground for everything that follows.** A road that was fitted to an older ground doesn't fit the body, and `corridor.place` refuses the two.

**Keep the road away from the buildings.** `corridor.fit` cuts the road's banks into the ground and doesn't know the level places. If a bank reaches a building, the ground under it isn't level any more, and there is no error.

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
| `ground.drape` | `step` | 2 | Greatest distance between two points, at least 0.1 |
| | `above` | 0 | How far the line lies above the ground |

Both `terrain` ops also give `deepest_cut` and `highest_fill`, compared with the ground that they got.

## Level places

- **Inside a rectangle the ground is exactly level,** at any angle and with any spacing of the samples.
- **It is level a little further than that:** up to two spacings around the rectangle. With samples 5 m apart that is 10 m.
- **Outside, the ground moves as little as it can.** It stays where it is if the slope to every level place is flat enough. A gentle slope can reach far: with `slope` = 0.1, 20 m of height need 200 m.
- **Between two samples** the ground can be up to 1.34 times as steep as `slope`, because the surface is curved. A slope of 1 reaches about 53 degrees.
- **Ground that was steeper before** can stay as steep as it was.
- **The order of the rows doesn't matter.**
- **A place can reach over the edge of the tile.** One that lies outside all samples is refused.
- **An empty table changes nothing.**

## The bed of a line

- **Across the line the bed is level.** It ends in half a circle around the first and the last point.
- **At each sample** it has the height of the nearest place of the line, minus `above`.
- **Kept places have to be level already.** So `terrain.level` comes first, with the same places and sizes.
- **A hut on the level ground of a larger place** can be kept too, with the height that `ground.height` gives there. The ground may differ from it by 1e-9 m.
- **Without `keep`** the bed takes ground away from under a building that is near, and there is no error.
- **A line can lead to a kept place or cross it** if it has the same height there, up to 0.1 m. A line from `ground.drape` on the levelled ground always has.
- **A line can pass a kept place** at another height if there is room for the slope. Samples up to two spacings from the wall belong to the building, and samples up to two spacings from the bed belong to the bed. So with samples 2 m apart, leave about 8 m between the wall and the edge of the bed, and the room for the slope. With samples 5 m apart, leave about 20 m. At 45 degrees to the grid it is up to 1.4 times as much.
- **Avoid a sharp corner on a steep part of the line.** Behind the corner the line comes near itself at another height. Give the line a bend, or allow a larger `slope`.

## Lines on the ground

- **`ground.drape` keeps every corner** and adds points between them. A point is named after the corner before it, such as `nw~3`. So parts of a fence keep their ids when another side gets longer.
- **It takes only straight pieces.** For a road with bends use `ground.follow`.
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
| `the ground isn't level at the place "store", so there is nothing to keep` | Put `terrain.level` before it, with the same places, widths and depths |
| `the curve has a bend at "b", but only a line of straight pieces can be laid on the ground` | Use `ground.follow` |

## What it costs

RelWithDebInfo with clang, 401 × 401 samples that are 5 m apart (2 km). The body and the road take most of the time after a change ([costs of the ground](procedural-terrain.md#what-it-costs)).

| `terrain.level` | 1 place | 12 places | 100 places |
|---|---|---|---|
| `slope` = 0.5 | 3 ms | 5 ms | 22 ms |
| `slope` = 0.1 | 5 ms | 20 ms | 49 ms |

`terrain.level_along` takes 25 to 52 ms there, with 0 to 100 kept places. All of this runs in one thread.

## For code

- **`gen/terrain/level.h`** has the rule without a graph: which samples a rectangle touches, and `lead_to_fixed()`, which fixes some samples and moves the others.
- **`gen/terrain/level_ops.cc`** has the two ops and their messages, and **`drape.cc`** has `ground.drape`.
- **`tests/support/ground_level.h`** has the rule in a second way, without any short cut. The tests compare the bits of both.
