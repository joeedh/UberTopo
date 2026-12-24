# Stage 7: collections, columns and their ops

Part of the [outcome of plan 3](../2026-12-23-evaluator-core-outcome.md). The specification is
[collections.md](../2026-12-23-evaluator-core/collections.md).

**What was built** (in `proc/nodes/`)
- **`collection.h`, `collection.cc`:** the values `coll` (`Collection`) and `column` (`ColumnValues`).
  - The ids, the draw keys and the cells of each column are counted objects that nobody changes. A collection with one more column shares the rest with the one it
    came from.
  - A `Collection` is made from `Rows`, and `Rows::add()` takes an id and a draw key. So there is no row without a draw key.
  - `CellsBuilder` makes a column, and refuses a number that isn't finite. A column has at most 2^28 bytes of strings.
- **`collection_form.cc`:** the `TypeFns` of both. The saved form is binary, and only one form of a value is accepted.
- **The ops:** `collection_ops.cc` (`series`, `series.each`, `NAME.rows`, `attr.*`, `filter`), `column_ops.cc` (`column.*`), `vector_ops.cc` (`vec.*`),
  `random_pick.cc`. `column_call.h` has what they share: matching rows, and the messages.
- **For a host:** `add_collection_ops(table, why)` adds the types `coll`, `column`, `math_op` and `choice`, and all ops but `NAME.rows`. It needs
  `add_compare_op()` first. `add_list_rows(table, list, why)` adds `NAME.rows` for one list type.
- **`match_rows()`** compares both lists of ids first. Only if they differ does it make a map.
- **`ident/id.h`** has two more tags: 282 for draw keys and for the key of `random.pick`, and 283 for the hashes of ids and cells.
- **G2 uses the real ops.** `column.scale` is gone, and `filter` takes `is_last` itself. `g2.graph.txt` and `g2.values.txt` are new; the files of G3 came out the same.

**The rule of levels, the graph text's grammar, the ops' keys, and the fence files with their hashes are unchanged.**

**Tests** (RelWithDebInfo, clang-cl, Windows; all passed)

| Test | What it covers |
|---|---|
| `test_proc_columns` | Each line of the table of types, results and errors: 24 cases at the ends of 64 bits, divisor 0, results that aren't finite, wrong types on either side, empty columns, columns with other rows. `vec.*` with -0 |
| `test_proc_collections` | The other ops with their errors and messages. T5: filter and join inside the group, in the root, and after the rows entered the group again give the same value with the same levels. T8: the same picks at depths 1, 2 and 3, in a second instance, in the root for rows that left the group, and with the whole graph in one more group |
| `test_proc_coll_types` | Hash, ids and renaming. 10 saved values, cut off at every byte, with single bits changed, and with 300 random changes each: what is read is written as the same bytes. Both types in the text of a state. 26 committed hashes: every output of every op, and two saved forms (those of `math.sub`, `math.div` and `choice.add` were added after stage 8). Every op again with an empty cache, and with one entry less |
| `test_dcc_proc_collections` | All 16 ops, `choice.add` and `switch.coll` as node types, a graph from a document, and an op's error with its node |
| The other `test_proc_*` and `test_dcc_proc_*`, without the two labelled `long` | 23 programs. T7 is among them |
| `check_shared_symbols`, `check_coredcc_includes`, `check_pcurve_readers` | |

- Three faults were put in on purpose, and tests failed for each: draw keys made from ids, flags matched by place, and a saved bool that is 2.

**The bridge needed nothing.** A host has to register a payload for each type, as for any other: `coll`, `column`, `choice`, and its own list types.

**Tiers: every op is exact.** What was read for that:
- **Philox and `Stream`** (litestl `util/rng.h`): multiplications, additions and xor of 32 and 64 bit unsigned integers. `uniform()` turns 53 bits into a double and multiplies it by 2^-53,
  and neither rounds.
- **SipHash and `mixHash`:** integers only. Arrays are hashed as bytes, which are the same everywhere since litestl is for little-endian hosts only.
- **`random.pick`** then adds the weights in the order of the list, multiplies once, and compares. If the product is rounded up to the sum, the double before the sum is taken.
- **`column.*`:** one of + - * / for each cell, comparisons, `std::floor`, and the conversion of an int to the nearest double. UberTopo is built with `/fp:precise` and without contraction.
- The others count, hash and copy.
- The committed hashes are the test of this on the compilers in CI. So far they were only compared with clang-cl's.

**The estimate against litestl's count** (`test_proc_coll_types --measure`)

| Value | Ratio |
|---|---|
| `coll` and `column` on their own, 0 to 5,000 rows, each type of column | 1.00 in all 21 cases |
| A cache with values that share columns: 5 results with 5,000 rows, and what they came from | 1.29 |

- `TypeFns::bytes` adds up the sizes of arrays, so it takes the same time for any number of rows.
- **A shared column counted for each collection that has it,** so a cache of collections was counted too high, and threw entries out earlier than it had to. The more ops add a column to
  one collection, the more. Plan 4 fixed it: the cache now knows the [parts](../2026-12-24-placement-record/prototypes.md#the-cache-counts-parts) of an object, and the 1.29 above is 1.00.

**Times with 100,000 rows** (medians of 15)

| Op | What | In the op | The whole run |
|---|---|---|---|
| `attr.join` | equal lists of ids, 1 column | 0.34 ms | 239 ms |
| `attr.join` | the ids in another order, 1 column | 7.9 ms | 248 ms |
| `attr.join` | 100,000 rows to 100, 11 columns | 23 ms | 149 ms |
| `filter` | equal lists, half of the rows match | 5.6 ms | 135 ms |
| `filter` | the ids in another order | 12.8 ms | 141 ms |
| `column.math` | with a number | 1.3 ms | 86 ms |
| `column.math` | two columns, equal lists | 1.9 ms | 123 ms |
| `column.math` | two columns, the ids in another order | 9.2 ms | 130 ms |
| `random.pick` | three choices; it matches no rows | 8.0 ms | 96 ms |

- In each run only that op ran, and the cache had the rest.
- **The runner takes most of the time.** By the code, that is `OutputBook` (`proc/ids.cc`): it lists and sorts the ids of each input and output, and puts those of the inputs into a map to find
  each one's level. It wasn't profiled.

**Differences from the plan, or details that it left open**
- **`column.floor` of ints gives the same object back,** and `attr.set` and `attr.join` share a column if the ids are equal.
- **Values for rows that aren't there are ignored** by `attr.set`, `filter` and `series.each`. The plan asks for equal rows only of `column.math` and `column.compare`; `column.vec3` asks for
  them too, as its three inputs are equals.
- **`random.pick` with bad weights fails without rows as well.** Otherwise the error would come only with the first row.
- **The place of a row in a message counts from 0.**
- **`attr.get` names at most 20 columns** in its error, and then how many more there are. `attr.join` does the same if `by` isn't there.
- **A collection has at most 2^26 rows,** also if `max_ids` is higher. With the default of 2^24, that limit comes first.
- **The names of columns aren't checked.** Any string can be one, the empty string too.
- **`choice.add` exists as well,** since every list type has a `NAME.add`.

**For stage 8**
- **The facade's table** needs `add_number_ops`, `add_compare_op`, `add_collection_ops`, the list `wall` with `add_list_rows`, and `add_switch` for `coll`. The payloads are
  `coll`, `column`, `choice` and `wall`. `test_dcc_proc_collections.cc` has a small graph like that.
- **`column.math` and `column.compare` always have the inputs `b` and `number` in the text:** `b = none` and `number = value` if there is only one column.
- **`random.pick` has `choices` as its second parameter,** which is what `ValueSlot::key` counts by (1, not 0).
- **`attr.join` fails if a joined name is taken,** so a graph that joins twice needs two prefixes.
- **`tests/support/proc_collections.h`** has `cells_text()`, which gives a column as a text to compare.
- **These lines of the design documents are wrong now,** and were left for stage 8:
  - `procedural-generators.md` 103 and 147: collections are in the order in which their rows were made, not in key order.
  - 117–118: that isn't `series` but `series.each`. There is no `math` that builds frames, but `column.vec3`.
  - 131: `math`, `compare` and `logic` don't take columns. `column.math`, `column.floor`, `column.compare` and `column.is` do. There is no `logic` for columns yet.
  - 132 and 134: columns are values of their own type, `column`, matched by the ids of the rows.
  - 133: `attr.join` copies all columns, with a prefix.
  - 138: `series.each` and `NAME.rows` are missing.
  - 141: picks go by the draw key of a row and not by its id.
  - `procedural-ir-text.md` 4: the state of the work is that of stage 4. 209–210: `coll` and `column` are types that `proc/nodes/` brings itself, and the op `NAME.rows` is missing
    beside `NAME.add` (215).

**Not tested**
- With gcc and cl, on Linux, or under a sanitizer. The times under a sanitizer aren't measured, and no test has the label `san_slow`: the slowest of the new ones takes 0.25 s here.
- Joins of more than 100,000 rows, and a column at its limit of 2^28 bytes.
