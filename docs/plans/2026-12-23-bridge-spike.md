# Bridge spike: from a `GraphDef` to IR text to a result

Status: **draft 4** (2026-12-23), approved by the owner, all four decisions as recommended. Pressure-tested twice; §9
records what broke. Stage 1 is built (§10). Plan 2 of the [procedural tasklist](procedural-tasklist.md).

- **Decided already, not reopened here:** DEC-025, DEC-027, PD-002 and PD-005.
- **Sources:** [procedural-core.md](../design/procedural-core.md) §2.3 and §3;
  [procedural-generators.md](../design/procedural-generators.md) §3 and §6.5; forgedcc's
  `docs/research/2026-12-16-repository-boundaries.md` §3, §5 (step 8) and §7 ("the report"); coredcc's
  `docs/embedding.md`, "Graphs" and "Checking a graph without evaluating or flattening it".
- **Read at:** UberTopo `9690290`, coredcc `e4f03c5`, litestl `818e036`.

## 1. What the spike answers

1. Can a `GraphDef` of a compiled kind be translated, one definition at a time, into text that is the same every time?
2. Does a program without coredcc get an equal result from that text?
3. Can equal group instances share cached results while every element keeps an id of its own?
4. Can a parameter change without translating anything again?
5. Can feedback, scripts and input from the document all be expressed this way?

**Not in the spike:** the evaluator's final API, cycles on (iteration), threads, region-keyed dependencies, `switch`,
`group.map`, attributes, random numbers, the script language's design, UI, commands, and showing a result in forgedcc.
PD-008 has generators build in Lattice coordinates; the operators used here exist only for `double`, so the spike uses
`double`.

## 2. The proof

### The graph: a fence
It uses only operators that exist (`ops/primitives.h`, `ops/extrude.h`), and is a small version of generator G2.

| Definition | Inputs → outputs | Nodes |
|---|---|---|
| `post_width` | height → width | A script, for example `width = height * 0.1 + 0.05;` |
| `post` | height → body, top | `post_width`, `body.box`, `body.extrude` on the box's top face. `top` is a `Ref` to that face |
| `cap` | body, top → body | `body.extrude` on a face that was made outside |
| `capped_post` | height → body, top | `post`, then `cap`. So `cap` is also used inside a group |
| `follow` | points → points | A feedback pair and `points.follow`: each point goes half way from its last position to its new one |
| root | height, spacing → body | below |

- **Root:** `doc.curve` gives the path and `curve.stations` the points along it. `points.offset` makes three parallel
  rows.
  - Rows 1 and 2 use `capped_post` with equal inputs, each row through its own `follow` group. Row 3 uses `post` with
    another height, then `cap`, then extrudes the same `top` a second time in the root.
  - `body.place` copies a post to each point of a row, and `body.merge` joins the rows.
- The rows and posts are far enough apart that no two bodies touch. The tests keep `height` within that range.
- **`curve.stations` names a point** by the path vertex before it and its number from there. A point keeps its id when
  the path moves, which `points.follow` relies on. New ids start at their target.

### Two larger graphs, translated but not run
The report asks for more than a toy. The node paths of G2 (barriers and power lines) and G3 (terrain with a road) in
generators §4 are written as `GraphDef`s, with op table entries that have a signature and no function. They are
translated, checked, and read back from text. This shows whether the graph and the text can carry a real generator
before its ops exist. They need more than the fence does:
- **Literals** of type bool, int, string, enum and vector, and `none` for an optional input without a link (the ground
  height in G2).
- **Collections** (points, placements) are value types with named columns, so the text only names their type.
- **Lists of records** (profile points, alignment segments, lanes) are chains of nodes, one for each record. If that
  is unusable, the finding goes to plan 3.
- **Merges** have two body inputs and are chained, since a coredcc node type has fixed sockets.
- **Terrain samples** are a second kind of snapshot, with a content hash like the curve's.
- **Connector names** are strings that an op looks up in a body made in the graph, so no id comes from outside.

### What "equal" means
| Compared | How |
|---|---|
| A body | `topo::content_hash`: everything serialised, which includes ids, row order and attributes |
| Scalars, points, refs | a 128-bit hash of the type and the raw bits, so −0 and +0 differ |
| The state after a run | the hash of each feedback value, by its key |
| The IR text | byte for byte |

Equal hashes would also hold if both sides were wrong in the same way. So the tests also check:
- `topo::validate` at the Global level, and the exact numbers of vertices, edges and faces;
- that no two elements share an id;
- that changing one number in the text changes the hash;
- positions and ids of one post that were worked out by hand;
- the reference evaluator of §5, because A, B and C share one evaluator and would share its bugs.

### Who computes it
| Run | Program | Input |
|---|---|---|
| A | `test_dcc_proc` (links coredcc) | the IR from the bridge, never written as text |
| B | `test_dcc_proc` | the same IR, written as text and read back |
| C | `test_proc_run` (doesn't link coredcc) | the text and values from files in the repository |

- The files for C are committed under `source/ubertopo/tests/data/proc/`, with the expected hashes. The author test
  builds its graph with fixed node ids (`insertNode`) and requires its text to equal the committed file.
- C runs in the presets that build the whole tree. `gcc-dcc` builds only `ut_dcc_tests`, so `test_proc_run` joins that
  target, and all three run there.
- A `.gitattributes` entry marks the data files `-text`. Without it, git on Windows would change their line ends.
- Each run covers three frames, with the path moved before the second and third.
- **The committed graph uses only exact operations** (+, −, ×, ÷, square root). `prism_arrays` calls `std::cos`, whose
  result may differ between C libraries, so it stays out.

## 3. Design to test

### 3.1 Targets
| Target | Holds | Links |
|---|---|---|
| `ubertopo_proc` (`proc/`) | IR, text form, op table, checks, evaluator, ids, cache, state | `ubertopo_ident`, litestl `util` |
| `ut_proc_ops` (`tests/support/proc/`) | the spike's geometry ops and value types | `ubertopo_proc`, `ubertopo_ops` |
| `ubertopo_dcc_proc` (`dcc/proc/`) | the bridge | `ubertopo_proc`, `ubertopo_dcc`, coredcc's graph library |

- On Windows the tests link one shared library, so `ubertopo_proc` and `ut_proc_ops` go into `UT_SHARED_MEMBERS`.
  `test_dcc_proc` names `ubertopo_dcc` among its libraries, which keeps it static as the other `dcc` tests are.
- `proc/` doesn't know geometry. A value type is registered with a name and functions to hash a value, list its ids
  and rename its ids. This tests generators §6.6's first risk.
- `register_complex` doesn't call the bridge's registration, so no host sees the kind yet.
- A CMake scan, modelled on `check_pcurve_readers.cmake`, fails when a file outside `dcc/` and `tests/dcc/` includes a
  coredcc header. It is recommended in DEC-027 and doesn't exist yet.

### 3.2 The op table
- One entry per op: name, version, inputs, outputs, parameters, and a function. A parameter is *structural* or a
  *value*.
- The bridge makes the coredcc node types from this table: `payloadInput` for value types without a literal, `param`
  for structural parameters, `valueParam` for the rest.
- A `Ref` parameter is refused when the table is built (DEC-025).

### 3.3 The IR text
Two texts, so that a parameter is never part of the graph:

```
ubertopo-proc 1                          ubertopo-run 1
op body.box 1                            graph <hash of the exact text>
op body.extrude 1                        value d1/41.height 1.2
def d1 group                             input spacing 2.5
  in 811 float "height"                  curve d2/77.block <content hash>
  out 902 body "body"                      point <id> 0 0 0
  node 41 body.box                         point <id> 4 0 0
    size_z = in 811
    size_x = value
  node 57 body.extrude
    body = 41 body
    face = 41 top
  result 902 = 57 body
```

- **Order:** definitions depth first from the root, following group nodes by `NodeId`, each after those it uses. Nodes
  go by `NodeId`, interface sockets by id, inputs in the op table's order.
- **Not in it:** `BlockId`s, labels, positions, link ids, and the order of edits.
- **Numbers** use the shortest decimal form that reads back to the same bits (`std::to_chars`). NaN and infinity are
  refused.
- **Two hashes.** The values file names the hash of the exact graph text, because it addresses nodes by label
  (`d1/41`). A definition also has a hash without labels, in which each nested definition is replaced by its own hash.
- **Labels are added last,** when the whole text is put together. The text kept per definition has none, so it stays
  valid when the numbering shifts.
- **Names** of interface sockets may hold almost any character in coredcc, so they are quoted and escaped. A script
  needs names that are identifiers and that no input and output share, and is refused otherwise.
- **Conversions:** the text has the type of every socket, and the run side converts. It allows int to float and float
  to int, by a rule of its own. The bridge refuses every other conversion that coredcc allows.

### 3.4 The evaluator
- **It pulls single sockets, not nodes.** A group with feedback can have an output that doesn't depend on its input.
  coredcc then lets that output feed the input, which looks like a cycle if a group is evaluated as one node.
- **The cache key** of a node: op and version, structural parameters, values, the hashes of its inputs, its `NodeId`,
  how deeply its definition is nested, and the determinism tier, of which the spike has one. It doesn't contain the
  instance path, so equal instances share results without a cache for groups.
- **A value's hash covers the levels of its ids** (§3.5) as well as its content. Two bodies can be equal in content
  and differ in who made their ids, and one must not be returned for the other.
- **`feedback.read` isn't cached.** Its result is the state value, whose hash then goes into the keys of what uses it.
- **The run side checks the text itself,** because a file can hold anything: unknown ops or versions, missing nodes,
  wrong types, cycles, recursion, and a `Ref` given as a literal.

### 3.5 Element ids
The design says equal instances share a cache entry, and that an id contains its instance path. Generators §6.5
proposes ids that are relative inside a group and completed when a value leaves it. Taken literally, that renames a
body which only passes through a group, and a `Ref` taken before the group then names nothing after it.

**The rule to test: every id has a level, the depth of the group that made it.**
- The root has depth 0, a group in it depth 1, and so on.
- **A node at depth d** makes ids `H(d, NodeId, what the op adds)`, at level d. Ids that an op keeps also keep their
  level.
- **A value leaves a group** at depth d through group node g: ids at level d become `H(g, id)` at level d − 1. All
  other ids stay as they are, with their level. The value remembers for each completed id the pair (g, inner id).
- **A value enters a group** at depth d through g: an id at level d − 1 that g itself completed becomes the inner id
  again, at level d. Without this, an element that leaves a group and comes back has two ids. That happens when a
  group's output feeds its own input, directly or through a feedback pair.
- **Ids from the document** have level −1, so nothing ever completes them.
- **State** is saved with the levels and pairs of its ids and read back with them. It is keyed by path, so the depth
  is the same.
- A value stores its own depth, a list of the ids at any other level, and the pairs.

| Case | What the rule gives |
|---|---|
| A body made outside goes through a group | Its level is below the group's depth, so it keeps its ids |
| The same inside a group that is used twice | The ids keep the outer group's level, and are completed when they leave that group |
| Two instances read state with the same relative ids | The ids are completed with each instance's group node, as in the run before |
| State holds an id from an input that is gone | Its level was saved, so nothing has to look for it |
| A group finds each point's last position by id, with the feedback pair outside the group | The ids become the inner ones again on the way in, so they match |
| A duplicated definition has the same `NodeId`s, and one copy's body goes into the other | The depth is part of the hash, so the ids differ. Instances at different depths share nothing |

- **One body that reaches a merge by two routes** brings the same ids twice: a box and the same box extruded, or a
  body and its own earlier state. That is an error which names the merge. The graph has to say what tells them apart.
- **Derived ids:** an edge id is a hash of its vertex ids, and a region id depends on the smallest face-side id. A
  rename changes vertices and faces, and derives the rest again. A `Ref` to an edge holds its two vertex ids. The
  spike has no `Ref` to a region.
- **`body.place` isn't this rename.** It makes new elements: every id becomes `H(d, place node, point id, id)` at
  level d, whatever its level was. Without the node in the hash, two place nodes on the same points would collide.
- **Every rename checks for equal ids** and fails if two elements get one.
- **Consequence:** moving nodes into a group, or out of one, changes the ids of what they make, and the path that
  their feedback state is kept under. Whatever names those elements by id from outside the graph then loses its
  target: a manual override, a saved selection. State starts again from `initial`. Renaming a group node, or moving it
  on the canvas, changes nothing.
- **How a body is renamed:** the spike builds it again through `build_from_arrays`, since the builder orders rows by
  id. That keeps positions, loops and ids only. A body with anything else is refused, not silently reduced: attribute
  columns, wires, curves, surfaces, face flags, side hints, a tolerance or frame that isn't the default. Row order and
  the traces of deleted rows, which an extruded body has, are lost without a refusal. So `content_hash` is compared
  between runs, never between a body and its renamed copy.
- **After a rename the regions are built again.** `build_from_arrays` doesn't build them, and Global validation skips
  its region checks when they are missing.

### 3.6 Parameters, and what is translated again
The bridge keeps each definition's text and its table of values, and what they were made from.

| Kept | Made again when |
|---|---|
| A definition's text | its `topology()` has another serial, or a structural parameter or a script's text differs |
| A definition's values | its `contentVersion` moved, that of a definition it uses directly moved, the Library's epoch moved, or its text was made again |
| The order and labels of definitions, and the hashes without labels | any text was made again, or the Library's epoch moved |
| The check for recursion and cycles, for every definition reached | any text was made again, or the Library's epoch moved |
| A curve's snapshot | the content hash of its block differs |

- **`structureVersion` isn't enough.** `setParam` moves only `contentVersion`, also for a structural parameter such as
  a script's text. So when `contentVersion` moves, the bridge compares the structural parameters with those it used.
- **An edit in an inner definition can close a cycle** in one that uses it, and moves no version of the outer one. So
  the check covers every definition, not only the changed one.
- **`topology()` already checks** the interfaces of the definitions it uses, and the registries.
- **A definition's values depend on the ones it uses:** an unlinked input of a group node takes the default of the
  inner definition's interface.

### 3.7 Feedback
- Two node types for each value type, since a coredcc socket has one fixed type: `feedback.read` (input `initial`;
  outputs `value` and `pair`) and `feedback.write` (inputs `pair` and `value`; no outputs). `pair` has a socket type
  of its own.
- The bridge refuses a read or write without exactly one partner.
- A run is `run(graph, values, state in) → (outputs, state out)`. State is keyed by the path of group `NodeId`s and
  the read's `NodeId`.
- **Which writes run:** the write of every read that was evaluated, repeated until no new read appears. Nothing else
  pulls a write, since it has no output.
- **State of a read that wasn't evaluated** is kept as it was. State whose read no longer exists, or has another type,
  is dropped and reported.
- **A run with an error** returns the state it was given. Errors aren't cached, so each names its own instance.

### 3.8 Scripts
- A script is a definition whose only node is `proc.script`, with the text as a structural parameter. The interface is
  the signature, and sockets are used by name.
- The run side parses it into the same IR nodes that a person would have wired.
- The spike's language has `name = expression;` with `+ - * /`, numbers and parentheses. **It is thrown away.** It
  says nothing about the real language.

### 3.9 Input from the document
- coredcc has no curve block. The path is a chain of straight wires in a `ubertopo.Complex` block, which is what a
  person can draw today.
- `doc.curve` has a pointer parameter to the block. The bridge turns it into a value of the run: the points, with
  their vertex ids, and a content hash.
- It refuses a branching or closed chain, a curved edge and a missing block.
- This makes `doc.curve` one of DEC-025's resolve nodes: ids from outside enter through it and nowhere else. An op
  that gets a `Ref` which its body doesn't have fails, naming the link and the node that made the `Ref`.

### 3.10 What the bridge refuses
Each with the definition and node it concerns, and each with a test: unknown type, a node of another kind, a group
that is missing, of another kind or recursive, a cycle (`graphCycles`), a link to an interior socket, a conversion the
IR doesn't have, an unpaired feedback node, a script beside other nodes, a node saved with another version of its op.
Broken links are reported and ignored, as coredcc ignores them.

## 4. What stays and what is thrown away

| Plan 3 keeps | Plan 3 replaces |
|---|---|
| The target split, the scan, and `dcc/proc/` as the place of the bridge | The cache: a map with no limit |
| The rules of §3.5, if they hold | Renaming a body by building it again |
| The bridge's checks and its versions table | The script language and its parser |
| The fence graph, its files and tests | The spike's ops (plan 5 writes the real ones) |
| The text format as a starting point. Version 1 carries no promise to read old files | The evaluator's inner loop: one thread, recursive |

## 5. Tests that decide each question

| Question | Test |
|---|---|
| 1. Same text | The same graph built in another order, after undo and redo, after save and load, and from a duplicated definition, gives the same bytes. Graphs that differ in one link, parameter or op version give different texts and hashes |
| 2. Equal result | Runs A, B and C agree on outputs and state for three frames, and with the numbers worked out by hand |
| 3. Sharing and ids | Two equal `capped_post` instances run each inner op once. Each case in §3.5's table has a test. So do two place nodes on the same points, and two bodies equal in content with different levels |
| 4. Parameters | 100 changes of a node's own parameter with `setParam`, and 100 of the root input `height`, translate no definition and rerun only the ops that depend on them |
| 5. The rest | The script gives the same values as the formula in nodes; each frame reads the state of the one before; a group with feedback works inside a loop; G2 and G3 come back from text unchanged |

Two tests on random graphs with nested groups, feedback and pass-through:
- **Against a reference evaluator:** no cache, and every id holds its full path from the root. The graphs must include
  groups whose output comes back to their own input. The two results must have the same geometry and a one-to-one
  match between ids, and each `Ref` must name the matching element.
- **Against a fresh translation:** after each random edit, the bridge's text and values must equal those of a new
  bridge. The edits include links that close a cycle two definitions up, interface defaults, names and types of inner
  definitions, links onto inputs with a literal, and undo.

**Measured, without a limit set beforehand:** the time to translate, read and evaluate the fence at 10 and 1,000
stations, and the time to rename a body against the time to make it.

## 6. What would change the design

| If the spike shows | Then |
|---|---|
| Text differs for equal graphs in a way that ordering can't fix | Order by structure, as `flattenGraph` does, and key ids by something other than `NodeId` |
| Renaming bodies costs more than making them | **Alternative A:** the same rule applied late. A body stays as it was made and carries the renames still to do, which happen when bodies are merged |
| The rule of levels is wrong in some case | **Alternative B:** ids contain the full path and equal instances don't share results. This gives up part of procedural-core §3.4, so the owner decides |
| A feedback pair can't be kept intact by editing (copy, paste, undo, duplicate) | Ask coredcc, through forge-planner, for a feedback mark on a link |
| `GraphDef` can't carry something generators need | Write down what is missing and ask coredcc for it. If that fails, DEC-027's third decision goes back to the owner |
| Runs A and C differ | Find the cause first. A build difference is a bug to fix. A dependence on coredcc's state would break DEC-027's first decision |

## 7. Stages
Each goes to a fresh builder agent. Each ends with its tests passing and a commit on `procedural/bridge-spike`.

1. **IR and text:** `proc/` with the op table, IR, reader, writer and checks; the include scan. Tests with number ops
   only.
2. **First bridge:** whether a `GraphDef` can be translated at all is the least proven part, so it comes before
   anything that depends on it. No evaluation, geometry or snapshots.
   - Node types made from the op table for a few number ops, one group used twice, one feedback pair.
   - The text is the same, byte for byte, for the same graph built in another order, after undo and redo, and after
     save and load.
   - A structural parameter changed with `setParam` changes the text, although only `contentVersion` moves.
   - What copy, paste, duplicate, delete and undo do to a feedback pair, and to half of one. The result is recorded
     here. If a pair can't be kept intact, §6 applies before stage 3 starts.
3. **Evaluator:** pull, cache, state, scripts, and the id rules on a small test value type that has ids and no
   geometry. The reference evaluator and the random graphs come here, before any geometry depends on the rules.
4. **Geometry:** the spike's ops, renaming a body, the fence as hand-written text, and `test_proc_run`.
5. **Rest of the bridge:** scripts, all checks of §3.10, the versions table of §3.6, snapshots, and the random edits.
6. **Proof:** the fence, G2 and G3 as `GraphDef`s, runs A, B and C, the tests of §5, the measurements. Then the
   results are recorded here, and the design documents are corrected where the spike proved them wrong.

- **Pictures:** from stage 4 on, the test program can write the fence as an OBJ file. Each stage pushes what it has to
  the owner's artifact viewer as soon as it exists, unfinished versions included.
- **Stop rule:** when a stage finds one of §6's cases, building stops and the plan is changed first.
- **Builds:** named targets in forgedcc's build tree, RelWithDebInfo, `-j 4`, at most 10 minutes of tests an hour,
  builds included.
- **Other repositories:** no change is expected in coredcc or litestl. forgedcc only moves its UberTopo pin.

## 8. Decisions for the owner
All four accepted as recommended (2026-12-23).

1. **The id rule of §3.5** (levels). Recommended: test it as written. Alternative A only answers cost, and alternative
   B gives up sharing.
   - **The price, with this rule and with alternative B:** when someone moves nodes into a group or out of one, a
     manual override on an element those nodes made loses its target. Overrides aren't built yet (procedural-core §3.1
     only reserves a place for them).
   - The command that groups nodes knows the old and the new place, so it could correct the overrides. That isn't
     designed, and isn't part of the spike. It belongs to the plan for overrides.
2. **Where the code goes.** Recommended: `proc/` and `dcc/proc/` from the start, on a branch, with the spike's ops
   under `tests/`. A separate `spikes/` folder would leave the target split untested.
3. **The path as a chain of wires in a complex.** Recommended: yes, since there is no curve block to use.
4. **G2 and G3 are translated but not run.** Recommended: yes. Running them needs the ops of plans 5 and later. It
   adds literals, `none` and a second kind of snapshot to the text.

## 9. Pressure test record

### Test of draft 1 (2026-12-23, a fresh agent, by reading only)
**Broke, and what changed:**

| Draft 1 said | Why it failed | Now |
|---|---|---|
| Ids that came in to a group are kept, all others completed | Two instances with feedback export the same id from the second run on. An id that passes through an inner group was never completed by the outer one | Levels (§3.5) |
| The cache key needs only a value's content | `feedback.read` returned the first run's value forever. A body from state could be returned with the wrong bookkeeping | §3.4 |
| `body.place` renames like a group does | Two place nodes on the same points collided. Bodies from the document weren't renamed at all | §3.5 |
| The first fence | Equal posts coincided, the trail repeated its ids, and nothing made the face `Ref` for `cap` | §2 |
| The edit table by versions | It missed a changed default, socket type or registration in an inner definition | `topology()`'s serial and the inner `contentVersion` (§3.6) |
| The values file names a hash without labels | It addresses nodes by label, so it could match a graph with other numbering | Two hashes (§3.3) |
| One pair of feedback node types | A coredcc socket has one fixed type | A pair for each value type (§3.7) |
| C runs in every preset | `gcc-dcc` builds only `ut_dcc_tests`; the shared test library needs its list; line ends change on Windows | §2, §3.1 |
| A, B and C agreeing proves the result | They share one evaluator | Reference evaluator, values by hand (§5) |
| The fence is enough | The report asks for a real generator's graph too | G2 and G3 (§2) |

**Held:**
- `setParam` moves only `contentVersion`; labels and positions move nothing.
- `NodeId`s are stable through undo, save and load. The order of definitions is deterministic.
- A compiled kind may have nodes without outputs. An output that doesn't depend on a group's input may feed that
  input.
- Extrude keeps the ids of existing faces, so a `Ref` can survive `cap`.
- Committed `content_hash` values are already tested in `test_daylit_road.cc`, so equal bits are plausible for exact
  operations.

**Not checked:** no build or run; Global validation of a real merged fence; equal hashes across compilers for these
ops; coredcc's paste of half a feedback pair; costs at 1,000 stations.

### Test of draft 2 (2026-12-23, another fresh agent, with a model that ran)
The agent wrote the evaluator, the cache and the id rule as a small model in JavaScript, and compared it on random
graphs with a reference that has no cache and full-path ids. The bodies are sets of ids, without geometry.

**Broke, and what changed:**

| Draft 2 said | Why it failed | Now |
|---|---|---|
| An id is completed on the way out and never changed back | An element that came back into its group had two ids, and a `Ref` or a lookup by id found nothing, in one case without an error. 247 of 100,000 graphs | Changed back on the way in (§3.5) |
| Text and versions say when to check again | An inner edit can close a cycle in an outer definition | §3.6 |
| Merging fails only on a body's own earlier state | Any two routes from one body do it | §3.5 |
| Renamed bodies are validated | Their regions weren't built, so not checked | §3.5 |
| G2 and G3 can be written with the fence's IR | They need more literals, `none` and other input | §2 |

**Held:**
- With the fix, 150,000 graphs of five runs each gave no difference from the reference: nesting to depth 4,
  definitions used at two depths, duplicated definitions, state across runs. I ran 20,000 more with other seeds: 39
  failed without the fix and none with it.
- The cache gave no wrong result in 1.5 million hits. Leaving out the depth, the `NodeId` or the levels in state each
  made graphs fail, so each is needed.
- Extruding the same face twice keeps its id, and an extruded box carries nothing that a rename refuses (read, not
  run).

**Not needed according to the model:** levels in a value's hash, since the ids already contain their depth. They stay
until stage 3 shows the same.

**Not tested by anyone:** the rules written after this test: errors and state, other op versions, and §2's literals.
Also Global validation of the merged fence, equal hashes across compilers, and speed.

### Draft 4 (2026-12-23, not pressure-tested again)
- **The first bridge moved** from stage 4 to right after stage 1. Suggested by forge-planner, and the owner agreed to
  have it sent. It only moves work earlier: before, a `GraphDef` that doesn't fit would have shown up after three
  stages of work.
- **The effect of grouping on overrides** is now stated in §3.5 and next to decision 1. The rule itself is unchanged.

## 10. Outcome

### Stage 1: IR and text (2026-12-23)
**Built:** `ubertopo_proc` in `source/ubertopo/proc/`, the tests `test_proc_ops`, `test_proc_text`, `test_proc_check` and
`test_proc_hostile`, and the scan `check_coredcc_includes`. The format is described in
[procedural-ir-text.md](../design/procedural-ir-text.md). None of §6's cases came up.

**Different from the plan, or left open by it:**

| Subject | Now | Why |
|---|---|---|
| Reading | The reader accepts only the one form that the writer gives | Then every accepted text comes back with the same bytes, and its hash stands for the graph |
| End of a text | Both texts end with `end` | A text cut off at a line end would otherwise look complete |
| `op` lines, `def` lines | `op` lines go by name; `def` says `group` or `root` | §3.3 didn't say |
| Structural parameters | Lines `param NAME LITERAL` | §3.3's example had none |
| Value parameters | No line in the graph text; every one is in the values text | The op table already says that they exist |
| Inputs of a run | `input ID`, not `input spacing` | Names in coredcc can repeat and hold any character |
| Snapshots | One general form: a type name, a row name, 1 to 4 numbers a row | It covers both the curve and G2's terrain |
| `none` | Only where an op's input is optional, also through groups | §2 asks for `none` but not where it may stand |
| Feedback | One `pair` type for all value types; `check()` compares the types of the two partners | §3.7 left open whether each value type has its own |
| Limits | 8 MB of text, 256 interface sockets on a side, 64 levels of groups, 2^20 outputs in a definition | Checking cycles per socket takes time that grows with the square of the interface. coredcc allows 4,096 sockets |

**Left to stage 3:**
- Scripts aren't in the IR yet.
- Value types have a name and a kind only. The functions that hash a value, list its ids and rename them (§3.1) are
  missing.
- An op's function has the type `void (*)(OpCall &)`, and `OpCall` is only declared.
- A short text can stand for a huge number of instances (2^64 with 65 definitions), so state kept by path needs a limit.

**For stage 2:**
- **Sockets:** `InputDef::default_value` and `ParamDef::default_value` are there to make node types from.
- **Building the text:** keep one `Definition` per `BlockId` at a fixed index in `Program::defs`, one
  `write_definition()` result for each, and call `assemble()` for the whole. `check()` has to run on the whole program,
  since an inner edit can close a cycle further out.
- **Errors:** set `Definition::label` to the block's name. It isn't written, and errors use it.
- **Every input needs a source.** For an input without a link, the bridge writes `value` or `none`. An input of a group
  node without a link takes the interface's default in coredcc, so its value has to be copied from there.
- **To decide:** an optional number input in coredcc always has a literal, so nothing says when it means `none`.
- **Feedback node types** need a coredcc payload type for `pair`. `check()` finds a read without a write, a second write
  and partners of two types, so half of a copied pair is reported.
- **Conversions:** coredcc converts between more types than the IR. `check()` refuses the others as `NoConversion`.

**Tested:** the four tests and `test_ident`, with clang-cl in RelWithDebInfo. The four also ran without a finding under
ASan and UBSan, in a build made by hand. The scan failed on an include planted in `proc/text.cc` and passes without it.
Not run here: gcc, cl, Linux, and `check_shared_symbols`, which needs the objects of all tests.
