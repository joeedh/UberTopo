# Evaluator core: outcome

- **Status:** all 8 stages are built (2026-12-23) and merged (2026-12-24, [UberTopo#10](https://github.com/joeedh/UberTopo/pull/10)).
- The plan is [2026-12-23-evaluator-core.md](2026-12-23-evaluator-core.md).
- No stage changed the graph text's grammar, or the committed files and hashes of the fence, the example graph of the [bridge spike](2026-12-23-bridge-spike-outcome.md).

## What this is

- UberTopo is going to generate buildings, fences, roads and plants from graphs. A graph is a set of nodes, each of which does one step, with links between them.
- People edit such a graph in a document of coredcc, the program that hosts it. The **evaluator** (`source/ubertopo/proc/`) computes the result. It works without coredcc,
  for example in a simulation or a game.
- The **bridge** (`source/ubertopo/dcc/proc/`) turns the document's graph into two texts: one for the graph and one for its values. The evaluator needs only these texts.
- The bridge spike built a first version of both. Plan 3 added what the first three generators need.

**The proof** ([stage 8](2026-12-23-evaluator-core-outcome/stage-8-proof.md)): a graph that lays out the windows of a facade is made in a document and written as text files. A
program without coredcc reads them and gets the same result, with the same hash.

## What it can do

- **Lists as parameters:** the corners of a fence or the walls of a building are one parameter of a node, edited with undo, and no longer a node for each entry.
- **Grids of samples as parameters,** such as terrain heights, up to 4,096 × 4,096. Grids of more than 4,096 samples are files beside the text.
- **Tables of rows with named columns,** and nodes that count, compute, join, filter and choose at random over them. The same seed gives the same choices wherever a group is used.
- **`switch`:** a graph chooses between two results, for example a plain wall or one with windows, and computes only the one it needs.
- **Stable ids:** a wall that is added leaves the ids of all other walls and their windows alone.
- **Repeated runs reuse what they can.** With 1,000 walls, the first run takes 176 ms, and one in which nothing changed 0.15 ms. The memory for kept results has a limit.
- **Strict runs:** a run can insist on nodes that give the same bits on every machine. All nodes so far do.
- **Several runs at once** on different threads, each with its own data.

## What it can't do yet

| What | Who has it |
|---|---|
| Real building, fence and road geometry. The nodes for bodies are test code | Plans 5 to 7 |
| Parts that are placed many times, and attached to each other | [Plan 4](2026-12-24-placement-record-outcome.md), built since |
| Joints that move | Plan 9 |
| Sums over groups of rows, random numbers, scatter | Plan 8 |
| Run a group once for each row; join two tables into one | Plan 9 |
| A node with a strict and a fast version | The first plan with such a node, 5 or 6 |
| A script language beyond simple arithmetic, manual overrides of single results, loops that repeat within a run, runs in the background, a cache on disk, nodes that run in parallel | Not planned yet |

## Stages

| Stage | File |
|---|---|
| 1 | [Lists of records in `proc/`](2026-12-23-evaluator-core-outcome/stage-1-lists.md) |
| 2 | [Lists in the bridge](2026-12-23-evaluator-core-outcome/stage-2-lists-in-the-bridge.md) |
| 3 | [Grids of samples in `proc/`](2026-12-23-evaluator-core-outcome/stage-3-grids.md) |
| 4 | [Grids in the bridge](2026-12-23-evaluator-core-outcome/stage-4-grids-in-the-bridge.md) |
| 5 | [`switch`, tiers, several runs at once](2026-12-23-evaluator-core-outcome/stage-5-switch-and-tiers.md) |
| 6 | [The cache with a limit](2026-12-23-evaluator-core-outcome/stage-6-cache.md) |
| 7 | [Collections, columns and their ops](2026-12-23-evaluator-core-outcome/stage-7-collections.md) |
| 8 | [The proof, and what a run costs](2026-12-23-evaluator-core-outcome/stage-8-proof.md) |

Each file says what was built, how it differs from the plan, what was measured, and what wasn't tested.

## Open points of all stages

**Speed**
- ~~**Most of a run with large tables goes into sorting ids:** about 200 of 250 ms for a join of 100,000 rows that itself takes 0.3 ms.~~ Solved on 2026-12-27 by the second of two remedies
  ([stage 8](2026-12-23-evaluator-core-outcome/stage-8-proof.md#where-a-run-with-100000-rows-spends-its-time)).
- **The same group at different nesting depths shares no results.** Three depths cost three times as much. (8)
- **A changed row runs the nodes on the whole table again.** The cache doesn't know single rows. (7)
- **A list that is made of many linked `NAME.add` nodes** costs the square of its length: 4,000 nodes take 2.4 s. A list parameter doesn't have this. (1)
- **After a change, the bridge reads a grid's samples several times:** about 100 ms for 2,000 × 2,000. (4)

**Memory**
- **A column that several tables share counted once for each.** The cache threw results out earlier than it had to: in one test it counted 29% too much. (7) Plan 4 fixed it: the cache now counts
  [parts](2026-12-24-placement-record/prototypes.md#the-cache-counts-parts).
- **Pages that two bodies share count twice.** (6)
- **The estimate for a body** contains a measured constant, 13.8 kB. It wasn't compared with the real size for bodies with curves or extra attribute columns. (6)

**What later plans have to supply** (also in the [tasklist](procedural-tasklist.md))
- **A draw key for each row** in every node that makes rows. It decides the random choices, and must not depend on the nesting depth. The ids of a body's faces do. (7)
- **The table with the ends of G2's wires.** Its join needs a `ref` to the matching connector of the next pole. (7)
- **Cache keys that contain the tier,** once a node has a strict and a fast version. (5)

**The document and its host**
- **A constant that doesn't fit the type of its input** counts as not set, without an error. For parameters it is an error, and since 2026-12-24 also for the name of an enum's item. (2)
- **A list that no longer fits its type** can be overwritten by the next edit of it. Undo brings it back. The change belongs in coredcc and is a request to forge-planner. (2)
  **Closed** (2026-12-24, coredcc `4a895c4`): such an edit is refused, and only setting the whole list replaces it.
- **Socket types for lists come from a C++ template,** so a host has to name each one. Also a request to forge-planner. (2) **Closed** (2026-12-24):
  `register_proc_graphs` registers them from the op table, and `payload.h` is gone.
- **Enums can't be sockets in a document** until coredcc has them (PD-011). **Closed** (2026-12-24): they can.
- **A block on the side of a `switch` that isn't chosen** is still read, and an error in it stops the translation. (4)
- **No list of all the grids that a text needs.** A run asks for each when it gets there. (3)
- **A process that is killed while it writes a grid** leaves a short file. Reading refuses it. (3)
- **On Windows, a folder of grids** can't be opened if its name isn't in the process's code page. (3)
- **The promise to read old texts** starts only after plan 5 (PD-017).

**Other compilers and systems:** the stages were tested with clang-cl on Windows. CI's full tier then passed on the finished branch (2026-12-24, commit `20fcba2`): gcc, clang and cl, Linux and
Windows, and the address, undefined-behavior and thread sanitizers. The "Not tested" lists of the single stages are from before that.

**Not tested**
- **An undoable command that changes samples,** as no such command exists. (4)
- **`switch` for a list or an enum** in a run. (5)
- **The default limit of 2 GB for a run,** and a column at its limit of 2^28 bytes. (6, 7)
- **Long lists in a document,** and commands on a path that starts at a document's root. (2)
- **Rows whose draw key comes from a document's id,** until plan 6 makes some. (7)
- **G2 and G3 as a whole:** they are translated and checked, but can't run before their nodes exist.
