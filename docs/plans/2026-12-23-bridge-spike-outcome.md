# Bridge spike: what each stage gave

Status: **in progress**. Of six stages, 1 and 2 are done. The plan is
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
| Broken links | An error | The brief for this stage asked for it, by mistake. The plan stands (§3.10): stage 5 reports a broken link as a warning and ignores it, as coredcc does |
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
- **Not checked yet:** a node saved with another version of its op (`GraphNode::typeVersion()` has it). Only the
  registered node type's version is compared with the op table's. Snapshots, scripts and a cache of definitions aren't
  there.
- A link to a socket inside a group, and conversions such as `vec3` to `float`, work in coredcc and are refused here.

**Tested:** `test_dcc_proc`, `test_dcc_proc_pairs`, the four `test_proc_*` and the scan `check_coredcc_includes`, with
clang-cl in RelWithDebInfo, in forgedcc's build tree with coredcc `e4f03c5`. The two new ones also ran 30 times each, as
coredcc's ids are random. The sample was built in 40 random orders. Not run here: gcc (`gcc-dcc`), cl, Linux, a
sanitizer, a Debug build, and UberTopo's other tests. UberTopo's own pin (`01aa33a`) has the same graph API by
comparison of the sources, but wasn't built. The translation runs on number ops only; opaque and `Ref` types got one
small test. Speed wasn't measured.
