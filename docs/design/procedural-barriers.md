# Fences, walls and power lines from a procedural graph

Status: **built** by [plan 6](../plans/2026-12-24-barriers-and-power-lines-outcome.md), merged on 2026-12-25 ([UberTopo#18](https://github.com/joeedh/UberTopo/pull/18)). For people who build graphs, or write a host for them.

- [A power line](#a-power-line), [a fence](#a-fence), [a noise wall](#a-noise-wall) and [a crash barrier](#a-crash-barrier) along a road have the order of the nodes. [Join or place?](#join-or-place) says when parts should become one body. [What can go wrong](#what-can-go-wrong) lists what to look out for when users can change the inputs.
- [ops.md](../plans/2026-12-24-barriers-and-power-lines/ops.md) has every op with its inputs, outputs, ids and errors. [procedural-placements.md](procedural-placements.md) explains frames, prototypes and connectors, and [procedural-buildings.md](procedural-buildings.md) shapes and bodies.
- The folder `source/ubertopo/tests/data/proc/` has four complete examples:
  - `power_line.graph.txt`: poles, cross-arms, insulators and wires, all as placed parts
  - `joined_pole.graph.txt`: the same line with poles that are one body each
  - `barriers.graph.txt`: a closed fence with posts, a noise wall with a coping, and one body of both
  - `road_barrier.graph.txt`: a road on uneven ground, with a crash barrier and its posts through a bend
- `tests/dcc/proc_barriers_proof.h` makes the first three node by node, which is easier to read than the texts, and `tests/support/proc_road_barrier.h` makes the last one.

## Paths and stations

- **`curve.polyline`** makes a path from a list of points with keys. Runs between points are straight.
- **`curve.stations`** puts rows along the path. Each has a `frame` with x along the path and z up, and in `next` the station after it. There are two ways to spread them:

| `spread` | Where stations stand | Use it for | What changes if a corner moves |
|---|---|---|---|
| `even` | At each corner, and evenly between two corners. No gap is longer than `spacing` | Poles, posts | Only the stations of the two runs beside it |
| `exact` | At equal distances from the start. Corners get none of their own | Signs, marks, anything with a fixed distance | Everything after the corner |

- **A path can't be an input of a run.** Its list of points is a value of the node `curve.polyline`. A host can change this list, and the graph stays the same.
- **Distances are measured on the map.** On a slope, two poles are further apart than `spacing`.
- **Ids stay the same if points keep their keys.** With `even`, a station is named by the corner before it and its number in the run. A new corner in the middle of a run gives new ids to the stations after it, up to the next corner.

## A power line

| Step | Nodes | What they do |
|---|---|---|
| 1. Stations | `curve.polyline`, `curve.stations` with `even` | The places of the poles |
| 2. Pole | `section.make` with `closed` off, `revolve`, `body.finish` with `inside` = `solid`, `proto.make.body` | The outline of one side of the pole, from the axis at the foot to the axis at the top, is turned around z. The prototype has a connector for the arm and one for the earth wire |
| 3. Cross-arm | `profile.make`, `extrude`, `shape.mirror`, `body.finish`, `proto.make.body` | One half of the arm with a side at x = 0, and its mirror image. It has a connector for the pole and one for each insulator |
| 4. Insulator | As for the pole | A connector for its foot, and one for the wire |
| 5. Ground | `place.offset` with a column of heights, such as [`ground.height`](procedural-terrain.md#standing-on-the-ground) gives | Lifts the stations to the ground |
| 6. Poles | `place.at`, then a column `material` | A pole on each station |
| 7. Arms | `place.connectors` of the poles, `place.at`, `place.mate` | An arm on each connector, turned so that both connectors meet |
| 8. Insulators | `place.connectors` of the arms, `filter` by `connector_kind`, `place.at`, `place.mate` | One on each place for an insulator |
| 9. Pairs for the wires | `place.connectors` of the insulators, `column.has_ref` of `next`, `filter`, `attr.join` with `by` = `next` and `prefix` = `to_` | For each wire a row with `frame` and `to_frame`. The last pole of an open path starts no wire |
| 10. Wires | `wire.span` | A hanging wire for each row, as an instance |

- The group takes the stations and the heights as inputs. A column of heights fits only the rows that the column was made for. If the group made the stations itself, no height from outside would fit those stations. So the spacing isn't an input of the group either.
- **Masts that are copies of a finished assembly,** each with its own pose, or two kinds of mast in one line: find the pairs with `attr.join_equal` in place of step 9 ([how](procedural-assembly-copies.md#wires-between-copies)).
- **Give each kind of wire its own `wire.span`,** for example the earth wire. One node has one sag, one radius and one material.
- **`sag` and `of_span`:** with `of_span` = 0 every wire hangs down by `sag`. Otherwise `sag` is right for a span of that length, and longer spans hang lower.
- **On level ground equal spans share one wire.** At a corner the arms are turned, so the outer wire is longer than the inner one and they don't share. On uneven ground nearly every span has a wire of its own, which costs time ([below](#time)).

## A fence

| Step | Nodes | What they do |
|---|---|---|
| 1. Sheet | `section.make` with `closed` off and two corners, one above the other; `sweep` | A sheet along the path. Start it 5 cm above the ground, for example |
| 2. Body | `body.finish` | `inside` doesn't matter, since a sheet encloses nothing |
| 3. Porosity | `shape.faces` of the shape, `attr.set`, `body.set_columns` with the list of names `porosity` | Writes the numbers to the body. The table of the shape's faces fits the body, because both have the same ids |
| 4. Placing | `proto.make.body`, `place.set` with the frame of the origin | One instance |
| 5. Posts | `curve.stations` with `even` on the same path, `place.at` with a turned post | A post at each corner and between them |

- A closed path gives a fence that goes all around. Every post then has a `next`.
- Each sheet has a front and a back, and the front is on the left of the path. For a yard whose points run counter-clockwise, that is the inside. A renderer that draws only fronts shows nothing from the other side.

## A noise wall

| Step | Nodes | What they do |
|---|---|---|
| 1. Section | `section.make` with `closed` on | The outline of the wall as seen along the path: x to the left, y up. Each corner has a class, which goes to the side that starts there, for example `wall` or `coping` |
| 2. Wall | `sweep` | A solid along the path, with mitred corners. Its top follows the slope |
| 3. Materials | `shape.faces`, `column.is`, `select`, `attr.set`, `shape.set_faces` | A material for each class, as for a building |
| 4. Finish and place | `body.finish` with `inside` = `solid`, `proto.make.body`, `place.set` | One instance |

- **Another section by a flag:** `switch.section` chooses between two sections, such as with and without a coping. `switch.curve` does it for paths.
- **Openings:** `face.openings` works on the upright sides of a swept solid.
- **The caps** at the ends of an open path always have the class `cap`.

## A crash barrier

It follows the line of a road through bends and over hills. `sweep` takes only straight runs without a height profile. `curve.chords` makes such a path out of the road's line.

| Step | Nodes | What they do |
|---|---|---|
| 1. Path | `curve.chords` on the road's own line, the one that `corridor.fit` gets. `from` and `to` are distances along it in metres. A negative `to` is measured from the end | A path of short straight pieces |
| 2. Beam | `section.make` with `closed` on | x is the distance to the left of the line, so a barrier on the right has negative numbers, such as -4.60 to -4.68. y is the height above the line |
| 3. Sweep | `sweep` with the section and the path from step 1, `body.finish` with `inside` = `solid`, `proto.make.body`, `place.set` | One instance |
| 4. Places of the posts | `curve.stations` **on the path from step 1** and not on the road's line, with `exact`, a `spacing` and an `anchor` | Posts at equal distances. `even` would put one at the end of each piece |
| 5. Posts | `place.turn` with a `frame.make` whose `at` is (0, distance to the left, height), then `place.at` | A post behind the beam |

- The parameter `deviation` (2 cm) is the largest distance allowed between the road's line and the pieces. The parameter `angle` (5 degrees) is the largest turn allowed between two pieces. The stricter one decides: `angle` in bends with a radius below 21 m, `deviation` in wider ones.
- **`to` = 0 means the end of the line,** and -4 means 4 m before the end. If your graph calculates `to` from the start, keep it above 0, or the barrier ends somewhere else.
- **A gap for a gate:** let the fence's line begin and end in the middle of the gate, and cut half of the opening from both ends: `from` = 4 and `to` = -4. The gate of the [site](procedural-sites.md#make-the-drive-and-the-gate-wider) works this way.
- **The line begins outside the tile.** So choose `from` and `to` so that the barrier stays inside.
- End the posts about 5 cm below the top of the beam, because a post close to a corner between two pieces isn't exactly at the beam. In tight bends that is up to 4 mm outside and 17 mm inside, and on a slope of 10% up to 4 cm in height. A smaller `angle` makes it less.
- **The last post can be missing.** The pieces are a few centimetres shorter than the arc. If the barrier is 160 m long along the road and the spacing is 2 m, no post stands at 160 m. Make `to` 1 m larger and set `anchor` to 0.5: then the beam reaches about 0.5 m beyond the first and the last post.
- **A curb** works in the same way. Let it reach at least 3 cm below the surface of the road, or a gap can show.
- **A handrail or a pipe** too: any path with bends or a profile will do, and any closed section.
- **Materials:** set them by the class of the section's sides. A material that is set on one piece moves along the bend when `angle` or `deviation` changes, since the pieces are counted from the start of the bend.
- **To make the pieces invisible,** average the normals. In forgedcc that is `forgedcc.shadeSmooth`. The outline still has its small corners.
- **A fence on uneven ground through a bend:** `curve.chords`, then `ground.drape`, which refuses bends too.
- **For `corridor.fit` keep the road's own line.** It refuses the path of pieces.

## Join or place?

**Place parts as instances if you can.** A host draws them directly, each kind is stored once, and nothing has to be calculated for the places where they touch.

Use `body.realize` to join the parts if a simulation needs one valid body, or if a later op has to change the whole.

- Join a single pole, and then place copies of that pole. Joining one pole takes about 70 ms. Placing 1,000 copies and adding their wires then takes another 80 ms on level ground. 100 poles that are joined in one call take 7 s.
- **How to join:**
  1. Put one pole at the origin with `place.set`, and attach its parts with `place.mate` as in a line.
  2. Add each table with `assembly.add`.
  3. Use `body.realize` and `proto.make.body`.
- The order of the parts changes the result: where two parts overlap, the part that comes first keeps its volume. A pole before its arm cuts the arm in two. With the arm first, the arm goes through the pole.
- **Set a material for every table.** Faces without one get that of the instance's column `material`.
- **Every part has to be solid:** `body.finish` makes empty bodies if `inside` doesn't say otherwise. Empty parts become rooms in the result.
- **The new body has no connectors.** Calculate their places in the graph from the sizes of the parts, as the group `joined_pole` does.
- **Wires can't be joined.** They stay instances, also between joined poles.
- **Fences:** a sheet that goes through posts or a wall loses the part inside them, whichever comes first. The porosity stays on the rest, and the faces of the other parts get 0.

## What a group should give

| Type | Is it cheap to give out of a group? |
|---|---|
| A prototype, or a table of instances | Yes. The ids inside a prototype stay as they are |
| `shape` | Yes, 0.13 ms for 811 faces. Only its tables get new ids. The body is finished outside then |
| `section`, `curve`, `assembly` | Yes, for the same reason |
| `body` | No. It gets new ids and is built again, 8 ms for 811 faces |

- **So give a fence or a wall as an instance:** `proto.make.body` and `place.set` in the group. A graph can still join it with other parts.
- **Give a pole as a prototype,** because the group outside decides where poles stand.
- If a group is used at another depth, the group makes its prototypes again. Make a prototype once and pass it on.

## What can go wrong

An error stops the run, and there is no result. A host whose users change the inputs should limit them, or show these messages. The test `test_proc_barriers_proof` prints most of them.

**Errors:**

| Input | What the message says | What to do |
|---|---|---|
| A spacing of 0 | `curve.stations: spacing is 0, but has to be at least 0.01 m` | Limit it |
| Two points with one key | `entries 1 and 2 have the key "b"`. The message doesn't name the op | Give each new point a key of its own |
| Two points that are closer than 1 cm on the map | `curve.polyline: the run from "b" to "c" is 0.005 m long in plan, which is less than 1 cm` | – |
| A path that turns back on itself | `curve.stations: the path turns by 180 degrees at the corner "b", so the station there has no direction` | Two paths |
| A sharp corner in a fence or a wall | `sweep: the path turns by 178.8 degrees at the corner "q", but 150 is the most` | A second point close to the corner |
| A fence or a wall that crosses itself or comes too close | `sweep: the run from "a" to "b" and the run from "c" to "d" meet, seen from above, or are less than 1 mm apart` | Two sweeps, also if one passes over the other |
| A road's line without `curve.chords` | `sweep: the path has a bend, "b", and only a path of straight runs can have a shape along it`, or `sweep: the path has a profile, …` | Put `curve.chords` before it |
| A barrier near the center of a tight bend, or a very short bend beside a much wider one | `sweep: the run from "b/1" to "b/2" is too short for the turns at its ends` | Move the barrier away from the center, or remove the tiny bend (in this message, `b` is the key of a road point) |
| `from` or `to` beyond the ends of the road | `curve.chords: to is 340, but the curve goes from 0 to 275.4 m` | Limit them |
| `from` behind `to` | `curve.chords: from is 50, but has to be at least 1 cm before the end, which is at 40 m` | Limit them |
| A sag of 0 | `wire.span: sag is 0, but has to be at least 0.001 m` | – |
| A sag larger than `of_span` | `wire.span: sag is 50 m, which is more than of_span, 40 m` | Limit it to `of_span` |
| A pole of height 0, or a wall with a negative height | `section.make: the side from "foot" to "edge" and the side from "edge" to "top" cross or touch` | Limit it. The messages name corners of the section, not the input |
| A radius below 1 cm | `section.make: the side from "foot" to "edge" is 0.001 m long, which is less than 1 cm` | – |
| A wall as thick as its coping is wide | `section.make: the side from "under_left" to "edge_left" is 0 m long, which is less than 1 cm` | The coping has to stick out by 1 cm, or use the section without a coping |
| An arm of width 0 | `profile.make: the side from "a" to "b" and the side from "d" to "a" cross or touch` | – |
| Fewer than 3 segments | `revolve: there are 2 segments, but it takes from 3 to 256` | – |
| A negative weight for a material | `random.pick: choice 1, "concrete", has the negative weight -1` | – |

**No error, but not what was meant:**
- **Parts without `inside` = `solid`** look right, but are hollow for a simulation. They are also slower to show: a program can draw detailed parts that are placed 8 times or more as copies of one mesh, but only solid ones.
- **Repeated parts with several spaces** aren't drawn as copies either, such as two solid blocks in one body. Make a prototype of each block.
- Parts don't adjust to each other's heights automatically. A fence follows the heights of its path's points, and not the ground between them.
- A wire can hang into the ground, because no check compares wires with the terrain.
- **With `of_span` the sag is kept** between 1 mm and the length of the span, without a message.
- **`is_last` is true for one station of a closed path too,** although it has a `next`. Use `column.has_ref` on `next` to find out where a wire or a span starts.
- **Two lines with the same seed and the same keys** get the same random materials. Give each a seed of its own.

## Time

Medians on one machine, for poles 40 m apart with a cross-arm, three insulators, three wires and an earth wire:

| 1,000 poles | Level ground | Uneven ground |
|---|---|---|
| First run | 156 ms | 509 ms |
| Another sag | 17 ms | 181 ms |
| One pole moved | 160 ms | 484 ms |

- On uneven ground the wires use most of the time and memory: each different wire costs about 0.17 ms and 33 KB.
- **One moved pole costs as much as a first run,** because each op works on its whole table. For a long line that is edited often, make several shorter ones.
