# Bridge spike, stage 4: geometry

Part of the [bridge spike's outcome](../2026-12-23-bridge-spike-outcome.md). The plan is
[2026-12-23-bridge-spike.md](../2026-12-23-bridge-spike.md); section numbers (§) are its.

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
- An extrusion of a box takes about 2 ms, some 15 times a rename of the result. Most of it is the editor's validation
  ([stage 6](stage-6-proof.md#why-extruding-a-box-takes-2-ms)).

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
- `test_proc_run`: hashes of bodies and state in three frames, with and without a cache; Global validation; exact
  numbers of vertices, edges, faces and regions; no id twice; the post by hand; equal posts made once; what runs again
  after four changes; seven changed numbers; the state through text; other document ids in another order give the same
  shape.
- `test_proc_body`: a rename keeps positions and loops; one hash whichever way a renamed body was reached; each refusal;
  a refusal in a run; a tower that grows through feedback, also when it goes back into the group that made it; 2,000
  damaged bodies, all refused.
- The seven older `test_proc_*`, `test_dcc_proc`, `test_dcc_proc_pairs`, `test_ident` and `check_coredcc_includes`.

**Not tested:**
- A Debug build; memory. gcc, clang on Linux, cl, ASan and UBSan passed later in
  [CI](../2026-12-23-bridge-spike-outcome.md#ci), **so the expected hashes hold with other compilers.** `test_proc_run`
  is in `ut_dcc_tests` too, so `gcc-dcc` runs it beside runs A and B.
- Faces with holes in the ops and in a rename; extruding a face at the side; bodies that touch or overlap in
  `body.merge`, which doesn't look for that.
- The expected hashes were taken from a run. What shows that they stand for the right fence is the other checks.
