# Placement record: the table

Part of [procedural plan 4](../2026-12-24-placement-record.md), draft 2.

## The agreed columns

A placement record is a row of a `coll`. Its id is the instance's id. These columns have an agreed meaning; all others are the user's.

| Column | Cells | Needed | Meaning |
|---|---|---|---|
| `frame` | `frame` (new) | Yes | Where it is and how it is turned, in the space of the collection |
| `prototype` | `prototype` (new) | For an instance | What stands there. Rows without it are only frames, such as stations or connectors |
| `mirrored` | `bool` | No; missing means false | Left and right are swapped before the frame applies |
| `connector_of` | `ref` | No | The instance on whose connector this row stands. It says where the row came from, not that anything is attached |
| `connector` | `string` | With `connector_of` | The name of that connector |
| `connector_kind` | `string` | No | What the connector's author called its kind |
| `attached_to` | `ref` | No | The instance it is attached to, its *parent*. Null: not attached |
| `attached_connector` | `string` | With `attached_to` | The name of the connector there |
| `mate_connector` | `string` | With `attached_to` | The name of the part's own connector |
| `mate_offset` | `float` | With `attached_to` | The gap between the two connectors, in metres |

**Who writes them:**

| Op | `connector_of`, `connector` | The four columns of an attachment |
|---|---|---|
| `place.connectors` | Writes them, and `connector_kind` | Drops them |
| `place.at` | Carries them along, like any column | Drops them |
| `place.mate` | Drops them | Writes them |
| `place.move`, `place.offset` | Keep them | Keep them |
| `place.set` | Has none | Has none |

- **Attached and placed are different things.** Only `place.mate` attaches (PD-009). A part that `place.at` sets down on a connector stands there, but isn't attached to anything.
- **One check for all ops** (`read_placements` in `nodes/placement.h`): it finds the columns and compares their cell types. An error says which column is missing or wrong, which columns there are,
  and which op makes it. It also refuses:
  - `connector_of` without `connector`, or the other way round;
  - one to three of the four columns of an attachment;
  - both kinds in one table, since the parent would then be named twice.
- **It gives** for each row the id, the prototype, the frame, the mirrored flag and the 3 × 4 matrix. `body.realize` is written with it, and so is [the reader for hosts](#the-reader-for-hosts).
- **Reserved names:** `scale`, `mate`, and every name that starts with `mate_` except the two above. All `place.*` ops refuse a collection that has one. Otherwise a graph of today could change its meaning when a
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

`place.mate`, `place.move` and `place.offset` give the same instances at other places: the ids stay. So there can be two versions of one table in a graph, and nothing in the ids tells them apart.

> Move first, then attach. Or move all tables of an assembly by the same `place.move`.

| What a graph does | Result |
|---|---|
| Poles get their ground heights by `place.offset`, then arms are attached to the moved poles | Right |
| Arms are attached to the poles, then `place.offset` moves the poles | The arms stay behind. Their `attached_to` still finds the poles |
| Afterwards `place.mate` again, with the arms and the moved poles | Right for the arms: `place.mate` also takes parts that are attached, and needs the offset again. The insulators on them have to be attached again too |
| Insulators are mated to the arms as they were before the arms' own `place.mate` | They stand on arms that aren't there |
| `place.move` on two of the three tables | The third stays behind |

- **No op notices this,** because an op sees one or two tables. The reader for hosts sees all of them and reports it.
- **`place.offset` can't move a whole assembly,** since it has a vector for each row. For ground heights: offset the stations or the poles, then attach the rest.

## Copying an assembly

- **Use its group again.** The second group node gives new ids for all rows, and every ref names a row of the same copy. The proof graph makes its second line in this way.
- **No op copies an assembly with new ids:**
  - `place.move` keeps the ids. An assembly and its moved version can't both be shown: the reader refuses one id in two tables.
  - `place.at` gives new ids, but it sees one table at a time. A ref to a row of another table can't follow, so it would go on naming the original. For this reason `place.at` drops the attachment. The copies of the
    arms then stand in the right places and aren't attached to anything, and a user's own ref to another table still names the original.

## The reader for hosts

`read_assembly` in `nodes/placement.h` takes all tables that a host shows together, such as poles, arms and insulators. A host calls it after the run, so nothing it finds can stop a run.

| It finds | Result | Why |
|---|---|---|
| One id in two tables, or a table given twice | **Error:** no list. The message has the id and both tables | The id is the key for picking and overrides. It would name two things |
| A table without the agreed columns, or without a prototype for its rows | **Error,** as in every op | Nothing can be drawn |
| An attached part whose parent isn't in any table | **Reported.** The part is in the list | A parent may be filtered out on purpose, or shown elsewhere |
| An attached part whose connectors don't meet | **Reported.** The part is in the list | Often a mistake, but the part can still be shown where it stands |
| An attached part, or its parent, whose prototype no longer has the connector | **Reported,** as connectors that don't meet | Someone replaced `prototype` after `place.mate` |

- **A report** has the table, the row and the reason. The host decides whether to show it.
- **When connectors meet:** the reader calculates both frames as `place.mate` does, with `mate_offset`. No coordinate of the origins may differ by more than 2⁻¹⁴ m (0.06 mm), and no component of the opposed z directions and
  the equal x directions by more than 2⁻²⁰.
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

## Refs follow

`place.at` and `place.connectors` make new rows from old ones. Both treat refs by one rule:

> A ref that names a row of the input is changed to what was made from that row. Any other ref stays.

- **After `place.at`:** a station's `next` names the next station. The pole's `next` names the next pole.
- **After `place.connectors`:** the insulator's `next` names the next insulator. Its connector `wire` has a `next` that names the connector `wire` of the next insulator.
- **Null stays null.** The last pole has no next one.
- **If the other instance has no connector of that name,** the ref becomes null. That can only happen if all connectors are asked for, without a name. With a name, every instance has to have it.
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
| After `place.mate`, `place.move`, `place.offset` | Kept |

**A consequence:** a pole and a sign at one station have the same draw key. Two `random.pick`s with the same seed and the same `name` then choose alike. Different values of `name` make them independent, as in plan 3.

## Mirroring

The instance's points are changed in this order: first y becomes −y if `mirrored` is set, then the frame turns and moves them. With x forward and z up, y is left, so mirroring swaps left and right.

| Case | Result |
|---|---|
| A connector of a mirrored instance | Its frame is the mirror image, and its row has `mirrored` set. Its x and z directions are true images; y is not, which the flag says |
| `place.at` on such a row | The new instance is mirrored too: a mirrored pole gets mirrored arms. With `mirror` = false it isn't, for a sign with text ([question 4](../2026-12-24-placement-record.md#for-the-owner)) |
| `place.mate` | Never changes the flag. A part that isn't mirrored stays so, also on a mirrored parent, and its connectors still meet the parent's |
| `place.move` with `mirrored` | Every flag is turned over and every frame becomes its mirror image. If all tables are moved in this way, the whole assembly is mirrored, signs included |

- **How to mirror single instances:** `attr.set` of `mirrored` on the frames, before `place.at`.
- **Another mirror plane** is this one and a turn: the plane across the direction of travel is left and right swapped and then half a turn about z.
- **Triangles** of a mirrored instance have to be wound the other way. The matrix has a negative determinant, which forgedcc's renderer already goes by [read].

## Room for joints (plan 9)

`place.mate` already writes the two connectors and the offset. The same table with these further columns holds a moving joint. They aren't built, but their names are reserved now.

| Column | Cells | Meaning |
|---|---|---|
| `mate` | `string` | `fastened`, `revolute` or `slider`. An attached row without this column is fastened |
| `mate_value` | `float` | The angle in degrees or the distance |
| `mate_min`, `mate_max` | `float` | The limits. A value outside is an error |

- **Example, a gate:** a row with the prototype `leaf`, `attached_to` = the post, `attached_connector` = `hinge`, `mate_connector` = `edge`, `mate_offset` = 0, `mate` = `revolute`, `mate_value` = 90, `mate_min` = 0, `mate_max` = 110.
- **`mate_offset` and `mate_value` of a slider** are both distances along z, and they add up. The offset is the fixed gap, the value is the motion.
- **The value goes into `frame`:** the turn about z, or the shift along z, comes between the parent's connector and the part's. A host that only draws never reads the `mate_` columns.
- **Joint motion is an input of the run** ([assemblies.md](../../design/procedural-generators/assemblies.md#minimum-version)). A new value runs the `place.*` ops after it again and no op that makes a body.
- **What plan 9 adds:** two items in the enum `mate`, inputs for values and limits, the check for loops, and exact sine and cosine, or angles given in another way. The reader for hosts has to include `mate_value` in its check.
