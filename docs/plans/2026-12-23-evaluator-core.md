# Procedural plan 3: the evaluator core

- **Status:** draft 1, not pressure-tested, not approved. The owner approved writing the plan, not building it.
- **Row 3** of the [tasklist](procedural-tasklist.md). It starts from the [bridge spike](2026-12-23-bridge-spike.md) and its
  [outcome](2026-12-23-bridge-spike-outcome.md), whose code works and is on the branch `procedural/bridge-spike` (pull
  request 7).
- **Owner decisions it follows:** DEC-025, DEC-027, PD-001 to PD-012. PD-010 (lists), PD-011 (enum inputs) and PD-012 (large
  samples) are in `docs/procedural-decisions.md` on the branch `procedural/owner-answers` and not on this one yet.
- **Marks:** [read] means I read it in the code, [measured] that I ran an existing program, [assumed] that nobody has
  checked it. Section 9 numbers the claims.

## 1. Goal and non-goals

**Goal:** the spike's `proc/` becomes the evaluator that generators G1 to G3 are built on:

| Part | Section | Needed by |
|---|---|---|
| Lists of records as parameters | 3.1 | G2, G3; G1 for `random.pick` |
| Grids of samples, large ones outside the text | 3.2 | G3 |
| Collections, columns and the stage 0 ops | 3.3 | G1, G2, G3 |
| `switch` that runs only the chosen side | 3.4 | G2 |
| A cache with a limit | 3.5 | all; G2 and G3 hold the largest bodies |
| Cancelling, and handing results to another thread | 3.7 | all, once a host runs graphs in the background |
| The strict tier as a run option | 3.8 | all, for test fixtures |

**Non-goals.** Section 4 says which plan has each: real geometry ops, faster renames of bodies, placement, `group.map`, running
nodes in parallel, a real script language, results on disk.

**Rule for the size of this plan:** a node or feature is built here only if a path of G1, G2 or G3 in
[procedural-generators §4](../design/procedural-generators.md) uses it. Adding an op later changes neither text format nor any
saved file that doesn't use it, so leaving one out costs nothing.

## 2. What exists, and what happens to it

About 165 KB in `source/ubertopo/proc/` and four `.cc`/`.h` groups in `source/ubertopo/dcc/proc/` [read].

| File | Verdict | Why |
|---|---|---|
| `ir.h`, `write_graph.cc`, `read_graph.cc` | **Kept unchanged** | Lists, grids and `switch` need no new line in the graph text (3.1, 3.2, 3.4) |
| `ids.*`, `state.*`, `text.*`, `format.h`, `error.h` | **Kept**; `error.h` gets the codes `Data` and `Cancelled` | The rule of levels held against a reference in the spike |
| `datum.*`, `object.h` | **Changed**: atomic count of users, `TypeFns::bytes` | 3.5, 3.7 |
| `value.h`, `values.*`, `line_reader.*` | **Changed**: list and grid values, and their lines | 3.1, 3.2 |
| `op_table.*`, `op_call.h` | **Changed**: kinds `List` and `Grid`, `add_list`, `add_switch`, `OpDef::tier` | 3.1 to 3.8 |
| `check.cc` | **Kept**, except that a list or grid parameter has to be a value parameter | `switch` needs nothing special in it (3.4) |
| `run.*` | **Changed**: `switch`, data, tier, cancelling. The `Cache` class is **replaced** and moves to `cache.*` | The loop already has a stack of its own, so the "recursive" loop that the spike's §4 wanted replaced is gone |
| `script.*` | **Kept as it is**, not extended | The real language is a later plan. The bridge and the fence tests use this one |
| `number_ops.*` | **Kept**; the new ops go to `proc/nodes/` | |
| `dcc/proc/*` | **Kept**, with lists, grids and stamps added, and one fault corrected (3.1) | |
| `tests/support/proc/` (the spike's ops) | **Kept** until plan 5 has real ops | They are the only geometry that runs |

New: `proc/cache.*`, `proc/grid.*` (grid values and data sources), `proc/list.*`, `proc/nodes/` (collections and ops). Everything
in `proc/` still links only litestl and `ident/`. The include scan already enforces that.

## 3. Design

### 3.1 Lists of records (PD-010)

**What coredcc can do** [read]:
- `PropertyDef::listProp(name, structProp(…))` is accepted by `NodeTypeDef::param` and `valueParam`. `tests/graph/test_graph_io.cc`
  sets, saves and loads a list of structs with an enum inside as a graph parameter.
- A refused item is named in the error (`stops[0]`). `GraphDef::setParam` on such a parameter moves the content version and not
  the structure version, as for a number.
- `core.list.insert`, `remove` and `move` edit a list by path, with one undo step each. Whether they reach a node's parameter
  isn't covered by a coredcc test that I found [assumed; stage 2 tests it].
- An index is a place, not an identity: after an insert, entry 2 is another entry.
- **A stored list that no longer fits its definition reads as the default.** `GraphDef::paramValue` coerces, and on failure returns
  the default without saying so. A struct field that was removed is enough.

**In the op table:** `OpTable::add_list(ListDef)`, like `add_feedback`. A `ListDef` has:
- a type name, such as `corner`;
- its fields, each with a name, a type and a default: bool, int, float, string, vectors and enums. No `Ref` (DEC-025), no opaque
  type, and no list inside a list;
- optionally the name of a `key` field, an int or a string.

It adds:
- **The type,** of the new kind `List`. It is allowed as a value parameter and as a socket. An unlinked socket of the type can only be
  `none`, because coredcc's payload sockets have no literals.
- **The op `NAME.add`:** optional input `before` of the list type, one input per field, output `items`. An enum field is a value
  parameter until coredcc has enum sockets (PD-011).

**A list and a chain together:**
- An op that takes a list has a value parameter of the type and an optional input `before` of the same type.
- Its list is `before`, followed by its own parameter. `OpCall::records()` returns the two as one list.
- So `profile.make` holds literal corners itself. A corner with a linked number is a `corner.add` node, linked into `before`.
- Order is always that of the chain, so a linked entry can stand first, last or between others. Literal entries before the last
  linked one need `corner.add` nodes too.

**What that saves,** counted in `tests/dcc/proc_generators.h`:

| | Entry nodes now | Entries with literals only (PD-010) | Entry nodes that go | Left |
|---|---|---|---|---|
| G2 | 25 | 15 | 13: insulator 8, rules 4, the cross-arm's last corner | 12 |
| G3 | 25 | 18 | 17: segments 5, grades 4, rules 3, shoulder widths 4, the turning lane's last width | 8 |

PD-010's 15 and 18 count entries. Three of those stand before a linked entry and stay nodes.

**Lanes:** a lane has a list of widths inside. `road.lane` stays an op with a chain, and its widths become a list parameter. In G3 all
three lanes have a linked number, so lists inside lists would save nothing there.

**Keys:**
- An op that makes ids from entries uses the `key` field, never the index.
- Key 0 or an empty string means "no key". The id then comes from the index, and the bridge warns that it isn't stable. This is what
  the generators document says for corners, and it is needed because `core.list.insert` adds an entry with default values.
- Two entries with the same key are an error: within a parameter in `check_values`, across `before` and the parameter at run time.

**In the values text:** the graph text doesn't change, because value parameters have no line there [read]. A list stands among the
`value` lines, in the place its parameter has:

```
list d1/30.corners corner 2 at key
  row 0 0 1
  row 0.5 0 2
```

- After the type and the number of entries come the names of the fields. The reader refuses names or an order that the op table
  doesn't have. Otherwise two float fields that changed places would be read wrongly without a word.
- One entry is one line, so a changed entry changes one line.
- `list`, `grid` and `row` become reserved words for the names of snapshot types.

**Limits and hash:** 65,536 entries in a list, also after joining. The hash covers the type's name, the names of the fields, the number
of entries and each value as today (bits of floats, names of enum items).

**The bridge:**
- `property_of()` in `kind.cc` gives a `listProp` of a `structProp`, and `value_of()` reads it. `same_value()` compares entries.
- **Correction:** `read_definition.cc` and `bridge.cc` call `paramValue`, so they would run a graph with the default when a stored value
  no longer fits. The bridge will coerce `GraphNode::param()` itself and fail with the node and the parameter. This applies to all
  parameters. With lists it matters more, because one lost field drops all entries.

### 3.2 Grids of samples, and data outside the text (PD-012)

**A grid type:** the new kind `Grid` is rows × columns of finite doubles.
- It replaces the spike's snapshot with a row and a made-up id for each sample. A grid has no ids. An op that needs one per sample makes
  it from the row and column.
- It isn't tied to terrain: heights, densities and masks are grids.
- Allowed only as a value parameter, like a snapshot. At most 2^24 samples (4,096 × 4,096, 128 MB).
- Snapshots with ids, such as a path, stay in the text. They are bounded by the 8 MB limit, about 100,000 points.

**In the values text:**

```
grid d3/10.samples samples 5f1c...e2 5 9
  row 100 100.25 101 ...
grid d3/11.samples samples 88aa...07 1000 1000
```

- The line has the type, the hash, the rows and the columns.
- **A grid of up to 4,096 samples (64 × 64) has its rows in the text. A larger one never has.** The count alone decides, so a program
  still has exactly one text. 4,096 samples are at most about 100 KB.
- The hash covers the type's name, the size and the bits of the samples. It is the same in both forms.

**Who supplies the data to a run:** `RunOptions::data`, a `const DataSource *` with one function:

```
/** The grid with that hash. Null, with a reason, if there is none. */
virtual GridPtr find(Hash128 hash, string &why) const = 0;
```

- `MemoryData` is a map. The bridge fills one with the grids of its translation.
- `FolderData` reads `<hash>.grid` in a folder. The file has a line `ubertopo-grid 1`, the type's name, the size and the samples as
  little-endian doubles. `write_grid()` makes one. The file name is made from a parsed hash, so a text can't name another path.
- A saved run is therefore a graph text, a values text and a folder of grids. The folder can serve many runs, since equal grids have
  one name.
- A host with its own storage writes a third source.

**When data is missing or wrong:**
- `FolderData` checks a file's length against its size before it allocates, and hashes what it read. The runner compares type and size
  with the text.
- The error has the code `Data` and names the node, the hash and the reason: missing, cut off, or another hash.
- **The runner asks for a grid only when it calls an op that has it.** The cache key uses the hash in the text. So data for the side of a
  `switch` that isn't chosen, or for a result that the cache has, isn't needed.
- `needed_grids(program, table, values)` lists all hashes, for a host that wants to check or fetch them first.

**The bridge without hashing in every translation:**
- Today `ProcSnapshotKind::content` hashes the whole block each time. `check_values` also sorts all its ids. Together they are most of
  24.6 ms for 500 × 500 samples with nothing changed [measured].
- `ProcSnapshotKind` gets an optional `stamp(data)` that returns a few numbers. The rule for whoever writes one: a stamp never comes back
  for other content of the same block. The bridge hashes only when the stamp or the data pointer is another one.
- For a complex, the stamps of its columns fit that rule, but `Complex::version()` doesn't, because an undo can bring back an old one
  (DEC-029).
- coredcc has nothing to use instead: the Library's change log has no entry for edited content, only for a replaced data pointer [read].
- Without `stamp`, the bridge hashes as now, so forgetting it costs time and never gives a wrong result.
- A grid has no ids, so the sort goes away. The bridge keeps its own copy of the samples, as today, because the document may change while
  a run is going on.

### 3.3 Collections, columns and the stage 0 nodes

**Two value types,** in `proc/nodes/`:
- **`coll`:** rows, each with a persistent id, and named columns of one type each: bool, int, float, string, a vector or `ref`. No two
  rows have the same id. The ids of a `ref` column are mentions in the sense of `IdList`, so levels and pairs work for them already.
- **`column`:** the values of one column with the ids of its rows as mentions. An op that takes a collection and a column matches rows by
  id and fails if an id is missing. Matching by position would silently mix two collections of equal length.

**Rows keep the order in which an op made them.** This differs from the generators document (draft), which says that collections are always
in key order:
- Leaving a group changes every id to a hash. Rows sorted by id would have another order outside the group than inside.
- `curve.polyline` needs the points of a path in path order.
- The order is part of the value and of its hash. No op may make an id from a row's place.
- Every op says what order it gives. `filter` and `attr.*` keep that of their input.

**The type question: an op for each type.**
- coredcc's sockets have one fixed type, and a link in the text needs the same type at both ends.
- An op that takes a number or a column would need sockets that change their type. Nothing in G1 to G3 is impossible without it: it
  costs names in the op table, not nodes in a graph.
- `math.*` is for numbers, `column.*` for columns. `column.math` and `column.compare` take either a second column or a number.

**Ops built here.** "Kept" means that the ids are those of the input.

| Op | Inputs; parameters (! structural) → outputs | Ids | Needed by |
|---|---|---|---|
| `math.add`, `sub`, `mul`, `div` | exist | – | all |
| `vec.make2`, `vec.make3` | x, y (, z): float → value | – | G2 (12 nodes) |
| `vec.split3` | value: vec3 → x, y, z | – | G2 |
| `series` | first, count: int → items: coll with `number` | (number) | G1, G2 |
| `series.each` | parents: coll, first: int, counts: column → items: coll with `parent` (ref), `number` | (parent id, number) | G1: `layout.grid` as a group |
| `attr.get` | items: coll; name! → values: column | Kept | G2, G1 |
| `attr.set` | items: coll, values: column; name! → items | Kept | G1, G2 |
| `attr.join` | items, from: coll; by!, prefix! → items | Kept | G2 (wires) |
| `column.math` | a: column, b: column?, number: float; op! → values | Kept | G1, G2 |
| `column.vec3` | x, y, z: column → values | Kept | G2 |
| `column.compare` | a: column, b: column?, number: float; op! → flags | Kept | G1, G2 |
| `filter` | items: coll, flags: column → match, rest | Kept | G1, G2 |
| `random.pick` | items: coll, seed: int; name!, choices: list → values: column of strings | Kept | G1 |
| `switch.T` | choice: bool, no: T, yes: T → value: T | Kept | G2, with T = body |

- `column.scale` of the spike's table goes: it is `column.math` with a number.
- `attr.join` fails if a `ref` is null or names no row of `from`.
- `random.pick` draws from litestl's Philox `Stream`, keyed by the seed and `name`, with the row's id as the element. `choices` is a list
  of items and weights.
  - The ids inside a group don't say which instance they are from. So two instances with the same seed pick the same, which is what
    PD-002 asks for: the difference comes from the `seed` input.

**Stage 0 nodes not built here:**

| Node | Where | Why that is safe |
|---|---|---|
| `logic`, `select`, `compare` for numbers | The first plan that needs one, likely 5 | Ordinary ops |
| `random.value`, `aggregate` | 8 (G4) | Ordinary ops. The path of G4 is the first to use `aggregate` |
| `seed.derive`, `merge` of collections | 9 (G5) | Ordinary ops |
| `resolve` for a connector's name | 4, with connectors | An ordinary op whose `Ref` comes from the ids of its input (3.6) |
| `resolve` for an id from outside | The plan for overrides | 3.6 fixes the form of such an id |
| `group.map` | 9 | Only G5 uses it. An element's id would take the place of a group's NodeId in the rule of levels, and in the paths of feedback state, which now have only NodeIds. That needs a plan and a test of its own |

`input`, `output`, `literal` and `group` exist as parts of the IR.

### 3.4 `switch`

- `OpTable::add_switch(type)` adds `switch.TYPE` with the new role `OpRole::Switch`. The text shows an ordinary op.
- `Runner::step_op` already fetches one input after the other and puts the pending one on its stack [read]. For a switch it fetches
  `choice` and then only the chosen input. The result is that input's value, ids and all, and isn't cached again.
- **Both sides have to be linked.** A result is never `none` in this IR, and the checks rely on it. G2 links only `yes` now and lets the
  result be `none`, but `body.merge` needs a value, so that graph couldn't run with `with_wall = false`. G2 gets an empty body for `no`
  (plan 5 has the op).
- **Checks see both sides.** A cycle through the side that isn't chosen is refused, and so is a type error in it.
- **Feedback** in a side that isn't chosen keeps its state. `finish_state()` already does that for reads that weren't evaluated.
- More than two choices are a chain of switches. G1 to G3 have none.

### 3.5 The cache

**What it holds today** [read]: results of ops and values renamed at a group's border, in one map without a limit.

**The limit:**
- `Cache::set_limit(bytes)`, 512 MB by default. The host chooses.
- `TypeFns` gets `bytes(const Object &)`, an estimate. A `Datum` adds its `IdBook`, which has 40 bytes for each id and completed level.
  Memory that two values share is counted twice, so the cache holds less than its limit, never more, as far as the estimates are right.
- An entry remembers the run and lookup that used it last.
- **Entries are thrown out only at the end of a run,** also of one that failed or was cancelled: the longest unused first, until the rest
  fits. During a run it would free little, because the run holds every value until it ends [read].

**Why the simple rule is good enough:** a key is made from the content of the inputs, not from how they were made. After an entry was thrown
out, the op runs once more, gives the same content, and everything after it is found. So a lost entry costs one call of its own op, or
one rename, and nothing downstream.

**A limit for one run:** `RunLimits::max_bytes`, 2 GB by default, counts the values made or taken from the cache in the run. Without it, a
limit on the cache wouldn't limit memory. The error is `TooLarge` at the node that went over.

**Copies of a body for each group level:**
- They stay. A body that leaves two groups is in the cache three times.
- They count in bytes and are thrown out like any entry. `RunStats` reports the bytes of results and of renamed values separately, so
  that plan 5 can decide with numbers.
- Real relief is plan 5's: a rename that shares everything but the id columns. Attribute columns are stored in shared pages already.
- **Not done: renaming late,** only when an op reads the value. Keys would have to be made from a hash of the value before the rename, and
  equal values that came by different ways would no longer find each other's results.

### 3.6 Ids inside groups

- The spike's rule of levels stays unchanged, with its reference test and its 60,000 random graphs.
- **An id alone is not enough outside a `Datum`.** To find the element again inside a group, one needs its level and its pairs: the
  completed id, the group node and the inner id, for each level.
- What has to keep them:

| What | Now | Plan |
|---|---|---|
| A value between nodes, a `ref` column included | `IdBook` | exists |
| Feedback state | `level` and `pair` lines of the state text | exists |
| A placement's id and its element in the prototype | – | 4 |
| An override or a selection that a document keeps | – | the plan for overrides |

- **The form for the last two is that of the state text:** an id, its level, and its `pair` lines. This plan moves the code that reads and
  writes them out of `state.cc` into `ids.*`. It adds no new user of it.
- **How `resolve` uses them:**
  - From a name: the op looks for the connector in its input and gives its id. The id is one of the input's, so `OutputBook` gives it the
    right level and pairs. The evaluator needs nothing new.
  - From an id outside: the id enters at the root with its pairs. Entering group g changes it back to the inner id, as for any value. If g
    didn't complete it, it stays as it is and matches nothing, and `resolve` says so in its status.

### 3.7 Threads, purity, cancelling, errors

- **The first version starts no threads.** One run is one thread. An op may use threads inside if its result doesn't depend on their number.
- **Several runs at once** are allowed if each has its own `Cache`, `State` and result. The op table, program, layout, values and a
  `DataSource` may be shared, since a run only reads them. This is enough for DEC-027's batches.
- **The count of users in `Object` becomes atomic.** It is a plain int now. A host that shows the last result while a worker computes the
  next one shares objects between two threads.
- **Purity:** an op may use its inputs, its parameters and its NodeId. No clock, file, global or random device. A test runs every op twice
  with an empty cache and compares hashes.
- **Cancelling:** `RunOptions::cancel` is a pointer to an atomic flag. The runner looks at it before each step, and long ops can ask
  `OpCall::cancelled()`.
  - A cancelled run has the error `Cancelled` and returns the state it was given, as every failed run does.
  - Results that were finished stay in the cache, so the next run goes on from there. An op that was cancelled inside gives nothing.
- **Errors:** the first one ends the run, as now. It has the definition, the node, the instance as a path of group nodes, and the node
  that a bad input came from. Errors aren't cached.

### 3.8 Determinism tiers

- `RunOptions::tier` is `Fast` (the default) or `Strict`. The key already has a place for it, a constant 0 now, which stays the value for
  `Fast`.
- `OpDef::tier` says what an op can do:
  - `Exact`: the same bits in both tiers. The key always has 0, so the tiers share the result.
  - `Both`: the function asks `OpCall::strict()` and uses `detmath` then. The key has the tier.
  - `FastOnly`: a strict run refuses it with the node's name. This is the default, so an op can't claim strictness by accident.
- All ops of 3.3 are `Exact`: integers, hashes, comparisons, and + − × ÷ on doubles. The build turns off fused multiply-add and fast math
  for every compiler [read].
- Core §3.11 allows a strict result to serve a fast request. For `Exact` ops that happens. For `Both` it isn't done here: no such op exists
  before plans 5 and 6.

### 3.9 Compatibility

- **The graph text stays `ubertopo-proc 1`,** and its grammar doesn't change.
- **The values text stays `ubertopo-run 1`** with two new kinds of lines. Old texts read as before. A build without lists refuses a new text
  at its first `list` or `grid` line.
- **The regression test for both:** the committed `fence.*` files and their hashes stay the same, byte for byte. `g2.*` and `g3.*` are
  made again, because their op table changes.
- **Versions of ops:** a graph names the version of every op, and the reader refuses another one [read]. No op is upgraded here. A text is
  made again from its document.
- **A list type has no version.** Its field names are in the text, so another set of fields is refused. A change of meaning under the same
  names needs a new version of the ops that use it.
- **No promise yet** to read old files (see "For the owner").

## 4. What is left out, and who has it

| What | Plan |
|---|---|
| Body ops, an empty body, renames that keep attribute columns and share pages, ops that take their ids | 5 |
| Prototypes, connectors, `resolve` by name, a frame type | 4 |
| Neighbouring stations, a path's direction | 6 |
| Real terrain and road ops, which use grids | 7 |
| `aggregate`, `random.value`, read regions of queries | 8 |
| `group.map`, `seed.derive`, `merge` | 9 |
| Running nodes in parallel | None yet. To plan when a measured run has independent slow nodes |
| Script language, overrides, a cache on disk | Not planned yet |

## 5. Stages

Each is for one fresh agent and ends with its tests passing, a commit and a push. Stages 1, 3, 5 and 6 don't need coredcc.

1. **Lists in `proc/`:** `add_list`, `NAME.add`, `records()`, checks, the `list` lines, hashes, hostile texts.
2. **Lists in the bridge:** properties, reading, the correction for stored values that don't fit, `core.list.*` with undo. G2 and G3
   rewritten with lists and `with_wall` corrected.
3. **Grids in `proc/`:** the kind, both text forms, `MemoryData`, `FolderData`, errors, hostile files.
4. **Grids in the bridge:** grids from blocks, stamps, G3 with 1,000 × 1,000 samples translated and read back.
5. **The runner:** `switch`, tiers, cancelling, atomic counts, runs on several threads.
6. **The cache:** sizes, the limit, throwing out, `max_bytes`, numbers from the fence.
7. **Collections:** `coll`, `column`, `vec.*`, `series`, `attr.*`, `column.*`, `filter`.
8. **`series.each`, `random.pick`, and the proof:** a graph for the openings of a facade as records, without geometry. It is made as a
   `GraphDef`, written as text and run without coredcc, with the same hash. It uses a list, a switch, two instances of a group and
   `layout.grid` as a group. Then the documents: `procedural-ir-text.md`, `procedural-core.md`, the generators document, and the tasklist.

Stages 1, 2; 3, 4; and 5, 6, 7 are three chains. They can run side by side, except that all touch `op_table.*`. Stage 8 needs all of them.

## 6. Tests

**Those that would show that the design is wrong:**

| # | Test | What a failure means |
|---|---|---|
| T1 | Random graphs run with a cache limit of 0, a small one and none. Outputs and state are the same bytes | A key misses something, or throwing out isn't harmless |
| T2 | Throw out one entry at a time and run again. Exactly one op or rename is done more | The reasoning in 3.5 is wrong, and the simple rule may be too expensive |
| T3 | The same records as a parameter, as a chain and mixed at each place. The consumer's output has the same hash | A list and a chain don't mean the same |
| T4 | Insert, move and remove entries with keys. The ids of other entries' elements stay | Keys don't do their work |
| T5 | A collection leaves a group, is filtered and joined outside, and enters again. The result equals the same work done inside, with ids completed | Row order or mentions break the rule of levels |
| T6 | A grid of 4,096 and one of 4,097 samples: write, read, run. Force the small one outside in a test: same hash, same op key | The two forms aren't one value |
| T7 | The `fence.*` files and hashes are unchanged after every stage | The change isn't an addition |

**Others:**
- **Lists:** wrong count, wrong field name, swapped fields, NaN, equal keys, 65,537 entries. In coredcc: a file whose struct def lost a field
  gives an error with node and parameter, not a default. A `stops[2].at` path and `core.list.*` edit with undo, and translate as a value
  change without a new graph text.
- **Grids:** a missing file, a short one, a long one, a changed byte, a size that would overflow, a NaN. An unchanged run with an empty data
  source succeeds from the cache. A stamp that doesn't move means no call of `content`, and one that moves without a change gives the same
  text.
- **Switch:** the other side has an op that always fails, and one that counts. Neither is called. Change the choice and back: nothing runs
  again. A feedback pair on the other side keeps its state. A cycle through it is refused.
- **Cancelling:** at every step number of a small graph. Afterwards the state is the one given, and a new run has the result of an uncancelled
  one.
- **Threads:** four threads run the same program, each with its own cache, under the thread sanitizer in CI. One thread drops results that
  another still uses.
- **Tiers:** a strict run of a `FastOnly` op fails and names it. `Exact` results are shared between tiers. Golden hashes of all ops of 3.3 are
  the same on every compiler in CI.
- **Purity:** every op twice with an empty cache.

## 7. Risks

| Risk | Way out |
|---|---|
| Lists need more than one level for a real generator | `add_list` can allow a list as a field later. The text would need a second indentation, which old texts don't have |
| A size estimate is far too low, and the cache goes over its limit | Stage 6 compares the estimate with litestl's allocation count for the fence. More than 25% off: count the pages of the columns |
| A run's own values are larger than the cache's limit, so an unchanged run repeats work each time | `RunStats` reports the bytes thrown out. The host raises the limit |
| A host writes a stamp that comes back for other content | A checked mode hashes anyway and compares. Tests run in it |
| The folder of grids is lost or grows without end | The error names the hash. `needed_grids()` of the kept texts says which files are still used |
| Matching columns by id is slow for 100,000 rows | Compare the two lists of ids first. They are usually equal, and the map isn't needed then |
| Two chains of stages change `op_table.*` at once | Stages 1 and 3 add their kinds one after the other |

## 8. Stop rule

Stop, write down what was found, and ask, if:
- a stage needs a change of the rule of levels, of the graph text's grammar, or of an owner decision;
- T1, T5 or T7 fails and the cause is the design, not a mistake in the code;
- a stage needs a change in coredcc or litestl;
- after stage 6, an unchanged run of the fence with 1,000 stations takes more than 1 ms (now 0.06 ms [measured]).

## 9. Claims that the plan depends on

**Read in the code:**
1. coredcc takes a list of structs as a structural and as a value parameter of a graph node and saves it (`node_type.cc`, `test_graph_io.cc`).
   The test covers a structural one with structs, and `flat_key_fixture.h` a value one with floats, not a value one with structs.
2. `GraphDef::paramValue` returns the default for a stored value that doesn't fit, and both places of the bridge use it.
3. Value parameters have no line in the graph text, so lists and grids don't change its grammar.
4. Of the 25 entry nodes, 13 go in G2 and 17 in G3 with the rule "`before`, then the parameter".
5. `step_op` can evaluate a switch without a change to `check.cc` or to the stack.
6. `finish_state()` keeps the state of reads that weren't evaluated.
7. G2's `switch.body` with an unlinked side can't work, because no result may be `none`.
8. The cache key is made from the hashes of the inputs' content and levels, so an entry that was thrown out costs only its own op.
9. The runner holds all values until the run ends, so throwing out earlier would save little.
10. coredcc's change log doesn't report edited content of a block.
11. No sharing across threads is safe now, because `Object::users_` is a plain int.
12. The key has a constant 0 for the tier. If `Fast` keeps it, no key changes.

**Measured on 2026-12-23,** with programs built before the last rebase (RelWithDebInfo, one run each):
13. 500 × 500 samples: 24.6 ms for a translation with nothing changed, 17 MB of text, refused as too long. 300 × 300: 8.3 ms, 6.1 MB, and
    159 ms to read.
14. The fence at 1,000 stations: 980 ms at first, 0.055 ms with nothing changed. One more group level: 1,416 ms and 0.061 ms. Its rename
    takes 334 ms.

**Assumed:**
15. `core.list.*` and paths into entries work on a node's parameter.
16. The names of a list's fields may be any identifier in coredcc. It refuses `length` and `active` for sockets and parameters.
17. With stamps and without the sort, an unchanged translation takes under 1 ms at any grid size.
18. Hashing 1,000 × 1,000 samples takes about 50 ms, once per load. This is scaled from the spike's 21 ms for 100,000 path points.
19. Atomic counts don't slow the unchanged run of the fence by more than 10%.
20. 512 MB is enough for G1 to G3 at the sizes people edit. Nobody has measured the size of a body in memory.
21. `series.each` and `column.math` are enough to build `layout.grid` as a group. Stage 8 tries it. If not, it becomes an op of plan 5.
22. The generators' signatures in `generator_table.h` are guesses, so the ops that G1 to G3 really need may differ. G1 has no graph yet and
    was judged from its path only.
23. + − × ÷ on doubles give the same bits on all compilers in CI with the flags in use.

## For the owner

1. **Lists with one level only.** PD-010 names a road's lanes as an example. A lane has a list of widths, so lanes as one parameter would
   need lists inside lists. Is one level enough for now? *Recommendation: yes. In G3 every lane has a linked number and would stay a node
   anyway. The widths become a parameter.*
2. **Where samples leave the text.** *Recommendation: above 4,096 samples (64 × 64), decided by the count alone, with a folder of files named
   by hash next to the text.* Small examples then stay one file.
3. **Missing samples when the result is in the cache.** Should the run fail? *Recommendation: no. It runs, and a host that wants to be sure
   asks for the list of needed data first.*
4. **When does the promise to read old texts start?** *Recommendation: when plan 5 is done, because the op signatures are guesses until a
   real generator has run.*

## For forge-planner

- Nothing is needed from coredcc to start. Enum sockets are asked for in PD-011. Until they exist, an enum field of `NAME.add` is a
  parameter.
- **For information:** `GraphDef::paramValue` hides that a stored value no longer fits. The bridge will check that itself.
- **If stage 2 finds** that `core.list.*` doesn't work on a node's parameter, that becomes a request here.
