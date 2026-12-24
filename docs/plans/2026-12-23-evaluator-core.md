# Procedural plan 3: the evaluator core

- **Status:** approved by the owner on 2026-12-23 with all five recommendations (PD-013 to PD-017), after two pressure tests. **Built**, and
  merged as [UberTopo#10](https://github.com/joeedh/UberTopo/pull/10). The [outcome](2026-12-23-evaluator-core-outcome.md) says what it can do and what is open.
- **Row 3** of the [tasklist](procedural-tasklist.md). It starts from the [bridge spike](2026-12-23-bridge-spike.md) and its
  [outcome](2026-12-23-bridge-spike-outcome.md), merged as [UberTopo#7](https://github.com/joeedh/UberTopo/pull/7).
- **Owner decisions it follows:** DEC-025, DEC-027, PD-001 to PD-017. PD-010 (lists), PD-011 (enum inputs) and PD-012 (large
  samples) are the answers to the spike's questions, in [procedural-decisions.md](../procedural-decisions.md).
- **Marks:** [read] means read in the code, [run] or [measured] that a program showed it. What nobody has checked is listed in section 8.

**The design by topic,** in [2026-12-23-evaluator-core/](2026-12-23-evaluator-core/):

| File | What it has |
|---|---|
| [lists.md](2026-12-23-evaluator-core/lists.md) | Lists of records as parameters, keys and places, the bridge, payload types |
| [grids.md](2026-12-23-evaluator-core/grids.md) | Grids of samples inside and outside the text, data sources, stamps |
| [collections.md](2026-12-23-evaluator-core/collections.md) | Collections, columns, draw keys, the ops, and the table of column types and errors |
| [runner.md](2026-12-23-evaluator-core/runner.md) | `switch`, tiers, the cache and its limits, threads, ids inside groups, compatibility |
| [proof.md](2026-12-23-evaluator-core/proof.md) | The graph of the last stage, node by node with types |
| [tests.md](2026-12-23-evaluator-core/tests.md) | The tests, by stage |

## 1. Goal

The spike's `proc/` becomes the evaluator that generators G1 to G3 are built on:

| Part | Needed by |
|---|---|
| Lists of records as parameters | G2, G3; G1 for `random.pick` and literal walls |
| Grids of samples, large ones outside the text | G3 |
| Collections, columns and the stage 0 ops | G1, G2, G3 |
| `switch` that runs only the chosen side | G1 (levels of detail), G2 |
| A cache with a limit | all; G2 and G3 hold the largest bodies |
| The strict tier as a run option | all, for test fixtures |

**Rule for the size of this plan:** a node or feature is built here only if a path of G1, G2 or G3 in
[procedural-generators §4](../design/procedural-generators/nodes.md) uses it. Adding an op later changes neither text format nor any
saved file that doesn't use it, so leaving one out costs nothing.

## 2. What changed since draft 1

- **`random.pick` draws from a draw key,** not from the row's id. The same group gives the same choices at every depth (B1).
- **More ops:** `column.floor`, `min`, `max`, `column.is`, `math.compare`, and `NAME.rows`, which makes a collection from a list parameter. A
  table defines the types, results and errors of `column.*` (B2). The proof graph is written out and its links were checked.
- **Threads are nearly all left out:** cancelling, shared objects, atomic counts, and handing out a running input (B3, C8, C11).
- **`max_bytes` counts each object once in a run** (B4).
- **A strict run is refused before it starts** if its graph has a `FastOnly` op. The third tier, `Both`, is gone (C2).
- **Entries of a list** have a discriminator that says key or place (C4). `add_list` refuses three field names (C7).
- **Payload types** for lists come from a template and a list of names in the host (C5).
- **A grid is an object that was checked and hashed once** (C9). Stamps come from one counter for the process (C12).
- **The stages** are one row, not three chains.
- **The file** is split by topic.

**Draft 3** changes no part of the design. It corrects how the cache and `max_bytes` count (objects once, ids and numbers too), compares a grid's size as well as
its hash, defines empty lists and grids, completes the list of places in `lists.md`, and says what one op table for each worker costs.

## 3. What exists, and what happens to it

About 165 KB in `source/ubertopo/proc/` and four `.cc`/`.h` groups in `source/ubertopo/dcc/proc/` [read].

| File | Verdict | Why |
|---|---|---|
| `ir.h`, `write_graph.cc`, `read_graph.cc` | **Kept unchanged** | Lists, grids and `switch` need no new line in the graph text |
| `ids.*`, `state.*`, `text.*`, `format.h`, `error.h` | **Kept**; `error.h` gets the code `Data` | The rule of levels held against a reference in the spike |
| `object.h` | **Changed**: `TypeFns::bytes` | For the cache's limit |
| `datum.*`, `value.h`, `values.*`, `line_reader.*` | **Changed**: list and grid values, and their lines | |
| `op_table.*`, `op_call.h` | **Changed**: kinds `List` and `Grid`, `add_list`, `add_switch`, `OpDef::tier`, `records()` | |
| `check.cc` | **Changed in one line**: a grid can't be the type of an interface socket | `switch` needs nothing special in it |
| `run.*` | **Changed**: `switch`, data, tier, `max_bytes`. The `Cache` class is **replaced** and moves to `cache.*` | The loop already has a stack of its own |
| `script.*` | **Kept as it is**, not extended | The real language is a later plan |
| `number_ops.*` | **Kept**; the new ops go to `proc/nodes/` | |
| `dcc/proc/*` | **Kept**, with lists, grids and stamps added, and one fault corrected | A stored value that doesn't fit reads as the default now |
| `tests/support/proc/` (the spike's ops) | **Kept** until plan 5 has real ops | They are the only geometry that runs |

New: `proc/cache.*`, `proc/grid.*`, `proc/list.*`, `proc/nodes/` (collections and ops). Everything in `proc/` still links only litestl and
`ident/`. The include scan already enforces that.

## 4. What is left out, and who has it

| What | Plan |
|---|---|
| Body ops, an empty body, attributes on a body, renames that share pages, ops that take their ids | 5 |
| Prototypes, connectors, `resolve` by name, a frame type | 4 |
| Neighbouring stations, a path's direction, G2's join of wires | 6 |
| Real terrain and road ops, which use grids | 7 |
| `aggregate`, `random.value`, read regions of queries | 8 |
| `group.map`, `seed.derive`, `merge` | 9 |
| An op with a strict and a fast version | The first plan with such an op, 5 or 6 |
| Runs in the background: cancelling, sharing between threads | A row under "Later" in the [tasklist](procedural-tasklist.md). No host needs it yet |
| **Cycles on** (DEC-025) | Not planned yet, now under "Later". No path of G1 to G3 needs more than one pass. It needs an iteration policy and a rule for the ids of elements that a later iteration makes, and OI-PC-8 is open |
| A list of all grids that a text needs | When a host wants to fetch them first |
| Running nodes in parallel | To plan when a measured run has independent slow nodes |
| Script language, overrides, a cache on disk | Not planned yet |

## 5. Stages

One after the other, each for one fresh agent. Each compiles and can be tested without the ones after it. It ends with its tests passing, a commit
and a push. Stages 1, 3, 5, 6 and 7 don't need coredcc, except to make the `g2.*` and `g3.*` files again.

1. **Lists in `proc/`:** the kind, `add_list`, `NAME.add`, `records()` with discriminators, the `list` lines, hashes, hostile texts. It ends with
   the [list of places](2026-12-23-evaluator-core/lists.md#places-that-assume-literal-or-object) in `proc/` ticked off.
2. **Lists in the bridge:** properties, reading, the error for stored values that don't fit, payload types by template, `core.list.*` with
   undo, the places in `dcc/proc/`. G2 and G3 are rewritten with lists.
3. **Grids in `proc/`:** the kind, `Grid::make`, both text forms, `MemoryData`, `FolderData`, errors, hostile files.
4. **Grids in the bridge:** grids from blocks, stamps, the checked mode, a test block that loads more than 4,096 samples, G3 with 1,000 × 1,000
   samples translated and read back.
5. **The runner:** `switch`, `math.compare`, tiers with the ops that become `Exact`, several runs at once. G2's `with_wall` is corrected here.
6. **The cache:** `bytes`, the limit, throwing out, `max_bytes`. The estimates are compared with the measured sizes.
7. **Collections:** `coll` with draw keys, `column`, and the other ops of [collections.md](2026-12-23-evaluator-core/collections.md). G2's table loses `column.scale`.
8. **The proof:** the graph of [proof.md](2026-12-23-evaluator-core/proof.md), made as a `GraphDef`, written as text, and run without coredcc. Then the
   documents: `procedural-ir-text.md`, `procedural-core.md`, the generators document, and the tasklist.

## 6. Risks

| Risk | Way out |
|---|---|
| Lists need more than one level for a real generator | `add_list` can allow a list as a field later. The text would need a second indentation, which old texts don't have |
| A size estimate is far too low, and the cache goes over its limit | Stage 6 compares it with litestl's count for the fence. More than 25% off: count the pages of the columns |
| A run's own values are larger than the cache's limit, so an unchanged run repeats work each time | `RunStats` reports the bytes thrown out. The host raises the limit |
| A host writes a stamp that comes back for other content | The checked mode finds it in tests |
| The folder of grids is lost or grows without end | The error names the hash. The hashes in the texts that are kept say which files are still used |
| Matching columns by id is slow for 100,000 rows | Compare the two lists of ids first. They are usually equal, and no map is needed then |
| Plan 5 finds no good draw key for a body's faces | Only `random.pick` on such rows is affected. Until then a graph can pick per wall from `series` |
| `layout.grid` with 26 nodes is unwieldy as a group | It becomes an op of plan 5, with the group as its reference in a test |

## 7. Stop rule

Stop, write down what was found, and ask, if:
- a stage needs a change of the rule of levels, of the graph text's grammar, or of an owner decision;
- T1, T5, T7 or T8 fails and the cause is the design, not a mistake in the code;
- a stage needs a change in coredcc or litestl;
- after stage 6, an unchanged run of the fence with 1,000 stations takes more than 1 ms (now 0.06 ms [measured]).

## 8. Results of the pressure test

An agent with a fresh context reviewed draft 1 on 2026-12-23. It read the code and ran two programs. Its open claims were then settled with
temporary tests, which are removed again.

**Claims of draft 1 that held:**
- coredcc takes lists of structs as parameters; `paramValue` hides a misfit; value parameters have no line in the graph text.
- 13 entry nodes go in G2 and 17 in G3.
- `step_op` can evaluate a switch without a change to its stack; the state of reads that weren't evaluated is kept.
- A cache entry that was thrown out costs only its own op; the runner holds all values until the run ends.
- coredcc's change log doesn't report edited content.
- + − × ÷ on doubles give the same bits on all compilers with the flags in use.
- The times: 500 × 500 samples 23 to 25 ms for an unchanged translation. The fence with 1,000 stations about 980 ms at first and 0.06 ms unchanged.

**Settled by experiment:**

| Claim | Result |
|---|---|
| 15. `core.list.*` works on a node's parameter | **Holds.** Insert, remove and move with undo and redo, on a value parameter that is a list of structs. The topology's serial doesn't move |
| 18. Hashing 1,000 × 1,000 samples takes 50 ms | **Better:** 7.3 ms as one block of bytes, 31.6 ms number by number |
| 19. Atomic counts cost under 10% | Not needed any more |
| 20. 512 MB is enough | **Holds for G1 and G2.** The largest fence's body has 52,000 vertices and 19 MB, and its cache 51 MB, or 75 MB in a group. A large terrain tile may need more |
| Equal draw keys solve B1 | **Yes.** By id, 119 and 122 of 200 picks differ between depths; by draw key, none |

**What broke, and what the plan does now:**

| Finding | Change |
|---|---|
| B1. `random.pick` gives other results at another depth | Draw keys, T8 |
| B2. The ops can't make G1's openings | New ops, a table of types, a proof that was walked through |
| B3, C8, C11. Runs in the background aren't safe | Left out, with what a later plan has to solve |
| B4. `max_bytes` refuses shared results | Each object counts once in a run |
| C1. The branch couldn't be built in forgedcc's tree | Solved: forgedcc pins coredcc `bd20970`. The experiments were built with it |
| C2. A strict run could return fast results | Refused before the run. The ops that become `Exact` are listed |
| C3. Feedback behind a switch was stated as a fact | Question 1 for the owner |
| C4. Ids from keys and places can collide | A tagged discriminator. The error for equal keys names both entries |
| C5. List types need C++ payload types | A template in `dcc/proc/`; a request to forge-planner |
| C6. One edit can wipe a list that doesn't fit | The error says so; a request to forge-planner. The experiment confirmed the loss, and that undo brings the list back |
| C7. Some field names fail later | `add_list` refuses them |
| C9, claim 17. Grids are read again in each translation and run | A grid is checked and hashed when it is made. The runner asks once for each hash |
| C10. Places that assume "literal or object" | A list in [lists.md](2026-12-23-evaluator-core/lists.md#places-that-assume-literal-or-object). Feedback of lists and grids is refused |
| C12. A stamp can come back | One counter for the process, `stream_stamp.h` for a complex |
| C13. Undefined details of `attr.*`, `is_last` and the order of rows | Defined in [collections.md](2026-12-23-evaluator-core/collections.md) |
| "Three independent chains of stages" | One row. `with_wall` moved to the stage with `switch` |
| "G1 to G3 have no more than two choices" | False: G1 has three levels of detail. Two switches in a chain |

**Small findings:** the 4,096 samples of the test block, `Runner::origin` through a switch, the place of `grid` lines, the base size of cache entries,
T2 with settled state, and "cycles on" in the table of section 4 are all corrected in the texts.

**Where the design differs from what the review or its follow-up proposed:**
- **`floor` is an op of its own,** not an item of `math_op`: it has one input and gives ints.
- **The runner keeps no list of checked data sources.** Only `Grid::make` makes grids, and it hashes what it gets. Comparing that hash with the one asked for is enough.
- **Runs at the same time don't share the op table either.** Its defaults can hold lists, whose count of users is a plain int.

**The second check** (another fresh agent, 2026-12-23, on what was new in draft 2) found nothing that breaks the design. It built a simplified proof graph with the real
evaluator, without `math.compare`, `switch.coll` and list types: at depths 1, 2 and 3 the numbers were right, all 21 ids distinct and the picks equal,
also after leaving a group and entering another.

| Finding | Change in draft 3 |
|---|---|
| The cache counted a shared body once for each entry: 91 MB counted as 1.2 GB | A count of holders for each object |
| `max_bytes` missed the lists of ids (0.44 MB for each instance), numbers and strings | It counts each distinct `Datum` too |
| A right hash with a wrong size could make an op read outside a grid | Rows and columns are compared, and an op sees only the grid's own size |
| Places missing in "literal or object" | Seven rows added |
| An estimate from rows is up to 8 times too low for small bodies | Allocated pages and a base size |
| One op table for each run | Said for each worker, with its cost |
| Six small ones | Corrected in the topic files |

**Claims that are still open:**
1. A list as a counted object goes through the existing code for objects on links. The second check read the code and agrees, apart from the places now listed.
2. With stamps and grids that know their hash, an unchanged translation takes under 1 ms at any grid size. It follows from the design; stage 4 measures it.
3. The proof graph can be built as a `GraphDef` with sockets for lists. The payload types for that don't exist yet.
4. An estimate of a body's bytes from its pages is within 25% of what litestl counts.
5. The spike's fence ops are `Exact`. This rests on reading them and on the fence's hashes, which agree in CI.
6. The signatures in `generator_table.h` are guesses, so the ops that G1 to G3 really need may still differ.

## For the owner

**Answered on 2026-12-23:** every recommendation was accepted, as PD-013 to PD-017 in [procedural-decisions.md](../procedural-decisions.md).

1. **Feedback behind a `switch`: what does it read after its side was off for a while?** DEC-025 says "the previous evaluation's output", but a side that
   isn't chosen has none.
   - *Frozen:* the state stays as it was when the side last ran. A tower that grew for 5 runs goes on from there.
   - *Reset:* it starts again from the initial value. Switching off and on then loses what has grown.
   - *The hidden side runs too:* the state is always that of the previous run. `switch` then saves no work for such a side.
   - **Recommendation: frozen.** It is what the evaluator already does for reads that weren't evaluated. It follows that a value can be many runs old.
2. **Is one level of lists enough for now?** PD-010 names a road's lanes as an example of a list parameter, and a lane has a list of widths inside. So the
   recommendation narrows that decision: lanes would not become a list yet.
   - *One level:* a lane stays a node, and its widths become a parameter.
   - *Two flat lists:* the lanes, and all their widths with the lane's key in each. It needs nothing new, but the user has to keep the keys in step.
   - *Lists inside lists:* a road's lanes could be one parameter, at the cost of a second level in the text, the editor and the checks.
   - **Recommendation: one level.** In G3 every lane has a linked number and would stay a node anyway. A second level can be added without changing old texts.
3. **At what size do samples leave the text?** (PD-012 left this open.)
   - *Above 4,096 samples (64 × 64):* small examples stay one file of at most about 100 KB more.
   - *Always outside:* one rule, but every small example needs a folder.
   - *A higher limit:* fewer folders, but large texts that are slow to read.
   - **Recommendation: above 4,096, decided by the count alone.** Larger grids are files named by their hash in a folder beside the text, and such a
     graph can't run without that folder, except for results that are still in the cache.
4. **What happens when a stored parameter no longer fits its definition?** Now the graph runs with the default and says nothing.
   - *An error for every parameter:* a graph that translates today may be refused after a definition changed.
   - *A warning, and the default:* the graph still runs, but a road may have lost all its lanes.
   - *An error only if stored data would be lost:* a number of the wrong type would pass, a list would not. The rule is harder to explain.
   - **Recommendation: an error.** It names the node and the parameter, and the stored value stays in the file until someone edits it.
5. **From when on do we promise to read old texts?**
   - *From now on:* every change of an op needs a conversion, while the ops are still guesses.
   - *After plan 5:* until then a text is made again from its document.
   - **Recommendation: after plan 5,** when a real generator has run. Texts that are kept without their document before that may become unreadable.

**Two things that need no answer unless you disagree:**
- **Rows of a collection keep the order in which they were made.** The generators document (draft) says key order. That would give another order
  outside a group than inside, because ids change at its border. [collections.md](2026-12-23-evaluator-core/collections.md) has the reasons.
- **Memory limits:** 512 MB for each cache and 2 GB for each run by default, both set by the host. Each worker thread has its own cache.

## For forge-planner

Neither of these blocks a stage.
1. **Payload sockets that are registered by name at run time.** `addPayloadType<T>` needs a C++ type for each, but a list type comes from the op table. It is
   the mechanism that enum sockets need for the same reason (PD-011, points 2 and 3 of "what the text needs"), so one design could serve both. Until then
   UberTopo makes the types from a template, and each host lists them.
2. **`core.list.insert`, `remove` and `move` should refuse a stored value that doesn't fit its definition.**
   - **What happens now:** they read the list through the parameter's getter. `GraphDef::paramValue` gives the default for a misfit, an empty list.
     The command then writes a list of one entry over the stored one.
   - **Tried at `bd20970`:** a node's stored list had two structs with a field that its type doesn't have. After one `core.list.insert` the stored list had
     one default entry. Undo restored the two.
