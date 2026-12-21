# Plan: the complex's face queries search the face BVH

- **Status:** v2, after one fresh-context review (§5). **Implemented** (§5, "Implementation").
- **Follows:** `2026-12-01-complex-spatial.md` (SP1), `2026-12-02-complex-pick.md` (SP2),
  `2026-12-03-complex-region.md` (SP3), which left a BVH out; DEC-023.
- **Asked for by:** the coredcc-1 session, passing on a task from the owner (2026-12-20).
- **Goal:** in `dcc/complex_spatial.h`, the Face cases of `pick`, `closest_elements` and
  `elements_in_region` find their candidate faces by traversing `FaceBvh::treelets()`
  instead of looping over every row of `sc.tess`. The answers stay the same.

## 1. Scope

- **In:** the three Face cases; where the tree comes from and when; a near-first traversal by
  any distance (`spatial/tree.h`, `spatial/treelets.h`); tests; a bench.
- **Out:**
  - vertices and edges, which `FaceBvh` doesn't hold. A pick still scans them;
  - `AnyBvh` (DEC-023's one primitive per tree), needed only when an object has several trees;
  - using the tree to cull triangles inside a face. A candidate face still has all its
    triangles tested, as before.

## 2. Design

### 2.1 Candidates, then the code there was

- **The search only chooses rows** (`dcc/face_rows.h`). Each row goes through the existing
  code: the `FaceShapes` box test, then the shapes. A row too many costs time and changes
  nothing.
- **It must not miss a face that the box test lets through.** A node's box contains the
  blocks below it, and a face's blocks together cover its shapes:
  - a face with T(f): its blocks hold every triangle;
  - a face without T(f): one bad block, the box of all its points, which contains the loop
    segments that `FaceShapes` gives;
  - `NoTess` is the only built status without triangles, so no face has segments to show and
    no block.
- **Finite positions are a precondition.** A box built from a NaN doesn't contain its points.
  The editor doesn't refuse them, and `FaceBvh` has the same limit for its other users.
- **Planes (pick, region):** a node is skipped when `outside_any(planes, box)` holds.
  `boxOutside` is monotone under rounding (`region_clip.h`), so a rejected box means every
  box inside it is rejected.
  - A face whose own box passes can have no block that does. Then every triangle is outside
    some plane, so pick would have culled each one and region would have found none in.
- **Distance (closest):** near-first, and a node is skipped when its box is strictly farther
  than `sink.radius()`, which is tested again when the node is popped.
- **Units:** block coordinates are `to_double` values, the same as `FaceShapes`'s boxes. For
  Lattice both are raw, so nothing is scaled.
- **Duplicates and order:** a bitmap with one bit per row. Pick and region collect into it,
  then walk it, so rows come once each and ascending. That keeps `PickSink`'s ties and
  region's order.
- **Closest adds faces in tree order.** `NearSink` sorts by distance, then element, so its
  hits don't depend on the order of the calls as long as no tied face is skipped. A face is
  skipped only when strictly farther, and `radius()` has room for rounding.
- **`cull = false`** never uses the tree: it stays the linear reference.

### 2.2 The tree

- **Source:** `Editor::face_bvh()` (DEC-023), through `ComplexBlock::face_bvh()` beside
  `tess()`. `SpatialCache` keeps the copy.
- **It matches `sc.tess`:** it is taken right after `current()`, so the complex's stamps equal
  the cache's. A refill and `drop()` drop it.
- **Inside an open transaction** it follows by updates. Every primitive and every rollback
  syncs the editor's stamp (`editor_impl_txn.h`), so `face_bvh()` drops no cache between them.
- **Thread:** the block's owning thread, like `tess()`.

### 2.3 When a scan is better

- **Small complexes:** fewer than `kTreeFaces` (512) rows are always scanned.
- **After an edit:** the first `kScansFirst` (2) Face queries after a refill scan, because an
  update costs about that many scans. `localBounds` never takes the tree, and a drag that
  picks once a tick never updates it.
- **The first build** is much dearer than an update, so it waits until the block's scans have
  cost about as much: `scans * rows >= kBuildRows (8) * triangles`.
- **The budget:** a search visits at most one node for `kRowsPerNode` (8) rows, then scans.
  Without it, a search that meets most of the tree costs far more than a scan where a few
  faces have most of the blocks (the daylit road: 1,897 faces, 204k blocks).
- **An infinite radius** went through a scan until coredcc fixed `NearSink::radius()` (§2.4).
- `SpatialCache::face_search` forces a scan, or a tree without a budget, for tests and
  benches.

### 2.4 A limit in coredcc

- With an infinite query radius, `NearSink::radius()` computes `inf - inf` for its rounding
  room and returns infinity even when the sink is full (`nearest.cc`). No tree can skip
  anything then, so an unbounded nearest query scans, as before.
- Reported to coredcc-1, and fixed in coredcc `d4f718a` (2026-12-20): the sink's radius now
  shrinks once it holds `maxCount` hits, even for an infinite query.
- UberTopo's pin moved from `a1b0e39` to `d4f718a`, and the `std::isfinite(radius())` test in
  `for_each_near_face_row` was removed, so unbounded nearest queries now use the tree too.

## 3. Tests

- **`tests/dcc/test_dcc_face_rows.cc`**, the three queries by scan, by tree, and by tree within
  the budget:
  - a sheet of 2,500 faces with random heights, and one of 2,500 with 25 faces without T(f),
    each of which is also found by its loops;
  - the terrain sheet: 16 faces with 767 blocks, where every search meets faces many times and
    wide ones spend the budget;
  - ties, at equal distances and at distance 0, where the sink's radius is exactly the tie's;
  - edits, undo, a deleted face, and a drag's open transaction with a savepoint rolled back at
    each tick, with no cache built again;
  - when a query takes the tree.
- **The oracles** of `test_dcc_pick`, `test_dcc_region` and `test_dcc_spatial` alternate
  between scan and tree.
- **`test_dcc_random`** compares every face's distance by tree and by scan after each step.
- **`bench_dcc_faces`** measures both ways; the constants of §2.3 come from it.

## 4. Risks

- A region over everything is slightly slower through the tree than by a scan.
- Once the editor has a tree, every compact and the undo of one rebuilds it at once
  (`EditBvh::rebuild_if_used`), even if no query follows.
- The tree's memory is kept with the block from the first build on.

## 5. Record

### Review 1 (fresh context, 2026-12-20, by reading only)

- **High:**
  1. v1 wanted a guard on `Editor::face_bvh()` inside transactions, saying it would drop every
     cache at each tick. Wrong: primitives sync the stamp. → no editor change; a test of the
     drag.
  2. v1 scaled Lattice boxes by the quantum. Both sides are raw, so that would have missed
     faces. → no scaling.
- **Medium:**
  3. The tie test couldn't fail: the sink's radius exceeds the tie by the matrix's Frobenius
     norm, except at distance 0. → a tie at distance 0.
  4. `closest_on_triangle` doesn't clamp its weights, so a thin triangle's point might leave
     its block's box and make the answer depend on the order. → not changed: 400,000 random
     trials with thin triangles gave no point outside its box.
  5. NaN positions can lose a face. → stated as a precondition.
  6. Only a one-vertex update was costed. → the rule for the first build, and §4.
  7. The traversal was depth first, not near-first, and tested the radius only when pushing.
     → `Treelets::traverse_near`.
- **Low:** rounded crossing points in `triangle_in` might in theory pass a plane that rejects
  the block's box by an ulp; the face-box cull has had the same gap since SP3.

### Implementation (2026-12-20)

- **Found by measuring:** the budget, the rule for the first build and the scan for an
  infinite radius were not in v1. Without them the daylit road and the unbounded queries were
  slower than before.
- **Mutants:** 12 of 12 caught: a face given twice, bad blocks skipped (planes, near), only a
  leaf's first block read, the tree kept across a refill, no scan after the budget (planes,
  near), tied children and tied items skipped, built at once, updated at once, a node box short
  on one axis. The first run caught 9: the sheets have one block per face, so nothing was ever
  met twice and no budget ran out. → the terrain test.
- **Timings** (Release, `bench_dcc_faces`, ms, the fastest of 7 rounds; another session was
  building, so differences of a few tens of percent mean nothing):

  | query | sheet, 1,024 faces: scan / tree | 10,000: scan / tree | 99,856: scan / tree | daylit road: scan / tree |
  |---|---|---|---|---|
  | pick (vertices and edges still scanned) | 0.053 / 0.025 | 0.36 / 0.24 | 4.6 / 1.9 | 0.20 / 0.11 |
  | region, 20 px | 0.033 / 0.002 | 0.27 / 0.007 | 3.0 / 0.06 | 0.38 / 0.04 |
  | region, 200 px | 0.042 / 0.019 | 0.36 / 0.10 | 3.7 / 3.7 | 0.31 / 0.25 |
  | region, everything | 0.037 / 0.034 | 0.29 / 0.30 | 4.2 / 4.5 | 0.07 / 0.10 |
  | nearest, finite radius | 0.024 / 0.001 | 0.22 / 0.001 | 3.0 / 0.002 | 0.14 / 0.03 |
  | nearest, unbounded (after the pin moved to `d4f718a`) | 0.042 / 0.002 | 0.37 / 0.002 | 3.9 / 0.003 | 0.14 / 0.016 |
  | the tree's update after one vertex moved | 0.02 | 0.12 | 0.44 | 1.2 |
  | the tree's first build | 0.87 | 5.5 | 56 | 150 |

  - The tree column has the budget. Without it, a region over everything on the road took
    5.6 ms against 0.07.
  - On the road the tree isn't built until about 1,700 queries have scanned.
  - `bench_dcc_spatial`, old and new binaries in turn, 8 runs each: no difference beyond the
    noise in any pick, region, nearest or refill. Its queries on the road all scan.
- **After the pin moved to `d4f718a`:** Release, the same 29 tests pass; MSVC ASan,
  `test_dcc_face_rows`, `test_dcc_spatial` and `test_dcc_random`.
- **Suites:** Release, the 29 tests of dcc, the BVH and T(f). MSVC ASan, 14 of them (not the
  long road tests). Not run: the full suite, the other compilers and CI.
- **Build:** `test_dcc_spatial` needs `/bigobj` under MSVC's AddressSanitizer.
