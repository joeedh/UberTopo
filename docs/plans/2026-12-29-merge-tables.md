# Plan: putting two tables together (`merge`)

- **Status:** both stages are **built**: the op ([outcome](2026-12-29-merge-tables/stage-1-op.md)), merged in [UberTopo#67](https://github.com/joeedh/UberTopo/pull/67), and forgedcc ([outcome](2026-12-29-merge-tables/stage-2-forgedcc.md)). This is draft 2, after a [pressure test](2026-12-29-merge-tables/pressure-test.md) with a prototype. **Approved** with both recommendations on 2026-12-29 ([PD-048](../procedural-decisions.md#pd-048-two-tables-are-put-together-with-merge-2026-12-29)). [What changed](#what-the-pressure-test-changed).
- **Where it comes from:** the [wires between copied masts](2026-12-29-wires-between-copies.md) (PD-047). A line with two kinds of mast needs four joins and four `wire.span`, because no op puts two tables together. `merge` was [put off in plan 9](2026-12-28-small-site.md#for-the-owner) until a generator needs it.
- **Marks:** [read] means that it is in the code, [prototype] that a throwaway program showed it, [inferred] that it follows from the code but nobody has run it.

## Summary

- One new op, `merge`. It gives a table with the rows of `first`, and after them those of `second`. It is the opposite of `filter`.
- Rows keep their ids, their random numbers and their values, so refs to them still work.
- An id that is in both tables is an error.
- A column that only one table has is an error too, unless the graph says to leave such columns out.
- A line with two kinds of mast then needs one join and one `wire.span`. The 18 wires are the same to the last bit as with four of each [prototype]. With three kinds it would be one instead of nine.

## For the owner

1. **What happens to a column that only one of the tables has?** For example, trees have a crown width and lamps don't.
   - **a. An error that names the columns, and a switch `common_only` that leaves them out. Recommended.** Nothing gets lost unless the graph asks for it.
   - b. Fill the gaps with 0 or an empty text. Then nobody can tell a real 0 from a gap.
   - c. Always leave them out. A misspelled column would disappear without a message.
   - **The switch leaves out all such columns, not only the one you have in mind.** It can drop the `class` that makes a door a door, or the `key` that leads from a clicked part to its row. So the error first suggests taking out the named columns with `attr.remove`, and only then the switch.
   - In all three, columns such as `scale` and `mirrored` are filled in, because a part without them has a known size and isn't mirrored.
2. **May rows from the two tables draw the same random numbers?** Two tables that each count from 0 have the same random numbers in row 0, in row 1 and so on. After merging, tree 5 of one and tree 5 of the other would get the same height if the height is drawn then.
   - **a. Yes, and the guide says so. Recommended.** Splitting a table, changing one part and merging it again then changes no random number. To get different numbers, draw them before merging, each table with its own seed.
   - Faces of joined bodies get their random numbers from the parts, so drawing earlier doesn't help there. Such parts can stay in separate tables of the assembly.
   - b. Give the rows of the second table new random numbers. Then splitting and merging changes how those rows look.

## The op

```text
op merge 1 exact in first:coll in second:coll in common_only:bool=false out items:coll
```

| What | Rule | Why |
|---|---|---|
| Rows | Those of `first` in their order, then those of `second` | The order is part of a table's value |
| Ids | Kept. An id that is in both is an error with both rows | Refs, wires and clicked parts find rows by id. The evaluator refuses a table with an id twice [read, `run/ids.h`], but its message can't name the two tables |
| Draw keys (random numbers) | Kept, also if both tables have the same | Question 2 |
| Column in both, same type | The values of both | |
| Column in both, different types | An error, also with `common_only`. For int and float it says that `column.math` with a number as the second operand makes floats | A silent change of type could lose digits |
| Column in one only | An error that lists up to 8 names for each table and suggests `attr.remove`, then `common_only`. With `common_only` the column is left out | Question 1 |
| Agreed column of placements in one only | Filled in, see below | Its absence has a meaning |
| Empty table | The same rules. Its columns count | Otherwise a graph would work until a filter lets the first row through |
| Number of rows | Checked with `check_row_count` before anything is allocated | As in other ops that make tables |
| Values of refs | Kept, whatever they name | They can name rows of any table |

- **More than two tables:** one `merge` after another. Each copies all rows again, which is no problem for a few tables.

### Columns of placements

This applies only if both tables have a column `frame` of the type `frame`. `nodes/place/placement.cc` has the list [read]. `merge` also fills in `copy_of`, but from its own list: in the shared one, `place.connectors` would drop the column, and kept graphs would change.

**An agreed name with another type,** such as a whole number in `scale`, is an error in both settings that names both types. Otherwise `common_only` would drop it, and every part would get the size 1.

| Column that one table lacks | Value in its rows |
|---|---|
| `scale` | 1 |
| `mirrored` | false |
| `connector_of`, `connector`, `connector_kind` | no ref, empty texts |
| `attached_to`, `attached_connector`, `mate_connector`, `mate_offset` | no ref, empty texts, 0 |
| `mate` | `fastened` |
| `mate_value`, `mate_min`, `mate_max`, `mate_name` | 0, 0, 0, empty |
| `copy_of` | no ref |
| `prototype` | Can't be filled: treated like any other column |

- **Why `copy_of`:** `assembly.place` writes it. Without this rule, copied poles could only be merged with poles placed by hand if the copies lost it, and no op makes a column of empty refs. `attr.join` by `copy_of` then stops at the first part that is no copy, so a filter has to come before it.
- **Other ops accept filled rows** [prototype]: `assembly.add`, `assembly.place` also with poses, `assembly.table`, `place.connectors`, `place.at`, `place.move`, `wire.span` and `body.realize`. `place.mate` and `place.joint` accept them as `parents`. As `items`, they refuse a row without a parent. The filled `copy_of` wasn't in the prototype.
- **One table has `connector_of` and the other `attached_to`:** an error, because `read_placements` refuses a table with both [read]. The message suggests `place.mate` for the parts that are only placed. Taking out `connector_of` and `connector` is for parts that need not follow a joint: with a pose, they stay in the air while the arm turns [prototype].

### Where the code goes

- `proc/nodes/place/merge.{h,cc}`, because it needs the agreed columns. Their "value without the column" goes next to the list in `placement.cc`, and `copy_of` stays out of that list.
- `add_merge` is called last of the `proc` ops in `shape/all_ops.cc`, so the line for the op is added in one place of `all_ops.txt` and no other line changes.
- Also changed: `CMakeLists.txt`, the number of ops in `tests/dcc/test_dcc_proc_shapes.cc`, and the row for `merge` in [nodes.md](../design/procedural-generators/nodes.md).
- Nothing that exists changes: no op, no kept text, no hash. With `merge` in the table, the 7 outputs of `mast_line` keep their hashes [prototype]. The other kept graphs weren't run.

## The line with two kinds of mast

| Step in the [guide](../design/procedural-assembly-copies.md#two-kinds-of-mast-in-one-line) | Today | With `merge` |
|---|---|---|
| Copies, insulators, wire ends (3 to 5) | Once for each kind | The same |
| `merge` | | The ends of both kinds |
| The next mast (6) | Once for each kind | Once, with all places |
| Pairs and wires (7 and 8) | Four times | Once |
| Wires in an assembly (9) | Four tables | One table |

- **Merge the ends, not the insulators.** `place.connectors` removes the columns of the attachment and writes `connector_of` itself [read], so the ends of both kinds have the same agreed columns. Insulators can differ: in the kept graph they are placed on one kind of mast and attached on the other.
- **Clicked wires and parts:** the evaluator finds the key of a copy's row by the id of the part [read, `run/copy_row_keys.cc`], so it also finds parts in a merged table [prototype].
- **The wires get other ids** than in today's graph, because another node makes them. The kept text `mast_line` stays as it is.

## Traps for the guide

- Rows of two tables that count from 0 draw the same random numbers (question 2).
- The column `key` can have the same text in both tables. That is no error, but a clicked part then leads to two rows.
- `common_only` leaves out every column that one table lacks, also `key`, `class`, `frame` and `prototype`. Only a missing `frame` or `prototype` is reported by a later op.
- After a split, the matching rows come first, and no op sorts rows. For storeys the order is their height in the building. Give the rows that belong first as `first`.
- If one table has `scale`, the merged one has it too. `assembly.place` then refuses it as `frames`.
- `place.at` gives its rows new ids. If it changes one half of a split table, refs from the other half lead nowhere.
- A table can't grow from step to step of a simulation by merging in rows from the same node: that node makes the same ids each time.

## Stages

1. **The op in UberTopo,** with tests, the guide and a second graph of the mast line that uses it. Its wires have to be the same as those of the kept graph, compared by their ends and shapes.
2. **forgedcc:** the pin and its guide. The script of the mast line uses `merge`, and its picture has to stay the same.

The owner asked that no permanent tests are run for now. They are written and compiled, and throwaway programs check the work.

## What the tests cover

- Order, ids, draw keys and every type of cell. Splitting with `filter` and merging again gives the same rows, those that matched first, and `random.value` gives each of them the same number.
- Each error, with its message. Both settings of `common_only`.
- Each agreed column that is filled in, and that `assembly.add`, `assembly.place`, `place.connectors` and `place.mate` accept the result.
- Empty tables, tables made in groups of different depth, too many rows, and texts that are too long together.
- A graph text with `merge` written and read again, and a line with three kinds of mast.
- 100,000 rows in each table, with the time. The prototype took about 26 ms for tables with one column and 71 ms with 17 columns.

## Rejected

| Idea | Why not |
|---|---|
| Any number of tables in one op | An op has a fixed number of inputs [read]. Chaining does the same |
| Merge the tables of an assembly | Tables in an assembly need prototypes [read], and wire ends have none |
| A row that is in both tables is taken once | The two rows can have different values, and one would be lost without a message |
| New ids for the rows of `second` | Refs to them would lead nowhere |
| A column that says from which table a row is | A column made before merging can say it. No graph needs it yet |
| `attr.join_equal` with several `from` tables | It would only help joins, and `wire.span` would still be needed for each kind |
| An op that sorts rows, and one that makes empty refs | Useful after a merge, but both can be added later without changing `merge` |

## What the pressure test changed

| Draft 1 | What the prototype showed | Now |
|---|---|---|
| `copy_of` was an ordinary column | Copies could only be merged with other parts by losing it | It is filled with no ref |
| Take out `connector_of` if the other table has `attached_to` | The parts no longer follow a posed arm, without a message | Use `place.mate` first |
| An agreed column with another type was an ordinary column | `common_only` dropped a whole-number `scale`, and all sizes became 1 | An error in both settings |
| Splitting and merging gives the same rows | The order changes | Said in the test and as a trap |
| Drawing before merging avoids equal random numbers | Not for the faces of joined bodies | Said in question 2 |
