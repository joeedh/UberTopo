# Generated output in a document (milestone K1): outcome

- **Status:** stage 1 of 5 is built, on the branch `procedural/generated-output`. It isn't merged.
- The plan is [2026-12-24-generated-output.md](2026-12-24-generated-output.md).

## Stage 1: the new coredcc, one table with all ops, the kit (2026-12-25)

### What is built

- **coredcc is `172d291`** (`UBERTOPO_COREDCC_TAG`). UberTopo's code needed no change for it.
- **`shape::add_all_ops(table, why)`** (`source/ubertopo/shape/all_ops.h`) puts all types and ops of buildings, barriers and power lines into a table. It includes nothing of coredcc.
  - The tests had this list in two places. Both call the function now.
- **The kit `ubertopo.procedural`** (`source/ubertopo/dcc/proc/kit.h`), version 1. It needs the kit `ubertopo`.
  - It registers the graph kind, a node type for each op, the node type of scripts, and the socket types that the ops use.
  - It also calls coredcc's function that registers the graph block and the commands on graphs. These stay coredcc's, and a host may have registered them before.
- **`dcc::kit_ops(rt)`** gives the table of the kit, and the kinds of snapshots, which are none so far. It gives null if the kit isn't loaded or failed to load.
  - They are kept in an extension of the `Runtime`, so each `Runtime` has its own, and they live as long as it does.
  - The alternative was one table for the whole process. Then two `Runtime`s would share something that neither of them owns.
- **A host that doesn't load the kit** has no graph kind and no node of it.

### What differs from the plan

- The kit doesn't register the block type yet, because stage 2 makes it.
- The plan didn't mention coredcc's graph commands. Without them nobody could edit a graph in a host that loads only UberTopo's kits.
- `ubertopo_dcc_proc` links `ubertopo_shape` now. forgedcc has to link only `ubertopo_dcc_proc` in stage 3, which brings `proc`, `shape` and `dcc` with it.

### What is tested

| Test | What it checks |
|---|---|
| `test_shape_all_ops` | The types and ops, with versions, inputs, outputs and parameters, against `tests/data/proc/all_ops.txt`. The file was written from the old list before the tests changed to the function. A second call for the same table is refused, and names the op or type |
| `test_dcc_proc_kit` | In a `Runtime` that refuses registrations outside kits: the kit is refused without `ubertopo` and when it is added twice; `validateAll` passes; the kind, every node type and some socket types belong to the kit, and the graph commands to coredcc; two `Runtime`s at once, one of which goes away first |
| `test_dcc_proc_kit` | A graph made with commands gives the right number with the kit's table, also after undo and redo. The building of plan 5 (G1), made with undoable edits, gives the same texts and hashes as before |
| `test_proc_kept_texts` | Unchanged: the kept texts read and give their hashes |

- **Run on Windows with clang, RelWithDebInfo:** the 18 programs `test_dcc_proc*`, 3 programs `test_proc_b*`, `test_shape_all_ops`, `test_proc_kept_texts`, `test_dcc_datapath` and `check_coredcc_includes`. All 25 passed.

### What isn't tested

- **UberTopo by itself with the new tag.** The local build is part of forgedcc and uses forgedcc's checkout of coredcc, which is at `172d291`. Only CI clones the tag.
- **Other compilers and the sanitizers.** CI does that.
- **The kit in forgedcc's host.** That is stage 3.

### For stage 2

- **Get the table with `dcc::kit_ops(rt)`.** A `ProcBridge` and `proc::run()` need its `table` and `snapshots`. Both keep their addresses until the `Runtime` goes away, so `Generators` has to go away before the `Runtime`.
- **Register the block type and its commands in `register_kit()`** in `dcc/proc/kit.cc`.
- **In tests,** `Doc` and `ProofDoc` take a function that loads the kits. `load_kits()` in `test_dcc_proc_kit.cc` is one. `ProofDoc(load_kits, building_recipe(), test::proof_hashes, 0, true)` makes G1 in such a host.
- **A new op** goes into `add_all_ops()`, and `test_shape_all_ops --write DIR` writes the file again. A changed line in it means that an op has changed, which [PD-017](../procedural-decisions.md#pd-013-to-pd-017-the-evaluator-cores-five-questions-2026-12-23) forbids for the ops in the kept texts.
