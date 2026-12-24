# Evaluator core: outcome

- **Status:** stages 1 to 5 of 8 are built (2026-12-23), on the branch `procedural/evaluator-core`.
- The plan is [2026-12-23-evaluator-core.md](2026-12-23-evaluator-core.md). Each stage adds a section here.

## Stage 1: lists of records in `proc/`

**What was built**
- The kind `List`, `OpTable::add_list(ListDef)`, and the op `NAME.add` for each list type.
- `proc/list.h` and `list.cc`: `List`, a counted object that never changes, and `ListBuilder`, which makes one. An entry's values are
  stored in three arrays of the list (whole numbers, floats, strings), not as a `Value` each. The list is hashed once, when it is made.
- `OpCall::records(param, before)`: the joined list, and for each entry a name to make ids from. Key and place have different tags.
- The lines `list` and `row` in the values text ([procedural-ir-text.md](../design/procedural-ir-text.md)).
- `tests/test_proc_lists.cc`.

**The graph text, its reader, and the fence files with their hashes are unchanged.**

**Differences from the plan, or details that it left open**
- **Entries are counted from 0** in messages, as in coredcc's paths (`corners[2]`). The plan's example doesn't say.
- **An error across `before` and the parameter** also says how many entries came from `before`, and which node gave them.
- **`TypeKind` and `ValueFault` moved** from `op_table.h` to `value.h`, since `list.h` needs them. `ValueFault` has a new member, `TooLarge`.
- **A list belongs to one type object of an op table.** Copies of a table share it. A table that is made anew makes new types, and
  refuses lists of the old ones as a wrong type.
- **`append_literal()` returns whether the type has literals.** `read_state()` refuses all types without a form in the state, not only lists.
- **`OpCall::fail()` keeps the first error.** Before, a later call replaced it. `records()` reports its own error, which would be lost
  if the op's function then failed too.
- **`OpCall` has `table()` and `op()`,** which `NAME.add` needs to know its fields.
- **In `dcc/proc/kind.cc`** only a `case` and a message were added. Until stage 2 the bridge refuses an op with a list, with a reason.

**The places in `proc/`** from the table in [lists.md](2026-12-23-evaluator-core/lists.md#places-that-assume-literal-or-object).
"Test" means that the code needed no change and a test shows it. All of these tests are in `test_proc_lists.cc`.

| Place | Lists |
|---|---|
| `op_table.cc`: `add_type`, `insert`, `valid_default`, `check_value` | Changed |
| `insert`, sockets | Test: `NAME.add` and the consumers have them (grids: stage 3) |
| `add_feedback` | Changed: refused |
| `check.cc`, sockets of an interface | Test: `test_groups` (grids: stage 3) |
| `hash_value` | Changed |
| `values.cc`: `is_snapshot` and the two passes | Changed |
| `run.cc`: `prepare` | Test: an op gives back the very object of its parameter |
| `run.cc`: `call_op`, outputs | Changed: type, limit and numbers of a list are checked |
| `read_literal`, `append_literal` | Changed |
| `read_state` | Changed: refused |
| `OpCall::grid()` | Stage 3 |
| `call_op`, ids from the document | Test: `test_document_rows` |
| An empty `Value` is the empty list | Changed in `hash_value` and `check_value` |

**Measured** (RelWithDebInfo, clang-cl, one run each, `test_proc_lists --times`; type with an int key and a float)

| What | Time |
|---|---|
| Make a list of 65,536 entries | 30 ms |
| Write its text | 74 ms |
| Read it (1.48 MB) | 210 ms |
| Run an op on it | 78 ms; from the cache 0.01 ms |
| 100, 1,000 and 4,000 `NAME.add` in a row | 8 ms, 131 ms, 2,410 ms |

- **A long chain of `NAME.add` costs the square of its length:** each node copies, hashes and checks the whole list. A chain is meant for the
  few entries with a linked number, so this was left as it is.
- **A long list is limited by the text's 8 MB** before its 65,536 entries if a row has more than about 120 bytes.

**Not tested**
- Lists as inputs of a script beyond the refusal: a script's sockets are numbers only.
- The tests under a sanitizer, or with gcc and cl. Only clang-cl was run here; CI has the others.
- Memory.
- Names of enum items that a stored document has and the type doesn't: that is stage 2 (PD-016).

## Stage 2: lists in the bridge

**What was built** (`source/ubertopo/dcc/proc/`)
- **A list parameter is a `listProp` of a `structProp`** (`kind.cc`), with the type's fields, their defaults, and at most 65,536 entries. An author edits it
  with `core.list.insert`, `remove` and `move`, and sets one field by its path. Each of these is a change of values: no definition is read again.
- **`read_param()`** (`read_definition.cc`) reads every parameter that isn't a snapshot, a script's text included. It checks the stored value
  itself. A value that doesn't fit gives `ProcError::Code::Param` with the node (PD-016), and the document keeps the value:
  - `parameter count: the stored value doesn't fit its definition (…)`
  - `parameter corners: the stored list doesn't fit the type corner; editing it here replaces the stored value (corners[0]: no field "bulge")`
  - `parameter count: it holds a block, and its definition is a value now`
- **A field that the stored entries don't have yet** gets its default, without an error.
- **Entries without a key** give a warning, one for each parameter and one for each `NAME.add` whose key is a literal 0 or an empty string.
- **`payload.h`:** `add_proc_payloads<"corner", "coll">(rt)` registers the socket types `proc.corner` and `proc.coll`. A type that is missing is refused by name.
- `tests/dcc/test_dcc_proc_lists.cc`.

**The graph text, its reader, and the fence files with their hashes are unchanged.**

**The places in `dcc/proc/`** from the same table. The tests are in `test_dcc_proc_lists.cc`.

| Place | Lists |
|---|---|
| `bridge.cc`: `collect` | Changed: only a snapshot parameter is a block pointer |
| `kind.cc`: `property_of`, `check_socket`, `node_type`, and `check_op` | Changed: the list property, and no snapshot kind is looked for |
| `kind.cc`: `proc_socket_name` | Changed: `proc.` and the type's name |
| `bridge.cc`: `zero()` and default `Value`s | Test: `test_texts`. A list that nobody set is the empty one |
| `read_definition.cc`: an open input is `none` | Test: `test_texts` and `test_groups` |
| `bridge.cc`: `KeptSnapshot`, `snapshot()`, `take_snapshots()` | Stage 4: they concern grids only |

**G2 and G3 with lists** (`tests/dcc/proc_generators.h`; the files `g2.*` and `g3.*` are made again)

| | Nodes before | Nodes now | Entries that moved into parameters | Entries that are still nodes |
|---|---|---|---|---|
| G2 | 115 | 102 | 9 corners, 4 rules | 12 corners |
| G3 | 38 | 21 | 5 segments, 4 grades, 3 rules, 5 lane widths | 5 lane widths |

- **An entry stays a node if one of its fields is linked,** and so does every entry before it, since `before` comes first in the joined list.
- **The three road lanes stay nodes,** as planned.
- **The enums `corner` and `segment`** are called `corner_style` and `segment_kind` now.
- **Two ops have other names than `before` for a chain.** `curve.alignment` takes two lists (`segments_before`, `grades_before`), and `road.lane` already has
  `before` for lanes (`widths_before`).

**Differences from the plan, or details that it left open**
- **A list type without a key field gives no warning,** as nobody could give its entries a key. `grade` and `width` are such types.
- **A key that comes from a link isn't checked for the warning:** its value isn't known before the run.
- **A stored value of a parameter that the op doesn't have any more is not an error.** There is no definition that it could fit.
- **Literals of inputs aren't checked.** PD-016 is about parameters. A stored literal that doesn't fit its socket still counts as not set.
- **The order of errors:** first the parameters in the graph's text, then the graph's own errors, then the other parameters.
- **The warnings about keys** come after those about links, and only if all values could be read.
- **Two entries with one key** are found by `proc/` (`Code::Ir`). So a copy made with `core.list.insert` and `from` is an error until it has a key of its own.

**For stage 4**
- `collect()` and `node_type()` ask for `TypeKind::Snapshot` where they mean a block pointer. A grid has to be added in both, and in `check_op()`.
- `read_param()` must not be called for a grid, which is a block pointer.

**Not tested**
- With gcc and cl, or under a sanitizer. Only clang-cl was run here. `payload.h` uses strings as template arguments, so CI has to show that all compilers take it.
- The commands on a path from a document's root (`graphs["main"]...`). The tests' paths start at the graph's block, since the tests' document has no root.
- Long lists in a document. No time was measured.

## Stage 3: grids of samples in `proc/`

**What was built**
- The kind `Grid`. `proc/grid.h` and `grid.cc`: `Grid`, a counted object that only `Grid::make()` makes, and `grid_value()`, which puts a grid
  or only its hash and size (`GridName`) into a `Value`.
- `proc/data_source.h` and `data_source.cc`: `DataSource`, `MemoryData`, `FolderData` and `write_grid()`.
- `RunOptions::data`, `OpCall::grid(i)`, and the error code `Data`.
- The `grid` lines in the values text, and the file form ([procedural-ir-text.md](../design/procedural-ir-text.md#grids)).
- `tests/test_proc_grids.cc`. It writes files into its own folder in the build tree and removes the folder.

**The graph text, its reader, and the fence files with their hashes are unchanged.**

**The places in `proc/`** from the same table. The tests are in `test_proc_grids.cc`.

| Place | Grids |
|---|---|
| `op_table.cc`: `add_type`, `insert`, `check_value` | Changed: a value parameter; refused as a structural one |
| `op_table.cc`: `valid_default` | Test: `test_refused_types`. The only default is the empty grid |
| `insert`, sockets, and the fields of a list | Changed for sockets: refused. Test for fields |
| `add_feedback` | Changed: refused |
| `check.cc`, sockets of an interface | Changed: refused |
| `hash_value` | Changed |
| `values.cc`: the two passes, and `check_values` | Changed: in the second pass, with the snapshots |
| `run.cc`: `prepare` | Test: `test_missing_data`. It reads no samples |
| `run.cc`: `call_op` | Changed: gets the samples before it calls the op |
| `read_literal`, `append_literal` | Changed: refused |
| `read_state` | Test: refused, with state texts that name a grid type |
| `OpCall::grid()` | Added |
| `call_op`, ids from the document | Test: `test_types_and_order` |
| An empty `Value` is the empty grid | Changed in `hash_value`, `check_value` and the writer |

**Differences from the plan, or details that it left open**
- **An op's key has the size from the text too,** not only the hash. With the hash alone, a text with a right hash and a wrong size would run without
  an error whenever the cache has the result of the right text, and fail otherwise.
- **If a value has its samples, the source isn't asked.** `check_values()` compares such a grid's hash and size with those in the value.
- **A small grid without samples is refused** by `check_values()`, as no text could be written for it.
- **`write_grid()` writes straight to the final name** and removes a file that it couldn't finish. If the process is killed while it writes, a short file
  stays, which `FolderData` refuses by its length.
- **Files are opened with `fopen`,** as in litestl. `proc/` read no files before. On Windows, a folder whose name isn't in the process's code page can't be opened.
- **In `dcc/proc/kind.cc`** only a `case` and a message were added. Until stage 4 the bridge refuses an op with a grid, with a reason.
- **"Two translations of an unchanged grid hash it once"** is a test for the bridge, so it belongs to stage 4. Here, tests run a large grid by its hash alone
  through `check_values()`, the text and the cache.

**Measured** (RelWithDebInfo, clang-cl, two runs of `test_proc_grids --times`; files just written, so probably in the system's file cache)

| What | 1,000 × 1,000 | 4,096 × 4,096 |
|---|---|---|
| `Grid::make`, with the hash and the check for NaN | 9.2 ms, 9.2 ms | 104 ms, 149 ms |
| Write the file | 6.6 ms, 7.1 ms | 328 ms, 363 ms |
| Read the file | 12.9 ms, 12.9 ms | 219 ms, 215 ms |
| First run of an op that sums it, file included | 8.5 ms, 14.4 ms | 227 ms, 245 ms |
| `check_values()` | 0.005 ms, 0.009 ms | 0.003 ms, 0.002 ms |
| Again from the cache | 0.008 ms, 0.012 ms | 0.018 ms, 0.023 ms |

- A grid of 64 × 64 random samples has a text of 70 KB, which takes 1.3 ms to write and 2.1 to 2.3 ms to read.

**For stage 4**
- **Make values with `grid_value(type, grid)`.** Keep the `GridPtr` beside the rows in `KeptSnapshot`. Then the bridge's own runs need no `RunOptions::data`.
- **To save a run,** call `write_grid()` for each grid that has more than 4,096 samples (`grid_in_text()`).
- **`check_op()` refuses grids now,** and a check in `test_dcc_proc.cc` expects that. Both change, along with `collect()` and `node_type()` (see "For stage 4" above).
- **`Grid::make` hashes every time.** So the stamp has to be compared before it is called.

**Not tested**
- With gcc and cl, on Linux, or under a sanitizer. Only clang-cl was run here. The test has one grid's hash and one file's bytes written out, so CI shows
  whether they are the same everywhere.
- A disk that is full, or a process that is killed while it writes a file.
- Folder names that aren't ASCII.

## Stage 4: grids in the bridge

**What was built** (`source/ubertopo/dcc/proc/`)
- **A grid parameter is a block pointer in the document** and a `Grid` in the values. The bridge's own runs need no `RunOptions::data`, at any size.
- **`ProcSnapshotKind::read_grid`** makes a grid from a block, as `read` makes rows. A type whose kind lacks the right one is refused when the node types
  are registered.
- **`ProcSnapshotKind::stamp`** is optional, and `next_stamp()` gives new ones. `content` is called only when the stamp or the address of the block's data
  is another one. The rules for a host are at the top of `snapshot.h`.
- **`complex_stamp()`** (`complex_stamp.h`) hashes a complex's `StreamStamp`.
- **`ProcBridge::check_stamps()`** is the checked mode. It calls `content` anyway. If the content is another one under the same stamp, the translation fails with
  `ProcError::Code::Stamp`, names the node and the parameter, and goes on failing until the stamp moves. `KeptBridge` and all other kept bridges of the tests
  run in it, apart from those that count the calls of `content` or measure times.
- `ProcCounts::blocks_hashed`: calls of `content`, without those that only the checked mode makes.
- `tests/dcc/test_dcc_proc_grids.cc`. It writes files into its own folder in the build tree and removes the folder.

**The graph text's grammar, its reader, and the fence files with their hashes are unchanged.**

**The places in `dcc/proc/`** from the table in [lists.md](2026-12-23-evaluator-core/lists.md#places-that-assume-literal-or-object). Nothing of the table is left.
The tests are in `test_dcc_proc_grids.cc`, unless another file is named.

| Place | Grids |
|---|---|
| `bridge.cc`: `collect` | Changed: a grid is a block pointer. `read_param()` is never called for one |
| `kind.cc`: `node_type` | Changed: a pointer to a block, as for a snapshot |
| `kind.cc`: `check_op` | Changed: needs a kind with `content` and `read_grid`. Test: `test_dcc_proc.cc` |
| `kind.cc`: `property_of` | Not reached for a grid |
| `kind.cc`: `check_socket`, `proc_socket_name` | A grid has no socket (stage 3). The message names grids now |
| `bridge.cc`: `zero()` and default `Value`s | Test: `test_runs`. No block is the empty grid |
| `bridge.cc`: `KeptSnapshot`, `snapshot()`, `take_snapshots()` | Changed: they keep a `GridPtr`, the stamp and the data's address |
| `read_definition.cc`: an open input is `none` | Doesn't concern grids, which can't be inputs |

**G3's terrain is a grid** (`tests/dcc/proc_generators.h`; the files `g3.*` are made again)
- `terrain.grid` has lost its input `columns`, since a grid knows its size. That is why `g3.graph.txt` differs by a line.
- The samples of the small terrain are the same as before. `g3.values.txt` went from 3.7 KB to 1.6 KB, as samples have no ids.
- **`g3.large.values.txt`** is new: G3 with 1,000 × 1,000 samples, which the text names by hash. `test_dcc_proc_grids` translates the graph, compares the texts with
  the files, and writes the folder. `test_proc_run`, which has no coredcc, makes the same samples from a formula, writes the folder and reads all of it back.
- The test block loads any number of samples that a grid may have, and refuses a file that has fewer than it says.

**Differences from the plan, or details that it left open**
- **A failed check is an error of the translation,** not an assert, so that a test can expect it.
- **No block is an error for a snapshot and none for a grid.** So a number that is stored where a grid's block belongs is refused with `Code::Param` (PD-016).
  Otherwise it would count as the empty grid without a word.
- **A block that is gone is an error,** also for a grid.
- **The bridge fills no `MemoryData`,** as [grids.md](2026-12-23-evaluator-core/grids.md#who-supplies-the-data-to-a-run) says it does. Its values have the grids.
- **A stamp of zeros** means that the payload has none. The block is then hashed in every translation.
- **A block that is used as two types** is hashed once for each.

**Measured** (RelWithDebInfo, clang-cl, three runs of `test_dcc_proc_generators --times`, G3 with a square terrain)

| What | 500 × 500 | 1,000 × 1,000 | 2,000 × 2,000 |
|---|---|---|---|
| **Nothing changed** | **0.020 ms** | **0.020 ms** | **0.020 to 0.021 ms** |
| The first translation | 6.2 to 6.7 ms | 25 to 27 ms | 100 to 106 ms |
| One sample changed | 5.3 to 6.4 ms | 22 to 26 ms | 99 to 105 ms |
| A new stamp, and the same samples | 1.6 to 1.9 ms | 7.1 to 7.5 ms | 15 to 30 ms |
| Nothing changed, a kind without a stamp | 1.8 to 2.0 ms | 7.4 to 7.6 ms | 29 to 30 ms |

- **The plan's claim holds:** an unchanged translation takes far less than 1 ms, and its time doesn't depend on the size. It was 23 to 25 ms for 500 × 500 samples.
- **After a change the samples are read several times:** once by `content`, once to copy them, once to look for NaN, and once by `Grid::make` for the hash. For 2,000 × 2,000
  samples, `content` takes 26 to 30 ms and making the grid 70 to 77 ms.

**For stage 5**
- **A grid or a snapshot on the side of a `switch` that isn't chosen is still read by the bridge.** A block there that can't be used fails the translation.
- **A value of the bridge holds a `GridPtr`, whose count isn't atomic.** So a worker on another thread can't take over the bridge's values. It needs values of its own: read the
  texts, and give it its own `FolderData` or `MemoryData` with its own grids.
- **Translate on the thread that owns the document's complexes,** since `complex_stamp()` fills a cache in their columns. `next_stamp()` may be called on any thread.
- **To save a run,** call `write_grid()` for each value of a grid type with more than 4,096 samples (`test_large_terrain` shows how).

**Not tested**
- With gcc and cl, on Linux, or under a sanitizer. Only clang-cl was run here.
- An undoable command that changes samples. The test block has none, so the tests change the payload directly. For paths, the random test has edits, undo and redo.
- A block with rows of its own payload type as a snapshot with stamps. Only complexes and height grids have them.

## Stage 5: `switch`, tiers, several runs at once

**What was built**
- **`OpTable::add_switch(type)`** adds `switch.TYPE` with the role `OpRole::Switch`: the inputs `choice`, `no` and `yes`, and the output `value`.
  - The runner evaluates `choice` and then only the side that it names. The result is that side's value itself, with its ids, levels and pairs,
    so the rule of levels has no new case, and a switch has no entry in the cache.
  - Both sides need a link or a literal. A cycle or a type error is found on both.
  - An error in a value that came through a switch names the op behind it, along the chosen side.
- **Feedback on a side that isn't chosen is frozen** (PD-013). This needed no code: `finish_state()` keeps the state of reads that weren't evaluated.
- **`math.compare`** (`proc/nodes/compare.h`, `add_compare_op()`), with the enum type `compare_op`: `less`, `equal`, `greater`.
- **`OpDef::tier`** (`Exact`, or `FastOnly` by default) and **`RunOptions::tier`** (`Fast` by default, or `Strict`). A strict run fails with
  `ErrorCode::NotStrict` at the first op that isn't exact, before anything is evaluated or looked up. Every definition that the root uses counts.
- **Several runs at once** needed no code. The rule is at the top of `run.h`.
- **In the bridge** nothing was changed: `proc.switch.TYPE` becomes a node type for each type that the host calls `add_switch` for.
- **G2's `with_wall`** has a `body.empty` (a signature only) for `no`. The files `g2.*` are made again. `g3.*` didn't change.

**The graph text's grammar, its reader, the ops' keys, and the fence files with their hashes are unchanged.**

**Ops that are `Exact` now,** and what was found when each was read

| Ops | What they do with numbers |
|---|---|
| `math.add`, `sub`, `mul`, `div`, and so every script | One operation on doubles each |
| `math.compare` | One comparison of doubles |
| `feedback.*`, `switch.*` | Nothing: the runner passes values on |
| `NAME.add` | Copies values, makes hashes and compares integer keys |
| `doc.curve`, `curve.stations`, `points.offset`, `points.follow` (test ops) | + − × ÷, `std::sqrt`, `std::floor`, `std::max` |
| `body.box`, `body.extrude`, `body.place`, `body.merge` (test ops) | + − × ÷ and `std::sqrt`. The code of `topo/` and `ops/` that they call copies, compares, sorts by ids, and adds and multiplies |

- **Powers of 2 from `exp2(ceil(log2(x)))`** set the cell size of a search grid in `topo/face_grid.cc`, and `geom/predicates.h` starts from one when it
  looks for a far point. Neither changes a result: the first only decides how much is searched, and the second is checked and enlarged.
- **`prism_arrays` uses `std::cos` and `std::sin`.** No op calls it now. An op that does isn't exact.
- **The parallel loops of the topology builder** write one result for each element, so the number of threads doesn't matter.

**Tests**
- `test_proc_switch.cc`: switches, feedback behind them, `math.compare`, strict runs. `test_proc_ops.cc`: what `add_switch()` refuses.
- `test_proc_random.cc`: the random graphs have switches of numbers, points, bodies and refs now, and the reference evaluator knows them.
- `test_proc_run.cc`: the fence without a cache is a strict run, and has to give the committed hashes.
- `test_proc_threads.cc`: four workers. Each makes its own table and reads its own copy of the fence, and of a graph with a list, a grid
  of 70 × 70 samples and a switch. Their results have to be those of a worker that runs alone.
- `test_dcc_proc_switch.cc`: the node types, the text, and runs with both choices.

**The threads under the sanitizer:** the CI job `gcc-tsan` runs every test without the labels `long` and `san_slow`. `test_proc_run` has `san_slow`, so
the threads have a program of their own, which must not get either label.

**Differences from the plan, or details that it left open**
- **`add_switch()` refuses snapshots, grids and `pair`,** which can't be on a link or belong to one definition. It takes lists.
- **For a script the error has node 0** and names the definition, since the script's nodes have no ids that an author knows.
- **`none` on a side is refused** by the check that all required inputs have.

**For stage 6**
- **A switch passes the `Datum` of its side on.** So `max_bytes` must not count it again. It shares the object and the `IdBook`.
- **The entries of the side that isn't chosen go unused** and will be among the first to be thrown out. Changing the choice back then runs those ops once more.
- **A strict run that is refused does no lookup.** It should not throw out entries or count as a run in which nothing was used.
- **`test_proc_switch` and `test_proc_threads` expect that nothing is thrown out** between two equal runs. They need a limit that is large enough.
- **Each worker has a cache with a limit of its own,** as the plan says.

**Not tested**
- With gcc and cl, on Linux, or under a sanitizer. Only clang-cl was run here. So the thread sanitizer hasn't seen `test_proc_threads` yet, and only CI can show it.
- `switch.TYPE` for an enum, a string or a list in a run. For an enum and a list only the signature is tested.
- G2 can't run: its ops have signatures only.
