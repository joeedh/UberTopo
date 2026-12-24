# Stage 5: `switch`, tiers, several runs at once

Part of the [outcome of plan 3](../2026-12-23-evaluator-core-outcome.md).

**What was built**
- **`OpTable::add_switch(type)`** adds `switch.TYPE` with the role `OpRole::Switch`: the inputs `choice`, `no` and `yes`, and the output `value`.
  - The runner evaluates `choice` and then only the side that it names. The result is that side's value itself, with its ids, levels and pairs,
    so the rule of levels has no new case, and a switch has no entry in the cache.
  - Both sides need a link or a literal. A cycle or a type error is found on both.
  - An error in a value that came through a switch names the op behind it, along the chosen side.
- **Feedback on a side that isn't chosen is frozen** (PD-013). This needed no code: `finish_state()` keeps the state of reads that weren't evaluated.
- **`math.compare`** (`proc/nodes/compare.h`, `add_compare_op()`), with the enum type `compare_op`: `less`, `equal`, `greater`.
- **`OpDef::tier`** (`Exact`, or `FastOnly` by default) and **`RunOptions::tier`** (`Fast` by default, or `Strict`). A strict run fails with
  `ErrorCode::NotStrict` at the first op that isn't exact, before anything is evaluated or looked up. Every definition that the root uses counts.
- **Several runs at once** needed no code. The rule is at the top of `run.h`.
- **In the bridge** nothing was changed: `proc.switch.TYPE` becomes a node type for each type that the host calls `add_switch` for.
- **G2's `with_wall`** has a `body.empty` (a signature only) for `no`. The files `g2.*` are made again. `g3.*` didn't change.

**The graph text's grammar, its reader, the ops' keys, and the fence files with their hashes are unchanged.**

**Ops that are `Exact` now,** and what was found when each was read

| Ops | What they do with numbers |
|---|---|
| `math.add`, `sub`, `mul`, `div`, and so every script | One operation on doubles each |
| `math.compare` | One comparison of doubles |
| `feedback.*`, `switch.*` | Nothing: the runner passes values on |
| `NAME.add` | Copies values, makes hashes and compares integer keys |
| `doc.curve`, `curve.stations`, `points.offset`, `points.follow` (test ops) | + − × ÷, `std::sqrt`, `std::floor`, `std::max` |
| `body.box`, `body.extrude`, `body.place`, `body.merge` (test ops) | + − × ÷ and `std::sqrt`. The code of `topo/` and `ops/` that they call copies, compares, sorts by ids, and adds and multiplies |

- **Powers of 2 from `exp2(ceil(log2(x)))`** set the cell size of a search grid in `topo/face_grid.cc`, and `geom/predicates.h` starts from one when it
  looks for a far point. Neither changes a result: the first only decides how much is searched, and the second is checked and enlarged.
- **`prism_arrays` uses `std::cos` and `std::sin`.** No op calls it now. An op that does isn't exact.
- **The parallel loops of the topology builder** write one result for each element, so the number of threads doesn't matter.

**Tests**
- `test_proc_switch.cc`: switches, feedback behind them, `math.compare`, strict runs. `test_proc_ops.cc`: what `add_switch()` refuses.
- `test_proc_random.cc`: the random graphs have switches of numbers, points, bodies and refs now, and the reference evaluator knows them.
- `test_proc_run.cc`: the fence without a cache is a strict run, and has to give the committed hashes.
- `test_proc_threads.cc`: four workers. Each makes its own table and reads its own copy of the fence, and of a graph with a list, a grid
  of 70 × 70 samples and a switch. Their results have to be those of a worker that runs alone.
- `test_dcc_proc_switch.cc`: the node types, the text, and runs with both choices.

**The threads under the sanitizer:** the CI job `gcc-tsan` runs every test without the labels `long` and `san_slow`. `test_proc_run` has `san_slow`, so
the threads have a program of their own, which must not get either label.

**Differences from the plan, or details that it left open**
- **`add_switch()` refuses snapshots, grids and `pair`,** which can't be on a link or belong to one definition. It takes lists.
- **For a script the error has node 0** and names the definition, since the script's nodes have no ids that an author knows.
- **`none` on a side is refused** by the check that all required inputs have.

**For stage 6**
- **A switch passes the `Datum` of its side on.** So `max_bytes` must not count it again. It shares the object and the `IdBook`.
- **The entries of the side that isn't chosen go unused** and will be among the first to be thrown out. Changing the choice back then runs those ops once more.
- **A strict run that is refused does no lookup.** It should not throw out entries or count as a run in which nothing was used.
- **`test_proc_switch` and `test_proc_threads` expect that nothing is thrown out** between two equal runs. They need a limit that is large enough.
- **Each worker has a cache with a limit of its own,** as the plan says.

**Not tested**
- With gcc and cl, on Linux, or under a sanitizer. Only clang-cl was run here. So the thread sanitizer hasn't seen `test_proc_threads` yet, and only CI can show it.
- `switch.TYPE` for an enum, a string or a list in a run. For an enum and a list only the signature is tested.
- G2 can't run: its ops have signatures only.
