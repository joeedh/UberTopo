# Placement record: the table

Part of [procedural plan 4](../2026-12-24-placement-record.md), draft 1.

## The agreed columns

A placement record is a row of a `coll`. Its id is the instance's id. These columns have an agreed meaning; all others are the user's.

| Column | Cells | Needed | Meaning |
|---|---|---|---|
| `frame` | `frame` (new) | Yes | Where it is and how it is turned, in the space of the collection |
| `prototype` | `prototype` (new) | For an instance | What stands there. Rows without it are only frames, such as stations or connectors |
| `mirrored` | `bool` | No; missing means false | Left and right are swapped before the frame applies |
| `parent` | `ref` | No | The instance it is attached to, or null |
| `parent_connector` | `string` | No | The name of the connector there |
| `connector_kind` | `string` | No | Only in rows from `place.connectors`: what the connector's author called its kind |

- **One check for all ops** (`read_placements` in `nodes/placement.h`): it finds the columns and compares their cell types. An error says which column is missing or wrong, which columns there are,
  and which op makes it.
- **A reader for hosts** uses the same check. It gives for each row the id, the prototype, the frame, the mirrored flag and the 3 × 4 matrix. `body.realize` and later the list for coredcc are written
  with it.
- **Reserved names:** `scale`, `mate` and every name that starts with `mate_`. All `place.*` ops refuse a collection that has one. Otherwise a graph of today could change its meaning when a later
  plan gives them one.

## A collection or a type

| | `coll` with agreed columns | A type `place` |
|---|---|---|
| Filter, join, random choice, columns, `switch`, feedback | Work as they are | Each needs a version for `place`, or conversions both ways |
| Attributes per instance | Any column | The same table inside the type |
| Rename at a group's border, hash, saved form | Built in plan 3 | Written again, or passed on |
| A link of the wrong kind | Found when the op runs, with the missing column | Found before the run |
| Frames without a prototype (stations, connectors) | The same table with a column less | A second type, or an empty prototype |

**Kept: the collection.** The table shows one real disadvantage, the late error. A type wouldn't remove it: whether an instance has a `parent` would still only show in the run.

## Frames are never relative

`frame` is where the instance is in the space of the collection, not in the space of its parent.
- Each table can be read alone. A host needs no parents to draw it.
- Removing a parent moves nothing.
- Nobody has to find the ancestors of a row, so nothing has to guard against loops while doing so.
- **The price:** when a parent moves, its children are placed again. In a graph that happens by itself, since the children's node depends on the parents' node.

A frame may have any size of position. Where the whole collection stands in the world is the object's transform in the document (DEC-029), not part of any row.

## Parents

- **Parents are rows of an earlier collection.** Poles are made first, then arms on their connectors, then insulators on the arms'. So the order of the graph is the order of the assembly.
- **`parent` is a ref,** and groups rename it with the row it names (plan 3).
- **No loops:** `place.at` and `place.connectors` only name rows of their input, which existed before. `place.mate` refuses a parent that is among its own items. A user can still write a loop with `attr.set`
  on `parent`. No op of this plan follows more than one step, so it does no harm; plan 9 checks for it and reports the path.
- **A parent that was filtered out:** the child keeps its frame and its ref. `place.mate` and `attr.join` stop with an error that names the child's row if they need the missing parent.
- **To remove the children too:** join the parents' flag to the children by `parent`, and filter both. This has to happen before the parents are filtered, because `attr.join` refuses a missing row.

## Refs follow

`place.at` and `place.connectors` make new rows from old ones. Both treat refs by one rule:

> A ref that names a row of the input is changed to what was made from that row. Any other ref stays.

- **After `place.at`:** a station's `next` names the next station. The pole's `next` names the next pole.
- **After `place.connectors`:** the insulator's `next` names the next insulator. Its connector `wire` has a `next` that names the connector `wire` of the next insulator.
- **Null stays null.** The last pole has no next one.
- **If the other instance has no connector of that name,** the ref becomes null. That can only happen if all connectors are asked for, without a name. With a name, every instance has to have it.
- **The columns that `place.connectors` sets itself,** `parent` above all, are the exception: `parent` names the instance.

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
| `place.at` on such a row | The new instance is mirrored too. A mirrored pole gets mirrored arms |
| `place.mate` | Never changes the flag. A part that isn't mirrored stays so, also on a mirrored parent |
| `place.move` with `mirrored` | Every flag is turned over and every frame becomes its mirror image: the whole assembly is mirrored |

- **How to mirror single instances:** `attr.set` of `mirrored` on the frames, before `place.at`.
- **Another mirror plane** is this one and a turn: the plane across the direction of travel is left and right swapped and then half a turn about z.
- **Triangles** of a mirrored instance have to be wound the other way. The matrix has a negative determinant, which forgedcc's renderer already goes by [read].

## Room for joints (plan 9)

Not built. The same table with these further columns holds a moving joint. The names are reserved now.

| Column | Cells | Meaning |
|---|---|---|
| `mate` | `string` | `fastened`, `revolute` or `slider` |
| `mate_connector` | `string` | The part's own connector. The parent's is in `parent_connector` |
| `mate_value` | `float` | The angle in degrees or the distance |
| `mate_min`, `mate_max` | `float` | The limits. A value outside is an error |

- **Example, a gate:** a row with the prototype `leaf`, `parent` = the post, `parent_connector` = `hinge`, `mate` = `revolute`, `mate_value` = 90, `mate_min` = 0, `mate_max` = 110.
- **The value goes into `frame`:** the turn about z, or the shift along z, comes between the parent's connector and the part's. A host that only draws never reads the `mate_` columns.
- **Joint motion is an input of the run** ([assemblies.md](../../design/procedural-generators/assemblies.md#minimum-version)). A new value runs the `place.*` ops after it again and no op that makes a body.
- **What plan 9 adds:** two items in the enum `mate`, inputs for values and limits, the check for loops, and exact sine and cosine, or angles given in another way.
