# Placement record: the ops

Part of [procedural plan 4](../2026-12-24-placement-record.md), draft 2.

- **All ops are `Exact`.** An input in brackets is optional. Inputs of the types int, float, bool, string and vec3 have a literal if nothing is linked. "Param" is a parameter; those marked ! are part of the graph's text.
- **Errors** name the op, and the row by its place and id, as in plan 3. Every op that makes rows checks their number before it allocates anything.
- **The check of the agreed columns** ([record.md](record.md#the-agreed-columns)) belongs to every op that reads a frame, a prototype or an attachment. Its errors aren't repeated below.
- **A calculated position that isn't finite** is an error in every op that calculates frames, with the row.

## Frames

| Op | Inputs | Outputs | Errors |
|---|---|---|---|
| `frame.make` | at: vec3; x: vec3 = 1 0 0; z: vec3 = 0 0 1 | frame | A direction that is 0 or not finite; x and z parallel |
| `frame.split` | frame | at, x, z: vec3 (both of length 1) | – |
| `column.frame` | at: column of vec3; (x), (z): columns of vec3; x_axis: vec3 = 1 0 0; z_axis: vec3 = 0 0 1 | values: column of frames. A direction without a column is the same for all rows | As `frame.make`, with the row; a column without a value for a row |
| `column.split_frame` | values: column of frames | at, x, z: columns of vec3 | Another cell type |

- None makes ids or draw keys. The rows of the columns are those of `at` or `values`.
- `frame.split` and `frame.make` aren't exact inverses of each other ([frames.md](frames.md#what-was-tried)).

## Prototypes

| Op | Inputs and parameters | Outputs | Ids and draw keys | Errors |
|---|---|---|---|---|
| `proto.make.TYPE` | content: TYPE; (before): connector. Param connectors: list of connector | prototype: proto | None listed | An empty name; two equal names; a connector's directions |
| `connector.add` | Made by `add_list`: (before): connector; name, kind, at, x, z | items: connector | – | – |
| `proto.entry` | (before): coll; name: string; prototype: proto | items: coll with `name` and `prototype`, the rows of `before` first | Id from the name; draw key from the name | An empty name; a name that is there already; `before` has other columns |
| `column.lookup` | keys: column of strings; from: coll. Param key!, value!: names of columns | values: the column `value` of the row whose `key` is equal | – | A key that `from` doesn't have; two equal keys in `from`; `key` isn't a column of strings |
| `switch.proto` | As every `switch` | value: proto | – | – |

`column.lookup` isn't about placements: it finds any value by a name, such as a height for each kind of wall.

## Placements

| Op | Inputs and parameters | Outputs | Ids | Draw keys |
|---|---|---|---|---|
| `place.set` | prototype: proto; frame: frame; mirrored: bool; key: int | items: coll with one row | New, one per node | From `key` |
| `place.at` | frames: coll; (prototype): proto; mirror: bool = true | items: coll, one row for each row of `frames`, in its order | New, from the row's id | Kept |
| `place.connectors` | items: coll; name: string | items: coll, one row for each connector asked for: by instance, then by name | New, from (instance id, name) | From (the instance's key, name) |
| `place.mate` | items, parents: coll; connector, parent_connector: string; offset: float. Param type!: mate | items: coll with other frames | Kept | Kept |
| `place.move` | items: coll; by: frame; mirrored: bool | items: coll with other frames | Kept | Kept |
| `place.offset` | items: coll; by: column of vec3 | items: coll, each moved by its own vector in the collection's space | Kept | Kept |

**`place.set`** places one thing, for example a building in its frame (G1). It differs from the row in the generators' [nodes.md](../../design/procedural-generators/nodes.md):
- It takes only a prototype, not a body. A body goes through `proto.make.body` first.
- It has no input for a parent. Only `place.mate` attaches.

**`place.at`**
- All columns are carried along, and refs follow ([record.md](record.md#refs-follow)).
- The prototype comes from the input or from the column `prototype`. **Errors:** both are there; neither is.
- On rows of `place.connectors` the new instance stands with its origin on the connector and its z in the connector's direction. It is **placed, not attached**: it keeps `connector_of` and `connector`, which `place.mate` reads.
  To attach a part, give it a connector of its own and use `place.mate`.
- It drops `attached_to`, `attached_connector`, `mate_connector` and `mate_offset`, because the new instance isn't the one that was attached.
- **`mirror` = false:** the new instances aren't mirrored, whatever their rows say. This is for a sign with text on a mirrored pole.
  - A later `place.move` with `mirrored` mirrors them like everything else. Such a part has to be placed after that move.

**`place.connectors`**
- With a name, every instance has to have that connector. **Error:** `place.connectors: row 3 (id 0123…): its prototype has no connector "seat"; it has "base", "inner", "outer"`.
- With an empty name it gives all connectors of all instances. `filter` by `connector_kind` then chooses.
- It sets `frame`, `mirrored`, `connector_of`, `connector` and `connector_kind`. It leaves out `prototype` and the four columns of an attachment, and carries the other columns along. Refs follow.

**`place.mate`**
- Each item gets the frame at which its `connector` meets the parent's, face to face ([frames.md](frames.md#the-operations)). `offset` is a gap along the parent's z.
- **The parent** is the row of `parents` that the item's `connector_of` names, or `attached_to` if the part is attached already.
- **The parent's connector** is the input `parent_connector`. If that is empty, it is the item's column `connector`, or `attached_connector` if the part is attached already.
- **It writes** `attached_to`, `attached_connector` (the parent's connector that was used), `mate_connector` (the input `connector`) and `mate_offset`, and drops `connector_of` and `connector`.
- **Two meanings of one word:** the input `connector` is the part's own connector. The column `connector` names the parent's.
- **Mating again** a part that is attached, for example to moved poles, takes the parent and its connector from the columns. `connector` and `offset` have to be given again.
- The enum `mate` has only `fastened` (PD-009). Plan 9 adds to it.
- **Errors:** neither `connector_of` nor `attached_to`; a null ref; a parent that `parents` doesn't have; a parent that is among `items`; no connector of that name, on either side, with the row and the names there are; a second column of frames, as in `place.move`.

**`place.move`**
- It puts the frame `by` before each frame. With `mirrored` the whole collection is mirrored first.
- It works on rows without prototypes too, such as stations.
- **Error in all three ops that change frames** (`place.mate`, `place.move`, `place.offset`): the collection has a second column of frames, for example `to_frame` from an `attr.join`. It would be left where it was, so the op refuses.
  Move first, then join.
- **All tables of an assembly** have to go through the same `place.move` ([record.md](record.md#moving)).

**`place.offset`** is for ground heights (plan 8, and the input `heights` that G2's sketch had). It moves only its own rows, so it comes before anything is attached to them.

## What a graph looks like

An arm on every pole:

```
poles     = place.at(stations, pole)
seats     = place.connectors(poles, "seat")
arms      = place.at(seats, arm)
arms      = place.mate(arms, poles, connector "base")
```

- **Rejected: `place.at` with an input for the part's own connector,** which would save the last node. There would then be two ways to fasten a part, and only one of them could become a joint.

## Not built here

| Op of the generators document | Why |
|---|---|
| `resolve` | Connectors are found by name. For ids from outside it comes with overrides |
| `body.realize` | Needs real bodies: plan 5 or 6. A test version for test bodies is in stage 5 |
| `curve.stations`, `array.linear`, `array.radial`, `wire.span`, `body.mirror` | Plan 6. They have to give a column `frame` with x along the path and z up, and stations also `next` and `is_last` |
| `frame.fit` | Plan 5 |
| `merge`, `group.map`, `seed.derive` | Plan 9 |

## For the tests only

| Op | Inputs | Outputs |
|---|---|---|
| `body.realize` | items: coll | body: all instances copied. Ids from (instance id, inner id), triangles of mirrored instances turned over. It refuses a prototype that doesn't hold a body |
| `test.stations` | count: int; gap: float; turn_at: int | items: coll with `frame`, `number`, `next` (ref or null) and `is_last`. The path starts at 0 along x, and turns left by a quarter at station `turn_at`. The draw key comes from the number |

Both are in `source/ubertopo/tests/support/proc/`.

## What changes in G2

G2's graph is in the tests only as text with guessed signatures (`tests/support/proc/generator_table.h`). Stage 5 gives it the real ones for the ops of this plan:

| Guess | Now |
|---|---|
| `proto.make(body, material)` | `proto.make.body`; the material becomes a column of the instances |
| `connector.add(proto, name, at, turn: vec4)` | Entries of the parameter `connectors`, or `connector.add` to a list if a number is linked |
| `resolve(proto, name)` and the type `ref.connector` | Gone |
| The type `place` | `coll` |
| `place.at(frames, proto, parent, heights)` | `place.at(frames, prototype)` on stations or on rows of `place.connectors`; heights by `place.offset` |
| Three frames in a row on each arm, by `series` | Three connectors of the arm |
| `place.mate(part, connector: ref, parent, parent_connector: ref, offset)` | With names |
| `mate` with three items | Only `fastened` |
| `place.connectors(place, name)` → frames | The same, with `next` following by itself |
