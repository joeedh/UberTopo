# Gaps in a road

- **Status:** built by the first two stages of the [bridges plan](../plans/2026-12-31-bridges.md) (outcomes: [gaps](../plans/2026-12-31-bridges/stage-1-gaps.md), [rivers under a road](../plans/2026-12-31-bridges/stage-2-crossings.md)). The bridge itself is in a [guide of its own](procedural-bridges.md).
- **For** people who build graphs, and those who write an op for what stands in a gap. Roads themselves are in [procedural-terrain.md](procedural-terrain.md).

A gap is a stretch of a road that is left out, such as over a river. The road stops at an upright wall, the abutment, and goes on behind the gap at another one. Between them the ground stays as it is.

- The graph automatically finds the gaps over rivers and lakes: [Gaps at rivers](#gaps-at-rivers).
- For other gaps, such as a gap over a dry valley, you list the gaps in a table: [How to make one](#how-to-make-one).
- **The deck, its piers and railings:** [Bridges](procedural-bridges.md).
- A separate page describes a tunnel for a brook with the road's dam above the tunnel: [Culverts](procedural-culverts.md).

## Gaps at rivers

`water.crossings` finds the stretches of a road that are over water, and how high the road has to be there. `curve.raise` lifts the road's line to these heights.

| # | Op | Links |
|---|---|---|
| 1 | `ground.follow` | `terrain`: the ground from **before** the river was dug. `curve`: the line of the road |
| 2 | `water.crossings` | `terrain`: the ground **with** the river's bed. `water`, `lanes`, and as `curve` the line of step 1 |
| 3 | `attr.get` with the name `height` | `items` of step 2 |
| 4 | `curve.raise` | `curve`: the line of step 1. `spans`: `items` of step 2. `heights`: the column of step 3 |
| 5 | `corridor.fit` | `terrain`: as in step 2. `curve`: the raised line. `gaps`: `items` of step 2 |
| 6 | `corridor.place` | As for any road |

```js
const items = add('water.crossings', {params: {room: 2}, links: {terrain: [dug, 'terrain'], water: [water, 'water'],
  curve: [line, 'curve'], lanes: [lanes, 'lanes']}})
const heights = add('attr.get', {params: {name: 'height'}, links: {items: [items, 'items']}})
const raised = add('curve.raise', {links: {curve: [line, 'curve'], spans: [items, 'items'], heights: [heights, 'values']}})
const fit = add('corridor.fit', {links: {terrain: [dug, 'terrain'], curve: [raised, 'curve'], lanes: [lanes, 'lanes'],
  gaps: [items, 'items']}})
```

These ops were run with these links, but not from this script.

- **If you change `cut`, `fill`, `verge` or `limit`** of `corridor.fit`, or `ramp` of `curve.raise`, give `water.crossings` the same number. It has to know how wide the slopes get. The defaults fit together. With other numbers a slope can stand in the water, and nothing says so.
- **The raised line is only for the road.** `water.crossings` gets the line from before.
- **When the river, its level or the road moves,** the gaps and heights follow.

### The inputs of `water.crossings`

| Input | Default | What it does |
|---|---|---|
| `room` | 2 | How far the lowest lane is above the water, at least. It is the free room under a bridge and the thickness of its deck |
| `margin` | 3 | Dry road between the water and the end of a gap. Beside the edge of the tile it can be less |
| `ramp` | 60 | That of `curve.raise` |
| `cut`, `fill`, `verge`, `limit` | 1.5, 2, 1, 40 | Those of `corridor.fit` |

### The table `items`

| Column | What |
|---|---|
| `key` | Name of the water. See below |
| `from`, `to` | Where the stretch begins and ends, in metres along the curve |
| `level` | The highest water in the stretch |
| `height` | How high the road's line has to be there: `room` above the water, also for the lowest lane, and at least 30 cm more than the ground below each lane |
| `frame` | The middle of the stretch on the raised line, with x along the road |

- **Slopes count too.** A gap goes on until no lane, slope or wall is over water. So it is long where a river crosses at a slant or the road is high.
- **Waters with less than 1 m of road between their stretches** share a row.
- If no water lies under the road, the table has no rows and the road has no gaps.
- **Keys:** a lake gives its own key. Rivers have none, so the first one is `river`, the next ones `river B` and `river C`, in the order in which `water.river` added them. Where a road crosses the same water again, the key ends in ` 2`, then ` 3`. A row with several waters has the name of the one that was added first.
- **Keys stay** when the river or the road moves, as long as the road crosses the same waters equally often.

### `curve.raise`

- **`spans`** is any table with the columns `from` and `to`, and `heights` a column with the height that each row needs. So it also works without water.
- **Between `from` and `to`** the line is at least so high. On both sides it comes down again over `ramp` metres, which is 60 without another number.
- The op leaves a line unchanged if the line is already high enough. The op also keeps every place that lies farther than `ramp` from a row that needs raising.
- **Where two ramps overlap,** the line is as high as the higher one asks for.
- **The grade** gets steeper by up to 1.8 times the missing height divided by `ramp`. So 3 m over 60 m add up to 9%.

### Messages about rivers

| Message | What to do |
|---|---|
| `the lake "tarn" is under the road or its slopes at the distance 51.25 m, too close to where the road enters the tile. …` | An abutment needs at least 1 m of dry road between the edge of the tile and the water. Move the road or the water, or let the tile end elsewhere |
| `the water was made for another terrain` | Link the ground that the water was made with, and not that of step 1 |
| `curve.raise: row 0 (…) needs the height 118.57 m from 265.5 m to 293.75 m, and beside it the ramp gets too steep: the grade is 49.7% at the distance 331.43 m, …` | Take a longer `ramp` in both ops, or less `room`. If the road goes down into the river bed, link the ground from before the river in step 1 |
| `curve.raise: row 0 (…) goes from 601 m to 610 m, but the curve goes from 0 to 600 m` | Give stretches that are on the curve |

## How to make one

1. **Make a table** with a row for each gap, and these columns:

   | Column | What |
   |---|---|
   | `from`, `to` | Where the gap begins and ends, in metres along the curve from its first point |
   | `key` | A name for the gap. The ids of faces are made from it, so don't change it later |

2. **Link the table** to `gaps` of `corridor.fit`. The walls take their material from the `wall_material` of the table.
3. **Link `corridor.place`** as for any road.

These nodes make the table, in the script of the [complete example](procedural-terrain.md#a-complete-example). The ops were run in this order, but not this script:

```js
const rows = add('place.points', {params: {points: [{key: 'river', x: 0, y: 0, direction: 0}, {key: 'path', x: 0, y: 0, direction: 0}]}})
const keys = add('attr.get', {params: {name: 'key'}, links: {items: [rows, 'items']}})
const by_key = numbers => add('column.by_text', {params: {numbers}, links: {keys: [keys, 'values']}})
const from = add('attr.set', {params: {name: 'from'}, links: {items: [rows, 'items'],
  values: [by_key([{text: 'river', number: 180}, {text: 'path', number: 300}]), 'values']}})
const gaps = add('attr.set', {params: {name: 'to'}, links: {items: [from, 'items'],
  values: [by_key([{text: 'river', number: 215}, {text: 'path', number: 308}]), 'values']}})
// then for corridor.fit: links: {..., gaps: [gaps, 'items']}, wall_material: 'concrete'
```

- The op reads only the columns of the rows from `place.points` and ignores the positions of the places.
- **The order of the rows** doesn't matter.
- **Without a column `key`** the gaps are called `1`, `2` and so on along the road. A new gap then changes the names of those behind it.
- **A table without rows** gives the same road as no table.

## Heights over a valley

- At both ends of a gap, the road must lie above the ground, because a wall goes down from it to the ground. How deep the ground is between them doesn't matter.
- **Give `ground.follow` the ground from before the river was dug.** On the dug ground the line goes down into the river bed.
- **Or lift the road** with [`curve.raise`](#curveraise), or give all heights yourself with `curve.profile`.
- **Leave out the dam.** If `terrain.level_along` raises the ground below the whole road, the dam is in the gap too.

## What comes out

- The op cuts the road straight across at both ends of a gap.
- **Walls:** one flat, upright face for each lane and slope at each end, with the class `abutment`. Each lane wall has four corners, and each slope wall has three corners.
- With gaps, the ground beside the road forms a single face with the key `beside`. Without gaps the ground has two faces, `left` and `right`. Each part of the road between two gaps is a hole in this face.
- **The table `faces`** has the pieces of the road first, then the walls from the right to the left at one end after the other, and the ground last.
  - The `key` of a wall is that of its lane. Next to a slope it is `left` or `right`. So if a lane is called `left`, two walls at each end have this key.
  - `number` counts the pieces along the road, and a gap counts as one. The wall where a gap begins has the number of the gap, and the wall where it ends has the next one.
- **Ids stay** when a gap moves or changes its length, and when the road gets higher.
  - The first gap changes the ids of the two faces of ground, as they become one.
  - Another key gives other ids to the walls, and to the piece of road that begins behind the gap.
  - If a gap covers the middle of a bend, the piece that began there is gone.

## What is refused

| Mistake | Message of `corridor.fit` | What to do |
|---|---|---|
| Too short | `the gap "a" goes from 90 m to 90.49 m, but has to be at least 0.5 m long` | Make it longer. If `to` is before `from`, exchange them |
| Too close to another gap | `the gap "a" ends at the distance 100 m, and the gap "b" begins at the distance 95 m. There has to be at least 1 m of road between them` | Make one gap out of both |
| Too close to the edge of the tile | `the gap "a" begins at the distance 10 m, and the edge of the tile cuts the road up to 50.92 m on. …` | A road has to begin and end with a piece of road. Distances count from the first point of the curve, which is outside the tile |
| The ground is too high at one end | `the gap "dig" can't begin at the distance 90 m: the ground there is 1.11 m higher than the lane "walk e", 5 m to the right of the line. …` | Raise the road, or make the gap longer. Below a lane a wall has to be at least 5 cm high |
| A missing column | `gaps has no column "to"` | Add it with `attr.set` |
| Two gaps with one key | `row 1 (…) has the \`key\` "ford", which another gap has too` | Give each its own |

- **A drive can't join the road in a gap.** `corridor.apron` says `the drive meets the road from 197.5 m to 202.5 m along its line, but the gap "ford" leaves the road out from 195 m to 205 m`. Move the gap or the drive.

## Other ops on such a road

- **`corridor.keep_clear` and `corridor.clearance`** treat a gap like the road, with slopes. So nothing is put where a bridge will stand.
- **The slopes go through a gap** with a width that changes smoothly from one end to the other. They don't follow the ground there. This keeps what `corridor.clearance` gives even over a deep valley.
- **`highest_fill` and `deepest_cut`** don't count what is in a gap.
- **`limit` isn't checked in a gap,** so a road can cross a valley of any depth. Slopes don't fold there in a tight bend either, but lanes still can.

## For code

- **`Corridor::gaps()`** (`gen/road/corridor.h`) gives the gaps in their order along the road, with key, `from` and `to` in steps. `is_open(piece)` says whether a piece is a gap.
- **`cross_section()`** (`gen/road/cross_section.h`) cuts the road straight across at any place, also in a gap. It gives a point for each border from the right foot to the left one: the distance from the line, and x, y and z.
- At the ends of a gap, these points are the upper corners of the walls, before rounding to whole steps. The points at the feet lie on the ground.
- **Inside a gap** the borders are the ones that a roof over a tunnel can use. Their feet are as far below the road's edge as at the ends, with a smooth change between the two, and not on the ground.
- **`gap_rows.h`** reads the table, `fit/abutments.*` checks the ends, `place/walls.cc` makes the walls, and `place/ground_beside.cc` the ground.
- **A saved corridor** has gaps only if there are any. One without them has the same bytes and the same hash as before.
