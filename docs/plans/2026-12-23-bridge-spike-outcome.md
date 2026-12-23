# Bridge spike: what each stage gave

Status: **in progress**. Of six stages, 1 to 5 are done. The plan is
[2026-12-23-bridge-spike.md](2026-12-23-bridge-spike.md); section numbers (§) are its.

## Stage 1: IR and text (2026-12-23)
**Built:** `ubertopo_proc` in `source/ubertopo/proc/`, the tests `test_proc_ops`, `test_proc_text`, `test_proc_check`
and `test_proc_hostile`, and the scan `check_coredcc_includes`. The format is described in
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

## Stage 2: first bridge (2026-12-23)
**Result:** a `GraphDef` can be translated, and equal graphs give equal bytes. A feedback pair survives undo, redo,
save, load and duplicating its graph. Editing can leave half a pair behind, and `check()` then names the node. No case
of §6 stops the plan, but two things a `GraphDef` can't carry are listed below.

**Built:** `ubertopo_dcc_proc` in `source/ubertopo/dcc/proc/`, and the tests `test_dcc_proc` and `test_dcc_proc_pairs`.
- `kind.h`: the graph kind `ubertopo.procedural`, and `register_proc_graphs()`, which makes a node type for each op of
  an op table (`num.add` becomes `proc.num.add`). `register_complex` doesn't call it.
- `translate.h`: `translate_proc_graph()` reads the root and every group definition it uses, each once, and gives the
  program, the values and both texts, or an error with the definition and the node.

**What a `GraphDef` can't carry:**

| Missing | Effect | Way out |
|---|---|---|
| Sockets of an enum type. coredcc's answer is "make them params" | An op with an enum input is refused at registration. An enum can't be linked or be an input of a group | Enum parameters work. If a generator needs an enum from outside, ask coredcc for enum sockets, or give the op an int input |
| Socket types made at run time. Each needs a C++ type of its own | The op table's names aren't enough for `body` or `ref.face` | The caller registers a small C++ type for each, named `proc.` + the type's name, before the ops. The bridge does it for `pair` |

**Different from the plan, or left open by it:**

| Subject | Now | Why |
|---|---|---|
| Broken links | An error until stage 5, then a warning, as §3.10 says | The brief for this stage asked for an error, by mistake |
| An optional input without a link | `none`, unless a literal is set and in use; then `value` | See below |
| `check()` in `proc/` | A write without a read is now `FeedbackPair`, not `NoLiteral` | The message was about literals. It now says that the input isn't linked to a feedback read |

**Decision: an optional input with a literal type and no link means `none` until somebody sets a literal.**
- Reason: stage 1 said that nothing in coredcc tells the two apart, which is wrong. `GraphDef::usesLiteral()` says
  whether a literal is set and in use, `useLiteral(false)` takes it out of use without losing its value, and both are
  saved. So a graph can say either, and an input that nobody touched counts as not given.
- An input of a group node is `value` if it has a literal or the inner interface has a default. Otherwise it is `none`
  if everything it feeds inside accepts `none`, and else the type's zero. An input of the root follows the same rule.
- Cost: setting the first literal of an optional input changes the graph text, not only the values.

**What editing does to a feedback pair.** The pair is read 10, write 12 and the link between them.
- coredcc has commands to remove nodes and links and to duplicate a whole block.
- **It has no command to copy, paste or duplicate nodes, nor to move nodes into a group.** It has the parts for a host
  to write them (`stateOf`, `newId`, `insertNode`, `insertLink`). The rows marked * use a paste written in the test, so
  they show what such a command would give, not what coredcc does.

| Edit | The nodes and the pair link | `check()` |
|---|---|---|
| Delete the read | The write stays, the link is gone | 12: input pair isn't linked to a feedback read |
| Delete the write | The read stays, the link is gone | 10: the feedback read has no write |
| Delete both | All gone; what the read fed takes its literal | ok |
| Remove the pair link | Both stay | 12: input pair isn't linked to a feedback read |
| Undo of any of these, redo, undo again | Same NodeIds and same LinkId; both texts as before | ok after undo |
| Save and load | Same NodeIds, same link | ok |
| Duplicate the group's block | A new block; inside it the same NodeIds and the link. The copy has the original's text | ok |
| Paste both * | Two new NodeIds, linked to each other; the original pair is untouched | ok |
| Paste the read alone * | A new read without a write | the feedback read has no write |
| Paste the write alone, links from outside dropped * | A new write without a read | input pair isn't linked to a feedback read |
| Paste the write alone, links from outside kept * | The new write is linked to the original read, which has two | feedback read 10 has a second write |
| Undo and redo of each paste * | Undo gives the old texts; redo gives the same new NodeIds | as before |
| Move one half into a group, link dropped * | One half in each definition | names the half in the inner definition |
| Move one half, the pair link led through the interface * | coredcc accepts an interface socket of type `proc.pair` | both feedback nodes have to be in one definition |
| Move both into a group * | The pair is whole inside. The loop closes through the group node, which coredcc allows, as that output doesn't depend on that input | ok |
| Link a float read to an int write | coredcc accepts it | the feedback read it is paired with has another type |

Undo and redo were also tested for moving one half with its link dropped, and not for the two other moves.

Half a pair was found in every case tried, and is never repaired. A paste or group command for these graphs should
take both halves together or refuse. No feedback mark on a link is needed from coredcc.

**For stage 3:**
- Nothing here changes the evaluator's design. It can take `ProcGraph::program`, `layout` and `values` as they are, or
  read the two texts.
- `none` will be common, since every untouched optional input gives it. An op function has to see it as its own case.
- coredcc makes NodeIds at random between 1 and 2^52. The order of nodes in the text says nothing about how the graph
  was made, and ids are long.
- Registering an op table needs a C++ payload type for each opaque and `Ref` type. Keep them beside the geometry ops'
  bridge code, not in `proc/`.

**For stage 5:**

| Edit | `structureVersion` | `contentVersion` | `topology()` serial | Graph text | Values text |
|---|---|---|---|---|---|
| Structural parameter, `setParam` | | moves | | changes | |
| Value parameter, `setParam` | | moves | | | changes |
| Another literal, `setLiteral` | | moves | | | changes |
| Optional literal set the first time, or `useLiteral` on or off | | moves | | **changes** | changes |
| Default of an inner interface input set or reset | | moves (inner) | | **changes (outer)** | changes |
| Link removed | moves | moves | another | changes | |
| Label | | | | | |

The values text also names the hash of the graph text, so its first lines change with every graph text.

- **§3.6's table needs two more rows for a definition's text.** Besides the topology and the structural parameters, it
  depends on which unlinked inputs have a literal in use, and, for its group nodes, on which inner inputs have a default
  and which accept `none`. The last can change through an edit two levels further in that moves no version of the outer
  definition (tested for `contentVersion`).
- **Which error comes first** can depend on ids when a graph has several, since links and nodes are visited by id.
- A link to a socket inside a group, and conversions such as `vec3` to `float`, work in coredcc and are refused here.

**Tested:** `test_dcc_proc`, `test_dcc_proc_pairs`, the four `test_proc_*` and the scan `check_coredcc_includes`, with
clang-cl in RelWithDebInfo, in forgedcc's build tree with coredcc `e4f03c5`. The two new ones also ran 30 times each, as
coredcc's ids are random. The sample was built in 40 random orders. Not run here: gcc (`gcc-dcc`), cl, Linux, a
sanitizer, a Debug build, and UberTopo's other tests. UberTopo's own pin (`01aa33a`) has the same graph API by
comparison of the sources, but wasn't built. The translation runs on number ops only; opaque and `Ref` types got one
small test. Speed wasn't measured.

## Stage 3: evaluator (2026-12-23)
**Result:** the rule for element ids and the cache key hold. 60,000 graphs with five runs each gave the same as a
reference that has neither a cache nor levels: the same values, ids that match one to one, `Ref`s that name the same
elements, and ids that stay the same between runs exactly where the reference's do. Without any one part of the rule or
of the key, some graphs differ.

One case that the plan didn't answer came up and was decided in the review, below. No case of §6 came up.

**Built:** in `source/ubertopo/proc/`, linking `ubertopo_ident` and litestl's `util` only.

| File | What it has |
|---|---|
| `run.h` | `run()`: outputs and the next state, dropped state, counters, limits; the `Cache` kept between runs |
| `ids.h`, `datum.h` | The rule of §3.5; a value with the levels and pairs of its ids |
| `object.h`, `op_call.h` | What a value type brings (hash, list ids, rename, write, read); what an op's function gets |
| `state.h` | The state, its text form and its hash |
| `script.h`, `number_ops.h` | The spike's script language and the four ops it is made of |

**Copies in the document (decided in the review of this stage).** A generated body is copied into the document with
its ids, and a later run of the same graph reads the copy. The copy's ids have level -1, and those the graph makes again
have level 0.
- **An op that gets both** first ended in an error, as one id had two levels. It is one element, so the graph's level
  and pair count now. Nothing is lost by that: nothing ever completes an id of the root, so the two levels differ only
  in whether there is a pair.
- **Inside a group the copy isn't recognised,** and nothing reports it. The copy has completed ids, the group has inner
  ones, and only a pair connects them. Whoever needs it has to save the pairs with the copy, as state does. A feedback
  pair does this already, and is what the design has for reading the graph's own earlier result.
- **A value's hash has to cover the levels** (§3.4) for the same reason. With a hash of the content alone, a value took
  the copy's cached result and lost its pairs on the way back into its group.
- `test_other_levels` in `test_proc_eval.cc` has all three.

**What each part is for.** Each was switched off alone, over 5,000 of the same graphs:

| Switched off | Graphs that differ |
|---|---|
| Completing ids on leaving a group | 1,647 |
| Levels in the saved state | 368 |
| Depth in the cache key | 205 |
| `NodeId` in the cache key | 128 |
| Depth in an id | 66 |
| Changing ids back on entering their group | 64 |
| Levels in a value's hash | None can: it needs the copy above, so a test of its own has it |

**How many of the 60,000 graphs had what:**

| In the graph or a run | Graphs | In the graph or a run | Graphs |
|---|---|---|---|
| Op that makes elements | 58,124 | One element by two routes | 11,599 |
| An id completed on leaving a group | 43,146 | A duplicated definition beside its original | 11,576 |
| One definition used several times | 32,001 | An element that names one elsewhere | 10,593 |
| State of the run before | 27,020 | A run that ends with an error | 10,294 |
| Feedback in the root | 24,755 | Merge that fails | 10,294 |
| Follow finds an earlier position | 21,838 | One definition used at two depths | 9,917 |
| An input goes straight to an output | 20,342 | Ids from the document | 9,628 |
| Place | 19,741 | A Ref its body doesn't have | 9,611 |
| A group in a group | 18,874 | A group's output feeds its own input | 5,999 |
| A Ref finds its element | 18,760 | State of a read that wasn't evaluated | 5,170 |
| `none` on an input | 17,777 | Extrude without a face | 4,792 |
| Op that keeps some elements and makes others | 16,209 | A group node that gets another definition between runs | 4,731 |
| Feedback in a group | 13,239 | An id changed back on entering its group | 4,072 |
| Merge | 12,958 | An op meets what it made in an earlier run | 675 |

**Different from the plan, or left open by it:**

| Subject | Now | Why |
|---|---|---|
| A rename that gives wrong ids | The ids are listed again after a rename and compared with what was asked for | A type's own function does the renaming, and a wrong one would only show much later |
| Ids an op gives | Each has to come from an input or a snapshot, or be made with `make_id()`. Any other is an error | Its level would be unknown |
| Pairs of an inner id | Kept too, when the inner id was itself completed further in | Else an element that comes back through two groups isn't recognised in the second |
| Cached results | An op's results only. Leaving and entering groups is done again in each run and instance (changed after stage 4) | The plan has no cache for groups |
| Converting a float to an int | Drops the fraction; beyond the range it is the nearest int | It is coredcc's rule |
| Scripts | `def LABEL script` with the interface and one `text` line, not a `proc.script` node | The brief for this stage; there is nothing else such a definition could hold |
| A script's `op` lines | List the ops the script is made of | Its hash then covers their versions |
| Limits (`RunLimits`) | 2 million steps, 1 million op calls, 2^20 states, 64 levels, 2^24 ids in a value | A short text can stand for 2^64 instances |

**For stage 4:**
- **An op's function** gets an `OpCall`. `given(i)` is false for `none`. `make_id(...)` takes numbers and the ids of
  what the element was made from. Results may not depend on the order of ids, as ids differ between depths.
- **A body's type functions:** list the ids of vertices and faces only. Edge and region ids follow from them, so
  `rename` derives them again. What it can't carry over (§3.5) is refused with a message, and the error names the
  group node.
- **A `Ref` to an edge** holds two vertex ids. Give both to `IdList::mention()`.
- **Renaming costs** a build whenever a body leaves the group that made any of it, or goes back in. That happens in
  every run, even if nothing changed. A body that only passes through a group isn't built again. If it shows in the
  times, keep renamed values in the cache under the value's hash, the group node and the direction.
- **The list of ids with another level** is as long as the body when a body from outside is used in a group.
- **Two extrudes in a row** by one node through feedback make the same ids again, as the ids are made from the face.
  The op has to handle finding its own earlier result.
- **`fail(message, input)`** adds the node that the input's value came from, looked for through the groups.
- **Building a fence by hand:** `proc_bench.h` in the tests runs a graph from its text. `write_state()` and
  `hash_state()` give what run C has to save and compare.

**For stage 5:**
- A script is `Definition::is_script` and `script`, without nodes and results. The interface's names have to be
  identifiers; `check()` says so if they aren't.
- A run's error has the instance too (`Error::instance`, `30/9/41`: the group nodes from the root, then the node).

**Tested:** with clang-cl in RelWithDebInfo, in forgedcc's build tree.
- `test_proc_eval` (every row of §3.5's table, two place nodes on the same points, equal content with other levels,
  what runs again after a change, errors, limits, a chain of 200,000 nodes, 20,000 damaged state texts),
  `test_proc_script` and `test_proc_random`, which takes 2 s with 1,500 graphs.
- `test_proc_random --long`, which gave the numbers above in 108 s. It is registered as `test_proc_random_long` with the
  label `long`.
- The four older `test_proc_*`, `test_ident`, `test_dcc_proc`, `test_dcc_proc_pairs` and the scan
  `check_coredcc_includes`.
- The three new tests and `test_proc_text` ran without a finding under ASan and UBSan, in a build made by hand, with 400
  random graphs.

**Not tested:** gcc, cl, Linux and a Debug build; UberTopo's other tests; any value with geometry; memory and speed on
large values. The reference shares the ops' functions with the evaluator, so a mistake in an op shows in neither. The
random graphs have no copy of generated ids in the document and no scripts.

## Stage 4: geometry (2026-12-23)
**Result:** geometry works with the id rule. The fence of §2 runs from text without coredcc, and its three frames pass
Global validation. The ids and positions of one post, worked out by hand, match in all three.

**Renaming a body** costs less than making it, so §6's case isn't met. Renames weren't cached at first, so a large body
that left a group was built again in every run, even if nothing had changed. They are cached since the review of this
stage. See "Measurements".

**Built:**

| Where (`source/ubertopo/tests/`) | What |
|---|---|
| `support/proc/` | `ut_proc_ops`: the types `body`, `points`, `ref.face` and the snapshot `curve`, and the eight ops. No coredcc |
| `data/proc/` | The fence as graph text, values for three frames, and the expected hashes. `.gitattributes` marks them `-text` |
| `test_proc_run` | The three frames and the checks of §2. Options: `--obj DIR`, `--times`, and `--hashes` after an edit of the texts |
| `test_proc_body` | The type functions of a body, a body in the state, and the errors of the ops |

**Different from the plan, or left open by it:**

| Subject | Now | Why |
|---|---|---|
| `ref.edge` | Not there | No op needs it |
| A body as a feedback value | Supported. Its text is `topo::write`'s bytes; other bytes than those are refused on reading | `topo/io.h` has all it takes |
| Edge ids | A rename also refuses an edge whose id isn't `edge_id()` of its vertices | It would silently get another id |
| Attribute columns | Any column is refused, temporary ones too | Simpler, and nothing in the spike has one |
| Two vertices with one id at one place | An error in `build_body` | The builder alone makes one vertex of them without a message |
| `body.extrude` | Runs `ops::extrude`, then builds the body again with other ids | `ops::extrude` derives ids itself, and the evaluator refuses ids that `make_id()` didn't make |
| Extruding inwards | Refused (`RadialTie`) | `ops::extrude` doesn't remove the old sides |

**Measurements:** clang-cl, RelWithDebInfo, medians, three runs of the program. Other sessions were building on the
machine, so the times at 1,000 stations differ by up to a factor of two. The path is straight here.

| | 10 stations | 1,000 stations |
|---|---|---|
| Vertices, faces | 520, 460 | 52,000, 46,000 |
| Reading the graph and values texts | 0.1 ms | the same texts |
| First run | 31 ms | 945 to 1,783 ms |
| Run again, nothing changed | 1.1 to 2.1 ms | 4.3 to 4.9 ms |
| The end of the path moved | 15 to 16 ms | 913 to 1,588 ms |
| Whole fence in one more group: first run | 33 to 34 ms | 1,412 to 2,546 ms |
| **Whole fence in one more group: nothing changed** | 6.8 to 7.1 ms | **475 to 814 ms** |
| Renaming the whole fence once | 3.0 ms | 304 to 458 ms |

| Op | Made in | Renamed in | Rename / make |
|---|---|---|---|
| `body.box` | 0.08 to 0.17 ms | 0.06 to 0.12 ms | 0.5 to 0.7 |
| `body.extrude` of a box | 1.9 to 2.5 ms | 0.10 to 0.17 ms | 0.04 to 0.07 |
| `body.place`, 12,000 vertices | 65 to 178 ms | 49 to 136 ms | 0.6 to 0.8 |
| `body.merge`, 24,000 vertices | 211 to 611 ms | 99 to 253 ms | 0.4 to 0.6 |

- "Made in" is what the op adds to a first run. At 10 stations the ratio for `body.place` was 0.6 to 0.9.
- `body.place` and `body.merge` end with the same build as a rename, so a rename can't be much cheaper than they are.
- **Renames are cached now** (`Runner::cross` in `run.cc`), by the value's hash, the group node and the direction. The
  two tables were measured before that. Afterwards, in one run of the program at 1,000 stations:

  | | Before | After |
  |---|---|---|
  | Nothing changed | 4.9 ms | 0.07 ms |
  | Whole fence in one more group: nothing changed | 565 ms | 0.06 ms |
  | Whole fence in one more group: first run | 1,579 ms | 1,412 ms |

- What stays: a body that did change is built once more for each level of groups that it leaves. If that shows with real
  generators, §6's alternative A is the way out. The cache also keeps a copy of the body for each level.
- An extrusion of a box takes about 2 ms, some 15 times a rename of the result. Why wasn't looked into.

**For stage 5:**
- **C++ payload types** are needed for `body`, `points` and `ref.face`, and a way to read a curve block as the snapshot
  `curve`: rows `point ID x y z` in path order.
- **To compare run A with these files,** the `GraphDef` needs the same NodeIds, interface ids and vertex ids as
  `fence.graph.txt` and the values files. With other ids every hash differs.
- **After an edit of the texts,** `test_proc_run --hashes` prints the hashes that the values files have to name.

**For stage 6:**
- **An operator that makes ids itself** can't be used in a graph without building its result again. An extrude that
  takes the new ids, or a function to make them, would avoid it.
- **Bodies from real generators** will have attribute columns such as materials, and a rename refuses those. Plan 5
  needs a rename that keeps them.
- **Very small changes** can be rounded away: 0.1 changed in its last digit and added to a height of 1.2 gives the same
  body and the same hash. That is right, but a test has to use a larger change.

**Tested:** with clang-cl in RelWithDebInfo, in forgedcc's build tree.
- `test_proc_run`: hashes of bodies and state in three frames, with and without a cache; Global validation; exact numbers
  of vertices, edges, faces and regions; no id twice; the post by hand; equal posts made once; what runs again after four
  changes; seven changed numbers; the state through text; other document ids in another order give the same shape.
- `test_proc_body`: a rename keeps positions and loops; one hash whichever way a renamed body was reached; each refusal;
  a refusal in a run; a tower that grows through feedback, also when it goes back into the group that made it; 2,000
  damaged bodies, all refused.
- The seven older `test_proc_*`, `test_dcc_proc`, `test_dcc_proc_pairs`, `test_ident` and `check_coredcc_includes`.

**Not tested:**
- gcc, cl and Linux. **So it isn't known yet that the expected hashes hold with another compiler.** `test_proc_run` is in
  `ut_dcc_tests` and has the label `dcc`, so the `gcc-dcc` job checks it.
- ASan, UBSan and a Debug build; UberTopo's other tests; memory.
- Faces with holes in the ops and in a rename; extruding a face at the side; bodies that touch or overlap in
  `body.merge`, which doesn't look for that.
- The expected hashes were taken from a run. What shows that they stand for the right fence is the other checks.

## Stage 5: the rest of the bridge (2026-12-23)
**Result:** a kept bridge always gave what a new one gives: after 122,469 random edits, and in 30,964 comparisons with
other roots, with the same texts, errors and warnings. The fence made as coredcc graphs has the bytes of
`fence.graph.txt` and `fence.frame1.values.txt`. No case of §6 came up.

**Question 4 (§5): yes.** Each line is 100 changes. None read a graph, made a text or checked the program, and each
collected the values of one definition.

| Changed in the fence | Ops that ran each time |
|---|---|
| `d6/35.distance` | `body.extrude`, `body.place` and `body.merge`, once each |
| The root input `height` | `math.mul`, `math.add` and `body.box` once; `body.extrude`, `body.place` and `body.merge` twice |
| A value parameter, on a `num.scale` added before `d6/35.distance` | `num.scale`, `body.extrude`, `body.place` and `body.merge`, once each |

The first is a literal of an input (`setLiteral`): the spike's ops have no number that is a parameter. So the third,
with `setParam`, needed an op of the test's.

**Built:**

| Where | What |
|---|---|
| `dcc/proc/bridge.h` | `ProcBridge`: keeps definitions, values and snapshots; counters; for tests, `ignore()` switches off one reason. `translate_proc_graph()` is one translation of a new bridge |
| `dcc/proc/read_definition.h` | One `GraphDef` as a definition of the IR, scripts and warnings included |
| `dcc/proc/snapshot.h` | `ProcSnapshots`: which blocks a snapshot parameter may point to, their content hash, and how they are read |
| `tests/dcc/proc_spike_dcc.h` | Payload types for `body`, `points` and `ref.face`; the snapshot of a path; a command that edits a path |
| `tests/dcc/proc_graph_from_text.h` | Makes `GraphDef`s from a graph text and a values text, with their ids |
| `test_dcc_proc_bridge`, `test_dcc_proc_fence`, `test_dcc_proc_random` | The tests; `test_dcc_proc_random_long` has the label `long` |

**Different from the plan, or left open by it:**

| Subject | Now | Why |
|---|---|---|
| §3.6: the Library's epoch | Not a reason for anything. The table is corrected | Every reference is looked up in each translation. The epoch moves with every new or renamed block, so it would only cause work (`test_epoch`) |
| §3.6: names of blocks | Read in every translation | Errors and warnings use them, and a rename moves no version of the graph |
| §3.6: the check | Also after another root, and after a check that failed | The table only named new texts |
| A link between types that don't convert | An error, not a warning | coredcc reports it but doesn't ignore it |
| Which end of a path is first | The one whose vertex id is smaller (`PersistentId`'s order) | The same after undo, saving and edits in another order. See "For stage 6" |
| Paths | Also refused: a vertex without an edge, faces, a tile frame that isn't the default | The snapshot would leave them out without a word |
| A script beside other nodes | A graph's own input and output nodes count too | The interface is the signature, so they have no use |

**What each reason is for.** Each was switched off alone. The random edits found all of them, so none is unneeded.

| Switched off | Differs after |
|---|---|
| Text: `topology()` | 4 edits |
| Text: a structural parameter; a script's text; whether a literal is in use | 83; 12; 75 |
| Text: an inner input's default; whether it accepts `none` | 359; 179 |
| Values: the definition's `contentVersion`; that of one it uses; its text was made again | 11; 79; 889 |
| The check, after a change further in | 12 |
| A block's content hash | 78 |
| A block's name | 170 |

**The random test**, `--long`: 2,000 documents in 47 s. The normal run has 25 and takes 1.5 s. It prints how often
each of its 37 kinds of edit was applied.
- From 924 times (redo) to 5,747 (link); undo 33,696 times, mostly to get back to a valid graph. Links onto a literal
  1,767, interface defaults set 4,874 and reset 2,877, names 2,814, types 1,939, definitions removed 973.
- Valid 82,874 times; an error 41,595 times; a warning 68,078 times, as a broken link stays until something removes it.
- 1,396 edits closed a cycle in another definition than the edited one, 1,168 of them two or more definitions up.
- Work, by the kept bridge and by new ones: graphs read 108,988 of 788,961; texts 86,301 of 584,732; values 152,150 of
  584,732; snapshots 8,379 of 85,262.

**For stage 6:**
- **Run A:** `graphs_from_text()` and `set_values()` build the fence with the ids of the files. Frames 2 and 3 need
  the path's vertices moved and the values set.
- **The end rule can turn a path round.** A vertex added at an end can have the smallest id, and then
  `points.offset` takes the other side. For plan 5, a path needs a direction of its own.
- **The content hash of each path is computed in every translation,** over the whole block. Its time wasn't measured. A
  large terrain would need a version of the block instead.
- `ProcBridge::graph()` is valid until the next `translate()`. After an error there is no graph, and what was kept
  stays.
- A script's error names its node, though the IR has none.

**Tested:** with clang-cl in RelWithDebInfo, in forgedcc's build tree: the three new tests, `test_dcc_proc`,
`test_dcc_proc_pairs`, all `test_proc_*`, `test_ident` and `check_coredcc_includes`. `test_proc_random --long`
passes with the cache of renames (108 s). Every refusal of §3.10 and every one of a path has a test that compares the
definition and the node.

**Not tested:** gcc, cl, Linux, a sanitizer and a Debug build; UberTopo's other tests; the time of a translation;
libraries linked from other files; a kept bridge over loading a file (a new document needs a new bridge). No payload is
ever made by coredcc, as nothing evaluates these graphs there; only `ref.face`'s comparison was tested. The random
edits never put another node beside a script and never use a graph of another kind; both have tests of their own.
