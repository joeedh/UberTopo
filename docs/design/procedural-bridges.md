# Bridges

- **Status:** built by stage 3 of the [bridges plan](../plans/2026-12-31-bridges.md) ([outcome](../plans/2026-12-31-bridges/stage-3-deck.md)). The permanent tests were compiled but not run yet. The numbers here come from throwaway programs.
- **For** people who build graphs. For a brook, a [culvert](procedural-culverts.md) in the road's dam may be enough. What stands under a bridge is explained in [gaps in a road](procedural-road-gaps.md): how a road stops at one bank and goes on at the other.

The bridge is a plain beam bridge: a flat slab with raised edges, on upright piers, with railings.

| Op | What it makes |
|---|---|
| `corridor.deck` | A slab for each gap, as a `shape`. The road's lanes go on over its top |
| `corridor.supports` | A table with a row for each pier: where it stands, how high and how wide it is |
| `corridor.edge` | A line along one side of a deck, for a railing |

Piers and railings themselves are made from other ops, so you decide how they look.

## A complete example

A road crosses a river in a bend, on a bridge with two piers and two railings. A program ran this graph with exactly these ops, links and numbers.

- **How to read it:** `name = op(input: value)`. A value without quotes can be the name of another node. `pier.corner` is the output `corner` of the group `pier`. Inputs and parameters that aren't named have their defaults.
- **Four nodes come from other guides:** `dug` is the ground with the river's bed, and `water` the water in it ([lakes and rivers](procedural-water.md)). `line` is the road's line on the ground from before the river was dug, and `lanes` are its lanes ([ground and roads](procedural-terrain.md)).

### The road and the deck

```text
gaps     = water.crossings(terrain: dug, water: water, curve: line, lanes: lanes, room: 2.8)
heights  = attr.get(items: gaps, name: "height")
raised   = curve.raise(curve: line, spans: gaps, heights: heights)
corridor = corridor.fit(terrain: dug, curve: raised, lanes: lanes, gaps: gaps)
ground   = terrain.body(terrain: dug, material: "grass")
road     = corridor.place(ground: ground, corridor: corridor, check: full)

slab     = corridor.deck(corridor: corridor)
deck     = body.finish(shape: slab, inside: solid, check: full)
```

- The value `room` is the free space under the deck plus the thickness of the deck. In this example the free space is 2 m and the thickness is 0.8 m. If you make the deck thicker, make `room` larger too, as nothing does it for you.

### The piers

```text
stand  = corridor.supports(corridor: corridor, terrain: dug, most_span: 14)
pier   = group pier(row: each of stand)
shift  = column.frame(at: pier.corner)
moved  = place.turn(items: stand, each: shift)
with   = attr.set(items: moved, values: pier.prototype, name: "prototype")
piers  = place.at(frames: with)

group pier(row) gives prototype, corner
  height    = row.number(row: row, name: "height")
  width     = row.number(row: row, name: "width")
  outline   = profile.rect(width: 1, depth: width)
  one       = series(first: 0, count: 1)
  zero      = attr.get(items: one, name: "number")
  heights   = column.math(a: zero, number: height, op: add)
  storeys   = attr.set(items: one, values: heights, name: "height")
  box       = extrude(profile: outline, storeys: storeys)
  body      = body.finish(shape: box, inside: solid)
  prototype = proto.make.body(content: body)
  half      = math.mul(a: width, b: -0.5)
  corner    = vec.make3(x: -0.5, y: half, z: 0)
```

- **The group runs once for each pier,** so each has its own height and width.
- A box begins at a corner, but the frame of a pier is in the middle of the pier. The output `corner` therefore moves the box.
- In `outline`, the 1 m gives the length of a pier along the road. Use the same number as `pier_length` of `corridor.supports`, and half of it in `corner`.
- **The box has no material.** Set one with `shape.faces`, `attr.set` and `shape.set_faces` before `body.finish`, as for [buildings](procedural-buildings.md).

### The railings

```text
left_rail    = group railing_left(row: each of gaps, corridor: corridor)
left_at      = attr.set(items: gaps, values: left_rail.origin, name: "frame")
left_with    = attr.set(items: left_at, values: left_rail.prototype, name: "prototype")
left_railing = place.at(frames: left_with)

group railing_left(row, corridor) gives prototype, origin
  key       = row.text(row: row, name: "key")
  top       = corridor.edge(corridor: corridor, gap: key, height: 1.3, side: left)
  low       = corridor.edge(corridor: corridor, gap: key, height: 0.3, side: left)
  section   = section.make(corners: [a -0.04 0, b 0.04 0, c 0.04 0.08, d -0.04 0.08])
  bar       = sweep(section: section, curve: top, material: "steel")
  bar_body  = body.finish(shape: bar, inside: solid)
  bar_part  = proto.make.body(content: bar_body)
  origin    = frame.make(at: (0, 0, 0))
  bar_there = place.set(prototype: bar_part, frame: origin, mirrored: false, key: 0)
  places    = curve.stations(curve: low, spacing: 2, anchor: 0.25)
  post_side = section.make(closed: false, corners: [a 0 0, b 0.03 0, c 0.03 1, d 0 1])
  post      = revolve(section: post_side, segments: 8, material: "steel")
  post_body = body.finish(shape: post, inside: solid)
  post_part = proto.make.body(content: post_body)
  posts     = place.at(frames: places, prototype: post_part)
  parts     = assembly.add(name: "bar", items: bar_there)
  all       = assembly.add(before: parts, name: "posts", items: posts)
  joined    = body.realize(parts: all)
  prototype = proto.make.body(content: joined)
```

- To cover the right side, add a second group. The second group differs only in having `side: right` in both `corridor.edge` nodes. Because `side` is a parameter, no link can set `side`.
- The value 0.3 is the height of the raised edges. The posts stand on the raised edges, and the bar is 1 m higher than the edges.
- **The group joins the bar and the posts into one body,** because a group that runs for each row can't give a table of parts. This is the slowest step: 100 to 150 ms for a railing of 100 m.
- **For one bridge whose name you know,** leave out `row` and `key`, and write the name into `gap`. The group is then an ordinary one, and can give `all` as an assembly. Then all posts share one prototype and nothing is joined. The example [`bridge_and_culvert`](procedural-culverts.md#the-example-bridge_and_culvert) does it. There `corridor.edge` is outside of the group, so one group does for both sides.

## The inputs

### `corridor.deck`

| Input | Default | What it does |
|---|---|---|
| `corridor` | | From `corridor.fit` |
| `thickness` | 0.8 | From the lanes down to the underside, 0.1 m to 10 m. It is the same everywhere |
| `edge_width` | 0.4 | Width of the raised edges, 0.05 m to 10 m. They stand outside of the lanes, so the lanes keep their width |
| `edge_height` | 0.3 | How far they stand above the edge of the lanes, 0.02 m to 10 m |
| `material` | `concrete` | Of everything but the lanes, which have their own |
| `gap` | empty | The key of one gap. Without it, every gap gets a deck, also one for a culvert |

- **Classes of faces:** `top` for the lanes, `edge` for the inner side and the top of a raised edge, `side`, `bottom`, and `end` for the two faces inside the abutments.
- **Each deck is a space of its own,** called `solid`. Its `number` is the place of the gap along the road, from 0.
- **It follows the road** to about 5 mm. A straight deck has pieces of up to 20 m, and one in a bend shorter ones.
- **It goes 5 cm into both abutments,** and its lanes are 2 cm lower there, so no slit can be seen.
- **Without gaps** the shape is empty. `body.finish` accepts that.

### `corridor.supports`

| Input | Default | What it does |
|---|---|---|
| `corridor` | | From `corridor.fit` |
| `terrain` | | The one that `corridor.fit` got |
| `most_span` | 20 | The largest distance from pier to pier, 1 m to 1000 m. A gap is divided into equal parts, and one that isn't longer than this has no pier |
| `thickness` | 0.8 | That of the deck |
| `pier_length` | 1 | Of a pier along the road, 0.05 m to 20 m |
| `below` | 0.3 | How far a foot goes below the lowest ground under the pier, 0 m to 100 m |
| `gap` | empty | As for the deck |

| Column of `items` | What |
|---|---|
| `frame` | The middle of the foot. x is along the road, y to the left, and z is up |
| `height` | From the foot to the top, which is inside the slab |
| `width` | Across the road: that of the lanes |
| `key`, `gap`, `number` | `river/1`, `river` and 1. The number counts the piers of a gap from 1 |
| `distance` | In metres along the road's line |

- **Rows keep their ids** when a gap moves or another one is added.
- The op puts no pier where less than 10 cm separates the deck from the ground. The other piers keep their numbers.
- **A pier gets narrower** than the lanes where the slab is so steep across that a level top wouldn't fit into it. On a wide road with crossfall it was 65% of the width.

### `corridor.edge`

| Input | Default | What it does |
|---|---|---|
| `corridor` | | From `corridor.fit` |
| `gap` | | The key of the gap |
| `beside` | 0.2 | How far outside the edge of the lanes, −10 m to 10 m. A negative number is over the lanes. With the default the line is in the middle of a raised edge of 0.4 m |
| `height` | 0.3 | Above the edge of the lanes, −10 m to 10 m. With the default it is on top of the raised edge |
| `side` | | `left` or `right`, as seen along the road |

- The line consists of straight pieces that begin and end where the pieces of the deck do. So the line stays on the deck in bends, and where a lane changes its width.
- The line goes from one abutment to the other. The line leaves out the 5 cm of the deck inside each abutment.

## What is refused

| Message | What to do |
|---|---|
| `the corridor has no gap "sea"; it has "river", "path"` | Correct the name. The keys come from the table that `corridor.fit` got |
| `the name of the gap is empty` | `corridor.edge` makes one line, so it needs a name |
| `in the gap "river", the outside of the raised edge on the left side is 15.5 m from the road's line, but at 136 m the road has a bend to that side with a radius of only 14 m` | The edge would fold there. Make it or the lanes narrower, or the bend wider |
| `the pier "river/1": the road is so steep there that the top of a pier doesn't fit into a deck with a thickness of 0.1 m` | Make the pier shorter along the road, or the deck thicker |
| `… is another one than corridor.fit got` | Link the same `terrain` to both |
| `the thickness is 0.05 m, and only 0.1 to 10 m are possible` | The same for the other numbers |

## What isn't checked

- **Whether the deck is high enough above the water.** `water.crossings` sees to that, if its `room` fits the thickness of the deck. In a table of gaps that you made yourself, nothing does.
- **Whether both ops got the same `thickness`.** With a larger one in `corridor.supports` the piers can end below the deck.
- **Whether the deck touches the ground.** Near the abutments its underside can be inside the bank, as an abutment can be only 30 cm high there. That can't be seen.
- **Whether a bridge would hold.**

## For code

- All of the bridge code is in `gen/road/bridge/`. `bridge_gaps.h` finds the gaps, says where a deck is cut (`deck_cuts()`), and refuses what folds in a bend. `deck_op.cc`, `supports_op.cc` and `edge_op.cc` are the ops. `culvert_op.cc` and `head_wall.*` are for [culverts](procedural-culverts.md).
- Any op that follows a deck has to use `deck_cuts()` too, so that the op gets the same straight pieces as the deck.
- **Tests:** `test_road_bridge` in `ut_tests_road`, and `test_proc_bridge_and_culvert` in `ut_tests_proof`, which runs an example with a bridge.
