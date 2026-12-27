# Evaluator core: switch, tiers, cache, threads

Part of [procedural plan 3](../2026-12-23-evaluator-core.md), draft 3. Paths are in `source/ubertopo/`.

## `switch`

- `OpTable::add_switch(type)` adds `switch.TYPE` with the new role `OpRole::Switch`. The text shows an ordinary op.
- `Runner::step_op` already fetches one input after the other and puts the pending one on its stack [read]. For a switch it fetches
  `choice` and then only the chosen input. The result is that input's value, ids and draw keys included, and isn't cached again.
- **Both sides have to be linked.** A result is never `none` in this IR, and the checks rely on it. G2 links only `yes` now, so it couldn't run
  with `with_wall = false`. In the stage with `switch`, G2 gets a `body.empty` for `no`. Plan 5 writes that op; here it has a signature only.
- **`step_op` has to move past the literal of the input that it skips,** or the next input reads the wrong one. A test has a switch of floats
  with a literal on the side that isn't chosen.
- **Checks see both sides.** A cycle through the side that isn't chosen is refused, and so is a type error in it.
- **More than two choices** are a chain of switches. G1 needs that: its three levels of detail are two `math.compare` of a level number and
  two `switch.body`.
- **An error in a value that came through a switch** names the op behind it. `Runner::origin` already walks through groups, and does the same for a
  switch, along the chosen side.

**Feedback in a side that isn't chosen** (question 1 for the owner). The plan is built for the recommendation, "frozen":
- The read and the write don't run, and the state stays as it is. `finish_state()` already does this for reads that weren't evaluated [read].
- When the side is chosen again, the read gives the output of the last run in which the side was chosen, also if that is 100 runs ago.

## Determinism tiers

- `RunOptions::tier` is `Fast` (the default) or `Strict`.
- `OpDef::tier` is one of two:
  - `Exact`: the same bits on every machine.
  - `FastOnly`: the default, so an op can't claim to be exact by accident.
- **A strict run is refused before it starts,** and so before any lookup in the cache, if a definition that the root uses has a `FastOnly` op. The
  error names the node. This includes the side of a `switch` that isn't chosen, because the choice isn't known yet.
- So a strict run has only `Exact` ops, whose results are the same in both tiers. The tier's place in the key keeps its constant 0, no key changes,
  and a strict run may use a cache that a fast run filled.
- **State that is given to a strict run is an input like the others.** The run promises that the same graph, values and state give the same bits
  everywhere. It doesn't promise that the state itself was made by a strict run, and the state's text doesn't say how it was made. A test that
  compares machines starts without state or with a committed state file.
- **Left out:** an op with a strict and a fast version of its function, and `OpCall::strict()`. The first op that needs `detmath` brings them (plan 5
  or 6), and with them the tier in the key.

**Ops that become `Exact`:**

| Ops | Why |
|---|---|
| `math.*`, and so every script | + − × ÷ on doubles. The build turns off fused multiply-add and fast math for every compiler [read] |
| `feedback.read.*`, `feedback.write.*`, `switch.*`, `NAME.add` | They pass values on |
| All ops in [collections.md](collections.md) | Integers, hashes, comparisons, and + − × ÷ |
| The spike's ops of the fence: `doc.curve`, `curve.stations`, `points.offset`, `points.follow`, `body.box`, `body.extrude`, `body.place`, `body.merge` | They use `std::sqrt` and `std::floor` besides, both exact on doubles [read]. The fence's committed hashes agree on the compilers in CI. They are test ops, but the fence is the fixture that the strict tier is for |

## The cache

**What it holds today** [read]: results of ops and values renamed at a group's border, in one map without a limit.

**The limit:**
- `Cache::set_limit(bytes)`, 512 MB by default. The host chooses.
- `TypeFns` gets `bytes(const Object &)`, an estimate. **For a body it counts the allocated pages of its columns and a base size,** not rows: a
  body of 8 vertices takes about 2,700 bytes for each vertex, one of 52,000 takes 341 [measured]. Small bodies are the normal case in G2.
- To it come the `IdBook` (24 bytes for each id, 40 for each completed level, and its list of other ids) and **a base size for each entry**. A
  `Datum` of one number takes 300 to 430 bytes [measured], so a million of them aren't free.
- **Each object counts once, however many entries hold it.** The cache keeps a count of holders for each object. The object's bytes are added with the
  first holder and taken away with the last. The books and base sizes count for each entry.
  - Draft 2 counted an object once for each entry. A body of 3 MB that enters and leaves 201 instances of a group takes 91 MB in the cache [measured]
    and would have counted as about 1.2 GB. With 1,000 instances nearly everything would have been thrown out after each run.
- Pages that two different bodies share are still counted twice, so the cache can hold less than its limit.
- An entry remembers the run and lookup that used it last.
- **Entries are thrown out only at the end of a run,** also of one that failed: the longest unused first, until the rest fits. During a run it would
  free little, because the run holds every value until it ends [read].

**Why the simple rule is good enough:** a key is made from the content of the inputs, not from how they were made. After an entry was thrown
out, the op runs once more, gives the same content, and everything after it is found. So a lost entry costs one call of its own op, or
one rename, and nothing downstream.

**One exception:** if that op has a large grid, it needs the samples again. A run that succeeded from the cache without the folder of grids then fails with `Data`.
The error is right, but it can come after a run in which nothing seemed to be missing.

**A limit for one run:** `RunLimits::max_bytes`, 2 GB by default. Without it, a limit on the cache wouldn't limit memory.
- **It counts each distinct object once in a run, and each distinct `Datum` once** (its base size, string and `IdBook`), whether they were made or came from
  the cache. The run keeps a set of both kinds of pointer. Grids that a data source gave count too.
- So 1,000 lamp posts that share one body of 3 MB count 3 MB for the body, and about 0.44 MB for the ids of each instance [measured], 440 MB together. Their
  renamed copies are distinct objects and count as well.
- The error is `TooLarge` at the node that went over.

**Measured with the fence** (litestl's own count of allocated bytes; "cache" is what is freed when it is cleared after a run whose results were
dropped):

| Stations | Vertices | The final body | Cache, 39 entries | Cache with the fence in one more group |
|---|---|---|---|---|
| 10 | 520 | 0.24 MB | 1.3 MB | 1.6 MB |
| 100 | 5,200 | 2.0 MB | 6.3 MB | 8.7 MB |
| 1,000 | 52,000 | 19.0 MB | 50.9 MB | 75.2 MB |

- A body takes about 380 bytes for each vertex.
- The cache holds about 2.7 times the final body. One more group adds a renamed copy (19 MB) and its pairs of ids (about 5 MB).
- So 512 MB hold about seven different versions of the largest fence in a group, or one version with about 350,000 vertices. That is enough for G1 and
  G2 at the sizes people edit. A large terrain tile (G3) may need a higher limit, which the host sets.

**Values that ops keep** (added 2026-12-26, [why](../2026-12-26-bodies-as-copies/wires-kept-test.md)):
- An op that makes many things in one call can keep each of them: `OpCall::keep(kind, key, value)` and `OpCall::find_kept(kind, key)`.
  `wire.span` keeps each finished wire, so a moved pole makes only the wires next to it.
- They are ordinary entries, with a tag of their own and the op's name and version in the key. The limit, `clear`, counting shared objects
  once, and one table and thread for each cache hold for them too.
- **Rules for the op:**
  - A value depends only on its key, which also has the ids in the value and their depth.
  - Only a finished value is kept, never a failure.
  - Both functions are called from the run's own thread.
  - An op has to work without them: with a limit of 0 nothing is kept, and an entry can be lost at any time.
- `RunStats::kept_made` and `kept_hits` count them apart from the results of ops.
- **What `max_bytes` counts can depend on earlier runs.** Objects are counted by address. If a wire was thrown out while an old result
  still holds it, an equal new one counts again. So a run close to the limit can pass or fail by what ran before. No result changes.

**Copies of a body for each group level:**
- They stay. They count in bytes and are thrown out like any entry. `RunStats` reports the bytes of results and of renamed values separately, so
  that plan 5 can decide with numbers.
- Real relief is plan 5's: a rename that shares everything but the id columns.
- **Not done: renaming late,** only when an op reads the value. Keys would have to be made from a hash of the value before the rename, and
  equal values that came by different ways would no longer find each other's results.

## Threads

- **A run uses one thread. Several workers may run at the same time if they share nothing.** Each worker has its own op table, program, values, cache, state,
  result and data source, and uses them again for its next run.
  - They belong together: a program and a cache hold indices of their op table.
  - The table is on the list because its defaults can hold lists, whose count of users is a plain int. The runner itself only reads the table.
- **What that costs:** up to 512 MB of cache for each worker, so 8 GB for 16 workers with the default, up to 2 GB for each run, and a copy of each large
  grid (at most 128 MB). A host with many workers sets lower limits.
- **What the workers still share** [read]: litestl's allocator and column registry (locked or atomic), the counters of versions (atomic), and the task pool, for
  which runs with parallel ops compete.
- One test holds the rule: four threads, each a worker with everything of its own, under the thread sanitizer in CI.
- An op may use threads inside if its result doesn't depend on their number.
- **Left out, because no host needs it yet:** cancelling, sharing objects between threads, atomic counts, and handing a running input out of the bridge.
  The plan that adds runs in the background has to solve (it has a row under "Later" in the [tasklist](../procedural-tasklist.md)):
  - **A fixed input for each run.** `ProcBridge::graph()` returns a reference that the next translation writes into, and the bridge drops grids that a
    running run may still ask for.
  - **Settled column versions before a body is shared.** `PagedStore::version()` is `const` and writes without a lock, and copying a `Complex` calls it.
    An atomic count of users alone doesn't make sharing safe.
  - **Dropping the outputs of a cancelled op.** An op that stops half way without calling `fail()` would put half a result into the cache under a normal key.

## Purity and errors

- **Purity:** an op may use its inputs, its parameters and its NodeId. No clock, file, global or random device. What it kept in earlier calls
  can only save time ("Values that ops keep"). A test runs every op twice
  with an empty cache and compares hashes.
- **Errors:** the first one ends the run, as now. It has the definition, the node, the instance as a path of group nodes, and the node
  that a bad input came from. Errors aren't cached.

## Ids inside groups

- The spike's rule of levels stays unchanged, with its reference test and its 60,000 random graphs.
- **An id alone isn't enough outside a `Datum`.** To find the element again inside a group, one needs its level and its pairs: the
  completed id, the group node and the inner id, for each level.

| What has to keep them | Now | Plan |
|---|---|---|
| A value between nodes, a `ref` column included | `IdBook` | exists |
| Feedback state | `level` and `pair` lines of the state text | exists |
| A placement's id and its element in the prototype | – | 4 |
| An override or a selection that a document keeps | – | the plan for overrides |

- **The form for the last two is that of the state text:** an id, its level, and its `pair` lines. The code stays in `state.cc` until one of them needs it.
- **`resolve` from a name** looks for the connector in its input and gives its id. The id is one of the input's, so `OutputBook` gives it the
  right level and pairs.
- **`resolve` for an id from outside:** the id enters at the root with its pairs. Entering group g changes it back to the inner id, as for any value. If
  g didn't complete it, it stays as it is and matches nothing, and `resolve` says so in its status.

## Compatibility

- **The graph text stays `ubertopo-proc 1`,** and its grammar doesn't change.
- **The values text stays `ubertopo-run 1`** with two new kinds of lines. Old texts read as before. A build without lists refuses a new text
  at its first `list` or `grid` line.
- **The regression test for both:** the committed `fence.*` files and their hashes stay the same, byte for byte. `g2.*` and `g3.*` are
  made again in the stages that change their op table.
- **Versions of ops:** a graph names the version of every op, and the reader refuses another one [read]. No op is upgraded here. A text is
  made again from its document.
- **A list type has no version.** Its field names are in the text, so another set of fields is refused. A change of meaning under the same
  names needs a new version of the ops that use it.
- **No promise yet** to read old files (question 5 for the owner).
