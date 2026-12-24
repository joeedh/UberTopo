# Bridge spike: outcome

Status: **done** (2026-12-23), all six stages. The plan is [2026-12-23-bridge-spike.md](2026-12-23-bridge-spike.md);
section numbers (§) are its.

**Result:** a coredcc `GraphDef` becomes a text, and a program without coredcc gets the same result from it. The bridge
that DEC-027 calls unproven is proven for the fence of §2. No case of §6 stopped the plan.

| Report | What it has |
|---|---|
| [Stages 1 and 2](2026-12-23-bridge-spike-outcome/stages-1-2-text-and-bridge.md) | The text; a first bridge; what editing does to a feedback pair |
| [Stage 3](2026-12-23-bridge-spike-outcome/stage-3-evaluator.md) | The evaluator, and what each part of the id rule is for |
| [Stage 4](2026-12-23-bridge-spike-outcome/stage-4-geometry.md) | The fence run from text; renaming against making |
| [Stage 5](2026-12-23-bridge-spike-outcome/stage-5-bridge.md) | The bridge that keeps what an edit didn't change; random edits |
| [Stage 6, the proof](2026-12-23-bridge-spike-outcome/stage-6-proof.md) | Runs A, B and C; which test covers each line of §5; times |
| [Stage 6, generators](2026-12-23-bridge-spike-outcome/stage-6-generators.md) | G2 and G3 as graphs, and where they had to be bent |

## The questions of §1

1. **Can a `GraphDef` be translated, one definition at a time, into a text that is always the same? Yes.** Other orders,
   undo, redo, save, load and a duplicated definition give the same bytes. After 122,469 random edits the kept bridge
   had the texts of a new one.
2. **Does a program without coredcc get an equal result from the text? Yes.** Runs A, B and C agree in three frames, in
   both texts and in the hashes of body and state. It holds with gcc, clang and cl.
3. **Can equal groups share results while every element has an id of its own? Yes, with the rule of levels (§3.5).**
   60,000 random graphs agree with an evaluator that has neither a cache nor levels. The price: an element made in a
   group is found there again only with its pairs, and moving nodes into or out of a group changes ids.
4. **Can a parameter change without translating anything again? Yes.** 100 changes of a node's number and 100 of the
   input `height` read no graph and made no text. Only the ops that depend on them ran.
   - What is left in every translation is hashing each path block: 0.02 ms for 4 vertices, 21 ms for 100,000.
5. **Can feedback, scripts and input from the document be expressed? Yes,** also feedback in a group inside a loop.
   G2 and G3 can be written down too, with the bends listed in their report. One of those is blocking: terrain samples
   as text reach the 8 MB limit at about 350 × 350.

## What goes to the next plans

**Plan 3, evaluator core:**
- **Lists of records.** A chain of nodes costs 25 of G2's 115 nodes and 25 of G3's 38. Parameters that are lists would
  need the IR, the text, the op table and the bridge; coredcc has them.
- **Snapshots:** a form for grids, and large ones kept outside the text or under another limit. A version of the block
  could replace the hash of its content in every translation.
- **`switch`** that runs only the chosen branch. It isn't in the IR, and neither is `group.map`.
- **One op for several types:** numbers and columns, and `switch`, merge and feedback for each type.
- **Ids:** whatever finds an element in a group again from outside, such as an override, has to keep its pairs.
- **The cache** needs a limit, and holds a copy of a body for each level of groups that it leaves.
- **A paste or a group command** has to take both halves of a feedback pair, or refuse.

**Plan 4, placement record:**
- Ids are completed at a group's border, so an instance's id and the id in its prototype are the same kind of pair.
- A frame has no type with a literal yet.

**Plan 5, simple building:**
- **Renaming a body** has to keep attribute columns, such as materials. The spike refuses them.
- **Operators that make ids themselves** have to take them from the graph. Else each result is built a second time.
- **Validation** is about two thirds of the time of a small extrusion (1.6 of 2.4 ms).
- The spike's ops use `double`, not `Lattice` coordinates (PD-008).

**Plan 6, barriers and power lines:**
- **A path needs a direction of its own.** Now the end with the smaller vertex id comes first, so an added vertex can
  turn the path round.
- Something has to pair neighbouring stations for the wires. No node of the design does.

**Plan 7, terrain with a road:**
- Terrain samples (see plan 3). Lanes, widths and segments are the lists that cost most.

## For the owner

Nothing here was decided. Each has a way that works for now.

1. **Lists of records:** keep chains of nodes, or add list parameters? A list parameter can replace only records whose
   numbers aren't linked: 15 of 25 in G2, 18 of 25 in G3.
2. **Enums as inputs of a group:** ask coredcc for sockets of an enum type, or use ints and bools? Until then a group's
   user picks a road's side as −1 or 1.
3. **Large terrain:** raise the text's limit, or let the text name a file or block by hash and keep the samples outside?
   The second means that a text alone is no longer enough to run a graph.
4. **UberTopo's `CLAUDE.md`** still says that the scan for coredcc includes "is recommended but not built yet". It
   exists (`check_coredcc_includes`).

## CI

- **The push tier passed on all 11 jobs** for the commit with runs A and B (run 51470193245): `gcc-rel`, `gcc-dcc`,
  `clang-rel`, `clang-v3`, `clang-noint128`, `gcc-asan`, `gcc-ubsan`, `gcc-tsan`, `clang-cl-rel`, `msvc-rel` and
  `msvc-asan`.
- So the fence's expected hashes hold with gcc and clang on Linux, and with cl and clang-cl on Windows.
- `gcc-dcc` ran runs A and B, and the random edits, against UberTopo's own pin of coredcc.
- The sanitizers found nothing in the `test_proc_*` programs. Tests with the label `san_slow` don't run there on a push.
- For the commit with G2 and G3 (run 51472417776), 10 of the 11 jobs passed. The next push cancelled the last one,
  `gcc-tsan`.
- The branch was then rebased onto master `a10b843`, and its last commit starts the full tier (`[ci full]`). Its result
  isn't recorded here.

## Not tested

- **Running G2 or G3.** Their ops have no functions, and the signatures are partly guesses.
- **Memory,** a Debug build, and any other determinism tier than the one that the spike has.
- **The coredcc tests under a sanitizer.** Only `gcc-dcc` builds them, without one.
- **Threads.** The evaluator has one.
- **A kept bridge over loading a file,** and libraries linked from other files.
- **coredcc's own paste.** It has none for nodes; the tests brought their own.
- **Bodies with attribute columns, curves, or faces with holes** in a graph.
