# Script geometry: UberTopo's part (a pointer)

Status: **done.** Approved by the owner (2026-12-23), built on the branch `forgedcc/script-geometry`, and merged to
master after the owner's review (2026-12-23).

- **The plan is forgedcc's:** forgedcc `docs/plans/2026-12-22-script-geometry.md` ("the plan"). It was
  pressure-tested there by a fresh-context agent, and its §8 records what survived and what changed. This file
  exists because UberTopo's plans live in its own `docs/plans/` (the plan's D16); it does not repeat the design.
- **Why:** a TypeScript script in forgedcc should make, read and edit complexes, with undo, saving and drawing,
  through commands and the datapath. UberTopo gets no TS binding API of its own for now (coredcc's strategy, §7).
- **Who changed UberTopo:** forgedcc's script geometry session, through forgedcc's submodule checkout, on the branch
  `forgedcc/script-geometry`, with no PR. The code reached master in one merge commit at the end of the task (the
  plan's D11); a merge, not a rebase, since forgedcc pins the branch's commits.
- **DEC-027 holds:** the run parts (`ops/`, `topo/edit/`) don't include or link coredcc; only `dcc/` does.

## UberTopo's stages

| Stage | What UberTopo gains | Tests |
|---|---|---|
| 1 | `dcc/complex_members.h`: live members (`edges`, `origin`, `version`, keys of a face's loops, an edge's vertices and faces, a vertex's edges); the Edges case in `complex_api.h`'s helpers | `tests/dcc/test_dcc_members.cc` |
| 2 | `dcc/complex_views.h`: `ubertopo.Topology`, columns as Bytes; `dcc/ts/`: the TS views and iterators | `tests/dcc/test_dcc_views.cc`; forgedcc's `topology.test.ts` |
| 3 | `ops/` (library `ubertopo_ops`): `MeshArrays`, `build_from_arrays`; `dcc/complex_make.h`: `create`, `make`; `newObject`'s `location` | `tests/test_ops_arrays.cc`, `tests/dcc/test_dcc_make.cc` |
| 4 | `Editor::set_positions` (`topo/edit/editor_impl_positions.h`, `OpKind::SetPositions`); `EditSession::on_commit()`; `dcc/complex_positions.h`: `setPositions` | `tests/test_edit_set_positions.cc`, `tests/dcc/test_dcc_positions.cc` |
| 5 | `dcc/complex_columns.h`: `listColumns`, `addColumn`, `setColumn`, `readColumn` | `tests/dcc/test_dcc_columns.cc` |
| 6 | `ops/`: `box_arrays`, `prism_arrays`, `extrude_faces`, `cut_hole`; the commands `box`, `prism`, `extrude`, `cutHole` | `tests/test_ops_*.cc`, `tests/dcc/test_dcc_ops.cc` |
| 7 | `register_complex`'s comment lists every command | |

- **`dcc/ts/` has no TS check in UberTopo's CI** (the plan's D17). forgedcc's `tests/node/run.mjs` type-checks and
  runs it. A check here comes when UberTopo has other TS.
- **`UBERTOPO_COREDCC_TAG` is `01aa33a`** (`bde3e51`): the new code needs nothing newer from coredcc.
