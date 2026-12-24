# Evaluator core: collections, columns and the stage 0 ops

Part of [procedural plan 3](../2026-12-23-evaluator-core.md), draft 3. The code goes to `source/ubertopo/proc/nodes/`.

## The two value types

- **`coll`:** rows. Each has a persistent id, a draw key (below) and named columns. A column has one type: bool, int, float, string, a
  vector or `ref`. No two rows have the same id. The ids of a `ref` column are mentions in the sense of `IdList`, so levels and pairs work
  for them already.
- **`column`:** the values of one column with the ids of its rows as mentions. An op that takes a collection and a column matches rows by
  id and fails if an id is missing. Matching by position would mix two collections of equal length without an error.
- **Columns are kept sorted by name,** so there is no order of columns that could make two equal collections differ.
- **No column has NaN or infinity.** The runner checks only values with literals, so each op that computes checks its own results.
- Both types need all five `TypeFns`, the text form included. The draw keys are part of that text and of the hash.

**Rows keep the order in which an op made them.** This differs from the generators document (draft), which says that collections are always
in key order:
- Leaving a group changes every id to a hash. Rows sorted by id would have another order outside the group than inside.
- `curve.polyline` needs the points of a path in path order.
- The order is part of the value and of its hash. No op may make an id from a row's place.

## Draw keys

**The problem in draft 1:** `random.pick` drew from a row's id. An id contains the depth of the group, so the same group with the same seed
picked other windows at depth 2 than at depth 1. PD-002 says that such instances come out identical.

**The rule:** every row has a draw key, a `Hash128` without a depth and without a NodeId. It isn't an id, so it doesn't change at a group's border.

| Where the row comes from | Its draw key |
|---|---|
| `series` | H("number", number) |
| `series.each` | H("each", the parent's draw key, number) |
| `NAME.rows` | H("entry", the entry's discriminator, which says key or place). Without a key, an insert changes the picks of the entries after it, as it changes their ids. The bridge's warning says both |
| A document | The row's own id. Ids from a document are the same at every depth. No op of this plan makes such rows, so plan 6 tests it |
| `filter`, `attr.*`, `switch` | That of the input row (`items`, not `from`) |

- **`random.pick` draws from** the seed, its `name` and the draw key: a litestl `rng::Stream` keyed by H(seed, name), with the draw key as
  the element.
- **Two rows with equal draw keys get the same draw.** That isn't an error. It follows from PD-002, and it is what makes two instances agree.
  - Within one collection it can't happen with the ops of this plan: numbers, keys and document ids are unique where they are made.
  - Two `series` in one graph have the same keys. Two `random.pick` nodes that should differ get different names or seeds.
  - The first op that puts the rows of two collections into one is `merge` (plan 9). It has to say whether it changes the keys.
- **Breaking ties** by place or by id was rejected. A place changes with every insert, and an id brings the depth back.
- **A requirement for later plans:** an op that makes rows has to supply their draw keys, without a depth or a NodeId in them. This concerns
  `body.elements` (plan 5), `curve.stations` and `place.connectors` (plan 6), and scatter (plan 8). For plan 5 it is real work: the ids of a
  body's faces contain a depth, so the body has to keep something else for each face. A `coll` can't be made without keys, so an op can't forget them.

**Tried with litestl's generator,** 5 storeys of 40 bays, three choices with weights 5, 3 and 1:

| Drawn from | Picks of 200 that differ between depths 1 and 2 | Between 2 and 3 | Inside and outside the group |
|---|---|---|---|
| The id (draft 1) | 119 | 122 | 122 |
| The draw key | 0 | 0 | 0 |

200,000 draw keys gave 200,000 different values, and the choices came out as 111,419, 66,157 and 22,424, which fits the weights.

## An op for each type

- coredcc's sockets have one fixed type, and a link in the text needs the same type at both ends.
- An op that takes a number or a column would need sockets that change their type. Nothing in G1 to G3 is impossible without it: it
  costs names in the op table, not nodes in a graph.
- `math.*` is for numbers, `column.*` for columns.

## The ops

"Kept" means that the ids and draw keys are those of the input. `!` marks a structural parameter, `?` an optional input.

| Op | Inputs; parameters → outputs | Ids of the rows | Order of the rows | Needed by |
|---|---|---|---|---|
| `math.add`, `sub`, `mul`, `div` | exist | – | – | all |
| `math.compare` | a, b: float; op! → flag: bool | – | – | G1 (levels of detail) |
| `vec.make2`, `vec.make3` | x, y (, z): float → value | – | – | G2 |
| `vec.split3` | value: vec3 → x, y, z | – | – | G2 |
| `NAME.rows` | before: NAME?; items: NAME → items: coll | (discriminator) | That of the list | G1 |
| `series` | first, count: int → items: coll with `number` | (number) | By number | G1, G2 |
| `series.each` | parents: coll, first: int, counts: column → items: coll with `parent` (ref), `number` | (parent id, number) | By parent in its order, then by number | G1 |
| `attr.get` | items: coll; name! → values: column | Kept | Kept | G1, G2 |
| `attr.set` | items: coll, values: column; name! → items | Kept | Kept | G1, G2 |
| `attr.join` | items, from: coll; by!, prefix! → items | Those of `items` | That of `items` | G1, G2 |
| `column.math` | a: column, b: column?, number: float; op! → values | Kept | Kept | G1, G2 |
| `column.floor` | a: column → values: int column | Kept | Kept | G1 |
| `column.vec3` | x, y, z: column → values | Kept | Kept | G2 |
| `column.compare` | a: column, b: column?, number: float; op! → flags | Kept | Kept | G1, G2 |
| `column.is` | a: column of strings, text: string → flags | Kept | Kept | G1 (walls by class) |
| `filter` | items: coll, flags: column → match, rest | Kept | Kept in both | G1, G2 |
| `random.pick` | items: coll, seed: int, before: choice?; name!, choices: choice → values: column of strings | Kept | Kept | G1 |
| `switch.TYPE` | choice: bool, no, yes: TYPE → value | Kept | Kept | G1, G2 |

- **`NAME.rows`** is the source op: it turns a list parameter into a collection with a column for each field. An enum field becomes a column of
  strings with the items' names. `add_list_rows()` adds it for a list type that needs it. Entries that repeat a key are refused as in
  [lists.md](lists.md).
- **`attr.get`** with a name that the collection doesn't have is an error. It names the columns that exist.
- **`attr.set`** on a name that exists replaces that column, also with another type.
- **`attr.join`** copies all columns of `from`, with the prefix. `by` has to name a `ref` column. A null `ref`, a `ref` to a row that `from` doesn't
  have, or a name that is taken is an error.
- **`random.pick`:** `choice` is a list type with `item` (string) and `weight` (float). No entries, a negative weight, or a sum that is 0 or
  not finite is an error. A weight of 0 is never picked.
- **`column.scale`** of the spike's table goes: it is `column.math` with a number.
- **`series`** and **`series.each`** refuse a negative count and a number beyond 64 bits. `RunLimits::max_ids` limits the rows.
- **`attr.set` acts on a `coll` only.** G1 also sets attributes on a body, which is an op of plan 5.
- **G2's `is_last`** is a column of bools. `filter` takes it as it is and G2 uses `rest`, so nothing compares a bool with a number.

## Types, results and errors of `column.*`

If `b` is linked, `number` isn't used. `b` has to have the same rows as `a`; they are matched by id.

| Op | `a` | With | Result | Errors |
|---|---|---|---|---|
| add, sub, mul, min, max | int | b: int | int | Overflow of 64 bits |
| add, sub, mul, min, max | int or float | `number`, or an int and a float column, or two float ones | float | A result that isn't finite |
| div | int or float | any of these | **always float** | A divisor of 0; a result that isn't finite |
| `column.floor` | float | – | int | A result beyond 64 bits |
| `column.floor` | int | – | the same | – |
| `column.compare` (less, equal, greater) | int | b: int | bool, compared as ints | – |
| `column.compare` | int or float | the other cases | bool, compared as floats | – |
| `column.is` | string | text | bool, equal bytes | – |
| `column.vec3` | int or float | the same | vec3 | – |

- **Every other combination is an error** that names the op, the column's type and the input. Bools, vectors and refs don't take part in arithmetic.
- **An error of one row** names the row's id and place. The whole op fails, as every error ends the run.
- **An int becomes a float** rounded to the nearest double, as on a link.
- **There is no int division.** Divide, then `column.floor`.
- **`min` and `max` with a number give floats,** also for an int column. So a count is first limited and then rounded down: `max`, then `floor`.
- **min and max** keep `a` when both are equal, so -0 and +0 are decided.
- **`column.floor` has no tolerance.** 1.2 / 0.4 is 2.9999999999999996, so three bays of 0.4 in a wall of 1.2 would come out as two. A graph that
  counts what fits adds a small number first, as the [proof](proof.md) does.
- **The same trap on a link:** a float linked to an int input such as `series.count` loses its fraction without a message, so 1.2 / 0.4 gives 2 there.
- **An empty column has a type** and gives an empty result of the type above.

## Stage 0 nodes not built here

| Node | Where | Why that is safe |
|---|---|---|
| `logic`, `select` | The first plan that needs one, likely 5 | Ordinary ops |
| `random.value`, `aggregate` | 8 (G4) | Ordinary ops. The path of G4 is the first to use `aggregate` |
| `seed.derive`, `merge` of collections | 9 (G5) | Ordinary ops; `merge` has to decide about draw keys |
| A split for columns of vectors | 5 | G1 gets a wall's height from a normal or a point only once bodies exist |
| `resolve` for a connector's name | 4, with connectors | An ordinary op whose `Ref` comes from the ids of its input |
| `resolve` for an id from outside | The plan for overrides | [runner.md](runner.md) fixes the form of such an id |
| `group.map` | 9 | Only G5 uses it. An element's id would take the place of a group's NodeId in the rule of levels and in the paths of feedback state. That needs a plan and a test of its own |

**G2's wires belong to plan 6.** G2 joins by `next`, which names a station, while `from` holds connector rows with ids of their own. `attr.join` would
refuse that. `place.connectors` has to give a `ref` to the matching connector of the next instance.

`input`, `output`, `literal` and `group` exist as parts of the IR.
