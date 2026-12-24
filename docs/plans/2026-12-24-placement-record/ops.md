# Placement record: the ops

Part of [procedural plan 4](../2026-12-24-placement-record.md), draft 3.

- **All ops are `Exact`.** An input in brackets is optional. Inputs of the types int, float, bool, string and vec3 have a literal if nothing is linked. "Param" is a parameter; those marked ! are part of the graph's text.
- **Errors** name the op, and the row by its place and id, as in plan 3. Every op that makes rows checks their number before it allocates anything.
- **The check of the agreed columns** ([record.md](record.md#the-agreed-columns)) belongs to every op that reads a frame, a prototype or an attachment. Its errors aren't repeated below.
- **What to do with these ops:** [graphs for common tasks](#what-a-graph-looks-like).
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

## Collections and columns

| Op | Inputs and parameters | Outputs | Ids and draw keys | Errors |
|---|---|---|---|---|
| `attr.remove` | items: coll; (before): column_name. Param names: list of column_name | items: coll without these columns | Rows, ids and draw keys stay, in their order | A name that `items` doesn't have, with the names there are; a name twice |
| `column.has_ref` | a: column of refs | flags: column of bools, true where the ref isn't null. The rows are those of `a` | – | Another cell type |

- **`attr.remove`** knows no agreed columns. If it takes out one column of a group that belongs together, the next `place.*` op says so.
  - What it is for: a second column of frames, names that two tables have before a join, and [detaching a part](record.md#the-agreed-columns).
  - `column_name` is a new list type with one field, `name`, which is its key. So one node removes any number of columns.
- **`column.has_ref`** doesn't look whether the row that a ref names still exists. `attr.join` does.
- Both are in `nodes/` beside the ops of plan 3, and have nothing to do with placements.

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
| `place.mate` | items, parents: coll; connector, parent_connector: string; offset: float; (offsets): column of floats. Param type!: mate | items: coll with other frames | Kept | Kept |
| `place.move` | items: coll; by: frame; mirrored: bool | items: coll with other frames | Kept | Kept |
| `place.offset` | items: coll; (by): column of vec3; (heights): column of floats | items: coll, each moved by its own vector and height in the collection's space | Kept | Kept |
| `place.turn` | items: coll; (by): frame; (each): column of frames | items: coll, each turned in its own space | Kept | Kept |

**`place.set`** places one thing, for example a building in its frame (G1). It differs from the row in the generators' [nodes.md](../../design/procedural-generators/nodes.md):
- It takes only a prototype, not a body. A body goes through `proto.make.body` first.
- It has no input for a parent. Only `place.mate` attaches.

**`place.at`**
- All columns are carried along, and refs follow ([record.md](record.md#refs-follow)).
- The prototype comes from the input or from the column `prototype`. **Errors:** both are there; neither is.
- On rows of `place.connectors` the new instance stands with its origin on the connector and its z in the connector's direction. It is **placed, not attached**: it keeps `connector_of` and `connector`, which `place.mate` reads.
  To attach a part, give it a connector of its own and use `place.mate`.
- It drops `attached_to`, `attached_connector`, `mate_connector` and `mate_offset`, because the new instance isn't the one that was attached.
- **`mirror` = false:** the new instances aren't mirrored, whatever their rows say. This is for a sign with text on a mirrored pole. For single rows: [the column `mirrored`](record.md#mirroring).
  - A later `place.move` with `mirrored` mirrors them like everything else. Such a part has to be placed after that move.

**`place.connectors`**
- With a name, every instance has to have that connector. **Error:** `place.connectors: row 3 (id 0123…): its prototype has no connector "seat"; it has "base", "inner", "outer"`.
- With an empty name it gives all connectors of all instances. `filter` by `connector_kind` then chooses.
- It sets `frame`, `mirrored`, `connector_of`, `connector` and `connector_kind`. It leaves out `prototype` and the four columns of an attachment, and carries the other columns along. Refs follow.

**`place.mate`**
- Each item gets the frame at which its `connector` meets the parent's, face to face ([frames.md](frames.md#the-operations)). `offset` is a gap along the parent's z.
- **`offsets`** gives each row a gap of its own, and then `offset` isn't used, as with `b` and `number` of `column.math`. Without it several parts on one connector would all stand in one place. **Errors:** another cell type; no value for a row.
- **The parent** is the row of `parents` that the item's `connector_of` names, or `attached_to` if the part is attached already.
- **The parent's connector** is the input `parent_connector`. If that is empty, it is the item's column `connector`, or `attached_connector` if the part is attached already.
- **It writes** `attached_to`, `attached_connector` (the parent's connector that was used), `mate_connector` (the input `connector`) and `mate_offset`, and drops `connector_of` and `connector`.
- **Two meanings of one word:** the input `connector` is the part's own connector. The column `connector` names the parent's.
- **Mating again** a part that is attached, for example to moved poles, takes the parent and its connector from the columns. `connector` and `offset` have to be given again.
- The enum `mate` has only `fastened` (PD-009). Plan 9 adds to it.
- **Errors:** neither `connector_of` nor `attached_to`; a null ref; a parent that `parents` doesn't have; a parent that is among `items`; no connector of that name, on either side, with the row and the names there are; a second column of frames, as in `place.move`.
- It keeps `connector_kind`.

**`place.move`**
- It puts the frame `by` before each frame. With `mirrored` the whole collection is mirrored first.
- It works on rows without prototypes too, such as stations.
- **Error in all four ops that change frames** (`place.mate`, `place.move`, `place.offset`, `place.turn`): the collection has a second column of frames, for example `to_frame` from an `attr.join`. It would be left where it was, so the op refuses, and names it:
  `place.mate: items has a second column of frames, "to_frame", which would stay where it is; take it out with attr.remove, or do this before the attr.join`.
- **All tables of an assembly** have to go through the same `place.move` ([record.md](record.md#moving)).

**`place.offset`** is for ground heights (plan 8, and the input `heights` that G2's sketch had). It moves only its own rows, so it comes before anything is attached to them.
- `heights` moves along z. If both inputs are given, they add up. If neither is, the result is `items` as it was.
- **Why neither is allowed:** a group such as G2's line has an optional input for the ground. It can be passed on only to an optional input.
- The columns are matched by ids. Heights for stations therefore belong on the stations, before `place.at`, because the poles have other ids.

**`place.turn`**
- It turns each instance in its own space, by one frame for all rows (`by`) or by one for each row (`each`). `frame` becomes `frame` ∘ `by`, and `frame` ∘ m(`by`) for a mirrored instance. [Why, and a turn about any other point](record.md#turning).
- A position in `by` shifts the instance along its own axes.
- It works on rows without prototypes too, such as stations.
- **Errors:** both inputs or neither; `each` with another cell type; `each` without a value for a row; a second column of frames; a row that is attached, with its connector:
  `place.turn: row 0 (id 0123…): it is attached by its connector "base"; attr.remove of attached_to, attached_connector, mate_connector and mate_offset detaches it`.

## What a graph looks like

An arm on every pole:

```
poles     = place.at(stations, pole)
seats     = place.connectors(poles, "seat")
arms      = place.at(seats, arm)
arms      = place.mate(arms, poles, connector "base")
```

- **Rejected: `place.at` with an input for the part's own connector,** which would save the last node. There would then be two ways to fasten a part, and only one of them could become a joint.

### Several parts on each connector

Strings of discs hang on the arms, and each connector has its own number of them. `kinds` is a table with the columns `name` and `discs` (ints), for example from a list type. The rows carry `type`, the name of the pole's kind, and from the stations `number` and `next`.

```
all       = place.connectors(arms, "")
flags     = column.is(attr.get(all, "connector_kind"), "insulator")
seats     = filter(all, flags).match
counts    = column.lookup(attr.get(seats, "type"), kinds, "name", "discs")
seats     = attr.remove(seats, "number", "next")
rows      = series.each(seats, 0, counts)                      parent, number
rows      = attr.join(rows, from seats, by "parent", prefix "")  frame, mirrored, connector_of, connector, …
discs     = place.at(rows, disc)
gaps      = column.math(attr.get(discs, "number") mul 0.125)
discs     = place.mate(discs, arms, connector "foot", offsets gaps)
```

- **Why `attr.remove` comes first:** `series.each` writes `number` itself, and `attr.join` refuses a name twice. `next` would name a connector and not a disc.
- **With an empty prefix** the frame and the two columns of the connector arrive under their agreed names, so nothing has to be copied.
- **With a prefix such as "s_"** it works too, but takes more nodes: `attr.get` and `attr.set` for `frame`, `mirrored`, `connector_of` and `connector`, and then `attr.remove` of `s_frame`, or `place.mate` refuses.
- **Each disc is attached to the arm,** with its own `mate_offset`.
- Tried with 11 discs on 5 connectors, for both ways: the places are right bit for bit, and the reader for hosts reports nothing [run].

### Wires between poles with different connectors

Some arms have the connectors `inner` and `outer`, others only `inner`. A wire goes to the next arm where that has the same connector.

```
all       = place.connectors(arms, "")
ends      = filter(all, column.is(attr.get(all, "connector_kind"), "insulator")).match
linked    = column.has_ref(attr.get(ends, "next"))
from      = filter(ends, linked).match
pairs     = attr.join(from, from all, by "next", prefix "to_")
```

- `next` is null for the last pole, and where the next arm lacks the connector ([record.md](record.md#refs-follow)). So `is_last` isn't needed here. With `is_last` alone `attr.join` stops at the `outer` of the first arm.
- **A wire doesn't skip a pole.** If the arms 1 and 3 have `outer` and arm 2 doesn't, there is no wire on `outer`.
- Tried with three arms of which the middle one has no `outer`: two wires, both on `inner` [run].

### A random turn for each tree

```
headings  = a table with the columns name and x (vec3), for example 16 directions from a list type
pick      = random.pick(trees, seed, name "heading", choices: the 16 names)
x         = column.lookup(pick, headings, "name", "x")
turns     = column.frame(at: zeros, x)
trees     = place.turn(trees, each turns)
```

- `zeros` is a column of vec3: `column.math` of any column of numbers times 0, and `column.vec3` of it three times.
- **This works with the ops of this plan,** for as many directions as the table has.
- **For any angle an op for random numbers is missing:** `random.value` ([nodes.md](../../design/procedural-generators/nodes.md)), which plan 8 builds. Two of its numbers from −1 to 1 are the x and y of a direction.
  - Such directions aren't spread evenly: of 16 sectors the fullest got 1.7 times as many as the emptiest [run]. And both numbers could be 0, which `column.frame` refuses.
  - Plan 8 should therefore give `random.value` a way to make even directions, for example by drawing again until the point lies in the circle. That needs only multiplications and comparisons and so stays `Exact`.
- The draw key decides, so a tree keeps its turn when others are added.

## Not built here

| Op of the generators document | Why |
|---|---|
| `resolve` | Connectors are found by name. For ids from outside it comes with overrides |
| `body.realize` | Needs real bodies: plan 5 or 6. A test version for test bodies is in stage 5 |
| `curve.stations`, `array.linear`, `array.radial`, `wire.span`, `body.mirror` | Plan 6. They have to give a column `frame` with x along the path and z up, and stations also `next` and `is_last` |
| `frame.fit` | Plan 5 |
| `merge`, `group.map`, `seed.derive` | Plan 9 |
| `random.value` | Plan 8. [What a random turn needs from it](#a-random-turn-for-each-tree) |
| `logic`, `select` for columns of bools | The first plan that needs them, probably plan 5 |
| A size for each instance | Plan 8 (PD-019) |

## For the tests only

| Op | Inputs | Outputs |
|---|---|---|
| `body.realize` | items: coll | body: all instances copied. Ids from (instance id, inner id), triangles of mirrored instances turned over. It refuses a prototype that doesn't hold a body |
| `test.prototypes` | count: int; the parameter levels: bool | items: coll with `name` and `prototype`, a row for each number from 0. Each prototype holds a different element of the tests' small element type, with `levels` one from the document. With it stage 3 gets 10,000 prototypes in one table |
| `test.stations` | count: int; gap: float; turn_at: int | items: coll with `frame`, `number`, `next` (ref or null) and `is_last`. The path starts at 0 along x, and turns left by a quarter at station `turn_at`. The draw key comes from the number |

`body.realize` and `test.stations` are in `source/ubertopo/tests/support/proc/`, `test.prototypes` in `tests/support/proc_elements.h`.
- **Why `test.prototypes`:** a chain of 10,000 `proto.entry` has 50 million rows in its tables together, about 2.6 GB if a row takes 56 bytes (estimated). That is over the default limit of 2 GB.

## What changes in G2

G2's graph is in the tests only as text with guessed signatures (`tests/support/proc/generator_table.h`). Stage 5 gives it the real ones for the ops of this plan:

| Guess | Now |
|---|---|
| `proto.make(body, material)` | `proto.make.body`; the material becomes a column of the instances |
| `connector.add(proto, name, at, turn: vec4)` | Entries of the parameter `connectors`, or `connector.add` to a list if a number is linked |
| `resolve(proto, name)` and the type `ref.connector` | Gone |
| The type `place` | `coll` |
| `place.at(frames, proto, parent, heights)` | `place.at(frames, prototype)` on stations or on rows of `place.connectors` |
| Heights as an optional input of `place.at`, from the group's optional input `ground` | `place.offset` with `heights` on the stations, before `place.at`. `ground` stays an optional column of floats |
| Three frames in a row on each arm, by `series` | Three connectors of the arm. The other way would be [several parts on each connector](#several-parts-on-each-connector) |
| `place.mate(part, connector: ref, parent, parent_connector: ref, offset)` | With names |
| `mate` with three items | Only `fastened` |
| `place.connectors(place, name)` → frames | The same, with `next` following by itself |
