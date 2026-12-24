# Stage 4: grids in the bridge

Part of the [outcome of plan 3](../2026-12-23-evaluator-core-outcome.md).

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

**The places in `dcc/proc/`** from the table in [lists.md](../2026-12-23-evaluator-core/lists.md#places-that-assume-literal-or-object). Nothing of the table is left.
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
- **The bridge fills no `MemoryData`,** as [grids.md](../2026-12-23-evaluator-core/grids.md#who-supplies-the-data-to-a-run) says it does. Its values have the grids.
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
