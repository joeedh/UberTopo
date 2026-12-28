# The new ops

Part of [plan 9](../2026-12-28-small-site.md), draft 2. The [outcome](../2026-12-28-small-site-outcome.md) says what is built and what differs. **[run]** means that a throwaway prototype does this, or that the [pressure test](pressure-test.md) did it. The others are design.

- All ops are exact: they use sums, products, quotients, roots, whole numbers and litestl's `detmath`.
- No op here replaces or changes an existing one.
- Every op that makes rows gives draw keys (the values that decide random choices). They come from a name or from the keys of the input's rows, and never from an id.

| Op | Used in the site by |
|---|---|
| a group with a `row` input, `row.number`, `row.seed` | Buildings |
| `place.points`, `place_point.add` | Buildings, gate posts, mast, lamps |
| `place.joint` | Gate leaves, pan unit, camera |
| `assembly.place` | Lamps |
| `terrain.level` | Ground under the buildings and the entrance |
| `terrain.level_along` | Bed of the drive, and the ground beside the road |
| `corridor.keep_clear` | An error if the road comes too close to a building or the entrance (added by stage 5b) |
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
  - rows in another order run only the ops that put the table together, and make no body [run];
  - when only a building's place changes, its `row.*` ops run again and give the same numbers, so everything after them is found [run].
- **Draw keys** don't depend on how deep the group is nested: the same at depth 1, 2 and 3, inside another group that runs for each row, and with a `switch` inside [run].
- `row.*` can't read a `ref` or a frame. An error says so.
- **No rows** give an empty column of the right type [run].
- **Size:** each different building takes about 4 ms and 0.36 MB once, and each unchanged one about 0.2 ms in every run [run].
  - The cache holds 512 MB, so about 1,400 different buildings. Beyond that, every change runs all of them again.
  - The guide says that a table should have at most about 1,000 rows. The only limits that stop a run are those that exist (steps, ops, bytes).

**Errors**
- An error inside names the row by its place and its key [run]:
  `d1/101 (instance 20/121/101, for row 4): profile.make: the side from "a" to "b" is 0 m long, which is less than 1 cm`. With a column `key` it also says `(key "store")`.
- **An op that fails after such a group** names the group node, and not a node inside the first row. With no rows there is no first row: the prototype crashes there.
- **Refused before the run:** two `row` inputs, a `row` input or output of the root, a `row` output of any group, and feedback inside such a group or in any group inside it. The path of a feedback value has only node ids, so two rows would share one state.

**In the text** nothing is new: the group's interface says `in 1 row "row"`, and the caller says `1 = 27 items`. The checker and the evaluator recognise the case by the two types.

**In a document**
- coredcc refuses a link between sockets of different types unless a conversion is registered. The kit registers `coll` to `row`, and each type of the table above to `column`. The whole site was built, edited, undone, redone, saved and loaded this way, and gives the same text again [run].
- The conversions are never called, because the bridge reads only the definitions [run]. They return an error if someone does.
- **The price:** the editor then also lets a user link a number to a column where no such group is involved. The checker refuses it, with a message that names both: `d1/118: input flags is a column and is linked to a bool` [run].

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
| `row.seed` | row, seed; name → seed (int) | A seed made from the row's draw key, the given seed and a name |

- The name is a structural parameter, as in `attr.get`. If the column is missing, the error lists those that there are.
- **`row.seed` does what `seed.derive` was meant for** (PD-002): each building gets its own windows, and the site has one seed. Two buildings with the same key in two tables get the same seed if the seed they are given is the same.
- Without `row.seed`, 30 equal rows give one and the same prototype [run]. With it they give 30.
- **Not built:** `row.whole` and `row.text`. The storeys go through `row.number`, and no op gives a column of texts by name, such as a wall material for each building. Both can be added later without a change to anything here.
- **Only rectangles:** a row has numbers and no list of corners, so all buildings from a table have the same kind of outline. Another outline needs another group. [Question 3](../2026-12-28-small-site.md#for-the-owner)

## `place.points`

`place.points(before; points) → items`. A list of places that a user types, as a table.

- An entry of the list type `place_point` has `key`, `x`, `y` and `direction` in degrees, counter-clockwise from x. `place_point.add` makes entries in a group.
- The table has the columns `key` and `frame`. Heights are 0, and `place.offset` adds them.
- Ids and draw keys come from the keys. Two entries with the same key are refused [run].
- An entry without a key takes its place in the list, for its id **and its draw key**, with the warning that exists for this. In the prototype, two such entries have the same draw key, so their buildings look the same.
- **Why it is needed:** no op makes a table with frames from a list. The way around it is `waypoint` lists, `curve.stations` and columns, which gives a direction along the line only.

## `place.joint`

`place.joint(items, parents, connector, parent_connector, offset, offsets, value, values, least, leasts, most, mosts, name, names; type) → items`

- Places each part on a connector of its parent as `place.mate` does, and turns or shifts it by the joint's value. [run]
- **`type`:** `revolute` turns about the connector's z axis, in degrees. `slider` shifts along it, in metres. The site turns everything and slides nothing. The slider is here because PD-009 names both types and it adds one line. It works, also on a tilted parent and in mirrored copies [run].
- **`value`** is for all rows. **`values`**, a column, has one for each row and wins. The gate gives +60 to the left leaf and −60 to the right one.
- **`offset`** is the fixed gap along z, as in `place.mate`. For a slider the two add up.
- **`offsets`, `leasts`, `mosts`** are columns with one number for each row, as `values` is, and win over the single number. All four take whole numbers or floats. `offsets` of `place.mate` still takes only floats. The op is in a kept text after this plan and can't get them later (PD-017). Without them, a table of doors in which each opens to another angle needs a node for each kind.
- **`least`, `most`:** a value outside is an error that names the row, the value and the limits [run]. It isn't cut off at the limit. The limit itself is allowed, and so are turns of more than 360 degrees if the limits allow them. A `least` above its `most` is an error of its own.
  - **The defaults are −180 and 180.**
  - A value beyond a limit by at most 1e-9 becomes the limit, because a calculated value can be rounded that far past it.
- **`name`,** or `names` for each row: what `assembly.place` calls the joint. It may be empty, and several joints can have one name.
- **It writes** the columns of `place.mate` and `mate`, `mate_value`, `mate_min`, `mate_max`, as [planned](../2026-12-24-placement-record/record.md#room-for-joints-plan-9), and `mate_name`.
- It keeps ids and draw keys. The bodies aren't touched, so another value runs 7 ops of 574 and makes no body [run].

**Why a new op,** although PD-009 speaks of one op with several types: `place.mate` is in the kept texts and can't get inputs (PD-017). PD-028 says that a new feature then gets an op with a name of its own.

**Built** in [stage 3](../2026-12-28-small-site-outcome/stage-3-joints.md). How to use it: [procedural-placements.md](../../design/procedural-placements.md#joints-parts-that-turn-or-slide).

**What changes in existing code**
- `read_placements` learns the five columns as a group: all or none, and only with `attached_to`. Before, they were refused, so no graph that runs today changes.
- `place.mate`, `place.at` and `wire.span` take them out, as they do with the other columns of an attachment. The message of `place.turn` names them. Stage 3 tests a part that was on a joint and is then fastened or placed anew.
- `read_assembly` includes the joint when it compares two connectors, checks the limits, and reports loops ([below](#loops)). A parent that is moved or turned after the part was attached is reported today already [run].

### Loops

- **What it is:** gate on post, post on wall, wall on gate. Each part has one parent, so a loop is a chain of parents that comes back.
- **It is hard to make one:** `place.mate` and `place.joint` need the parents' finished table and refuse a parent among their own items. It takes two tables and columns that were put together by hand, or a table from a host. The pressure test made one of two tables with `column.lookup`, `attr.set` and `place.mate`. Today `read_assembly` reports nothing [run].
- `read_assembly` follows the parents and reports a loop with the names of its parts. Each part is visited once, so the time grows only with the number of parts. Only the parts of the loop are reported, and the text names up to eight. It follows `attached_to` and not `connector_of`.
- **A closed mechanism,** such as a four-bar linkage, needs two parents for one part. The record can't say that, and nothing here solves it.

## `assembly.place`

`assembly.place(parts, frames, before; poses) → parts`. Copies a finished assembly to each frame. All parts of all copies are written out. [run]

- **Tables** keep their names. Each has its rows once for each frame.
- **Id** of a part: made from the id of the frame's row and the part's own id. **Draw key:** from both keys.
- **Refs** to rows of the same assembly are changed to the rows of the same copy. Others stay.
- **A column `copy_of`** has a ref to the frame's row.
- **Prototypes are shared.** 300 lamps have 600 instances and two bodies, and need 0.6 ms [run].
- **Refused:** frames with a `scale`, because lengths such as `mate_offset` stay in metres (decision 6a of plan 8), a second column of frames in a table, and a result with too many rows.
- **Mirrored copies** work if the frames have a column `mirrored`: the parts' frames are mirrored and their flags turned round. Also with joints, sliders and tilted parents: `read_assembly` finds no fault, and a copy that is mirrored equals an original that was made mirrored within 1e-9 m [run].
- **A copy of a copy:** `copy_of` leads to the frame of the last copying. Joints keep their names, and an entry sets all joints of that name in the copy.
- **A pose for each copy:** the list `poses` says which joint reads which column of the frames ([poses.md](poses.md)).

**What plan 9 had to settle** ([list](../2026-12-24-placement-record/prototypes.md#assemblies-as-parts-plan-9))

| Topic | Answer |
|---|---|
| Content | The type `assembly` holds several tables, and the op copies all of them. A prototype still holds one body |
| Naming an element | As now: one id for the part, one for the face. The part's id contains the copy's. `copy_of` leads back to the copy |
| Joints | The rows are written out, so each copy has its own columns. A copy has the values of the original, or its own from columns of the frames ([poses.md](poses.md)) |
| Connectors | None is offered for the whole. A finished assembly stands on frames, and not on a connector |
| Connectors on moving parts | Written-out rows are ordinary placements. `place.connectors` finds the connector where the part stands. The camera on the pan unit works like this [run] |
| Reading a file | Nothing is nested, so no limit is needed |
| Counting and drawing | Instances written out. Hosts and coredcc need no change |

**The other design,** a prototype that holds an assembly, saves rows when a large assembly is copied very often. It needs a path of ids, a nesting limit, joint values beside the rows, and changes in drawing, picking, cutting, `read_assembly`, `body.realize` and coredcc's list of instances. With 600 rows for 300 lamps there is nothing to save.

## `terrain.level`

`terrain.level(terrain, places, widths, depths, slope) → terrain, deepest_cut, highest_fill`

- Makes the ground level under rectangles. Each stands on the frame of a row, with `widths` along its x and `depths` along its y. The frame's height is the height of the level place.
- **Exactly level inside.** The surface between samples is a smooth curve through four samples in each direction, so a sample reaches two cells far. Every sample that can touch the rectangle gets its height. Measured over 201 × 201 points under each of three buildings: no difference at all [run].
- **At any angle,** at the edge of the tile, for rectangles much smaller than the spacing, and where two of the same height overlap: 81 rectangles at 81 angles with spacings of 1, 2 and 5 m, no difference [run].
- **Outside,** a sample may lie at most `slope` × distance above or below the level place. Ground that already does stays as it is.
  - **This holds at any distance.** The prototype stops at 60 m, and with a slope of 0.1 on high hills it leaves a cliff 20 times as high as it is wide. The distance to look at is the greatest difference of heights divided by `slope`.
- **Between samples the ground can be up to 1.34 times as steep as `slope`,** because the curve overshoots [run]. A slope of 1 (45 degrees) reaches about 53 degrees. The guide says so.
- **Refused:** a `slope`, width or depth that isn't above 0.
- **The order of the rows doesn't matter.** If two places are so near that no ground fits between them with this slope, the error names both by their keys, and says which slope would do. The prototype names only row numbers and ids.
- `deepest_cut` and `highest_fill` are in metres, as in `corridor.fit`.
- **Cost:** 3.6 ms for 121 × 121 samples. Then the ground's body and the road are made again, about 120 ms.
- A road has to be fitted to the terrain that comes out, since curved ground can't be cut (PD-035).

## `terrain.level_along`

`terrain.level_along(terrain, curve, width, slope, above, keep, keep_widths, keep_depths) → terrain, deepest_cut, highest_fill`

- The same along a line: at each place of the curve the ground is level across, at the curve's height minus `above`, and `width` wide.
- **Used twice:** below the drive, which would otherwise be half buried where the ground falls to one side (seen in the first picture [run]), and along the road's line, so that the drive ends at the road's height.
- **`keep`, `keep_widths`, `keep_depths`** (optional, all or none) are the places of a `terrain.level` before it. They stay as they are.
  - Without them the bed takes the ground from under buildings, and nobody is told. A bed of 5 m whose line passes 7 to 8 m from a building's wall lowers or raises the ground inside by up to 1.7 m [run].
- **The rule** [run]:
  - Fixed are the samples of the bed and those of the kept places. A sample of the bed is one that can touch the `width` along the line.
  - Every other sample moves as little as it can, so that it lies within `slope` × distance of every fixed one.
  - If two fixed samples are too near each other for their heights, it is an error. It names the kept place, or the two places along the line, such as a hairpin on a hillside. The prototype of draft 1 gave slopes of up to 5.9 there, with a limit of 1 and without an error.
- **Cost:** 8.7 ms in the site, instead of 5.5 without `keep`.
- **A building's place may touch the bed** only if both have the same height there. The entrance does: the drive begins on it. It keeps its height, and the drive follows from there.
- Its inputs are single numbers because each line has one width.

## `ground.drape`

`ground.drape(terrain, curve, step, above) → curve`

- Lays a line of straight pieces on the ground: it keeps the corners and adds points at most `step` apart, each `above` the ground.
- An added point is named after its corner, such as `nw~3`, so parts of the fence keep their ids when another side gets longer.
- **Why not `ground.follow`:** that op gives one smooth line that crosses the tile once. A fence has corners and stays inside, and `sweep` refuses lines with bends.
- **Refused:** lines with arcs, and points outside the tile.
- **The drawn ground isn't exactly the ground of `ground.height`.** `terrain.body` draws flat triangles, and where level ground bends into a slope they differ by up to 0.22 m, and 0.26 m on hills twice as high [run]. A lamp or a fence can stand that much too deep or too high there.
  - The bottom of the fence is 0.05 m above the ground by design. Measured to the drawn ground, it lies between 0.07 m below and 0.19 m above it.
  - Posts begin 0.4 m below the ground, so none hangs in the air.

## `corridor.keep_clear`

Added by stage 5b (PD-043). [Its outcome](../2026-12-28-small-site-outcome/stage-5b-roads.md) has the reasons.

```
corridor.keep_clear  corridor, places, widths, depths, distance = 0  ->  corridor
```

- It gives the road back unchanged, or an error. `places`, `widths` and `depths` are those of `terrain.level`.
- `distance` is how many metres around each place have to stay free, from 0 to 1,000.
- The error names the worst place first, then up to eight others.

## Put off

| What | Why |
|---|---|
| `merge` | One table of places, filtered twice, serves both the buildings and the level places. `assembly.add` holds the rest. So the question about equal draw keys stays open |
| `array.linear`, `array.radial` | Nothing in the site stands in a row or circle that `curve.stations` or a list doesn't give. Both are groups of existing ops |
| Profile inset | The building takes its wall thickness as a number. The full inset is plan 10 |
| Tables from groups that run for each row | See [above](#a-group-that-runs-once-for-each-row) |
| A table out of an assembly | Needed to attach something to a copied lamp. The site attaches first and copies afterwards |
| Exact rectangles in `query.distance` | Plants keep their crowns 12.2 m away from the middle of a building, whose largest half diagonal is 11.7 m. Beside a long wall that is more than needed |
| `row.whole`, `row.text`, outlines from a table | See [above](#reading-a-row) |
| Other mates (cylindrical, ball), relations such as gears, a solver for loops | Not in G5 |
| Junctions, a road that ends inside a tile | [Question 1](../2026-12-28-small-site.md#for-the-owner) |
