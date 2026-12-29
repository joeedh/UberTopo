# Wires between copied masts

- **Status:** draft 2, after a [pressure test](2026-12-29-wires-between-copies/pressure-test.md) of draft 1 that changed the design. Not approved, and nothing is built.
- **Where it comes from:** the open point "An op that gives a table back out of an assembly" in the [task list](procedural-tasklist.md#from-plan-9), and the doubts of [stage 4 of plan 9](2026-12-28-small-site-outcome/stage-4-copies.md#doubts).
- **Marks:** [read] in the source at `b74b058`, [prototype] run in a pressure test, [inferred] from the source.

## 1. Summary

- A mast can be put together once and copied to many places, each copy with its own pose. Wires from one copy to the next can't be made in a practical way.
- **Proposed:** two small ops.

| Op | What it does |
|---|---|
| `assembly.table` | Gives one table of an assembly, by its name |
| `attr.join_equal` | Finds for each row of a table the row of another table that is equal in the columns that the user names, and adds that row's columns |

- **How they give wires:** each insulator knows its mast and the name of its place on the mast. The other end of its wire is the insulator with the same place name on the next mast.
- The same op also joins parts within one mast, for example a stay from pole to arm that follows the pose.
- No existing op, kept text or saved graph changes.

## 2. For the owner

1. **Should the pairs come from a general join, `attr.join_equal`, and not from a second copying op that links the copies?** I recommend the join. The [linking op](#8-rejected) of draft 1 saves the user one name on the original mast. But it can't connect two kinds of mast in one line, such as a tension tower among plain masts.
2. **Is it all right that masts placed one by one get their order from a line through them?** I recommend it for now. `curve.polyline` through the places and `curve.stations` give each mast its successor today. The masts then face along the line, and `place.turn` turns them. An op that links the rows of a list in their order can be added at any time.

## 3. The ops

### `assembly.table`

`parts`: assembly, `name`: string → `items`: collection

- The result is the table as it is in the assembly. Rows, order, ids, draw keys and columns stay. It shares the memory.
- **An unknown name is an error** that lists the names that there are.
- **The keys of the copies stay,** because they are found by the parts' ids [prototype].

### `attr.join_equal`

`items`: collection, `from`: collection, optional `before`, parameters `columns` and `prefix` → `match` and `rest`: collections

- **`columns` is a list** with two fields: `column`, a column of `items`, and `other`, the one of `from` that has to be equal. An empty `other` means the same name. `before` takes entries from an op `equal.add`, as other lists do.
- **`match`** has the rows of `items` with a partner, and the partner's columns with `prefix` before their names. Ids, draw keys and order stay.
- **`rest`** has the rows without a partner, unchanged. For wires this is the last mast of an open line, and every mast whose next one was filtered out.
- **Two columns are comparable** if both are refs, texts, whole numbers or flags. Floats aren't, because calculated ones are seldom equal.
- **An empty ref has no partner,** also if the other side has an empty one.
- **Errors:**
  - An empty list, a missing column, or two columns of different types.
  - Two rows of `from` that both fit one row of `items`. The message has all three rows and the columns that were compared.
  - A joined column whose name is there already, as in `attr.join`.

## 4. How a graph uses them

| Step | Ops |
|---|---|
| 1. Put one mast together | As today, with joints. Each insulator gets a text column `slot`, such as `left`. It can be a copy of the column `connector`, which has the name of the arm's connector |
| 2. Places | `curve.stations`. They have `next` |
| 3. Copy | `assembly.place` with `poses`, for each kind of mast from its own part of the places |
| 4. Insulators | `assembly.table` with their name |
| 5. Wire ends | `place.connectors` |
| 6. The next mast | `attr.remove` of `frame` from the places, then `attr.join` with `by` = `copy_of` and `prefix` = `mast_`. The ends now have `mast_next` |
| 7. Pairs | `attr.join_equal` of the ends with themselves: `mast_next` = `copy_of` and `slot` = `slot`, `prefix` = `to_` |
| 8. Wires | `wire.span` on `match` |
| 9. Put them back | `assembly.add` with the copied assembly as `before` |

- **Two kinds of mast:** steps 3 to 6 once for each kind. Step 7 then once for each pair of kinds, with the ends of one as `items` and those of the other as `from`. No op puts two tables together today (`merge` is on the [task list](procedural-tasklist.md#from-plan-9)), so two kinds need four joins and four `wire.span`.
- **From a connector `out` to `in` of the next mast:** two tables of ends, and `slot` or `copy_of` as above.
- **Within one mast:** the ends of the two tables, joined by `copy_of` = `copy_of`, and by `slot` if a mast has more than one.
- **If the author forgets `slot`,** a mast with one insulator still works. With more there are several partners, and that is an error and not a wrong wire.

## 5. The key of parts that are made after the copying

[The guide for ops](../design/procedural-placements.md#for-people-who-write-an-op) asks this plan how a part gets its key if another op made it from a copied one, such as a lamp on the connector of a copied arm.

- **Such parts get no `copyRowKey`.** They keep the column `copy_of`, which leads to the mast's row.
- **The graph can give them a `rowKey`:** step 6 above also brings `mast_key`. `attr.set` writes it into `key`. It replaces a key that the part had itself.
- Stations have `corner` and no `key`. It has the name of the point, and is empty between the points.
- **Wires need none,** because nobody can click a wire as a face today.
- **Rejected for now:** the evaluator could follow `copy_of` by itself. Two copyings can have the same rows with different keys, so it would have to notice that and give nothing. It can be added later without a change to a graph.

## 6. Stages

| Stage | What | Has to prove |
|---|---|---|
| 1 | The two ops in UberTopo with `equal.add`, tests, a kept graph of posed masts of two kinds with wires, and the guides | Both ends of every wire are at the connectors that it should join, for random masts, poses, mirrored copies, two kinds, open and closed lines. The join equals a simple search over all pairs of rows. The keys stay through `assembly.table`, also in nested groups. All old hashes and kept texts stay |
| 2 | forgedcc: the pin, a test by script, a picture, and the guide for scripts | Turn one mast's arm by script. Only the wires at that mast change |

Then a pull request in each repository.

## 7. Costs and risks

- **`attr.join_equal` looks rows up by a hash,** so its time grows evenly with the rows.
- **Wires on uneven ground** take most of the time, as in the power line: about 0.17 ms for each different one. With poses nearly every wire is different.
- **More nodes than the power line:** four more for each kind of wire. A group can hold them.
- **A wire can still hang into the ground or through another mast.** Nothing reports it.
- **A row in `rest` isn't reported.** A misspelled `slot` on one of two kinds of mast gives missing wires without an error. The guide shows how to look at `rest`.

## 8. Rejected

| Way | Why not |
|---|---|
| `assembly.place_linked`, a copying op that gives each part a link to the same part of the next copy (draft 1) | It works, but not with two kinds of mast in a line, not from `out` to `in`, and not for stays within a mast [prototype]. It would be a second op that nearly does what `assembly.place` does |
| Only `assembly.table` | It is possible: join texts to one name for each insulator, and find the frame with `column.lookup` [prototype]. It takes about 14 nodes, and stations without a name need their number spelled out by further nodes |
| `attr.next`, a link to the following row | Section 2, question 2. It also links the last mast of one row to the first of another without an error [prototype] |
| `wire.span` takes an assembly | It would only help wires, and `wire.span` can't change, because kept texts have it |

## 9. What the pressure test changed

The [report](2026-12-29-wires-between-copies/pressure-test.md) has the details.

| Finding on draft 1 | Change |
|---|---|
| Two kinds of mast in one line can't be linked | A join takes the place of the linking op |
| "One op alone isn't enough" was wrong | Section 8 has the way, and why it isn't practical |
| The recipe for a wire within a mast failed: `place.connectors` removes `attached_to` | It uses the join |
| The key recipe failed: `frame` was joined too | `frame` is removed from the places first |
| Masts placed one by one can get `next` today | `attr.next` isn't needed |
| A link column took 32 bytes for each part, not 16 | No such column any more |
