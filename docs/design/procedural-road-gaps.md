# Gaps in a road

- **Status:** built by stage 1 of the [bridges plan](../plans/2026-12-31-bridges.md) ([outcome](../plans/2026-12-31-bridges/stage-1-gaps.md)). There is no op for the bridge itself yet.
- **For** people who build graphs, and those who write an op for what stands in a gap. Roads themselves are in [procedural-terrain.md](procedural-terrain.md).

A gap is a stretch of a road that is left out, such as over a river. The road stops at an upright wall, the abutment, and goes on behind the gap at another one. Between them the ground stays as it is.

## How to make one

1. **Make a table** with a row for each gap, and these columns:

   | Column | What |
   |---|---|
   | `from`, `to` | Where the gap begins and ends, in metres along the curve from its first point |
   | `key` | A name for the gap. The ids of faces are made from it, so don't change it later |

2. **Link the table** to `gaps` of `corridor.fit`. Its `wall_material` is the material of the walls.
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

- **The places** of `place.points` don't matter here. Only the columns count.
- **The order of the rows** doesn't matter.
- **Without a column `key`** the gaps are called `1`, `2` and so on along the road. A new gap then changes the names of those behind it.
- **A table without rows** gives the same road as no table.

## Heights over a valley

- **The road has to be above the ground at both ends of a gap,** as a wall goes down from it to the ground. How deep the ground is between them doesn't matter.
- **Give `ground.follow` the ground from before the river was dug.** On the dug ground the line goes down into the river bed.
- **Or give the heights yourself** with `curve.profile`.
- **Leave out the dam.** If `terrain.level_along` raises the ground below the whole road, the dam is in the gap too.

## What comes out

- **The road is cut straight across** at both ends of a gap.
- **Walls:** one flat, upright face for each lane and slope at each end, with the class `abutment`. A wall of a lane has four corners, and one of a slope has three.
- **The ground beside the road is one face** with the key `beside`. Without gaps there are two, `left` and `right`. Each part of the road between two gaps is a hole in this face.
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
- **At the ends of a gap** these points are the upper corners of the walls, before rounding to whole steps. The points at the feet lie on the ground.
- **Inside a gap** the borders are the ones that a roof over a tunnel can use. Their feet are as far below the road's edge as at the ends, with a smooth change between the two, and not on the ground.
- **`gap_rows.h`** reads the table, `fit/abutments.*` checks the ends, `place/walls.cc` makes the walls, and `place/ground_beside.cc` the ground.
- **A saved corridor** has gaps only if there are any. One without them has the same bytes and the same hash as before.
