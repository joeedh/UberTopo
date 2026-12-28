# Placement record: the table

Part of [procedural plan 4](../2026-12-24-placement-record.md), draft 3.

## The agreed columns

A placement record is a row of a `coll`. Its id is the instance's id. These columns have an agreed meaning; all others are the user's.

| Column | Cells | Needed | Meaning |
|---|---|---|---|
| `frame` | `frame` (new) | Yes | Where it is and how it is turned, in the space of the collection |
| `prototype` | `prototype` (new) | For an instance | What stands there. Rows without it are only frames, such as stations or connectors |
| `mirrored` | `bool` | No; missing means false | Left and right are swapped before the frame applies |
| `connector_of` | `ref` | No | The instance on whose connector this row stands. It says where the row came from, not that anything is attached |
| `connector` | `string` | With `connector_of` | The name of that connector |
| `connector_kind` | `string` | No | The kind of the connector that the row came from, as its author called it. It stays after `place.mate` |
| `attached_to` | `ref` | No | The instance it is attached to, its *parent*. Null: not attached |
| `attached_connector` | `string` | With `attached_to` | The name of the connector there |
| `mate_connector` | `string` | With `attached_to` | The name of the part's own connector |
| `mate_offset` | `float` | With `attached_to` | The gap between the two connectors, in metres. Each row has its own |

**Who writes them:**

| Op | `connector_of`, `connector` | The four columns of an attachment |
|---|---|---|
| `place.connectors` | Writes them, and `connector_kind` | Drops them |
| `place.at` | Carries them along, like any column | Drops them |
| `place.mate` | Drops them | Writes them |
| `place.move`, `place.offset` | Keep them | Keep them |
| `place.turn` | Keeps them | Refuses a row that is attached, otherwise keeps them |
| `place.set` | Has none | Has none |

- **Attached and placed are different things.** Only `place.mate` attaches (PD-009). A part that `place.at` sets down on a connector stands there, but isn't attached to anything.
- **To detach a part and keep its id,** take out the four columns with `attr.remove`. Its frame stays.
- **One check for all ops** (`read_placements` in `nodes/placement.h`): it finds the columns and compares their cell types. An error says which column is missing or wrong, which columns there are,
  and which op makes it. It also refuses:
  - `connector_of` without `connector`, or the other way round;
  - one to three of the four columns of an attachment;
  - both kinds in one table, since the parent would then be named twice.
- **It gives** for each row the id, the prototype, the frame, the mirrored flag and the 3 × 4 matrix. `body.realize` is written with it, and so is [the reader for hosts](#the-reader-for-hosts).
- **Reserved names:** `scale` (plan 8 gives instances a size, PD-019), `mate`, and every name that starts with `mate_` except the two above. All `place.*` ops refuse a collection that has one. Otherwise a graph of today could change its meaning when a
  later plan gives them one.
- **No clash with the ops that exist** [read]: `series` writes `number`, `series.each` writes `parent` and `number`, and `NAME.rows` writes the names of a list's fields. The graphs and list types of the tests use none of the names
  above. Draft 1 called the instance that a part is attached to `parent`, which is `series.each`'s name for the row that a series was made for. A table can now have both.

## A collection or a type

| | `coll` with agreed columns | A type `place` |
|---|---|---|
| Filter, join, random choice, columns, `switch`, feedback | Work as they are | Each needs a version for `place`, or conversions both ways |
| Attributes per instance | Any column | The same table inside the type |
| Rename at a group's border, hash, saved form | Built in plan 3 | Written again, or passed on |
| A link of the wrong kind | Found when the op runs, with the missing column | Found before the run |
| Frames without a prototype (stations, connectors) | The same table with a column less | A second type, or an empty prototype |

**Kept: the collection.** The table shows one real disadvantage, the late error. A type wouldn't remove it: whether an instance is attached would still only show in the run.

## Frames are never relative

`frame` is where the instance is in the space of the collection, not in the space of its parent.
- Each table can be read alone. A host needs no parents to draw it.
- Removing a parent moves nothing.
- Nobody has to find the ancestors of a row, so nothing has to guard against loops while doing so.
- **The price:** when a parent moves, its children have to be placed again. If an input of the graph changes, that happens by itself, because all ops after it run again. An op that moves instances
  doesn't do it: see [Moving](#moving).

A frame may have any size of position. Where the whole collection stands in the world is the object's transform in the document (DEC-029), not part of any row.

## Parents

- **Parents are rows of an earlier collection.** Poles are made first, then arms on their connectors, then insulators on the arms'. So the order of the graph is the order of the assembly.
- **`attached_to` is a ref,** and groups rename it with the row it names (plan 3).
- **Loops:** `place.mate` refuses a parent that is among its own items. It doesn't notice a loop through two tables, which a user can make by writing the four columns with `attr.set`. No op of this plan
  follows more than one step, so a loop does no harm here. Plan 9 checks for loops and reports the path.
- **A parent that was filtered out:** the child keeps its frame and its ref. The reader for hosts reports it. `place.mate` and `attr.join` stop with an error that names the child's row, because they need the parent.
- **To remove the children too:** join the parents' flag to the children by `attached_to`, and filter both. This has to happen before the parents are filtered, because `attr.join` refuses a missing row.

## Moving

`place.mate`, `place.move`, `place.offset` and `place.turn` give the same instances at other places: the ids stay. So there can be two versions of one table in a graph, and nothing in the ids tells them apart.

> Move and turn first, then attach. Or move all tables of an assembly by the same `place.move`.

| What a graph does | Result |
|---|---|
| Poles get their ground heights by `place.offset`, then arms are attached to the moved poles | Right |
| Arms are attached to the poles, then `place.offset` moves the poles | The arms stay behind. Their `attached_to` still finds the poles |
| Arms are attached to the poles, then `place.turn` turns the poles | The same: the arms stay behind |
| Signs are placed on the poles by `place.at` alone, then `place.offset` moves the poles | The signs stay behind too |
| Afterwards `place.mate` again, with the arms and the moved poles | Right for the arms: `place.mate` also takes parts that are attached, and needs the offset again. The insulators on them have to be attached again too |
| Insulators are mated to the arms as they were before the arms' own `place.mate` | They stand on arms that aren't there |
| `place.move` on two of the three tables | The third stays behind |

- **No op notices this,** because an op sees one or two tables. The reader for hosts sees all of them and reports [these cases](#the-reader-for-hosts), for parts that are attached and for parts that were only placed.
- **`place.offset` can't move a whole assembly,** since it has a vector for each row. For ground heights: offset the stations or the poles, then attach the rest.

## Turning

Each instance can have any turn (PD-019). Its frame holds it, so a turn can come from the frames that `place.at` gets, or afterwards from `place.turn`.

> `place.turn` turns the part in its own space first, and then places it as before.

- **Without mirroring:** `frame` becomes `frame` ∘ `by`. With a position of 0 in `by` the instance turns about its own origin, and the origin stays where it is.
- **A mirrored instance:** `frame` becomes `frame` ∘ m(`by`), with the mirror image m of [frames.md](frames.md#the-operations). So the instance is the mirror image of the turned part: a turn to the left becomes one to the right, seen from above.

| | `frame` ∘ m(`by`), chosen | `frame` ∘ `by` for all, rejected |
|---|---|---|
| Mirror an assembly before or after the turn | The same result [run] | Two results |
| A gate with its hinge at (0, 0.5, 0), mirrored, at x = 5. It is turned by a quarter about the hinge | The hinge stays at (5, −0.5, 0) [run] | The hinge moves to (6, 0.5, 0): the turn was about a point beside the part |
| All instances have to turn to the left, mirrored or not | `place.turn` with a column that has the other direction for the mirrored ones, or a turn in the frames before `mirrored` is set | By itself |

- **About any other point:** `by` has a position. A turn about the point c of the part takes two nodes and no calculation: `place.turn` with `frame.make`(at c, the new directions x and z), then `place.turn` with `frame.make`(at −c). The point c stays
  where it is, also for a mirrored instance (within 10⁻¹⁴ m in 2,000 random cases [run]).
- **An attached part** is refused, with an error that names the row and its connector.
  - Its attachment says where it stands, so any turn but a full one would contradict it.
  - A turn about the axis of a connector is a joint. Plan 9 builds it (`revolute`), with a value and limits, and the reader will know it.
  - Until then: give the part a connector with another direction x, or detach it with `attr.remove`.
- **A part that was only placed** can be turned. If it turns about the z direction of its connector, it still stands there. Otherwise the reader [reports it](#parts-that-were-moved-on-purpose).
- **A turn before `place.mate` is lost,** because the mate calculates the whole frame.
- **Parts that stand on the instance** don't turn with it. Turn first, then attach.
- **Rows without a prototype** can be turned too, such as stations.
- A random turn for each tree: [ops.md](ops.md#a-random-turn-for-each-tree).

## Copying an assembly

- **Use its group again.** The second group node gives new ids for all rows, and every ref names a row of the same copy. The proof graph makes its second line in this way.
- **No op copies an assembly with new ids:**
  - `place.move` keeps the ids. An assembly and its moved version can't both be shown: the reader refuses one id in two tables.
  - `place.at` gives new ids, but it sees one table at a time. A ref to a row of another table can't follow, so it would go on naming the original. For this reason `place.at` drops the attachment. The copies of the
    arms then stand in the right places and aren't attached to anything, and a user's own ref to another table still names the original. So does `connector_of`: a copied sign that was only placed names the original pole, and is reported
    unless the graph takes the column out.

## The reader for hosts

`read_assembly` in `nodes/assembly.h` takes all tables that a host shows together, such as poles, arms and insulators. A host calls it after the run, so nothing it finds can stop a run.

| It finds | Result | Why |
|---|---|---|
| One id in two tables, or a table given twice | **Error:** no list. The message has the id and both tables | The id is the key for picking and overrides. It would name two things |
| A table without the agreed columns, or without a prototype for its rows | **Error,** as in every op | Nothing can be drawn |
| An attached part whose parent isn't in any table | **Reported.** The part is in the list | A parent may be filtered out on purpose, or shown elsewhere |
| An attached part whose connectors don't meet | **Reported.** The part is in the list | Often a mistake, but the part can still be shown where it stands |
| An attached part, or its parent, whose prototype no longer has the connector | **Reported** | Someone replaced `prototype` after `place.mate` |
| A part that was only placed (`connector_of`, `connector`) and no longer stands on its connector | **Reported.** The part is in the list | The pole was moved after its signs were placed. Or the part was moved [on purpose](#parts-that-were-moved-on-purpose) |
| The same, and the instance no longer has the connector | **Reported** | Someone replaced `prototype` |

- **A report** has a table, a reason and the rows that it is about. So there is at most one for each table and reason, also if 1,000 signs hang in the air. Its text names the number of rows and the first one. The host decides whether to show it.
- **Attached and placed parts have different reasons,** so a host can show the ones as warnings and the others as hints.
- **When connectors meet:** for an attached part the reader calculates both frames as `place.mate` does, with `mate_offset`. No coordinate of the origins may differ by more than 2⁻¹⁴ m (0.06 mm), and no component of the opposed z directions and
  the equal x directions by more than 2⁻²⁰.
- **When a placed part stands on its connector:** its origin is that of the connector, and its z direction is the same, within the same limits. The x direction isn't compared, since a sign may face any way on its post. Neither is the flag `mirrored`,
  which `mirror` = false changes.
- **Why not bit for bit:** `place.move` rounds the parent and the part separately.

| Moves, each by up to | How often | Origins apart by | Directions differ by |
|---|---|---|---|
| 10 km | 1,000 times | 2 × 10⁻⁹ m | 1 × 10⁻¹⁴ |
| 1,000 km | 1,000 times | 2 × 10⁻⁷ m | 1 × 10⁻¹⁴ |
| 1,000,000 km | once | 1 × 10⁻⁷ m | 1 × 10⁻¹⁵ |
| 1,000,000 km | 100 times | 2 × 10⁻⁵ m | 3 × 10⁻¹⁵ |

  The worst of 300 random mates for each line [run]. So the limits are above the rounding in all these cases. With very many moves at a million kilometres a report could come from rounding alone.
- **Why not larger:** 2⁻¹⁴ m is half a step of a body's grid, which is what `body.realize` may round anyway. A turn of 2⁻²⁰ moves a point 60 m away by about the same distance.
- **The cost** is one table of all ids. Stage 4 measures it with 100,000 rows.

**What it doesn't notice:**
- **A placed part whose instance isn't in any table.** `connector_of` says only where a row came from. The instance may never have been meant to be shown, for example a layout whose connectors only give places for trees. So if a pole is filtered out,
  its signs hang in the air without a report. Whoever wants the report attaches them with `place.mate`.
- **Parents that were mirrored afterwards.** If the flag of a pole is turned over after its arms were attached, and the connector lies in the plane y = 0, the connectors still meet. The arms stay unmirrored. It looks the same as `mirror` = false.

**A host that shows only some tables on purpose,** for example the arms without the poles, gets one report for the table. If it is unwanted, the graph detaches the parts with `attr.remove`.

### Parts that were moved on purpose

Three poles have a connector `top`, and `place.at` puts a lamp on each [run]:

| What the graph does | Reported |
|---|---|
| Nothing more | Nothing |
| `place.turn` turns each lamp about its z direction | Nothing: it still stands on the connector |
| `place.move` moves poles and lamps alike, 1,000 times | Nothing |
| `place.offset` lifts one pole by 1.5 m | One report with one row: this lamp was left behind |
| `place.turn` tilts the lamps by 30° | One report with three rows, though it was meant |
| `place.offset` lifts the lamps by 0.2 m | The same |
| The same, then `attr.remove` of `connector_of` and `connector` | Nothing |

- **Decided: the reader reports it until the graph takes out the two columns.** In doing so the author says that the lamps no longer belong to the connector. From then on nobody checks whether they follow the poles.
- **Better, if the lamps should still follow:** declare the tilted or lifted place as a connector of the pole. Then nothing is reported, and a pole that moves later is noticed.
- **Why the ops don't drop the columns by themselves:** `place.offset` on poles and signs by the same heights is right, and the reader can confirm it only if the columns are there. No op can know whether a move was meant.
- **Why this doesn't flood ordinary graphs:** things that stand on stations or on the ground have no `connector_of`; mated parts are checked as before; and a table gives at most one report for each reason.

## Refs follow

`place.at` and `place.connectors` make new rows from old ones. Both treat refs by one rule:

> A ref that names a row of the input is changed to what was made from that row. Any other ref stays.

- **After `place.at`:** a station's `next` names the next station. The pole's `next` names the next pole.
- **After `place.connectors`:** the insulator's `next` names the next insulator. Its connector `wire` has a `next` that names the connector `wire` of the next insulator.
- **Null stays null.** The last pole has no next one.
- **If the other instance has no connector of that name,** the ref becomes null. That can only happen if all connectors are asked for, without a name. With a name, every instance has to have it.
  - `is_last` doesn't say so. `column.has_ref` of `next` does, and finds the last pole as well ([the wires between different poles](ops.md#wires-between-poles-with-different-connectors)).
- **`connector_of`** is the exception after `place.connectors`: it names the instance, not its connector.
- **Refs into another table stay,** also if that table is copied or moved ([Copying an assembly](#copying-an-assembly)).
- **After a `filter`** some rows of a `next` name an instance and others a station that was filtered out before `place.at`, and `is_last` can be out of date. Only `attr.join` notices, and stops. Filter first, then set such
  columns.

This is what the wires of G2 need: `attr.join` by `next` gives both ends of each wire in one row.

## Ids

- **An instance gets a new id,** made from the id of its row. If it kept the station's id, a pole and a sign at the same station would have one id, and a pick couldn't tell them apart.
- **A connector's row** gets an id from the instance's id and the connector's name. So a renamed connector is a new one, and a moved one is the same.
- **An element of an instance** is named by two ids: that of the instance, and that of the element in the prototype ([prototypes.md](prototypes.md#ids-inside-a-prototype)).

## Draw keys

A draw key decides what a row gets from `random.pick`. It must not depend on the depth of a group (plan 3).

| Row | Draw key |
|---|---|
| An instance from `place.at` | That of the row it was made from |
| A connector's row | From the instance's draw key and the connector's name |
| `place.set` | From its input `key` |
| `proto.entry` | From the prototype's name |
| After `place.mate`, `place.move`, `place.offset`, `place.turn`, `attr.remove` | Kept |

**A consequence:** a pole and a sign at one station have the same draw key. Two `random.pick`s with the same seed and the same `name` then choose alike. Different values of `name` make them independent, as in plan 3.

## Mirroring

The instance's points are changed in this order: first y becomes −y if `mirrored` is set, then the frame turns and moves them. With x forward and z up, y is left, so mirroring swaps left and right.

| Case | Result |
|---|---|
| A connector of a mirrored instance | Its frame is the mirror image, and its row has `mirrored` set. Its x and z directions are true images; y is not, which the flag says |
| `place.at` on such a row | The new instance is mirrored too: a mirrored pole gets mirrored arms. With `mirror` = false it isn't, for a sign with text (PD-021) |
| `place.mate` | Never changes the flag. A part that isn't mirrored stays so, also on a mirrored parent, and its connectors still meet the parent's |
| `place.move` with `mirrored` | Every flag is turned over and every frame becomes its mirror image. If all tables are moved in this way, the whole assembly is mirrored, signs included |
| `place.turn` | Keeps the flag. The turn is mirrored with the instance ([Turning](#turning)) |

- **How to mirror single instances:** `attr.set` of `mirrored` on the frames, before `place.at`.
- **How to switch mirroring off** (PD-021):
  - *For a whole table:* `place.at` with `mirror` = false.
  - *For single rows:* `attr.set` of `mirrored` on the rows of `place.connectors`, before `place.at`, with false for these rows and the old value for the others. The parts still meet their connectors.
  - A column that is "mirrored, and not a sign" needs `logic`, which isn't built (probably plan 5). Until then `filter` splits the rows by their kind, and each half gets its own `place.at`, one of them with `mirror` = false.
- **Another mirror plane** is this one and a turn: the plane across the direction of travel is left and right swapped and then half a turn about z.
- **Triangles** of a mirrored instance have to be wound the other way. The matrix has a negative determinant, which forgedcc's renderer already goes by [read].

## Room for joints (plan 9)

`place.mate` already writes the two connectors and the offset. The same table with these further columns holds a moving joint. They aren't built, but their names are reserved now.

| Column | Cells | Meaning |
|---|---|---|
| `mate` | `string` | `fastened`, `revolute` or `slider`. An attached row without this column is fastened |
| `mate_value` | `float` | The angle in degrees or the distance |
| `mate_min`, `mate_max` | `float` | The limits. A value outside is an error |
| `mate_name` | `string` | The name by which `assembly.place` finds the joint, or empty. Added by [plan 9](../2026-12-28-small-site/poses.md) |

- **Example, a gate:** a row with the prototype `leaf`, `attached_to` = the post, `attached_connector` = `hinge`, `mate_connector` = `edge`, `mate_offset` = 0, `mate` = `revolute`, `mate_value` = 90, `mate_min` = 0, `mate_max` = 110.
- **`mate_offset` and `mate_value` of a slider** are both distances along z, and they add up. The offset is the fixed gap, the value is the motion.
- **The value goes into `frame`:** the turn about z, or the shift along z, comes between the parent's connector and the part's. `place.turn` isn't this turn: it knows no connector and refuses attached parts. A host that only draws never reads the `mate_` columns.
- **Joint motion is an input of the run** ([assemblies.md](../../design/procedural-generators/assemblies.md#minimum-version)). A new value runs the `place.*` ops after it again and no op that makes a body.
- **What plan 9 adds:** two items in the enum `mate`, inputs for values and limits, the check for loops, and exact sine and cosine, or angles given in another way. The reader for hosts has to include `mate_value` in its check.
