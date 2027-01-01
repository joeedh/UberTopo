# Placements: parts that stand in many places

Status: **built** by [procedural plan 4](../plans/2026-12-24-placement-record.md), merged on 2026-12-24 ([UberTopo#13](https://github.com/joeedh/UberTopo/pull/13)).
[Joints](#joints-parts-that-turn-or-slide) were added by stage 3 of [plan 9](../plans/2026-12-28-small-site.md) ([outcome](../plans/2026-12-28-small-site-outcome/stage-3-joints.md)), and [copies of an assembly](procedural-assembly-copies.md) by its stage 4.
The [outcome](../plans/2026-12-24-placement-record-outcome.md) has the measurements and what is open.

This page is for people who write an op, a generator or a host. The page lists the available features and their pitfalls. The reasons are in the plan, whose
[ops.md](../plans/2026-12-24-placement-record/ops.md) also lists every error and has graphs for common tasks. The evaluator itself is described in
[procedural-core.md](procedural-core.md).

## The idea

A power line has a thousand poles but only two kinds of pole. A graph makes each kind once and then says where the copies stand.

- **A prototype** is a finished part, such as a pole, with its connectors.
- **A connector** is a named place on the part where another part can be attached. It has a position, a direction that points out of the part (z), and a
  direction that lines up with the other part's (x).
- **A frame** is a position and a turn.
- Each **instance** places one copy of a prototype at one location. An instance occupies a row of a collection, and its id is the row's id. The body isn't copied.
- Any row with a frame counts as a **placement**. A placement can be an instance, or only a frame, such as a station along a path or a connector.

```
poles = place.at(stations, pole)
seats = place.connectors(poles, "seat")
arms  = place.at(seats, arm)
arms  = place.mate(arms, poles, connector "base")
```

The collections are those of the evaluator core, so `filter`, `attr.join`, `random.pick` and all other ops on collections work on instances too.

## Where the code is

Everything is in `source/ubertopo/proc/nodes/place/`. It knows no geometry and doesn't need coredcc.

| File | What it has | Function that adds it to an op table |
|---|---|---|
| `frame.*` | The type `frame`, its arithmetic, `frame.make`, `frame.split`, `column.frame`, `column.split_frame` | `add_frame_ops` |
| `prototype.*` | The types `proto` and `connector`, `connector.add`, `proto.entry`, `column.lookup`, `switch.proto` | `add_prototype_ops` |
| `prototype.*` | `proto.make.TYPE`, once for each type that can be a prototype | `add_prototypes` |
| `placement.*`, `place_mate.cc`, `place_move.cc` | The agreed columns and their check, the enum `mate`, the seven `place.*` ops of plan 4 | `add_placement_ops` |
| `joint.*` | The kinds of joint, their limits, and `attached_frame()`, the one function that calculates where an attached part stands | – |
| `place_mate.cc` | `place.joint` and the enum `joint`. The op shares its code with `place.mate` | `add_place_joint` |
| `assembly_place.cc`, `assembly_pose.*` | `assembly.place`, the list `pose`, and the frames of posed parts | `add_assembly_place` |
| `assembly.*` | `read_assembly`, the reader for hosts, which isn't an op. Also `assembly.table` and `assembly.merge` | `add_assembly_table` and `add_assembly_merge` for these two |

- **The order:** `add_compare_op` and `add_collection_ops` come first, then the functions in the order of the table.
- **They are separate** so that a host needs the types for frames and prototypes only if it uses them. A host that wants all ops, also those of `shape/` and `gen/`, calls `generators::add_all_ops()` (`gen/all_ops.h`).
- **A host with coredcc** gets all ops with the kit `ubertopo.procedural` (`dcc/proc/kit.h`). It doesn't name any socket types. `register_proc_graphs` makes those that the ops use from the table: `proc.frame`, `proc.proto`,
  `proc.connector` and so on. The enum `mate` gets none, because only a parameter has it.

## Frames

A frame moves a point v to `at` + R(`turn`) · v. Positions are in metres. x is forward, y is left, z is up. A frame has no scale. An instance can have a size of its own, in the column `scale`.

| Op | Inputs → outputs | Notes |
|---|---|---|
| `frame.make` | `at`, `x` = 1 0 0, `z` = 0 0 1 → `frame` | The directions may have any length. z is kept, and x loses its part along z. A direction that is 0 or not finite is an error, and so are parallel directions |
| `frame.split` | `frame` → `at`, `x`, `z` | |
| `column.frame` | `at`: column; `x`, `z`: columns, optional; `x_axis`, `z_axis`: one value for all rows, used without the column → `values` | The columns `x` and `z` need exactly the rows of `at` |
| `column.split_frame` | `values` → `at`, `x`, `z`: columns | |

- **Quarter turns are exact:** the 24 turns along the axes, their products and their mirror images have the same bits on every machine, however they were
  reached.
- The frame stores all other turns with rounding. Two ways of computing the same turn can therefore give two stored forms with different hashes. Compare such frames through `matrix_of`, not by
  their hash.
- **In C++:** `compose(a, b)` applies b first and then a. An op has to check every frame that it calculates with `is_finite`; `add_new_frame` does that and
  names the row.

## Prototypes

| Op | Inputs → outputs | Notes |
|---|---|---|
| `proto.make.TYPE` | `content`: TYPE, `before`: connectors, optional; parameter `connectors`: a list → `prototype` | Errors: a connector without a name, two with one name, directions that make no frame |
| `connector.add` | `before`, `name`, `kind`, `at`, `x`, `z` → `items` | For a connector with a calculated number. Constants go into the parameter `connectors` |
| `proto.entry` | `before`: collection, optional; `name`, `prototype` → `items` | Adds a row to a table with the columns `name` and `prototype`. Errors: an empty name, a name that is there already, other columns in `before` |
| `column.lookup` | `keys`: column of strings, `from`: collection; parameters `key`, `value`: names of two columns of `from` → `values` | Finds each string in the column `key` and gives the cell of the column `value`. Errors: a string that isn't there, two equal ones in `from` |
| `switch.proto` | `choice`, `no`, `yes` → `value` | As for every other type |

- **Several kinds of part in one table:** `random.pick` gives each row a name, `column.lookup` finds the prototype of that name in a table from
  `proto.entry`, and `attr.set` writes it into the column `prototype`.
- **The content's type** has to be opaque and have functions (`TypeFns`). `coll`, `column` and `proto` are refused, so there are no prototypes inside
  prototypes. A whole assembly is copied with [`assembly.place`](procedural-assembly-copies.md) instead, which writes out the rows of each copy.
- **Any opaque type fits into the one type `proto`.** An op that needs a body has to check `Prototype::type_name()`.

### Ids inside a prototype are sealed

- A prototype lists no ids, so the evaluator never renames what is inside. It passes any number of groups as the same object.
- **Inner ids aren't unique outside.** Two prototypes can hold different bodies whose faces have the same ids. So an element of an instance is always named
  by two ids: the instance's id, and the id inside the prototype.
- **No op gives the content back.** A generator that others build on gives what they need, for example its footprint, as a further output beside the
  prototype. A place on the part is declared as a connector.

### Prototypes at several depths

- The depth of a node in nested groups is part of the ids that it makes. So a group that makes an arm, used at two depths, gives two arms of the same shape
  with different ids. They share neither the body nor a mesh.
- **Make prototypes in one place and pass them into the groups as inputs.** Then there is one body, however deep the groups are nested.
- Instances of a group at the *same* depth share everything already.
- Measured with a line of poles at three depths: 8 bodies if the arm and the insulator are made inside the line, and 4 if they are passed in.

## The agreed columns

A placement is a row of a collection (`coll`). These columns have an agreed name, cell type and meaning. All others belong to the user, and the ops carry
them along.

| Column | Cells | Needed | Meaning |
|---|---|---|---|
| `frame` | frame | Yes | Where the row stands and how it is turned, in the space of the collection. It is never relative to another row |
| `prototype` | prototype | For an instance | What stands there |
| `mirrored` | bool | No; missing means false | Left and right are swapped before the frame applies |
| `scale` | float | No; missing means 1 | The size: how many times as large as its prototype the instance is, the same in all directions. From 0.01 to 100 |
| `connector_of` | ref | No | The instance on whose connector the row stands |
| `connector` | string | With `connector_of` | The name of that connector |
| `connector_kind` | string | No | The kind of that connector, for choosing rows |
| `attached_to` | ref | No | The instance to which this one is attached, its *parent*. Null: not attached |
| `attached_connector` | string | With `attached_to` | The name of the parent's connector |
| `mate_connector` | string | With `attached_to` | The name of the part's own connector |
| `mate_offset` | float | With `attached_to` | The gap between the two connectors, in metres |
| `mate` | string | For a [joint](#joints-parts-that-turn-or-slide) | `fastened`, `revolute` or `slider`. Without the column every attached part is fastened |
| `mate_value` | float | With `mate` | How far the joint is turned or shifted, in degrees or metres |
| `mate_min`, `mate_max` | float | With `mate` | The limits of the value |
| `mate_name` | string | With `mate` | The name of the joint, which may be empty |
| `copy_of` | ref | No | In a copy of an assembly: the row of the frames on which the copy stands |

**Who writes them:**

| Op | `frame` | `prototype` | `mirrored` | `scale` | `connector_of`, `connector` | `connector_kind` | The four columns of an attachment | The five of a joint |
|---|---|---|---|---|---|---|---|---|
| `place.set` | Writes | Writes | Writes | – | – | – | – | – |
| `place.at` | Keeps | Writes, or keeps the column | Keeps. With `mirror` = false it sets an existing column to false | Keeps | Keeps | Keeps | Drops | Drops |
| `place.connectors` | Writes | Drops | Writes the instance's flag | Drops | Writes | Writes | Drops | Drops |
| `place.mate` | Writes | Keeps | Keeps | Keeps | Drops | Keeps | Writes | Drops |
| `place.joint` | Writes | Keeps | Keeps | Keeps | Drops | Keeps | Writes | Writes |
| `place.move` | Writes | Keeps | Writes, always | Keeps | Keeps | Keeps | Keeps | Keeps |
| `place.offset`, `place.turn`, `place.twist`, `place.bend` | Writes | Keeps | Keeps | Keeps | Keeps | Keeps | Keeps | Keeps |
| `assembly.place`, in each table | Writes | Keeps | Writes, if the frames or the table have it | Keeps | Keeps | Keeps | Keeps | Keeps, and writes `mate_value` for a pose |
| `wire.span` | Writes | Writes | Drops | Drops | Drops | Drops | Drops | Drops |

- **Ops that know nothing of placements,** such as `filter` and `attr.set`, keep all columns. `attr.join` adds the other table's columns with its prefix.

- **No op makes the column `scale` by itself.** It comes from `attr.set`, with values from `column.math` for example.

- **Attached and placed are different things.** Only `place.mate` and `place.joint` attach. A part that `place.at` puts on a connector stands there, but it isn't attached.
- **Refused by every op that reads placements:** a wrong cell type, one column of a group that belongs together without the others, both `connector_of`
  and `attached_to` in one table, and a size below 0.01 or above 100. The error about a size names the row. Whole numbers are a wrong cell type for `scale`.
- **Also refused:** some of a joint's five columns without the others, a joint without `attached_to`, and a text in `mate` that is none of the three.
- **Reserved names,** refused too: every name that starts with `mate_` and isn't in the table.

## Size

The program transforms the points of the prototype in a fixed order. First it multiplies the points by the size, then it negates y if the row is mirrored, and finally the frame turns and moves the points.

- **Connectors:** their positions grow with the part, and their directions stay.
- **Lengths that a user types stay in metres,** whatever the size: `offset` and `offsets` of `place.mate` and `place.joint`, the value of a slider, the position in `by` and `each` of
  `place.turn`, and everything in `place.move` and `place.offset`.
- **A part on a connector has its own size.** `place.connectors` leaves the column out, so a lamp on a pole of size 2 is a normal lamp at the right height.
  - **To pass the size on,** join the poles to the lamps by `connector_of` with a prefix such as `pole_`, and write `pole_scale` into `scale` with
    `attr.set`. Take out `pole_frame` before a `place.mate`.
- **`place.mate`** finds each connector with the size of its own part, and changes neither size.
- **Set the size before `place.connectors` and `place.mate`.** They calculate places from it. A size that is changed afterwards leaves the attached parts
  where they are, as a move does. The reader for hosts reports them.
- **Before or after `place.move`, `place.offset`, `place.turn`, `place.twist` and `place.bend`** makes no difference.
- **A size of 1** in every row gives the same frames and points as no column, bit for bit.
- A placement cannot have a negative size or a different size in each direction. To mirror a copy, set `mirrored`.
- **An example** with a random size for each plant: [procedural-vegetation.md](procedural-vegetation.md#sizes).

**What a size does where the instance is shown or joined:**

| What | With the size s |
|---|---|
| Positions, lengths | Times s |
| The `area` of a face | Times s² |
| The `thickness` that a face states | Times s, also in the body that `body.realize` makes |
| Normals | Stay 1 long |
| Wires inside a prototype | Their span, sag and thickness grow, all times s |
| Curved faces, such as ground | Keep their triangles, which get as much larger as the rest |

- **Curved faces look coarser when they are enlarged.** A body is split into triangles once, for the size 1. The edges of ground and roads are at most
  1.6 cm off there, so 31 cm at the size 20. For a much larger hill, make it larger instead of resizing it. Flat faces and wires don't have this problem.
- **A size on the rows of `wire.span`** makes each wire grow from its start, so its end no longer reaches the other connector. Change the poles instead.
- **`body.realize` rounds each point of a resized part to the grid,** 2^-13 m or about 0.12 mm, as it does for a part that is turned by an odd angle.
  - At a small size, points or faces of fine details can meet. Then the part is refused with "it isn't a valid body where it stands".
  - The limit of 8,192 m from the origin counts in the size that the part gets.
  - It checks each such part by itself: 400 parts take 340 ms instead of 80.

## Mirroring

First y becomes −y if the row is mirrored, and then the frame turns and moves the points.

- x is forward and z is up, so mirroring swaps left and right in the part's own space.
- The matrix of a mirrored row has a negative determinant. Its triangles have to be wound the other way.
- **A part that is placed on a mirrored instance's connector is mirrored too.** `place.at` with `mirror` = false switches that off, for example for a sign
  with text.
- **To mirror single instances,** set the column `mirrored` with `attr.set` before `place.at`.
- **`place.mate` never changes the flag.** Connectors meet in all four combinations of a mirrored or unmirrored part and parent.
- **`place.move` with `mirrored`** mirrors the whole collection first: every frame becomes its mirror image and every flag is turned over. Then `by` moves it.

## The placement ops

All of them are exact (`OpTier::Exact`), and their output is `items`.

| Op | Inputs | What it does | What it refuses |
|---|---|---|---|
| `place.set` | `prototype`, `frame`, `mirrored`, `key`: int | Places one part. `key` only decides the row's random choices, and the id comes from the node | |
| `place.at` | `frames`: collection, `prototype`: optional, `mirror` = true | Makes a new instance for each row of `frames`. The prototype comes from the input or from the column `prototype` | Both the input and the column, or neither |
| `place.connectors` | `items`, `name` | Gives the connectors of the instances as rows: the one called `name`, or all if `name` is empty | An instance without a connector of that name |
| `place.mate` | `items`, `parents`, `connector`, `parent_connector`, `offset`, `offsets`: column, optional; parameter `type` = `fastened` | Moves and turns each part so that its `connector` meets the parent's | See below |
| `place.joint` | Those of `place.mate`, and `value`, `values`, `least`, `leasts`, `most`, `mosts`, `name`, `names`; parameter `type` = `revolute` or `slider` | The same, and then turns or slides the part | See [Joints](#joints-parts-that-turn-or-slide) |
| `place.move` | `items`, `by`: frame, `mirrored` | Mirrors the collection if asked to, and then puts `by` before each frame | |
| `place.offset` | `items`, `by`: column of vectors, `heights`: column of floats, both optional | Shifts each row in the space of the collection. Both inputs add up. Without either it gives `items` back | A row without a value |
| `place.turn` | `items`, `by`: frame, `each`: column of frames | Turns each part in its own space and then places it as before. It needs exactly one of `by` and `each`. The turn is mirrored with the instance. A shift in it is in metres | An attached row, and a row without a value |
| `place.twist`, `place.bend` | `items`, `axis`: frame, optional, `angle`, `extent`, `bands`: int = 0 | Moves and turns the parts as `shape.twist` and `shape.bend` do the shape that they stand on. They have a second output, `end` ([guide](procedural-buildings.md#parts-that-follow-a-twist-or-a-bend)) | An attached row, and a part too near the centre of a bend |

- **`assembly.place`** copies all tables of an assembly at once. It has [a page of its own](procedural-assembly-copies.md).
- **A second column of frames** is refused by `place.mate`, `place.joint`, `place.move`, `place.offset`, `place.turn`, `place.twist`, `place.bend` and `assembly.place`. Such a column, for example `to_frame` from an
  `attr.join`, would stay where it was. Take it out with `attr.remove`, or do the join later.
- **Rows without a prototype,** such as stations, are fine for `place.at`, `place.move`, `place.offset`, `place.turn`, `place.twist` and `place.bend`.

**`place.mate` in detail:**
- **The two connectors meet face to face:** their z directions are opposite, their x directions are equal, and their origins are `offset` metres apart
  along the parent's z. The gap doesn't grow with the parent. `offsets` gives each row a gap of its own and replaces `offset`.
- The column `connector_of` names the **parent** row in `parents`. For a part that is already attached, the column `attached_to` names the parent row instead. So attached
  parts can be attached again, for example to poles that were moved.
- **The parent's connector** is `parent_connector`. If that is empty, the column `connector` or `attached_connector` names it.
- **It refuses** a table with neither `connector_of` nor `attached_to`, a null ref, a parent that isn't in `parents` or is among `items`, a connector that
  the part or the parent doesn't have, and a row without a value in `offsets`. The error names the row and the connectors there are.
- The node `place.mate` ignores the part's old frame, so any turn applied before `place.mate` is lost.

### Joints: parts that turn or slide

`place.joint` attaches a part as `place.mate` does, and then turns or slides it: a gate leaf on its post, or a camera on its mast.

| Input | Column with one for each row | Default | Meaning |
|---|---|---|---|
| `value` | `values` | 0 | How far it is turned or shifted |
| `least` | `leasts` | −180 | The lowest value that is allowed |
| `most` | `mosts` | 180 | The highest one |
| `name` | `names` | empty | What the joint is called. Several can have one name |

- **`revolute`** turns the part about the z direction of the parent's connector, in degrees. **`slider`** shifts it along that direction, in metres, in addition to `offset`.
- **The direction:** a positive angle turns the part counter-clockwise for someone who looks at the parent's connector from outside. On a hinge whose z points up, that is counter-clockwise on the map. On a mirrored parent, a positive angle turns the part clockwise.
- **If a column is given, the single number beside it isn't used.** The columns `values`, `leasts`, `mosts` and `offsets` take whole numbers or floats. `offsets` of `place.mate` takes only floats.
- **Both leaves of a gate** can come from one node. Give the left one a positive value and the right one a negative value, with limits to match.
- A joint may take a value equal to one of its limits. A value outside the limits is an error: `row 0 (id …): its joint "left" has the value 101, but 0 to 100 degrees are allowed`.
  - A value that is outside by at most 1e-9 becomes the limit, because a calculated value can be rounded that far.
  - A `least` above the `most` is an error of its own.
  - **The defaults are made for angles.** Give a slider limits of its own, because −180 to 180 means metres there. For more than half a turn, widen them.
- **Quarter turns are exact,** also those beyond a whole turn, and a joint at 0 gives the same bits as `place.mate`.
- **What another value costs:** the bodies, ids and draw keys stay. The frames are new for the part and for everything that later nodes attach to it.
- **What hangs on the part** has to be attached after the joint, for example pales on a gate leaf, or a camera on a pan unit ([below](#parts-dont-follow-a-parent-that-is-moved-later)).
- **To fasten a part that was on a joint,** use `place.mate`. It takes the joint's columns out.

### Parts don't follow a parent that is moved later

A frame is never relative to a parent, and an op sees only its own tables. If `place.offset` moves the poles after the arms were attached, the arms stay
behind. No op notices.

- **Move and turn first, then attach.** For ground heights, shift the stations and place the poles on them.
- **Or move all tables of an assembly alike,** each by the same `place.move`.
- **Or attach again:** `place.mate` with the arms and the moved poles, and then again for everything that stands on the arms.
- If an *input* of the graph changes, for example the height of the poles, everything after it runs again and is right.
- **A new size of the parent or of the part** has the same effect as a move, and the same ways out.
- The reader for hosts reports parts that were left behind.

### Detaching and copying

- **To detach a part,** take out `attached_to`, `attached_connector`, `mate_connector` and `mate_offset` with `attr.remove`, and for a part on a joint also `mate`, `mate_value`, `mate_min`, `mate_max` and `mate_name`. Its frame and its id stay. The error of `place.turn` lists the names.
- **To copy an assembly,** use [`assembly.place`](procedural-assembly-copies.md), or its group again. All rows get new ids, and every ref names a row of the same copy.
- **A table and its moved version have the same ids,** so they can't both be shown.

## Ids, refs and draw keys

| Rows from | Id | Draw key |
|---|---|---|
| `place.set` | From the node | From `key` |
| `place.at` | New, from the id of the row in `frames` | That of the row |
| `place.connectors` | New, from the instance's id and the connector's name | From the instance's draw key and the connector's name |
| `assembly.place` | New, from the ids of the row in `frames` and of the part | From the draw keys of both |
| `proto.entry` | From the node and the name | From the name |
| `place.mate`, `place.joint`, `place.move`, `place.offset`, `place.turn`, `place.twist`, `place.bend` | Kept | Kept |

- **Refs follow.** In `place.at` and `place.connectors` a ref that names a row of the input is changed to what was made from that row. So a station's
  `next` becomes the pole's `next`, and then the `next` of the pole's connector. Any other ref stays.
  - If the next instance has no connector of the same name, the ref becomes null. `column.has_ref` finds such rows.
- **Wires** use this: `attr.join` by `next` with the prefix `to_` gives a row with both ends, `frame` and `to_frame`.
- **Filter first, then place.** A `next` whose row was filtered out isn't changed, and `attr.join` stops there.
- A pole and a sign at one station share one draw key. Two `random.pick` nodes with equal `seed` and `name` therefore make the same choice for the pole and the sign.
  Give the nodes different names to make the choices independent.

## For hosts: listing and drawing

A host calls `read_assembly` (`nodes/assembly.h`) after a run, with all tables that it shows together:

```cpp
const AssemblyTable tables[] = {{"poles", poles}, {"arms", arms}}; /* const Collection * */
AssemblyList list;
string why;
if (!read_assembly(tables, list, why)) {
  /* no list; why says what is wrong */
}
for (const AssemblyInstance &i : list.instances) {
  /* draw the content of *i.prototype with i.matrix() */
}
```

- The 3 × 4 **matrix** combines the size, the mirroring and the frame. So the matrix columns can have another length than 1, and a normal has to be made one
  unit long after it was turned. `AssemblyInstance::scale` is the size alone. If its determinant is negative, wind the triangles the other way.
- **One mesh for each prototype.** Rows that share a prototype have the same `Prototype` object within a column. Two prototypes that differ only in their
  connectors have the same `content().content_hash()`, so they can share a mesh.
  That hash covers the ids inside, so equal shapes that were made at two depths have two.
- **What a selection or an override stores** is the instance's id and, for a face, also the id inside the prototype. The place in the list changes when the
  graph does.
- **The parent** (`parent`, `parent_at`) is there only for attached parts. Drawing doesn't need it.
- The list holds pointers into the tables, so the tables must stay alive as long as the list exists.
- **It fails, with an empty list,** if one id is there twice, or if a table isn't one of instances.

**What it reports,** beside the list. A reported part is in the list too:

| Fault | About | Show it as |
|---|---|---|
| `ParentMissing` | An attached part whose parent is in none of the tables | A warning |
| `ConnectorMissing` | An attached part whose connector, or its parent's, is no longer there | A warning |
| `ConnectorsApart` | An attached part whose connectors don't meet, after a move, a new size or another value of the joint | A warning |
| `PlacedConnectorMissing` | A part that was only placed on a connector that is no longer there | A hint |
| `PlacedApart` | A part that was only placed and no longer stands on its connector | A hint |
| `JointLimit` | A joint whose value is outside its limits, or whose limits are the wrong way round | A warning |
| `Loop` | Parts that are attached to each other in a circle. The text names up to eight of them | A warning |

- There is at most one report for each table and fault, with all its rows. A part can be in several reports.
- **Loops:** no op can make one. It takes tables that were put together by hand, such as an `attached_to` from `attr.set`. Only the parts of the loop are reported, and not those that hang on it.
- **Hints can be meant,** for example a lamp that was tilted on its pole. `attr.remove` of `connector_of` and `connector` ends the report.
- **Not reported:** a part that was only placed, if its instance is in none of the tables; and a parent that was mirrored after its parts were attached, if
  the connector lies in the plane y = 0. A loop that goes through a part that was only placed isn't reported either.

coredcc has no list of instances yet. [host.md](../plans/2026-12-24-placement-record/host.md) says what one needs.

## For people who write an op

- **Read placements with `read_placements`** (`nodes/placement.h`). It checks the agreed columns and gives the id, the prototype, the flag, the size and the matrix
  of each row. `fail_placement` ends the run with the row's number and id in the message.
- **Use `Placements::matrix`** and not the frame alone, or mirrored rows and those with a size come out wrong. It is for points of the prototype.
  - **`frame_on`** is for a frame in metres along the part's own axes, such as a shift that a user typed. It has no size in it.
  - **`connector_frame`** is for a connector. `own_connector` gives the same place in the part's own space, for example to add a gap with `with_gap`.
- **Match columns by the ids of their rows,** never by place (`nodes/column_call.h`).
- If you copy the content of prototypes, build the id of each new element from both ids with `make_id(instance, inner id)`. Turn the loops of mirrored instances round.
- **An op that attaches parts,** or moves them with their joints, calculates their frames with `attached_frame()` (`nodes/place/joint.h`). Then the bits are those of the other ops. `check_joint()` checks a value against its limits.
- **An op that makes new rows from attached ones** takes the columns out with `remove_attachment()`, which knows all nine.
- **An op that changes frames** calls `only_one_frame`, so that no second column of frames is left behind.
- **An op that puts copies on the rows of a table** sets `OpDef::copy_rows_input` to the input with that table, and writes the ids of the rows into the column `copy_of`. Only then does a run know the [key of each copy's row](procedural-assembly-copies.md#for-programs-the-key-of-a-copys-row). Today `assembly.place` is the only one.
- **An op that takes a table out of an assembly has to keep the keys of the copies.** `assembly.table` does, because it hands out the table itself.
  - Such an op has to leave the ids of the parts as they are. The keys are found by them.
  - Rows that other ops make from such a table, for example lamps on the connectors of copied arms, have new ids. They have the column `copy_of` and no key. The graph can [give them one](procedural-assembly-copies.md#a-key-for-parts-that-are-made-afterwards).
- **A pole has another id than its station,** because `place.at` makes new ones. So a column with values for the stations, such as ground heights, fits the
  stations and not the poles.

### Types whose values share objects

The cache and `RunLimits::max_bytes` count an object once, however many values hold it. They can do that only if the type says which objects its values share.

- **`TypeFns::parts`** adds every such object to a list, also those inside other parts. **`TypeFns::bytes`** then gives the size *without* them.
- **An op does nothing itself.** If it returns a collection that shares columns with its input, `coll` lists them. Only someone who adds a value type has
  to write `parts`.
- **It has to list the same parts every time** for one value. The cache asks when it takes the value and again when it gives it up.
- **It has to be quick.** Every run calls it for every value, also if nothing changed.
- **Without `parts`** a shared object is counted once for each value that holds it, and the cache throws results out too early.
- `coll` lists its ids, its draw keys, the cells of each column, and each prototype with its content. `proto` lists its content, and the levels and pairs
  of its ids if there are any.
- **Many different prototypes are slow:** an unchanged run takes 2 ms with a table of 10,000 different prototypes, and 8 to 16 ms if ten more tables share
  its column.
  The [way out](../plans/2026-12-24-placement-record/prototypes.md#the-cache-counts-parts) isn't built.

## What runs again after an edit

- **A changed prototype runs every op again that gets a table of its instances,** also ops that read another column, because the prototypes are a column of
  the table. In the proof graph with 1,000 poles in each line, 49 of 71 ops run if one kind of pole gets taller.
- The ops before that column stay: stations, random picks, and the bodies of the other parts.

## Not built

| What | Who has it |
|---|---|
| Arrays: frames in a row, a grid or a ring | Put off by plan 9 |
| Sizes that differ by direction | Nobody |
| Relations between joints, such as gears, and closed mechanisms, such as a linkage of four bars | Nobody |
| A list of instances in coredcc, and drawing them in forgedcc | Not planned yet |

The [tasklist](../plans/procedural-tasklist.md#from-plan-4) has what plan 4 found for these plans.
