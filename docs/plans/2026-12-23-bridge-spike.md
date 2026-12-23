# Bridge spike: from a `GraphDef` to IR text to a result

Status: **draft 1** (2026-12-23), not approved. Plan 2 of the [procedural tasklist](procedural-tasklist.md).

- **Decided already, not reopened here:** DEC-025, DEC-027, PD-002 and PD-005.
- **Sources:** [procedural-core.md](../design/procedural-core.md) §2.3 and §3;
  [procedural-generators.md](../design/procedural-generators.md) §3 and §6.5; forgedcc's
  `docs/research/2026-12-16-repository-boundaries.md` §3, §5 (step 8) and §7 ("the report"); coredcc's
  `docs/embedding.md`, "Graphs" and "Checking a graph without evaluating or flattening it".
- **Read at:** UberTopo `9690290`, coredcc `e4f03c5`, litestl `818e036`.

## 1. What the spike answers

1. Can a `GraphDef` of a compiled kind be translated, one definition at a time, into text that is the same every
   time?
2. Does a program without coredcc get an equal result from that text?
3. Can equal group instances share cached results while every element keeps an id of its own?
4. Can a parameter change without translating anything again?
5. Can feedback, scripts and input from the document all be expressed this way?

**Not in the spike:** the evaluator's final API, cycles on (iteration), threads, region-keyed dependencies,
`switch`, `group.map`, attributes, random numbers, the script language's design, UI, commands, and showing a result
in forgedcc.

## 2. The proof

### The graph: a fence
It uses only operators that exist (`ops/primitives.h`, `ops/extrude.h`), and is a small version of generator G2.

- **Root definition**, inputs `height` (float) and `spacing` (float):
  - `doc.curve` gives the path from a block of the document.
  - `curve.stations` puts points along it.
  - Two `graph.group` nodes use the definition `post` with equal inputs. A third uses it with another height.
  - `body.place` copies each post to a set of points. `body.merge` joins the copies into one body.
  - A group `cap` takes the merged body and a face `Ref` from outside, extrudes that face, and returns the body.
    The root then uses the same `Ref` again on the result.
  - A feedback pair keeps the points of earlier runs, so the fence leaves a trail when the path moves.
- **`post`**: `body.box`, then `body.extrude` on the box's top face, wired as a `Ref`. Its width comes from the
  definition `post_width`.
- **`post_width`**: a script, for example `width = height * 0.1 + 0.05;`.

### What "equal" means
| Compared | How |
|---|---|
| A body | `topo::content_hash`: topology, positions and ids |
| Scalars, points, refs | a 128-bit hash of the type and the exact bits |
| The state after a run | the hash of each feedback value, by its key |
| The IR text | byte for byte |

Equal hashes would also hold if both sides were wrong in the same way. So the tests also check:
- `topo::validate` at the Global level, and the exact numbers of vertices, edges and faces;
- that no two elements share an id;
- that changing one number in the text changes the hash.

### Who computes it
| Run | Program | Input |
|---|---|---|
| A | `test_dcc_proc` (links coredcc) | the IR from the bridge, never written as text |
| B | `test_dcc_proc` | the same IR, written as text and read back |
| C | `test_proc_run` (doesn't link coredcc) | the text and values from files in the repository |

- The files for C are committed under `source/ubertopo/tests/data/proc/`, with the expected hashes. The author test
  builds its graph with fixed node ids (`insertNode`) and requires its text to equal the committed file.
- So C runs in every CI preset, and A and B run in `gcc-dcc`, which builds `dcc/`.
- Each run covers three frames, with the path moved before the third.
- **The committed graph uses only exact operations** (+, −, ×, ÷, square root). `prism_arrays` calls `std::cos`, whose
  result may differ between C libraries, so it stays out.

## 3. Design to test

### 3.1 Targets
| Target | Holds | Links |
|---|---|---|
| `ubertopo_proc` (`proc/`) | IR, text form, op table, checks, evaluator, ids, cache, state | `ubertopo_ident`, litestl `util` |
| `ut_proc_ops` (`tests/support/proc/`) | the spike's geometry ops and value types | `ubertopo_proc`, `ubertopo_ops` |
| `ubertopo_dcc_proc` (`dcc/proc/`) | the bridge | `ubertopo_proc`, `ubertopo_dcc`, coredcc's graph library |

- `proc/` doesn't know geometry. A value type is registered with a name and functions to hash a value, list its ids
  and rename its ids. This tests generators §6.6's first risk.
- `register_complex` doesn't call the bridge's registration, so no host sees the kind yet.
- A CMake scan, modelled on `check_pcurve_readers.cmake`, fails when a file outside `dcc/` and `tests/dcc/` includes
  a coredcc header. It is recommended in DEC-027 and doesn't exist yet.

### 3.2 The op table
- One entry per op: name, version, inputs, outputs, parameters, and a function. A parameter is *structural* or a
  *value*.
- The bridge makes the coredcc node types from this table: `payloadInput` for value types without a literal,
  `param` for structural parameters, `valueParam` for the rest.
- A `Ref` parameter is refused when the table is built (DEC-025).

### 3.3 The IR text
Two texts, so that a parameter is never part of the graph:

```
ubertopo-proc 1                          ubertopo-run 1
op body.box 1                            graph <hash of the graph text>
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

- **Order:** definitions depth first from the root, following group nodes by `NodeId`, each after those it uses.
  Nodes go by `NodeId`, interface sockets by id, inputs in the op table's order.
- **Not in it:** `BlockId`s, labels, positions, link ids, and the order of edits.
- **Numbers** use the shortest decimal form that reads back to the same bits (`std::to_chars`). NaN and infinity are
  refused.
- **A definition's hash** covers its own text with each nested definition replaced by that one's hash. Labels such as
  `d1` aren't in it.
- **Conversions:** the text has the type of every socket, and the run side converts. It allows int to float and float
  to int, by a rule of its own. The bridge refuses every other conversion that coredcc allows.

### 3.4 The evaluator
- **It pulls single sockets, not nodes.** A group with feedback can have an output that doesn't depend on its input.
  coredcc then lets that output feed the input, which looks like a cycle if a group is evaluated as one node.
- **The cache key** of a node: op and version, structural parameters, values, the hashes of its inputs, its
  `NodeId`, and how deeply its definition is nested. It doesn't contain the instance path, so equal instances share
  results without a cache for groups.
- **The run side checks the text itself,** because a file can hold anything: unknown ops or versions, missing nodes,
  wrong types, cycles, recursion, and a `Ref` given as a literal.

### 3.5 Element ids
The design says equal instances share a cache entry, and that an id contains its instance path. Proposed: ids are
relative inside a group and completed when a value leaves it (generators §6.5). Reading the code shows that this rule
is incomplete in four ways.

| Problem | Rule to test |
|---|---|
| **A body that passes through a group is renamed.** A `Ref` taken before the group then names nothing after it | Only ids made inside are completed: `id → H(group node, id)`. An id that came in is kept. Each value carries the set of ids that came in with what it was made from |
| **State and document input inside a group** have ids that weren't made there | They count as ids that came in. State is saved with its set, because the input it came from may be gone by the next run |
| **A duplicated definition keeps its `NodeId`s.** If one copy's body goes into the other, both make the same relative ids | The nesting depth is part of the ids a node makes. Cost: instances at different depths share nothing |
| **Edge ids are hashes of vertex ids,** and region ids depend on the smallest face-side id, so they can't be renamed by themselves | Rename vertices and faces, and derive the rest again. A `Ref` to an edge holds its two vertex ids. The spike has no `Ref` to a region |

- **Consequence:** moving nodes into a group changes the ids of what they make. Renaming or moving a group node on
  the canvas doesn't.
- **How a body is renamed:** the spike builds it again through `build_from_arrays`, since the builder orders rows by
  id. That loses attribute columns, wires and curves. A body with any of them is refused, not silently reduced.
- **`body.place` uses the same rename,** with the point's id in place of the group node's.

### 3.6 Parameters, and what is translated again
The bridge keeps, per definition, the text it made and the versions it was made from.

| Edit | What the bridge does |
|---|---|
| Label, position | nothing |
| Value parameter or literal | reads that definition's values again |
| Structural parameter | translates that definition again |
| Node, link, interface | translates that definition again |
| A block that `doc.curve` names | takes its snapshot again |

- **`structureVersion` isn't enough.** `GraphDef::setParam` moves only `contentVersion`, also for a structural
  parameter such as a script's text. So when `contentVersion` moves, the bridge compares the structural parameters
  with those it translated.
- A deleted or replaced group definition moves the Library's epoch and not the definition's versions, so the bridge
  keeps the epoch too.

### 3.7 Feedback
- Two node types: `feedback.read` (input `initial`; outputs `value` and `pair`) and `feedback.write` (inputs `pair`
  and `value`; no outputs). `pair` has a socket type of its own.
- The bridge refuses a read or write without exactly one partner.
- A run is `run(graph, values, state in) → (outputs, state out)`. State is keyed by the path of group `NodeId`s and
  the read's `NodeId`.
- **Which writes run:** the write of every read that was evaluated, repeated until no new read appears. Nothing else
  pulls a write, since it has no output.

### 3.8 Scripts
- A script is a definition whose only node is `proc.script`, with the text as a structural parameter. The interface
  is the signature, and sockets are used by name.
- The run side parses it into the same IR nodes that a person would have wired.
- The spike's language has `name = expression;` with `+ - * /`, numbers and parentheses. **It is thrown away.** It
  says nothing about the real language.

### 3.9 Input from the document
- coredcc has no curve block. The path is a chain of straight wires in a `ubertopo.Complex` block, which is what a
  person can draw today.
- `doc.curve` has a pointer parameter to the block. The bridge turns it into a value of the run: the points, with
  their vertex ids, and a content hash.
- It refuses a branching or closed chain, a curved edge and a missing block.

### 3.10 What the bridge refuses
Each with the definition and node it concerns, and each with a test: unknown type, a node of another kind, a group
that is missing, of another kind or recursive, a cycle (`graphCycles`), a link to an interior socket, a conversion the
IR doesn't have, an unpaired feedback node, a script beside other nodes. Broken links are reported and ignored, as
coredcc ignores them.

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
| 1. Same text | The same graph built in another order, after undo and redo, after save and load, and from a duplicated definition, gives the same bytes |
| 2. Equal result | Runs A, B and C agree on outputs and state for three frames |
| 3. Sharing and ids | Two equal `post` instances run each inner op once; the merged body has no repeated id; the `Ref` survives `cap`; one test for each row of §3.5's table, which fails when its rule is switched off |
| 4. Parameters | 100 changes of `height` translate no definition, and rerun only the ops that depend on it |
| 5. The rest | The script gives the same values as the same formula in nodes; a frame reads the previous one's state; a group with feedback works inside a loop; an edited path changes the result |

**Measured, without a limit set beforehand:** the time to translate, read and evaluate the fence at 10 and 1,000
stations, and the time to rename a body against the time to make it.

## 6. What would change the design

| If the spike shows | Then |
|---|---|
| Text differs for equal graphs in a way that ordering can't fix | Order by structure, as `flattenGraph` does, and key ids by something other than `NodeId` |
| Keeping track of ids that came in is wrong in some case, or costs more than making the body | **Alternative A:** a body stays as it was made and carries its path beside it, as (instance id, inner id). It is renamed only when bodies are merged |
| Alternative A fails too | **Alternative B:** ids contain the full path and equal instances don't share results. This gives up part of procedural-core §3.4, so the owner decides |
| A feedback pair can't be kept intact by editing (copy, paste, undo, duplicate) | Ask coredcc, through forge-planner, for a feedback mark on a link |
| `GraphDef` can't carry something generators need | Write down what is missing and ask coredcc for it. If that fails, DEC-027's third decision goes back to the owner |
| Runs A and C differ | Find the cause first. A build difference is a bug to fix. A dependence on coredcc's state would break DEC-027's first decision |

## 7. Stages
Each goes to a fresh builder agent. Each ends with its tests passing and a commit on `procedural/bridge-spike`.

1. **IR and text:** `proc/` with the op table, IR, reader, writer and checks; the include scan. Tests with number ops
   only.
2. **Evaluator:** pull, cache, state, scripts, and the id rules on a small test value type that has ids and no
   geometry.
3. **Geometry:** the spike's ops, renaming a body, the fence as hand-written text, and `test_proc_run`.
4. **Bridge:** node types from the op table, translation, the checks of §3.10, versions, snapshots.
5. **Proof:** the fence as a `GraphDef`, runs A, B and C, the tests of §5, the measurements. Then the results are
   recorded here, and the design documents are corrected where the spike proved them wrong.

- **Stop rule:** when a stage finds one of §6's cases, building stops and the plan is changed first.
- **Builds:** named targets in forgedcc's build tree, RelWithDebInfo, `-j 4`, at most 10 minutes of tests an hour,
  builds included.
- **Other repositories:** no change is expected in coredcc or litestl. forgedcc only moves its UberTopo pin.

## 8. Decisions for the owner

1. **The id rules of §3.5.** Recommended: test them as written, with alternative A as the fallback.
2. **Where the code goes.** Recommended: `proc/` and `dcc/proc/` from the start, on a branch, with the spike's ops under
   `tests/`. A separate `spikes/` folder would leave the target split untested.
3. **The path as a chain of wires in a complex.** Recommended: yes, since there is no curve block to use.

## 9. Pressure test record
Not done yet.
