# The new ops

Part of [plan 9](../2026-12-28-small-site.md), draft 1. **[run]** means that a throwaway prototype does this. The others are design.

- All ops are exact: they use sums, products, quotients, roots, whole numbers and litestl's `detmath`.
- No op here replaces or changes an existing one.
- Every op that makes rows gives draw keys (the values that decide random choices). They come from a name or from the keys of the input's rows, and never from an id.

| Op | Used in the site by |
|---|---|
| a group with a `row` input, `row.number`, `row.whole`, `row.text`, `row.seed` | Buildings |
| `place.points`, `place_point.add` | Buildings, gate posts, mast, lamps |
| `place.joint` | Gate leaves, pan unit, camera |
| `assembly.place` | Lamps |
| `terrain.level` | Ground under the buildings and the entrance |
| `terrain.level_along` | Bed of the drive, and the ground beside the road |
| `ground.drape` | Fence, drive |

## A group that runs once for each row

This is `group.map` of the older documents. It isn't an op but a rule for groups.

**The rule**
- There is a new value type, `row`: one row of a table, with all its columns.
- A definition can have one input of the type `row`. If a table (`coll`) is linked to it, the group runs once for each row. [run]
- The other inputs are the same for all rows. They are evaluated once.
- An output gives a `column` with one value for each row of the table. The column has the table's ids, so `attr.set` puts it back into the table. [run]
- If a `row` is linked to a `row` input, the group runs once, as any group does. So a group can pass its row to an inner group.

**Which outputs are possible**

| Type of the output | From a group that runs for each row |
|---|---|
| `proto`, `float`, `int`, `bool`, `string`, `vec3`, `frame` | A column [run for `proto`] |
| `body`, `shape`, `coll`, `assembly` and all others | An error before the run, when something is linked to the output [run]. A body is made into a prototype inside the group |

**Ids, keys, cache**
- **No id leaves a row's run.** Only cells come out, and the ids inside a prototype stay as they are in every group. So no rule is needed for how a row's id takes the place of a group's node, which plan 3 left open.
- **A row's hash** is made from its draw key and all its cells, but not from its id or from cells of the type `ref`. So:
  - an unchanged row finds all its results after another row changed [run];
  - when only a building's place changes, its `row.*` ops run again and give the same numbers, so everything after them is found [run].
- `row.*` can't read a `ref` or a frame. An error says so.
- **No rows** give an empty column of the right type [run].

**Errors**
- An error inside names the row by its place and its key [run]:
  `d1/101 (instance 20/121/101, for row 4): profile.make: the side from "a" to "b" is 0 m long, which is less than 1 cm`. With a column `key` it also says `(key "store")`.
- **Refused before the run:** two `row` inputs, a `row` input or output of the root, a `row` output of any group, and feedback inside such a group. The path of a feedback value has only node ids, so two rows would share one state.
- **Refused in the run:** more than 65,536 runs in one map.

**In the text** nothing is new: the group's interface says `in 1 row "row"`, and the caller says `1 = 27 items`. The checker and the evaluator recognise the case by the two types.

**In a document**
- coredcc refuses a link between sockets of different types unless a conversion is registered. The kit registers `coll` to `row`, and each type of the table above to `column`. `SocketTypeRegistry::addConversion` exists for this [read].
- The conversions are never called, because the bridge reads only the definitions [read]. They return an error if someone does.
- **The price:** the editor then also lets a user link a number to a column where no such group is involved. The checker refuses it, with a message that names both.

**Other designs**

| Design | Why not |
|---|---|
| **A group with a `row` input** (chosen) | |
| An op `group.map` with a definition as a parameter | The text has no parameter for a definition, and coredcc has none either. Both would need new grammar |
| The rows' tables merged into one | Needs the rule for ids, a rule for equal draw keys, and tables with equal columns. The site doesn't need it. It can be added later for outputs of the type `coll`, which are errors now |
| coredcc's `graph.foreach` | It can't be used in this kind of graph [read] |
| Three group nodes, one for each building | Works today. A fourth building needs another node, and a list of buildings can't be an input |

## Reading a row

| Op | Inputs → outputs | What it does |
|---|---|---|
| `row.number` | row; name → value (float) | A number of the row. Accepts whole numbers |
| `row.whole` | row; name → value (int) | A whole number |
| `row.text` | row; name → value (string) | A text |
| `row.seed` | row, seed; name → seed (int) | A seed made from the row's draw key, the given seed and a name |

- The name is a structural parameter, as in `attr.get`. If the column is missing, the error lists those that there are.
- **`row.seed` does what `seed.derive` was meant for** (PD-002): each building gets its own windows, and the site has one seed. Two buildings with the same key in two tables get the same seed if the seed they are given is the same.
- Without `row.seed`, 30 equal rows give one and the same prototype [run]. With it they give 30.
- `row.whole` and `row.text` aren't in the site's graph yet: the storeys go through `row.number`, and all walls are of brick. Stage 1 decides whether to use or drop them.

## `place.points`

`place.points(before; points) → items`. A list of places that a user types, as a table.

- An entry of the list type `place_point` has `key`, `x`, `y` and `direction` in degrees, counter-clockwise from x. `place_point.add` makes entries in a group.
- The table has the columns `key` and `frame`. Heights are 0, and `place.offset` adds them.
- Ids and draw keys come from the keys. An entry without a key takes its place in the list, with the warning that exists for this.
- **Why it is needed:** no op makes a table with frames from a list. The way around it is `waypoint` lists, `curve.stations` and columns, which gives a direction along the line only.

## `place.joint`

`place.joint(items, parents, connector, parent_connector, offset, value, values, least, most; kind) → items`

- Places each part on a connector of its parent as `place.mate` does, and turns or shifts it by the joint's value. [run]
- **`kind`:** `revolute` turns about the connector's z axis, in degrees. `slider` shifts along it, in metres. The site turns everything and slides nothing. The slider is here because PD-009 names both types and it adds one line. Not tried yet.
- **`value`** is for all rows. **`values`**, a column, has one for each row and wins. The gate gives +60 to the left leaf and −60 to the right one.
- **`offset`** is the fixed gap along z, as in `place.mate`. For a slider the two add up.
- **`least`, `most`:** a value outside is an error that names the row, the value and the limits [run]. It isn't cut off at the limit.
- **It writes** the columns of `place.mate` and `mate`, `mate_value`, `mate_min`, `mate_max`, as [planned](../2026-12-24-placement-record/record.md#room-for-joints-plan-9).
- It keeps ids and draw keys. The bodies aren't touched, so another value runs 7 ops of 574 and makes no body [run].

**Why a new op,** although PD-009 speaks of one op with several types: `place.mate` is in the kept texts and can't get inputs (PD-017). PD-028 says that a new feature then gets an op with a name of its own.

**What changes in existing code**
- `read_placements` learns the four columns as a group: all or none. Before, they were refused, so no graph that runs today changes.
- `place.mate` and `place.at` take them out, as they do with the other columns of an attachment.
- `read_assembly` includes the joint when it compares two connectors, checks the limits, and reports loops ([below](#loops)).

### Loops

- **What it is:** gate on post, post on wall, wall on gate. Each part has one parent, so a loop is a chain of parents that comes back.
- **It is hard to make one:** `place.mate` and `place.joint` need the parents' finished table and refuse a parent among their own items. It takes two tables and columns that were put together by hand, or a table from a host. Today nobody notices such a loop.
- `read_assembly` follows the parents and reports a loop with the names of its parts. Each part is visited once, so the time grows only with the number of parts.
- **A closed mechanism,** such as a four-bar linkage, needs two parents for one part. The record can't say that, and nothing here solves it.

## `assembly.place`

`assembly.place(parts, frames) → parts`. Copies a finished assembly to each frame. All parts of all copies are written out. [run]

- **Tables** keep their names. Each has its rows once for each frame.
- **Id** of a part: made from the id of the frame's row and the part's own id. **Draw key:** from both keys.
- **Refs** to rows of the same assembly are changed to the rows of the same copy. Others stay.
- **A column `copy_of`** has a ref to the frame's row.
- **Prototypes are shared.** 300 lamps have 600 instances and two bodies, and need 0.6 ms [run].
- **Refused:** frames with a `scale`, because lengths such as `mate_offset` stay in metres (decision 6a of plan 8), and a result with too many rows.
- **Mirrored copies** work if the frames have a column `mirrored`: the parts' frames are mirrored and their flags turned round. Not checked for joints.

**What plan 9 had to settle** ([list](../2026-12-24-placement-record/prototypes.md#assemblies-as-parts-plan-9))

| Topic | Answer |
|---|---|
| Content | The type `assembly` holds several tables, and the op copies all of them. A prototype still holds one body |
| Naming an element | As now: one id for the part, one for the face. The part's id contains the copy's. `copy_of` leads back to the copy |
| Joints | The rows are written out, so each copy has its own columns. All copies start with the value of the original. [Question 2](../2026-12-28-small-site.md#for-the-owner) |
| Connectors | None is offered for the whole. A finished assembly stands on frames, and not on a connector |
| Connectors on moving parts | Written-out rows are ordinary placements. `place.connectors` finds the connector where the part stands. The camera on the pan unit works like this [run] |
| Reading a file | Nothing is nested, so no limit is needed |
| Counting and drawing | Instances written out. Hosts and coredcc need no change |

**The other design,** a prototype that holds an assembly, saves rows when a large assembly is copied very often. It needs a path of ids, a nesting limit, joint values beside the rows, and changes in drawing, picking, cutting, `read_assembly`, `body.realize` and coredcc's list of instances. With 600 rows for 300 lamps there is nothing to save.

## `terrain.level`

`terrain.level(terrain, places, widths, depths, slope) → terrain, deepest_cut, highest_fill`

- Makes the ground level under rectangles. Each stands on the frame of a row, with `widths` along its x and `depths` along its y. The frame's height is the height of the level place.
- **Exactly level inside.** The surface between samples is a smooth curve through four samples in each direction, so a sample reaches two cells far. Every sample that can touch the rectangle gets its height. Measured over 201 × 201 points under each of three buildings: no difference at all [run].
- **Outside,** a sample may lie at most `slope` × distance above or below the level place. Ground that is nearer stays as it is.
- **Between samples the slope can be a little steeper,** because the curve overshoots. By how much isn't measured.
- **The order of the rows doesn't matter.** If two places are so near that no ground fits between them with this slope, the error names both. The prototype does that [run]. The real op also says which slope would do.
- `deepest_cut` and `highest_fill` are in metres, as in `corridor.fit`.
- **Cost:** 3.6 ms for 121 × 121 samples. Then the ground's body and the road are made again, about 120 ms.
- A road has to be fitted to the terrain that comes out, since curved ground can't be cut (PD-035).

## `terrain.level_along`

`terrain.level_along(terrain, curve, width, slope, above) → terrain, deepest_cut, highest_fill`

- The same along a line: at each place of the curve the ground is level across, at the curve's height minus `above`, and `width` wide.
- **Used twice:** below the drive, which would otherwise be half buried where the ground falls to one side (seen in the first picture [run]), and along the road's line, so that the drive ends at the road's height.
- If a line has two places near a sample, the nearest counts.
- **It changes a level place that it crosses.** The entrance has differences of 2.5 mm where the drive begins [run]. Under the guard's hut, 2.5 m beside it, there are none. The guide says that a building shouldn't stand on the bed.
- Its inputs are single numbers because each line has one width.

## `ground.drape`

`ground.drape(terrain, curve, step, above) → curve`

- Lays a line of straight pieces on the ground: it keeps the corners and adds points at most `step` apart, each `above` the ground.
- An added point is named after its corner, such as `nw~3`, so parts of the fence keep their ids when another side gets longer.
- **Why not `ground.follow`:** that op gives one smooth line that crosses the tile once. A fence has corners and stays inside, and `sweep` refuses lines with bends.
- **Refused:** lines with arcs, and points outside the tile.

## Put off

| What | Why |
|---|---|
| `merge` | One table of places, filtered twice, serves both the buildings and the level places. `assembly.add` holds the rest. So the question about equal draw keys stays open |
| `array.linear`, `array.radial` | Nothing in the site stands in a row or circle that `curve.stations` or a list doesn't give. Both are groups of existing ops |
| Profile inset | The building takes its wall thickness as a number. The full inset is plan 10 |
| Tables from groups that run for each row | See [above](#a-group-that-runs-once-for-each-row) |
| Copies of an assembly with a pose of their own | [Question 2](../2026-12-28-small-site.md#for-the-owner) |
| A table out of an assembly | Needed to attach something to a copied lamp. The site attaches first and copies afterwards |
| Exact rectangles in `query.distance` | Plants keep a distance from the middle of a building. 15 m covers the largest half diagonal of 11.7 m |
| Other mates (cylindrical, ball), relations such as gears, a solver for loops | Not in G5 |
| Junctions, a road that ends inside a tile | [Question 1](../2026-12-28-small-site.md#for-the-owner) |
