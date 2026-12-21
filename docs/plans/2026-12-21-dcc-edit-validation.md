# Edits through a coredcc block check only what they touched

Status: **v2** (2026-12-21), approved by the owner in outline and revised after its fresh-context review. Being built.

- **Reported by:** forgedcc. Setting one face's `weight` on a cylinder with n sides took 0.4 s at n = 1,000 and 35 s at
  n = 9,998.
- **Cause:** `ComplexBlock` makes its `Editor` with the default options, and the default is `ValidateMode::Full`: a full
  validation of the whole complex after every primitive. It is meant as a test oracle.

## The change

1. **`ComplexBlock` sets `ValidateMode::Local`** on its editor, in `hold()`, which both constructors call. The editor then
   checks the rows each primitive touched, and what is around them.
2. **`complex_block<C>(lib, h)` returns null if the block isn't a complex of type C.** Today it casts whatever the block
   holds, which crashed a forgedcc test. Its comment then says so.

3. **`set_attr` on a custom column isn't validated,** and doesn't mark the editor's caches, as `set_attr_bulk` already
   does. No validator or cache reads a custom column. So setting `weight` costs nothing in proportion to the complex, in
   any mode, and builds no cache. A column that holds pool refs keeps the old path.
4. **The vertex check in `validate_local` looks up its edges** instead of scanning every edge for every vertex.
5. **A lower edge tolerance is checked at its vertices.** Checks at a vertex use the largest tolerance of its edges, so
   lowering or removing one can break a neighbour. `Full` refuses that; `Local` and `OnCommit` missed it.
   `set_edge_tol` and `disk_remove` now ask for the vertices to be checked (`recheck_vert`).
6. **`complex_ref` checks the block's type too.**
7. **`EditGrid`'s list of marks is kept short,** as `EditTess`'s is: undo and redo mark rows and never validate.

8. **A vertex move writes a radial cycle only if its order changed.** `set_position` re-sorts the faces around every edge of
   each face at the vertex. It wrote each cycle back even when it was the same, which marked every face around a large
   face for validation: 1,005 faces for one move beside a 1,000-sided one. Without this change such a move took longer in
   `Local` (0.83 s) than in `Full` (0.53 s). Other primitives still write, because some rely on those marks.
9. **`OnCommit` checks nothing if nothing was touched** (a transaction of custom values only).

`EditorOptions`' own default stays `Full`: tests rely on it as the oracle.

## Why `Local` and not `OnCommit`

- `OnCommit` checks once, at the outermost commit. An interactive command (`EditCommand::update`) keeps an outer
  transaction open for the whole drag, so nothing would be checked until the end. The drag would show invalid geometry,
  and its commit would then fail and lose the whole drag.
- `Local` refuses the bad update and leaves the drag open, as `Full` does today.
- `OnCommit` would be faster for many primitives in one transaction (below), and either is far faster than today.

## Measured

In the editor alone, on a cylinder:

| | n = 1,000 | n = 2,000 | n = 9,998 |
|---|---|---|---|
| One weight, before | 365 ms | 1,300 ms | 35 s (forgedcc, through coredcc) |
| One weight, now | 0.01 ms | – | 0.01 ms |
| A rim vertex moved, before (triangulated sides) | 0.52 s | – | – |
| A rim vertex moved, now | 0.29 s | 1.04 s | – |

- **Memory:** the first edit that is validated builds the editor's face grid and triangle cache. A small block grows by
  36 KiB, one of 10,000 faces by 17.6 MB. Most of a small block's part is the cache's keys, which
  `2026-12-21-tess-cache-small.md` makes smaller. Setting a custom value builds neither.

## What changes in behaviour

- **A complex that is already invalid somewhere can be edited elsewhere.** Today every edit of it is refused. This matters
  for files: reading one checks its topology, not its geometry, and the first edit used to find a fault there. Now
  `validate(k, ValidateLevel::Global)` has to be called for that. `create_complex_block`'s comment says so. Validating on
  load isn't added: it would cost what this plan removes, once per file.
- **`rebuild_regions`** checks what reads regions, not the whole complex.
- **Which edits of a valid complex are refused** is meant to stay the same. `test_edit_random` holds `Local` to `Full` by
  hash for the primitives it runs. It doesn't run `set_edge_tol`, `set_attr`, `set_side_hint`, `set_face_surface` or
  `set_coedge_pcurve`.

## Not in this plan

- Moving a vertex of a face with very many sides stays quadratic: the face's own check tests every pair of its sides.
  `Full` has the same cost today.

## Tests

- **`test_dcc_commands`:**
  - both constructors' editors are in `Local`;
  - a drag with an update that runs a wire through a face: refused by validation (`WireCrossesFace`), the drag still open,
    then committed. In the middle, and as the last update;
  - `complex_block` and `complex_ref` give null for another type of block and for a null handle.
- **`test_dcc_render`:** `render_face_ref` gives a null reference for another type of block.
- **`test_dcc_random`:** every block passes the full validation every 50 steps.
- **`test_edit_curves`:** a tolerance that a neighbour relies on can't be lowered or removed, in all three modes.
- **`test_edit_attr_bulk`:** one custom value builds no cache, leaves no marks, and is undone, redone and rolled back.
- **`test_edit_primitives`:** a vertex move that changes the order of the faces around an edge, and one that doesn't.
- **`test_validate_local`:** an edge missing from its vertex's disk cycle.
- **Mutants:** `OnCommit`, `None` and `Full` for `Local`; each type check removed; each `recheck_vert` removed; the vertex
  check's lookup broken; `set_attr` marking again; the new order not compared, or always written.

## Docs

`dcc/complex_block.h`'s comments, and `docs/debugging.md` (the symptom, "one small edit takes seconds on a large complex").

## Review of v1 (fresh context, 2026-12-21)

Taken:

- Edits next to a many-sided face stayed quadratic in `Local`. Measured: slower than `Full` for a vertex move. The scan the
  review named (change 4) wasn't the cause; change 8 was. Hence also change 3. (A `weight` on the cylinder's end itself
  took 6 ms, not the quadratic time the review expected.)
- `Local` missed edits that lower or remove a tolerance. Hence change 5.
- "Blocks read from a file are validated in full" was false. The behaviour is now stated.
- The tests couldn't tell `Local` from `None`. The drag test now needs the validator to refuse.
- `complex_ref`, `rebuild_regions` and the grid's marks were missing.

Noted, unchanged: compacting costs more once the grid exists; debug builds still hash the whole complex at each commit
(`verify_redo`); a block's `byteSize` doesn't count the editor's caches.
