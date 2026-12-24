# Stage 3: grids of samples in `proc/`

Part of the [outcome of plan 3](../2026-12-23-evaluator-core-outcome.md).

**What was built**
- The kind `Grid`. `proc/grid.h` and `grid.cc`: `Grid`, a counted object that only `Grid::make()` makes, and `grid_value()`, which puts a grid
  or only its hash and size (`GridName`) into a `Value`.
- `proc/data_source.h` and `data_source.cc`: `DataSource`, `MemoryData`, `FolderData` and `write_grid()`.
- `RunOptions::data`, `OpCall::grid(i)`, and the error code `Data`.
- The `grid` lines in the values text, and the file form ([procedural-ir-text.md](../../design/procedural-ir-text.md#grids)).
- `tests/test_proc_grids.cc`. It writes files into its own folder in the build tree and removes the folder.

**The graph text, its reader, and the fence files with their hashes are unchanged.**

**The places in `proc/`** from the table in [lists.md](../2026-12-23-evaluator-core/lists.md#places-that-assume-literal-or-object). The tests are in `test_proc_grids.cc`.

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
- **`check_op()` refuses grids now,** and a check in `test_dcc_proc.cc` expects that. Both change, along with `collect()` and `node_type()` (see "For stage 4" in [stage 2](stage-2-lists-in-the-bridge.md)).
- **`Grid::make` hashes every time.** So the stamp has to be compared before it is called.

**Not tested**
- With gcc and cl, on Linux, or under a sanitizer. Only clang-cl was run here. The test has one grid's hash and one file's bytes written out, so CI shows
  whether they are the same everywhere.
- A disk that is full, or a process that is killed while it writes a file.
- Folder names that aren't ASCII.
