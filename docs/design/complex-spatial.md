# Complex spatial queries: pick, box select and the face BVH

- **Status:** bounds, the cache and the EditCommand notices (SP1), pick (SP2), box select (SP3) and
  the face-BVH choice (2026-12-20) are built. §5 covers SP1.
- **Where:** `dcc/complex_spatial.h` (slots), `dcc/region_clip.h` (shape tests),
  `dcc/face_rows.h` (candidate rows from the tree). Tests: `tests/dcc/test_dcc_pick.cc`,
  `test_dcc_region.cc`, `test_dcc_spatial.cc`, `test_dcc_random.cc`; timings in
  `bench_dcc_spatial` and `bench_dcc_faces`.
- **Coredcc side:** DEC-023 (one `AnyBvhSource` primitive per tree). The slots are coredcc's
  `pick` and `elementsInRegion`, both optional; `closestElements` is required.

## 1. What the slots answer

- **Elements are rows.** A hit names a vertex, edge or face row of the complex as it was at
  the last `evaluateScene`. Rows past `INT32_MAX` are not reported.
- **Shown geometry** (the same as `closestElements`):
  - Point: each live vertex.
  - Edge: each live edge's flattened chain, as segments.
  - Face: T(f)'s triangles. A face whose T(f) fails is given by its loop segments.
    Segments are thin, so they never occlude.
  - A face with no shown geometry (empty points or box) is skipped. An empty box is
    inverted, and `boxOutside` would call it "not outside".
- **Space:** the complex's tile-local frame. The object's transform carries the origin.
- **Order:** domains Point, Edge, Face; rows ascending within each.
- **Pick** feeds `PickSink`:
  - the sink keeps a hit by the domain last set, so `sink.element(domain, row)` must be
    called before every element's shapes, including faces given only to occlude;
  - faces are given when Face is wanted **or** occlusion is on (the default), so a face hides
    what is behind it even when faces are not wanted. Their loop segments are given only
    when Face is wanted.
- **Box select** (`elementsInRegion`) answers "touch": an element is returned when some point
  of its shown geometry lies inside every half-space of the query.
  - A box drawn wholly inside a face whose T(f) failed misses it.
  - Object mode (`pickRegion` with no domain) asks Point, then Edge, then Face, and takes
    the object on the first non-empty answer. A face covering the box with no vertex or edge
    in it is found on the third call.
  - Enclose (the whole element inside) is not offered: the slot has no mode argument.
    Whether the owner wants it is open (it would need a coredcc change).
- **Errors:** none. The slots set no sticky error and change nothing.

## 2. Culling is exact

- **Planes:** six, in object space, unnormalised: four sides, near and far. A finite
  `maxViewDistance` replaces the far plane when nearer.
- **Why a culled answer equals an unculled one:** every plane sum runs in `boxOutside`'s order.
  Floating-point rounding is monotone, so a box that `boxOutside` rejects has every shape in it
  rejected, and a box that `inside_all` accepts has every corner accepted. The tests compare
  culled and unculled answers and expect them equal.
- **Tolerance** is coredcc's `outsidePlane`: a shape is outside a plane when its largest
  `n·p + w` over its corners is below `-8ε·size`, where `size` is `|w| + Σ|nₐ|·max|pₐ|`.
  Box and shape use the same rule, so a culled element has every shape outside too.
  Pick's side planes already widen by `1e-12` of their translation terms, so the rounding
  excludes nothing shown.
- **Cull order:**
  - a face that is not live, has no points or has an empty box is skipped before any box test;
  - an element whose box is outside one plane is rejected;
  - an element whose box is inside every plane is accepted without testing its shapes
    (`inside_all`). A large selection box takes most faces this way;
  - otherwise each shape's own box is tested, then the exact test.
- **Per shape matters.** A heightfield face's box spans the whole terrain, so without a
  per-triangle and per-segment cull a pick sends every triangle through the sink's clipping.
- **Shape tests:**
  - point: no plane has it outside;
  - segment: Cyrus-Beck clipping of the parameter interval;
  - triangle: Sutherland-Hodgman clipping as a polygon (at most nine vertices, fixed buffer);
  - a shape with a non-finite corner is out before any clipping.
- **Degenerate planes:** an invalid view gives plane 0 a zero normal and `w = -1`, so every
  shape is out. A zero normal with `w >= 0` (no far plane, or a default region) excludes nothing.
- **Cost** (Release, daylit road, 1,897 faces): an unculled pick 29–41 ms, a warm culled pick
  0.07–0.08 ms. The first pick after a refill fills T(f), 250–330 ms; that is the cost to expect
  on a host that picks on hover after load.

## 3. Face queries use the face BVH only when it pays

- **Candidates, then the same code.** The tree chooses rows. Each row then goes through the
  existing box and shape tests, so a row too many costs time and changes nothing.
- **Coverage rule:** a node's box contains the blocks below it, and a face's blocks cover its
  shapes. A face without T(f) is one bad block holding the box of all its points, which contains
  the loop segments. So no face the box test would accept is missed.
- **Precondition:** finite positions. A box made from a NaN does not contain its points, and the
  editor does not refuse NaN positions.
- **Scan or tree** (`SpatialCache::face_search`, constants in `face_rows.h`):
  - fewer than 512 rows: always scan;
  - the first 2 Face queries after a refill scan, since an update costs about that much;
  - the first build waits until the block's scans have cost about as much as a build:
    `scans * rows >= 8 * triangles`;
  - a search visits at most one node per 8 rows of budget, then scans. Without the budget, a
    search over most of the tree costs far more than a scan where a few faces hold most blocks
    (the daylit road: 1,897 faces, 204k blocks; a region over everything took 5.6 ms against 0.07 ms);
  - `cull = false` never uses the tree (the oracle).
- **Infinite radius:** coredcc's `NearSink::radius()` stayed infinite when full, so unbounded
  nearest queries scanned until coredcc `d4f718a`. See `debugging.md`.
- **Measured** (Release, ms, scan / tree): a region of 20 px on 99,856 faces 3.0 / 0.06;
  nearest with a finite radius on the same 99,856 faces 3.0 / 0.002. Pick is the exception:
  its vertex and edge scans are not replaced, so the tree saves less (4.6 / 1.9 ms on that model).
- **Tree maintenance:** an update after one vertex moved costs 0.4 ms on 99,856 faces; the first
  build 56 ms on that model. Every compact, and its undo, rebuilds the tree at once even if no query
  follows (`EditBvh::rebuild_if_used`).

## 4. Not covered here, and open

- Persistent IDs are not reported; hits name rows.
- Instances and AnyBvh splitting are out of scope (DEC-023 lists them as open).
- Box select on a failed face misses boxes inside it (a rare case: `NoTess` faces).
- Vertices and edges have no tree: pick and box select scan their cached arrays, with the cull above.

## 5. Bounds, the cache and notices (SP1)

- **Slots:** `Spatial` on `ubertopo.Complex` (`localBounds`, `domains`, `closestElements`) and
  `Invalidation` (`invalidate` drops the cache). Registered in `dcc/complex_spatial.h`: `registerAdaptor`
  for Spatial, then Invalidation, under `complex_type_name<C>()`. One bind function binds all four
  slots, since coredcc keeps one descriptor per name. Only `C = double` is registered.
- We rejected a layout wrapper. A wrapper like testapp's `BoxShape` would be unsound, because
  `ComplexBlock` is not standard-layout.
- **Elements are rows** of their group (vertex, edge or face). A hit names the row as the complex
  was at the last `evaluateScene`. Rows are reused after a delete, and compact renumbers them.
  Rows past `INT32_MAX` are not reported. Persistent IDs are not reported; read them through the
  datapath. (Open: OQ-S1, in todos.md.)
- **Space** is tile-local (`geom::to_double3` of stored points). UberTopo does **not** add the frame origin
  anywhere, because the object transform carries the origin.
  - `ubertopo.complex.newObject` (`dcc/complex_object.h`) sets `location` to the origin, no rotation,
    unit scale. A host that calls `core.object.new` itself must do the same.
  - coredcc's reserved `dataMatrix` takes the origin when it is built, so children are not shifted.
  - `ubertopo.Complex` has `coredcc.ObjectData` as its parent struct; without it `core.object.new`
    refuses a complex as an object's data.
- **Bounds** are the box of: every live vertex; every live curved edge's flattening points; every
  surfaced face's interior points (`Skeleton::face_points`). That set holds every T(f) corner and
  every point `closestElements` can report, so each hit lies inside `localBounds`, as
  `nearestInScene` requires. No live vertex: empty box, no hits. A non-finite position cannot be stored.
  - A face whose T(f) fails is found by its loop segments.
  - A curved edge that fails to flatten (`edge_failed`) has no interior points: it is reported as its
    chord, and its carrier can lie outside the bounds.
- **Closest queries:** scan the cached arrays in ascending row order. An element is skipped only when
  its box is strictly farther than `sink.radius()`. No sticky error. Another domain adds nothing.
  Face queries use the face BVH (§3).
- **Cache** (`SpatialCache` in `complex_block.h`; filled in `complex_spatial.h`):
  - Holds the stamps, the box, flat arrays for vertex rows and edge chains, one kept entry per edge
    row and per face row, and face triangles built lazily on the first Face query. A bounds-only
    scene never builds T(f).
  - Filled from the complex alone (its const API and a local Skeleton). It never calls the editor,
    so no editor cache is flushed.
  - Refills when `tess_stamps(k)` or the `.live` columns of vertices and edges change. Not
    `Complex::version()`: that is a maximum of stamps, so an undo can return it to an old value over
    other geometry.
  - **Edge entry key:** curve ref, `.e.range`, and both end vertices' positions. `flatten_edge` drops
    rounded points equal to an end, so the positions are inputs.
  - **Face entry key:** surface ref, projection axis, and each loop coedge's start vertex position,
    edge row, sense and the edge entry's `gen`. It is built from `FacePoints::gather` without a
    skeleton, so checking it flattens nothing.
  - All entries drop when `k.geom`'s version or `.g.skeleton_tol`'s stamp moves. A pool ref cannot key
    an entry across a collect: a collect frees a slot and a later intern reuses it. The pool version
    moves on every collect that frees something and on every intern miss, so entries drop then too.
  - **Threads:** one call at a time, from the thread that runs `evaluateScene`, `pickScene` and
    `nearestInScene`. Neither the cache nor `Skeleton` is locked; a host calling from other threads
    must serialise the calls.
- **Cost** (Release, daylit road: 2,073 vertices, 3,969 edges, 1,897 faces; ms from
  `bench_dcc_spatial`; runs varied by up to 2x):

  | Case | ms |
  |---|---|
  | `Skeleton::warm()` alone (curved edges 1,490; face samples 140) | 1,590 |
  | full refill; first Face query after it | 1,500; 250 |
  | cached `localBounds` | 0.003 |
  | refill after one vertex moved (3 curved edges, 2 faces) / after its undo | 1.6 / 1.5 |
  | unbounded nearest Point / Edge / Face (before the face tree) | 0.011 / 0.28 / 4.5 |

- **Notices** (EditCommand). coredcc's evaluator needs the following notices (see below):
  - The evaluator keeps a box only for a type with `Invalidation`, and drops it only on a ChangeBus
    notice of the block with Topology or Positions aspects. So every change to a held complex must
    notify.
  - Notify on every exit of exec, undo, redo and `update()` once the block is resolved: `update()`
    (live update) always; exec's failure after a partial take-back; undo's refusal in pass 2; redo's
    refusal after a partial redo. An extra notice costs one re-read; a missing one leaves a stale scene.
  - `setValue` notifies mid-transaction. With stamp keys, a rollback moves the stamps again, so a
    listener's refill at those stamps is refilled after the rollback.
- **Rejected alternatives:**
  - Keying the cache on a dropped-on-notice flag (v1): it depended on the notices that were missing,
    and on a mid-transaction notice. Replaced by stamp keys.
  - Keying on `Complex::version()`: not monotone under undo.
  - Boxing T(f) corners without building T(f) (v1): contradicted the lazy T(f). The box is now the
    warm skeleton's points.
  - Using the editor's FaceBvh or caches: they flush the editor's marks, and a `Spatial` call must
    change nothing.
  - Persistent IDs as hits: `NearHit::element` is an `int32_t`, so it would need a coredcc change.
- **Assumptions** (checked against coredcc at SP1): slots are called with the block's data pointer;
  the evaluator keeps a box only for an `Invalidation` type in `CapMode::Table`; `EditCommand::notify`
  passes `kAllAspects`; no two Spatial slots run on different threads at once; a warm `Skeleton` has
  every point a face or edge has, apart from failed edges.
- **Tests:**
  - `tests/dcc/test_dcc_spatial.cc`: bounds over five complexes (box, curved edge, loose vertex and
    wire with dead rows, terrain, empty) including a nonzero origin; closest hits against a brute-force
    oracle; the cache through exec, undo, redo, drags and a cancel; kept entries; notices; the scene;
    `newObject`.
  - `tests/dcc/spatial_check.h`: `fresh_bounds`, `same_box`, `entries_fresh`.
  - `test_dcc_random.cc`: after each step, every live block's bounds and kept entries are checked.
    Deleted blocks are skipped (they answer no interface).
  - Mutants caught: `update()` without its notice; failed exec without its notice; cache never
    refilled; bounds without face interior points; edges pruned at half the radius; face key missing
    the gens, loop points or surface; edge key missing the range or end positions; no loop fallback.
  - Kept as a guard, not a gap: refill stamps without `.live` (equivalent on every editor path, since
    `free` touches the row).
  - Not caught: no drop when `k.geom`'s version moves. Showing it needs a collect and a slot reuse
    between two refills.

