# Culverts

- **Status:** built by stage 4 of the [bridges plan](../plans/2026-12-31-bridges.md) ([outcome](../plans/2026-12-31-bridges/stage-4-culvert.md)). The permanent tests were compiled but not run yet. The numbers here come from throwaway programs.
- **For** people who build graphs. [Gaps in a road](procedural-road-gaps.md) and [lakes and rivers](procedural-water.md) explain the ops that come before.

In a culvert the road stays on its dam, and the river goes through the dam in a tunnel that is open at both ends. Use one for a brook, and a [bridge](procedural-bridges.md) for a river.

- To make a culvert, the op closes a gap again above the water. The gap's two abutments are the side walls of the tunnel. The river's bed and the water go through as they are.
- The op `corridor.culvert` builds the parts above the tunnel: the lanes and slopes of the dam, a flat roof, and an upright head wall at both ends.

## How to make one

```text
gaps     = water.crossings(terrain: dug, water: water, curve: line, lanes: lanes, room: 1.5, margin: 0.5)
heights  = attr.get(items: gaps, name: "height")
raised   = curve.raise(curve: line, spans: gaps, heights: heights)
corridor = corridor.fit(terrain: dug, curve: raised, lanes: lanes, gaps: gaps)
ground   = terrain.body(terrain: dug, material: "grass")
road     = corridor.place(ground: ground, corridor: corridor)

level    = attr.get(items: gaps, name: "level")
roofs    = column.math(a: level, number: 0.8, op: add)
shape    = corridor.culvert(corridor: corridor, gaps: gaps, roofs: roofs)
culvert  = body.finish(shape: shape, inside: solid)
```

`dug`, `water`, `line` and `lanes` are those of the [bridge's example](procedural-bridges.md#a-complete-example).

- The value 0.8 in `roofs` sets the free height, measured from the highest water in the gap to the roof.
- **`room`** has to be at least the free height plus `wall_height` plus 0.05 m, which is 1.15 m here. Give it about 0.3 m more, as the slopes beside the lanes are lower than the lanes. Nothing connects the two numbers, so change both.
- The parameter `margin` sets the width of dry ground between the water and the side walls. With the default of 3 m the tunnel gets much too wide.
- The culvert is a separate body that touches the dam but isn't joined to the dam.

## A bridge and a culvert in one road

They need different `room`, so `water.crossings` and `curve.raise` run twice. The second time they get the line that the bridge has raised:

```text
first    = water.crossings(terrain: dug, water: water, curve: line, lanes: lanes, room: 2.8)
key      = attr.get(items: first, name: "key")
is       = column.is(a: key, text: "river")
bridge   = filter(items: first, flags: is)
height   = attr.get(items: bridge.match, name: "height")
higher   = curve.raise(curve: line, spans: bridge.match, heights: height)

gaps     = water.crossings(terrain: dug, water: water, curve: higher, lanes: lanes, room: 1.5, margin: 0.5)
heights  = attr.get(items: gaps, name: "height")
raised   = curve.raise(curve: higher, spans: gaps, heights: heights)
corridor = corridor.fit(terrain: dug, curve: raised, lanes: lanes, gaps: gaps)

key2     = attr.get(items: gaps, name: "key")
is2      = column.is(a: key2, text: "river")
parts    = filter(items: gaps, flags: is2)
slab     = corridor.deck(corridor: corridor, gap: "river")
level    = attr.get(items: parts.rest, name: "level")
roofs    = column.math(a: level, number: 0.8, op: add)
shape    = corridor.culvert(corridor: corridor, gaps: parts.rest, roofs: roofs)
```

- **`gap: "river"`** is needed in `corridor.deck` and `corridor.supports`. Without it they fill the culvert's gap too.
- **Rivers are called** `river`, `river B` and so on, in the order in which the `water.river` ops add them.
- **Don't join two tables that were both made from the first line.** The bridge's ramp lifts the road at the culvert too, so its slopes get wider than the table says. In 12 of 120 random roads the dam then stood in the water, and nothing said so.

### The example `bridge_and_culvert`

The graph is `source/ubertopo/tests/data/proc/bridge_and_culvert.graph.txt`, with `.values.txt` beside it, which has the heights of the ground too.

- The tile measures 180 m x 90 m and has samples 2.5 m apart. A river with a bed of 14 m and a brook of 4 m flow from the north to the south.
- The bridge is 18 m long and has one pier and two railings of 9 posts each. The road is 2.8 m above the water.
- The culvert is 6 m wide. Measured from the water, the culvert's road is 1.5 m high and the culvert's roof is 0.8 m high.
- **Outputs:** `tile`, `water`, `culvert`, `bridge` (an assembly) and `crossings` (the table of gaps).
- You can try these changes. The `number` of node 72 sets the free height, and `room` of node 45 has to grow by the same amount. The `points` of node 13 define the line of the brook, and the `points` of node 14 define the line of the road.

## The inputs of `corridor.culvert`

| Input | Default | What it does |
|---|---|---|
| `corridor` | | From `corridor.fit` |
| `gaps` | | A table with the column `key`. Each row makes a culvert in the gap with this key. Gaps without a row stay open |
| `roofs` | | The height of each roof in metres, above 0 of the ground's heights and not above the water |
| `wall_height` | 0.3 | How much higher than the roof the slope is where it meets the head wall, 0.05 m to 10 m. A larger number moves the walls closer to the road |
| `most_width` | 12 | A culvert that is wider is refused, 0.5 m to 1000 m |
| `material` | `concrete` | Of the roof and the head walls. Lanes and slopes have those of the road |

- **Classes of faces:** `top` for the lanes, `slope`, `head wall`, `roof`, and `end` for the two faces inside the dam.
- **Each culvert is a space of its own,** called `solid`. Its `number` is the place of the gap along the road, from 0.
- **An empty table** gives an empty shape. `body.finish` accepts that.
- **Ids stay** when a gap moves, when another culvert is added and when the rows have another order.

## The head walls

- The head wall has a level, straight top, which is 10 cm higher than the highest point of the slope behind the wall. The wall is 30 cm thick, or down to 10 cm where there is no room.
- **A little turned from the road.** The wall follows the slope's own direction there, usually by about 2 degrees. In tight bends it was up to 20 degrees.
- **Higher above the slope on uneven ground.** The slope's height changes along the wall, but the wall's top doesn't. Up to 12 m of width the largest distance was 0.55 m, and usually it is about 0.2 m.
- **Outside of the lanes,** by at least 5 cm.

## What is refused

| Message | What to do |
|---|---|
| `` the culvert "river" is 15.25 m wide, and `most_width` allows 12 m. Use a bridge there, or lead the river under the road at a right angle, where it needs less room `` | As it says. A lower dam helps too, and so does a narrower bed. Or allow more, and look at the result |
| `the culvert "river": the road is too low for a roof at 102.37 m. It has to be 2.88 m higher at 201.75 m along the road` | Give `water.crossings` more `room`, or make the free height or `wall_height` smaller |
| The same, with `or the head wall on its left side has no room beside the lanes` | A higher road helps here too, as its slopes are longer. So does a wider bend |
| `the road bends too much for a straight head wall on its left side at 136.16 m` | Make the bend wider or the culvert narrower |
| `the corridor has no gap "brook"; it has "river"` | Correct the name. The keys come from the table that `corridor.fit` got |
| `row 1 (id …) is another culvert in the gap "river"` | Leave out one of the rows |
| `row 0 (id …) has a roof that isn't within 8192 m of the height 0` | Correct the height |
| `the height of the head walls is 0.01 m, and only 0.05 to 10 m are possible` | The same for `most_width` |

## Limits

- **Many crossings are too wide.** A culvert goes square through the road and is as wide as the water from foot to foot of the dam. Of 2,200 random roads, whose rivers often cross at a slant or wind, 59% were refused for more than 12 m. A straight river at a right angle needs its own width plus about 1 m.
- **Ground can come through a slope.** The ground beside the river stays in the tunnel, and it can be higher than a low slope. Up to 12 m of width this happened in 14 of 1,181 culverts, by at most 16 cm. In wider ones it was up to 2.3 m. It never came through the lanes.
- **Very wide culverts can fail.** Without the limit, 4 of 2,200 roads had head walls that crossed a slope. `body.finish` finds that only with `check: full`. With 12 m it never happened.
- The tunnel has a rectangular cross-section and a flat roof. There are no pipes, and no wing walls beside the head walls.
- At the joint between the culvert and the dam, the drawn slopes differ by up to 3 mm and the drawn lanes differ by up to 1 mm.

## What isn't checked

- **Whether the roof is above the water.** The op doesn't know the water. Add the free height to `level`, as above.
- The op doesn't check whether a deck is in the same gap. See `gap` above.
- **Whether the dam would hold,** or the tunnel is large enough for a flood.

## For code

- **`gen/road/bridge/culvert_op.cc`** makes the shape, and `head_wall.h` finds where the walls stand. `bridge_gaps.h` has what it shares with bridges.
- **Cost:** about 1 ms for a culvert, and 7 ms for `body.finish` with the full check. The slowest were 9 ms and 51 ms.
- **Tests:** `test_road_culvert` in `ut_tests_road`, and `test_proc_bridge_and_culvert` in `ut_tests_proof`, which runs the example.
