# Bridge spike, stage 5: the rest of the bridge

Part of the [bridge spike's outcome](../2026-12-23-bridge-spike-outcome.md). The plan is
[2026-12-23-bridge-spike.md](../2026-12-23-bridge-spike.md); section numbers (§) are its.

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
- **The content hash of each path is computed in every translation,** over the whole block. A
  large terrain would need a version of the block instead ([times](stage-6-proof.md#times)).
- `ProcBridge::graph()` is valid until the next `translate()`. After an error there is no graph, and what was kept
  stays.
- A script's error names its node, though the IR has none.

**Tested:** with clang-cl in RelWithDebInfo, in forgedcc's build tree: the three new tests, `test_dcc_proc`,
`test_dcc_proc_pairs`, all `test_proc_*`, `test_ident` and `check_coredcc_includes`. `test_proc_random --long`
passes with the cache of renames (108 s). Every refusal of §3.10 and every one of a path has a test that compares the
definition and the node.

**Not tested:** a sanitizer with coredcc, and a Debug build; libraries linked from other files; a kept bridge over
loading a file (a new document needs a new bridge). No payload is ever made by coredcc, as nothing evaluates these
graphs there; only `ref.face`'s comparison was tested. The random edits never put another node beside a script and never
use a graph of another kind; both have tests of their own. gcc on Linux and UberTopo's other tests passed later in
[CI](../2026-12-23-bridge-spike-outcome.md#ci), and translations were timed in [stage 6](stage-6-proof.md#times).
