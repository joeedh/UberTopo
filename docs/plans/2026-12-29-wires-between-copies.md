# Wires between copied masts

- **Status:** draft 1, not pressure-tested and not approved. Nothing is built.
- **Where it comes from:** the open point "An op that gives a table back out of an assembly" in the [task list](procedural-tasklist.md#from-plan-9), and the doubts of [stage 4 of plan 9](2026-12-28-small-site-outcome/stage-4-copies.md#doubts).
- **Marks:** [read] in the source at `b74b058`, [inferred] from the source. Nothing was run for this draft.

## 1. Summary

- A mast can be put together once and copied to many places, each copy with its own pose. Wires from one copy to the next can't be made.
- The task list says that one op is missing, which gives a table back out of an assembly. **That op alone isn't enough.** It gives all insulators of all masts in one table, but nothing says which insulator of the next mast a wire goes to.
- **Proposed:** three small ops.

| Op | What it does |
|---|---|
| `assembly.table` | Gives one table of an assembly, by its name |
| `assembly.place_linked` | Copies like `assembly.place`. Each part also gets a link to the same part in the next copy |
| `attr.next` | Gives each row of a table a link to the row after it. Hand-placed masts need it, as only `curve.stations` makes such links today |

- After that, the wires are made like those of the [power line](../design/procedural-barriers.md), with the ops that exist.
- No existing op, kept text or saved graph changes.

## 2. For the owner

1. **Should copying with links be an op of its own, `assembly.place_linked`?** I recommend it. `assembly.place` can't get another input, because saved graphs use it (PD-017, PD-028). The price is two ops that do nearly the same.
2. **Should `attr.next` be part of this plan?** I recommend it. Without it, wires work between masts at even distances along a line, but not between masts that somebody placed one by one, for example with `pan` angles by name.

## 3. Why a table alone isn't enough

A wire needs a pair: this insulator, and the one at the same place on the next mast.

- **`copy_of` leads from a part to the row of its mast,** and that row can have `next`. So a graph can find the next mast's row, but not the part on it.
- **Nothing in the copied tables says which original a part comes from.** Its id is a hash, and refs between parts lead to the same copy [read: `copy_refs`].
- **Finding it by a text doesn't work in general.** `column.lookup` finds rows only by a text, stations have no text of their own, and no op makes a text from a number [read: `all_ops.txt`].
- **`assembly.place` knows the answer while it copies.** It has the id of every part in every copy in one list [read: `CopiedParts::at`].

## 4. The ops

### `assembly.table`

`parts`: assembly, `name`: string → `items`: collection

- The result is the table as it is in the assembly. Rows, order, ids, draw keys and columns stay. It shares the memory.
- **An unknown name is an error** that lists the names that there are.
- **The keys of the copies stay,** because they are found by the parts' ids [read: `find_copy_row_keys`].
- **If a graph outputs the assembly and the table,** each part is drawn once, as with any placement that is in two outputs.

### `assembly.place_linked`

The inputs, the parameter `poses` and the output of `assembly.place`, and the parameter `link`: the name of a column of refs in `frames`, for example `next`.

- Every table of the result gets a column with this name.

| The link of the mast's row | The link of its parts |
|---|---|
| Another row of `frames` | The same part in that row's copy |
| Empty, as for the last mast of an open line | Empty |
| A row that isn't in `frames`, for example because it was filtered out | The same ref. A later `attr.join` reports it, as it does today for the poles of a power line |

- **Errors:** `frames` has no such column, it isn't one of refs, the name is empty or one that placements use (`frame`, `copy_of`, `attached_to` and so on), or a table of the assembly has a column with this name already.
- Everything else is as in `assembly.place`. Both use the same code.
- It sets `OpDef::copy_rows_input`, so a clicked part has its `copyRowKey`.

### `attr.next`

`items`: collection, `closed`: bool = false, parameter `name` → `items`: collection

- A new column `name` with a ref to the row after it. The last row has an empty ref, or with `closed` one to the first row.
- With one row and `closed`, the ref is empty, because a wire can't go from a mast to itself.
- A column that is there already is replaced, as in `attr.set`.

## 5. How a graph uses them

| Step | Ops |
|---|---|
| 1. Put one mast together | As today, with joints. Its insulators have a connector for the wire |
| 2. Places | `curve.stations`, or `place.points` and `attr.next` with the name `next` |
| 3. Copy | `assembly.place_linked` with `link` = `next` and `poses` |
| 4. The insulators | `assembly.table` with their name |
| 5. Pairs | `place.connectors`, `column.has_ref` of `next`, `filter`, `attr.join` with `by` = `next` and `prefix` = `to_` |
| 6. Wires | `wire.span` |
| 7. Put them back | `assembly.add` with the copied assembly as `before` |

- **Steps 5 and 6 are those of the power line,** without a change. `place.connectors` turns a link between two parts into one between their connectors of the same name [read: `carry_columns`].
- The ends of the wires follow the poses, because the pairs come from the copied parts.
- A wire inside one mast that has to follow its pose, such as a stay from pole to arm, needs no `next`. It joins two tables of the copied assembly by `attached_to` or `connector_of`.

## 6. The key of parts that are made after the copying

[The guide for ops](../design/procedural-placements.md#for-people-who-write-an-op) asks this plan how a part gets its key if another op made it from a copied one. An example is a lamp on the connector of a copied arm.

- **Such parts get no `copyRowKey`.** They keep the column `copy_of`, which leads to the mast's row.
- **The graph can give them a `rowKey`:** `attr.join` with `by` = `copy_of` and `from` = the places, then `attr.set` of the joined key as `key`. A click then gives the mast's key, and `rowsOf` in forgedcc finds its rows with it.
- **Wires need none,** because nobody can click a wire as a face today.
- **Rejected for now:** the evaluator could follow `copy_of` by itself. Two copyings can have the same rows with different keys, so it would have to notice that and give nothing. It can be added later without a change to a graph.

## 7. Stages

| Stage | What | Has to prove |
|---|---|---|
| 1 | The three ops in UberTopo, with tests, a kept graph of posed masts with wires, and the guides | Both ends of every wire are at the connectors that it should join, for random masts, poses, mirrored copies and links. The result of `assembly.place_linked` without its new column has the same content as that of `assembly.place`, apart from the ids. The keys stay through `assembly.table`, also in nested groups. All old hashes and kept texts stay |
| 2 | forgedcc: the pin, a test by script, a picture, and the guide for scripts | Turn one mast's arm by script. Only the wires at that mast change |

Then a pull request in each repository.

## 8. Rejected

| Way | Why not |
|---|---|
| Only `assembly.table` | Section 3 |
| `assembly.table` numbers the parts of each copy, and another op pairs equal numbers | Wrong pairs without an error if a graph filtered some parts out first |
| An op that finds the pairs afterwards from the draw keys | It needs the original assembly as another input, and draw keys can be there twice |
| `wire.span` takes an assembly | It would only help wires, and `wire.span` can't change either |
| Place the parts without `assembly.place` | This works today and stays possible. But the graph has to put the mast together in terms of all masts |

## 9. Costs and risks

- **Time:** one more column of refs for each table. I expect less than the 37 to 50 ms that 10,000 masts of 4 parts take today [inferred].
- **Memory:** 16 bytes for each part.
- **Every table gets the link,** also those that need none. It is simpler than a list of tables.
- **Wires on uneven ground** take most of the time, as in the power line: about 0.17 ms for each different one. With poses nearly every wire is different.
- **A wire can still hang into the ground or through another mast.** Nothing reports it.
